// Copyright (C) Explorer++ Project
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE in the top level directory

/*
 * Creates and manages a 'display window'. This window
 * can be used to show various information (e.g. file
 * information) and is drawn with a gradient background.
 *
 * Icon:
 * The icon passed in when this class is created will be
 * drawn at 48x48 pixels. To avoid drawing issues, the
 * icon itself should be 48x48 pixels.
 *
 * Text drawing:
 * Text will be drawn in columns. Text height (and width)
 * is calculated, and once a particular column is full,
 * text will be placed in the next column.
 */

#include "stdafx.h"
#include "DisplayWindowView.h"
#include "Config.h"
#include "DisplayWindowViewDelegate.h"
#include "PopupMenuView.h"
#include "../Helper/WindowHelper.h"
#include "../Helper/WindowSubclass.h"

/* Custom (preview pane): the pane is drawn as a header, a preview block and aligned detail rows.
   The old fixed indent / two-column flow is gone, so those constants are no longer used. */
#define MAIN_ICON_LEFT 20
#define MAIN_ICON_TOP 20

/* Determines how much spacing there is
at the top and bottom of the thumbnail. */
#define THUMB_HEIGHT_DELTA 20

DisplayWindowView::DisplayWindowView(HWND parent, const Config *config) :
	ViewBase(CreateDisplayWindow(parent)),
	m_config(config),
	m_font(CreateFontIndirect(&m_config->displayWindowFont.get()))
{
	m_bSizing = FALSE;
	m_hbmThumbnail = nullptr;
	m_bShowThumbnail = FALSE;
	m_bThumbnailExtracted = FALSE;
	m_bThumbnailExtractionFailed = FALSE;

	InitializeCriticalSection(&m_csDWThumbnails);

	AddSubclass(std::make_unique<WindowSubclass>(GetHWND(),
		std::bind_front(&DisplayWindowView::WndProc, this)));

	// Custom (preview pane): bold for the name in the header, small for the type line.
	CreateVariationFonts();

	m_connections.push_back(m_config->displayWindowCentreColor.addObserver(
		std::bind(&DisplayWindowView::InvalidateWindow, this)));
	m_connections.push_back(m_config->displayWindowSurroundColor.addObserver(
		std::bind(&DisplayWindowView::InvalidateWindow, this)));
	m_connections.push_back(m_config->displayWindowFont.addObserver(
		std::bind(&DisplayWindowView::OnFontConfigChanged, this)));
	m_connections.push_back(m_config->displayWindowTextColor.addObserver(
		std::bind(&DisplayWindowView::InvalidateWindow, this)));
	m_connections.push_back(m_config->displayWindowVertical.addObserver(
		std::bind(&DisplayWindowView::InvalidateWindow, this)));

	FAIL_FAST_IF_FAILED(GetDefaultFolderIconIndex(m_defaultFolderIconIndex));

	FAIL_FAST_IF_FAILED(SHGetImageList(SHIL_EXTRALARGE, IID_PPV_ARGS(&m_systemImageList)));
	FAIL_FAST_IF_FAILED(m_systemImageList->GetIconSize(&m_folderIconWidth, &m_folderIconHeight));
}

DisplayWindowView::~DisplayWindowView()
{
	DeleteCriticalSection(&m_csDWThumbnails);
}

HWND DisplayWindowView::CreateDisplayWindow(HWND parent)
{
	static bool classRegistered = false;

	if (!classRegistered)
	{
		auto res = RegisterDisplayWindowClass();
		CHECK(res);

		classRegistered = true;
	}

	HWND displayWindow = CreateWindow(CLASS_NAME, L"", WS_VISIBLE | WS_CHILD | WS_CLIPSIBLINGS, 0,
		0, 0, 0, parent, nullptr, GetModuleHandle(nullptr), nullptr);
	CHECK(displayWindow);

	return displayWindow;
}

ATOM DisplayWindowView::RegisterDisplayWindowClass()
{
	WNDCLASS windowClass = {};
	windowClass.style = CS_HREDRAW | CS_VREDRAW;
	windowClass.lpfnWndProc = DefWindowProc;
	windowClass.cbClsExtra = 0;
	windowClass.cbWndExtra = 0;
	windowClass.hInstance = GetModuleHandle(nullptr);
	windowClass.hIcon = nullptr;
	windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
	windowClass.hbrBackground = nullptr;
	windowClass.lpszMenuName = nullptr;
	windowClass.lpszClassName = CLASS_NAME;
	return RegisterClass(&windowClass);
}

void DisplayWindowView::SetDelegate(DisplayWindowViewDelegate *delegate)
{
	m_delegate = delegate;
}

void DisplayWindowView::SetFolderIconIndex(int iconIndex)
{
	m_folderIconIndex = iconIndex;

	InvalidateWindow();
}

void DisplayWindowView::BufferText(const std::wstring &text)
{
	m_lines.push_back(text);

	InvalidateWindow();
}

void DisplayWindowView::ClearBuffer()
{
	m_lines.clear();
	// Custom: tells a late folder-size result that the preview has moved on.
	m_bufferGeneration++;

	InvalidateWindow();
}

void DisplayWindowView::SetThumbnail(const std::wstring &filePath)
{
	m_bShowThumbnail = true;

	CancelThumbnailExtraction();

	if (m_hbmThumbnail)
	{
		DeleteObject(m_hbmThumbnail);
	}

	m_iImageWidth = 0;
	m_iImageHeight = 0;
	m_bThumbnailExtracted = FALSE;
	m_bThumbnailExtractionFailed = FALSE;
	m_thumbnailImageFile = filePath;

	InvalidateWindow();
}

void DisplayWindowView::ClearThumbnail()
{
	m_bShowThumbnail = false;

	InvalidateWindow();
}

LRESULT DisplayWindowView::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg)
	{
	case WM_LBUTTONUP:
		m_bSizing = FALSE;
		ReleaseCapture();
		break;

	case WM_MOUSEMOVE:
		return OnMouseMove(lParam);

	case WM_LBUTTONDOWN:
		OnLButtonDown(lParam);
		break;

	case WM_CONTEXTMENU:
		OnShowContextMenu({ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) });
		break;

	// Custom: the folder-size worker finished, so the (already measured) result can be added.
	case WM_FOLDER_SIZES_READY:
		if (m_delegate)
		{
			m_delegate->OnFolderSizesReady();
		}
		return 0;

	case WM_ERASEBKGND:
		return 1;

	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		HDC hdc;
		RECT updateRect;
		RECT rc;

		GetUpdateRect(hwnd, &updateRect, FALSE);
		GetClientRect(hwnd, &rc);

		hdc = BeginPaint(hwnd, &ps);

		Draw(hdc, &rc, &updateRect);

		EndPaint(hwnd, &ps);
	}
	break;
	}

	return DefSubclassProc(hwnd, msg, wParam, lParam);
}

void DisplayWindowView::InvalidateWindow()
{
	RedrawWindow(GetHWND(), nullptr, nullptr, RDW_INVALIDATE);
}

void DisplayWindowView::OnFontConfigChanged()
{
	m_font.reset(CreateFontIndirect(&m_config->displayWindowFont.get()));
	CreateVariationFonts();
	InvalidateWindow();
}

void DisplayWindowView::CreateVariationFonts()
{
	LOGFONT logFont = m_config->displayWindowFont.get();

	// Bold: the name in the header should stand out from the details below it.
	logFont.lfWeight = FW_SEMIBOLD;
	m_fontBold.reset(CreateFontIndirect(&logFont));

	// Small: the type line and the keys read as secondary information.
	logFont = m_config->displayWindowFont.get();
	logFont.lfHeight = logFont.lfHeight + (logFont.lfHeight / 6);
	m_fontSmall.reset(CreateFontIndirect(&logFont));
}

void DisplayWindowView::Draw(HDC hdc, RECT *rc, RECT *updateRect)
{
	HDC hdcMem = CreateCompatibleDC(hdc);
	HBITMAP hBitmap = CreateCompatibleBitmap(hdc, rc->right - rc->left, rc->bottom - rc->top);
	HGDIOBJ hOriginalObject = SelectObject(hdcMem, hBitmap);

	DrawBackground(hdcMem, rc);

	// Custom (preview pane): header, then the preview, then the details. Nothing is drawn in a second
	// column, so a narrow pane never cuts text in half.
	int detailsTop = DrawHeader(hdcMem, rc);

	if (detailsTop > 0)
	{
		detailsTop = DrawSummary(hdcMem, rc, detailsTop);
		detailsTop = DrawPreviewBlock(hdcMem, rc, detailsTop, rc->bottom);
		DrawDetails(hdcMem, rc, detailsTop);
	}
	else
	{
		// Nothing is selected (or the folder is empty): say so instead of an empty gradient.
		DrawEmptyState(hdcMem, rc);
	}

	BitBlt(hdc, updateRect->left, updateRect->top, rc->right, rc->bottom, hdcMem, updateRect->left,
		updateRect->top, SRCCOPY);

	SelectObject(hdcMem, hOriginalObject);
	DeleteObject(hBitmap);
	DeleteDC(hdcMem);
}

int DisplayWindowView::DrawHeader(HDC hdcMem, RECT *rc)
{
	if (m_lines.empty())
	{
		return 0;
	}

	const int padding = 16;
	const int iconSize = 40;

	// The first line is the name (file name, or the folder name), the second one is its type.
	const std::wstring &name = m_lines.at(0);
	std::wstring type = m_lines.size() > 1 ? m_lines.at(1) : std::wstring();

	int textLeft = padding + iconSize + 12;
	int textWidth = std::max(10, static_cast<int>(rc->right) - textLeft - padding);

	int folderIconIndex = m_folderIconIndex ? *m_folderIconIndex : m_defaultFolderIconIndex;
	// The image list is the extra-large one (256 px); drawing it at the icon size keeps the header
	// compact instead of pushing everything down.
	ImageList_DrawEx(reinterpret_cast<HIMAGELIST>(m_systemImageList.get()), folderIconIndex, hdcMem,
		padding, padding, iconSize, iconSize, CLR_NONE, CLR_NONE, ILD_TRANSPARENT);

	SetBkMode(hdcMem, TRANSPARENT);
	SetTextColor(hdcMem, GetTextColour().ToCOLORREF());

	HGDIOBJ hOriginalFont = SelectObject(hdcMem, m_fontBold.get());

	RECT rcName = { textLeft, padding - 2, textLeft + textWidth, padding + 24 };
	DrawText(hdcMem, name.c_str(), -1, &rcName,
		DT_LEFT | DT_TOP | DT_NOPREFIX | DT_SINGLELINE | DT_END_ELLIPSIS);

	SelectObject(hdcMem, m_fontSmall.get());

	RECT rcType = { textLeft, padding + 22, textLeft + textWidth, padding + 44 };
	DrawText(hdcMem, type.c_str(), -1, &rcType,
		DT_LEFT | DT_TOP | DT_NOPREFIX | DT_SINGLELINE | DT_END_ELLIPSIS);

	SelectObject(hdcMem, hOriginalFont);

	int headerBottom = padding + iconSize + 14;

	// A hairline under the header separates it from the preview without needing a full border.
	Gdiplus::Graphics graphics(hdcMem);
	Gdiplus::Pen separator(GetDimColour());
	graphics.DrawLine(&separator, (float) padding, (float) headerBottom, (float) (rc->right - padding),
		(float) headerBottom);

	return headerBottom + 12;
}

// Draws the preview box between `top` and `bottom` and returns where the details should start.
int DisplayWindowView::DrawPreviewBlock(HDC hdcMem, RECT *rc, int top, int bottom)
{
	const int padding = 16;

	// The preview gets a share of the pane, but the details below it matter more: the block is capped
	// so a tall pane doesn't leave a large empty gap.
	int previewHeight = std::max(0, std::min((bottom - top) * 2 / 5, 220));

	m_previewRect.left = padding;
	m_previewRect.right = rc->right - padding;
	m_previewRect.top = top;
	m_previewRect.bottom = top + previewHeight;

	if (m_bShowThumbnail)
	{
		if (!m_bThumbnailExtracted)
		{
			ExtractThumbnailImage();
			return m_previewRect.bottom + 10;
		}

		if (!m_bThumbnailExtractionFailed && m_hbmThumbnail)
		{
			if (m_iImageWidth > 0 && m_iImageHeight > 0)
			{
				BITMAP bm = {};

				if (GetObject(m_hbmThumbnail, sizeof(bm), &bm) == sizeof(bm) && bm.bmWidth > 0
					&& bm.bmHeight > 0)
				{
					// Keep the aspect ratio and fit inside the box (never stretch).
					double scale = std::min(
						static_cast<double>(m_previewRect.right - m_previewRect.left) / bm.bmWidth,
						static_cast<double>(previewHeight) / bm.bmHeight);
					int drawWidth = std::max(1, static_cast<int>(bm.bmWidth * scale));
					int drawHeight = std::max(1, static_cast<int>(bm.bmHeight * scale));

					int x = m_previewRect.left
						+ ((m_previewRect.right - m_previewRect.left) - drawWidth) / 2;

					HDC hdcSrc = CreateCompatibleDC(hdcMem);
					HGDIOBJ hOldBitmap = SelectObject(hdcSrc, m_hbmThumbnail);

					SetStretchBltMode(hdcMem, HALFTONE);
					SetBrushOrgEx(hdcMem, 0, 0, nullptr);
					StretchBlt(hdcMem, x, m_previewRect.top, drawWidth, drawHeight, hdcSrc, 0, 0,
						bm.bmWidth, bm.bmHeight, SRCCOPY);

					SelectObject(hdcSrc, hOldBitmap);
					DeleteDC(hdcSrc);
				}
			}

			return m_previewRect.bottom + 10;
		}
	}

	// No thumbnail (a folder, or a file Windows can't preview): one centred icon keeps the pane
	// looking deliberate instead of half empty. It is drawn at a fixed size, because the image list
	// holds 256 px icons.
	int placeholderSize = std::min(72,
		static_cast<int>(m_previewRect.bottom - m_previewRect.top) - 8);

	if (placeholderSize > 0)
	{
		int folderIconIndex = m_folderIconIndex ? *m_folderIconIndex : m_defaultFolderIconIndex;
		int x = m_previewRect.left
			+ ((m_previewRect.right - m_previewRect.left) - placeholderSize) / 2;
		int y = m_previewRect.top
			+ ((m_previewRect.bottom - m_previewRect.top) - placeholderSize) / 2;

		ImageList_DrawEx(reinterpret_cast<HIMAGELIST>(m_systemImageList.get()), folderIconIndex,
			hdcMem, x, y, placeholderSize, placeholderSize, CLR_NONE, CLR_NONE, ILD_TRANSPARENT);
	}

	return m_previewRect.bottom + 10;
}

void DisplayWindowView::DrawEmptyState(HDC hdcMem, RECT *rc)
{
	int folderIconIndex = m_folderIconIndex ? *m_folderIconIndex : m_defaultFolderIconIndex;

	if (m_lines.empty())
	{
		// Nothing selected: a dim line in the middle of the pane.
		SetBkMode(hdcMem, TRANSPARENT);
		SetTextColor(hdcMem, GetDimColour().ToCOLORREF());

		HGDIOBJ hOriginalFont = SelectObject(hdcMem, m_font.get());
		RECT rcText = { 16, rc->bottom / 2 - 10, rc->right - 16, rc->bottom / 2 + 10 };
		DrawText(hdcMem, L"Select a file or folder to see it here", -1, &rcText,
			DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
		SelectObject(hdcMem, hOriginalFont);
		return;
	}

	if (!m_bShowThumbnail)
	{
		// Custom: the image list holds 256 px icons, so the size is given explicitly here too.
		int iconSize = std::min(64, static_cast<int>(rc->right) - 32);

		if (iconSize > 0)
		{
			ImageList_DrawEx(reinterpret_cast<HIMAGELIST>(m_systemImageList.get()), folderIconIndex,
				hdcMem, m_previewRect.left, m_previewRect.top + 4, iconSize, iconSize, CLR_NONE,
				CLR_NONE, ILD_TRANSPARENT);
		}
	}
}

// Custom (preview pane): summary rows (marked with SUMMARY_MARKER) drawn fixed under the header,
// above the preview block. Returns the y the preview should start at.
int DisplayWindowView::DrawSummary(HDC hdcMem, RECT *rc, int top)
{
	const int padding = 16;
	const int rowHeight = 20;
	int y = top;
	bool drewAny = false;

	HGDIOBJ hOriginalFont = SelectObject(hdcMem, m_font.get());
	SetBkMode(hdcMem, TRANSPARENT);

	for (size_t i = 2; i < m_lines.size() && y + rowHeight <= rc->bottom; i++)
	{
		const std::wstring &line = m_lines.at(i);

		if (line.empty() || line[0] != SUMMARY_MARKER)
		{
			continue;
		}

		std::wstring text = line.substr(1);
		auto separator = text.find(L": ");

		if (separator == std::wstring::npos)
		{
			SetTextColor(hdcMem, GetTextColour().ToCOLORREF());
			RECT rcRow = { padding, y, rc->right - padding, y + rowHeight };
			DrawText(hdcMem, text.c_str(), -1, &rcRow,
				DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
		}
		else
		{
			std::wstring key = text.substr(0, separator);
			std::wstring value = text.substr(separator + 2);

			// Align the value column the same way as the detail rows below.
			SIZE keySize = {};
			GetTextExtentPoint32(hdcMem, key.c_str(), static_cast<int>(key.size()), &keySize);
			int keyWidth = std::min<int>(keySize.cx, (rc->right - padding * 2) / 2);

			SetTextColor(hdcMem, GetDimColour().ToCOLORREF());
			RECT rcKey = { padding, y, padding + keyWidth, y + rowHeight };
			DrawText(hdcMem, key.c_str(), -1, &rcKey,
				DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

			SetTextColor(hdcMem, GetTextColour().ToCOLORREF());
			RECT rcValue = { padding + keyWidth + 10, y, rc->right - padding, y + rowHeight };
			DrawText(hdcMem, value.c_str(), -1, &rcValue,
				DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_PATH_ELLIPSIS);
		}

		y += rowHeight;
		drewAny = true;
	}

	SelectObject(hdcMem, hOriginalFont);

	// A small gap between the summary rows and the preview block.
	return drewAny ? y + 8 : y;
}

void DisplayWindowView::DrawDetails(HDC hdcMem, RECT *rc, int top)
{
	if (m_lines.size() <= 2)
	{
		return;
	}

	// The first two lines are shown in the header; the rest are the details. "Key: value" lines are
	// split so the keys line up in a column.
	const int padding = 16;
	const int rowHeight = 20;

	// Custom: the rows always start at the left edge, below the preview block. (They used to start
	// next to the icon, which pushed them 256 px right because the image list holds extra-large
	// icons.)
	int rowsLeft = padding;
	int keyWidth = 0;

	HGDIOBJ hOriginalFont = SelectObject(hdcMem, m_font.get());
	SetBkMode(hdcMem, TRANSPARENT);

	// Size the key column first, so every value starts at the same x.
	for (size_t i = 2; i < m_lines.size(); i++)
	{
		const std::wstring &keyLine = m_lines.at(i);

		// Summary rows are drawn under the header (see DrawSummary), not here.
		if (!keyLine.empty() && keyLine[0] == SUMMARY_MARKER)
		{
			continue;
		}

		auto separator = keyLine.find(L": ");
		std::wstring key = separator == std::wstring::npos ? std::wstring()
														  : keyLine.substr(0, separator);

		if (key.empty())
		{
			continue;
		}

		SIZE size = {};

		if (GetTextExtentPoint32(hdcMem, key.c_str(), static_cast<int>(key.size()), &size))
		{
			keyWidth = std::max<int>(keyWidth, size.cx);
		}
	}

	keyWidth = std::min<int>(keyWidth, (rc->right - rowsLeft - padding) / 2);

	int y = top;

	for (size_t i = 2; i < m_lines.size() && y + rowHeight <= rc->bottom; i++)
	{
		const std::wstring &line = m_lines.at(i);

		// Summary rows are drawn under the header (see DrawSummary), not here.
		if (!line.empty() && line[0] == SUMMARY_MARKER)
		{
			continue;
		}

		auto separator = line.find(L": ");

		if (separator == std::wstring::npos)
		{
			// A plain line (for example a selection total): one full-width row.
			SetTextColor(hdcMem, GetTextColour().ToCOLORREF());
			RECT rcRow = { rowsLeft, y, rc->right - padding, y + rowHeight };
			DrawText(hdcMem, line.c_str(), -1, &rcRow,
				DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
			y += rowHeight;
			continue;
		}

		std::wstring key = line.substr(0, separator);
		std::wstring value = line.substr(separator + 2);

		// Key in the dim colour, value in the normal one - that is what makes the rows scannable.
		SetTextColor(hdcMem, GetDimColour().ToCOLORREF());
		RECT rcKey = { rowsLeft, y, rowsLeft + keyWidth, y + rowHeight };
		DrawText(hdcMem, key.c_str(), -1, &rcKey,
			DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

		SetTextColor(hdcMem, GetTextColour().ToCOLORREF());
		RECT rcValue = { rowsLeft + keyWidth + 10, y, rc->right - padding, y + rowHeight };
		DrawText(hdcMem, value.c_str(), -1, &rcValue,
			DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_PATH_ELLIPSIS);

		y += rowHeight;
	}

	SelectObject(hdcMem, hOriginalFont);
}

RECT DisplayWindowView::GetPreviewBox() const
{
	return m_previewRect;
}

bool DisplayWindowView::IsDarkTheme() const
{
	// System means "follow Windows", which is dark in this setup; the theme manager is only consulted
	// through config here, so both cases fall back to dark when the config asks for it.
	return m_config->theme == Theme::Dark || m_config->theme == Theme::System;
}

Gdiplus::Color DisplayWindowView::GetBackgroundColour() const
{
	if (IsDarkTheme())
	{
		// Matches DarkModeColorProvider::BACKGROUND_COLOR so the pane reads as part of the window.
		return Gdiplus::Color(28, 28, 28);
	}

	Gdiplus::Color colour;
	colour.SetFromCOLORREF(m_config->displayWindowCentreColor.get());
	return colour;
}

Gdiplus::Color DisplayWindowView::GetTextColour() const
{
	if (IsDarkTheme())
	{
		return Gdiplus::Color(255, 255, 255);
	}

	Gdiplus::Color colour;
	colour.SetFromCOLORREF(m_config->displayWindowTextColor.get());
	return colour;
}

Gdiplus::Color DisplayWindowView::GetDimColour() const
{
	if (IsDarkTheme())
	{
		// DarkModeColorProvider::BACKGROUND_TEXT_COLOR: readable, but clearly secondary.
		return Gdiplus::Color(176, 176, 176);
	}

	return Gdiplus::Color(120, 120, 120);
}

void DisplayWindowView::DrawBackground(HDC hdcMem, RECT *rc)
{
	Gdiplus::Graphics graphics(hdcMem);

	Gdiplus::Rect displayRect(0, 0, rc->right - rc->left, rc->bottom - rc->top);

	// Custom (preview pane): a flat surface that follows the theme. The old path-gradient made the
	// pane look like a separate blue window instead of part of the app.
	Gdiplus::SolidBrush backgroundBrush(GetBackgroundColour());
	graphics.FillRectangle(&backgroundBrush, displayRect);

	/* This draws a separator line across the top edge of the window,
	so that it is visually separated from other windows. */
	Gdiplus::Pen newPen(BORDER_COLOUR, 1);

	if (m_config->displayWindowVertical.get())
	{
		graphics.DrawLine(&newPen, 0, 0, 0, rc->bottom);
	}
	else
	{
		graphics.DrawLine(&newPen, 0, 0, rc->right, 0);
	}
}

void DisplayWindowView::ExtractThumbnailImage()
{
	ThumbnailEntry te;

	te.pdw = (void *) this;
	te.bCancelled = FALSE;
	m_thumbnailEntries.push_back(te);

	HANDLE hThread = CreateThread(nullptr, 0, ThreadExtractThumbnailImage,
		(LPVOID) &m_thumbnailEntries.back(), 0, nullptr);
	CloseHandle(hThread);
}

DWORD WINAPI DisplayWindowView::ThreadExtractThumbnailImage(LPVOID lpParameter)
{
	DisplayWindowView *pdw = nullptr;

	pdw = (DisplayWindowView *) ((ThumbnailEntry *) lpParameter)->pdw;

	CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

	pdw->ExtractThumbnailImageInternal((ThumbnailEntry *) lpParameter);

	/* TODO: Erase the item. */
	// g_ThumbnailEntries.erase();

	CoUninitialize();

	return 0;
}

void DisplayWindowView::ExtractThumbnailImageInternal(ThumbnailEntry *pte)
{
	IExtractImage *pExtractImage = nullptr;
	IShellFolder *pShellFolder = nullptr;
	PIDLIST_ABSOLUTE pidlParent = nullptr;
	PIDLIST_ABSOLUTE pidlFull = nullptr;
	PITEMID_CHILD pridl = nullptr;
	HBITMAP hBitmap;
	BITMAP bm;
	RECT rc;
	SIZE size;
	TCHAR szImage[MAX_PATH];
	DWORD dwPriority;
	DWORD dwFlags;
	HRESULT hr;

	m_bThumbnailExtracted = TRUE;
	m_bThumbnailExtractionFailed = TRUE;

	hr = SHParseDisplayName(m_thumbnailImageFile.c_str(), nullptr, &pidlFull, 0, nullptr);

	if (SUCCEEDED(hr))
	{
		pidlParent = ILCloneFull(pidlFull);
		ILRemoveLastID(pidlParent);

		pridl = ILCloneChild(ILFindLastID(pidlFull));

		hr = SHBindToObject(nullptr, pidlParent, nullptr, IID_PPV_ARGS(&pShellFolder));

		if (SUCCEEDED(hr))
		{
			hr = GetUIObjectOf(pShellFolder, nullptr, 1, &pridl, IID_PPV_ARGS(&pExtractImage));

			if (SUCCEEDED(hr))
			{
				GetClientRect(GetHWND(), &rc);

				/* First, query the thumbnail so that its actual aspect
				ratio can be calculated. */
				dwFlags = IEIFLAG_OFFLINE | IEIFLAG_QUALITY | IEIFLAG_ORIGSIZE;
				size.cx = GetRectHeight(&rc) - THUMB_HEIGHT_DELTA;
				size.cy = GetRectHeight(&rc) - THUMB_HEIGHT_DELTA;

				hr = pExtractImage->GetLocation(szImage, std::size(szImage), &dwPriority, &size, 32,
					&dwFlags);

				if (SUCCEEDED(hr))
				{
					hr = pExtractImage->Extract(&hBitmap);

					if (SUCCEEDED(hr))
					{
						/* Get bitmap information (including height and width). */
						GetObject(hBitmap, sizeof(BITMAP), &bm);

						/* Delete the original bitmap. */
						DeleteObject(hBitmap);

						/* ...now query the thumbnail again, this time adjusting
						the width of the suggested area based on the actual aspect
						ratio. */
						dwFlags =
							IEIFLAG_OFFLINE | IEIFLAG_QUALITY | IEIFLAG_ASPECT | IEIFLAG_ORIGSIZE;
						size.cy = GetRectHeight(&rc) - THUMB_HEIGHT_DELTA;
						size.cx = (LONG) ((double) size.cy
							* ((double) bm.bmWidth / (double) bm.bmHeight));
						m_iImageWidth = size.cx;
						m_iImageHeight = size.cy;
						pExtractImage->GetLocation(szImage, std::size(szImage), &dwPriority, &size,
							32, &dwFlags);
						hr = pExtractImage->Extract(&m_hbmThumbnail);

						if (SUCCEEDED(hr))
						{
							/* Check first if we've been cancelled. This might happen,
							for example, if another file is selected while the current
							thumbnail is been found. */
							EnterCriticalSection(&m_csDWThumbnails);

							if (!pte->bCancelled)
							{
								m_bThumbnailExtractionFailed = FALSE;
								InvalidateRect(GetHWND(), nullptr, FALSE);
							}

							LeaveCriticalSection(&m_csDWThumbnails);
						}
						else
						{
							m_bThumbnailExtractionFailed = TRUE;
							m_hbmThumbnail = nullptr;
						}
					}
				}

				pExtractImage->Release();
			}

			pShellFolder->Release();
		}

		CoTaskMemFree(pidlFull);
		CoTaskMemFree(pidlParent);
		CoTaskMemFree(pridl);
	}
}

LONG DisplayWindowView::OnMouseMove(LPARAM lParam)
{
	POINT cursorPos;
	static POINT prevCursorPos;
	RECT rc;
	RECT rc2;

	cursorPos.x = GET_X_LPARAM(lParam);
	cursorPos.y = GET_Y_LPARAM(lParam);

	GetClientRect(GetHWND(), &rc);

	GetClientRect(GetParent(GetHWND()), &rc2);

	if (m_bSizing)
	{
		if ((prevCursorPos.x == cursorPos.x) && (prevCursorPos.y == cursorPos.y))
		{
			return 0;
		}

		prevCursorPos.x = cursorPos.x;
		prevCursorPos.y = cursorPos.y;

		ResizeDimension dimension;
		int updatedSize;

		if (m_config->displayWindowVertical.get())
		{
			dimension = ResizeDimension::Width;
			updatedSize = rc.right - cursorPos.x;
		}
		else
		{
			dimension = ResizeDimension::Height;
			updatedSize = rc.bottom - cursorPos.y;
		}

		if (m_resizeRequestedCallback)
		{
			m_resizeRequestedCallback(dimension, updatedSize);
		}
	}

	if ((m_config->displayWindowVertical.get() && cursorPos.x <= (rc.left + 5))
		|| (!m_config->displayWindowVertical.get() && cursorPos.y <= (rc.top + 5)))
	{
		SetCursor(
			LoadCursor(NULL, m_config->displayWindowVertical.get() ? IDC_SIZEWE : IDC_SIZENS));
	}

	/* Custom (preview pane): the preview block is clickable, so the pointer becomes a hand over it. */
	if (m_bShowThumbnail)
	{
		RECT rcThumbnail = GetPreviewBox();

		if (PtInRect(&rcThumbnail, cursorPos))
		{
			SetCursor(LoadCursor(nullptr, IDC_HAND));
		}
	}

	return 1;
}

void DisplayWindowView::OnLButtonDown(LPARAM lParam)
{
	POINT cursorPos;
	RECT rc;

	cursorPos.x = GET_X_LPARAM(lParam);
	cursorPos.y = GET_Y_LPARAM(lParam);

	GetClientRect(GetHWND(), &rc);

	if ((m_config->displayWindowVertical.get() && cursorPos.x <= (rc.left + 5))
		|| (!m_config->displayWindowVertical.get() && cursorPos.y <= (rc.top + 5)))
	{
		SetCursor(
			LoadCursor(NULL, m_config->displayWindowVertical.get() ? IDC_SIZEWE : IDC_SIZENS));
		m_bSizing = TRUE;
		SetFocus(GetHWND());
		SetCapture(GetHWND());
	}

	/* Custom (preview pane): clicking the preview opens the file, the same as before - only the area
	to hit is the preview block now. */
	if (m_bShowThumbnail && m_delegate)
	{
		RECT rcThumbnail = GetPreviewBox();

		if (PtInRect(&rcThumbnail, cursorPos))
		{
			SetCursor(LoadCursor(nullptr, IDC_HAND));
			m_delegate->OnThumbnailImageClicked(m_thumbnailImageFile);
		}
	}
}

void DisplayWindowView::OnShowContextMenu(const POINT &ptScreen)
{
	if (!m_delegate)
	{
		return;
	}

	POINT ptClient = ptScreen;
	auto res = ScreenToClient(GetHWND(), &ptClient);
	CHECK(res);

	// Custom (preview pane): the folder icon sits in the header now.
	RECT rc = { 16, 16, 16 + m_folderIconWidth, 16 + m_folderIconHeight };

	if (PtInRect(&rc, ptClient))
	{
		m_delegate->OnShowIconContextMenu(ptScreen);
	}
	else
	{
		m_delegate->OnShowBackgroundContextMenu(ptScreen);
	}
}

void DisplayWindowView::CancelThumbnailExtraction()
{
	EnterCriticalSection(&m_csDWThumbnails);

	for (auto itr = m_thumbnailEntries.begin(); itr != m_thumbnailEntries.end(); itr++)
	{
		itr->bCancelled = TRUE;
	}

	LeaveCriticalSection(&m_csDWThumbnails);
}

void DisplayWindowView::SetResizeRequestedCallback(ResizeRequestedCallback callback)
{
	m_resizeRequestedCallback = callback;
}
