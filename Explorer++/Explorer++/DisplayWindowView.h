// Copyright (C) Explorer++ Project
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE in the top level directory

#pragma once

#include "ViewBase.h"
#include <boost/signals2.hpp>
#include <wil/com.h>
#include <wil/resource.h>
#include <gdiplus.h>
#include <functional>
#include <optional>
#include <vector>

struct Config;
class DisplayWindowViewDelegate;

class DisplayWindowView : public ViewBase
{
public:
	enum class ResizeDimension
	{
		Width,
		Height
	};

	using ResizeRequestedCallback = std::function<void(ResizeDimension dimension, int updatedSize)>;

	DisplayWindowView(HWND parent, const Config *config);
	~DisplayWindowView();

	void SetDelegate(DisplayWindowViewDelegate *delegate);

	void SetFolderIconIndex(int iconIndex);
	void BufferText(const std::wstring &text);
	void ClearBuffer();

	// Custom: the folder size comes from a background thread, so the result can arrive after the
	// preview has already moved on. The generation tells the caller whether the preview is still
	// the one it started with, and the line count keeps the size line at the end of the text.
	UINT GetBufferGeneration() const
	{
		return m_bufferGeneration;
	}

	size_t GetBufferLineCount() const
	{
		return m_lines.size();
	}

	bool AppendTextIfBufferSize(size_t expectedLineCount, const std::wstring &text)
	{
		if (m_lines.size() != expectedLineCount)
		{
			return false;
		}

		BufferText(text);
		return true;
	}

	bool ReplaceTextIfBufferSize(size_t expectedLineCount, size_t index, const std::wstring &text)
	{
		if (m_lines.size() != expectedLineCount || index >= m_lines.size())
		{
			return false;
		}

		m_lines[index] = text;
		InvalidateWindow();
		return true;
	}

	// Custom: posted by the folder-size worker thread when a result is ready.
	static constexpr UINT WM_FOLDER_SIZES_READY = WM_APP + 77;
	void SetThumbnail(const std::wstring &filePath);
	void ClearThumbnail();

	void SetResizeRequestedCallback(ResizeRequestedCallback callback);

private:
	static inline const Gdiplus::Color BORDER_COLOUR{ 128, 128, 128 };

	static constexpr wchar_t CLASS_NAME[] = L"Explorer++DisplayWindowClass";

	struct ThumbnailEntry
	{
		void *pdw;
		BOOL bCancelled;
	};

	static HWND CreateDisplayWindow(HWND parent);
	static ATOM RegisterDisplayWindowClass();

	LRESULT CALLBACK WndProc(HWND displayWindow, UINT msg, WPARAM wParam, LPARAM lParam);

	LONG OnMouseMove(LPARAM lParam);
	void OnLButtonDown(LPARAM lParam);
	void OnShowContextMenu(const POINT &ptScreen);

	// Custom (preview pane): the pane is drawn in three parts instead of one flat run of text - a
	// header (icon, name, type), a preview block (thumbnail or a large icon), and one aligned row per
	// detail. Anything that doesn't fit is clipped instead of flowing into a second column.
	void Draw(HDC hdc, RECT *rc, RECT *updateRect);
	void DrawBackground(HDC hdcMem, RECT *rc);
	int DrawHeader(HDC hdcMem, RECT *rc);
	// Custom (preview pane): lines starting with SUMMARY_MARKER (total size, selection count,
	// directory counts) are drawn right under the header, so size always sits in the same place -
	// above the preview - instead of moving with the preview/details layout.
	int DrawSummary(HDC hdcMem, RECT *rc, int top);
	static constexpr wchar_t SUMMARY_MARKER = L'\x01';
	int DrawPreviewBlock(HDC hdcMem, RECT *rc, int top, int bottom);
	void DrawDetails(HDC hdcMem, RECT *rc, int top);
	void DrawEmptyState(HDC hdcMem, RECT *rc);

	void ExtractThumbnailImage();
	static DWORD WINAPI ThreadExtractThumbnailImage(LPVOID lpParameter);
	void ExtractThumbnailImageInternal(ThumbnailEntry *pte);
	void CancelThumbnailExtraction();

	void InvalidateWindow();
	void OnFontConfigChanged();
	// Custom (preview pane): bold + small variations of the configured preview font.
	void CreateVariationFonts();

	// Custom (preview pane): dim colour used for the type line, the keys and the separators. Follows
	// the theme, so the pane doesn't look like a white box inside a dark window.
	Gdiplus::Color GetDimColour() const;
	Gdiplus::Color GetBackgroundColour() const;
	Gdiplus::Color GetTextColour() const;
	bool IsDarkTheme() const;

	DisplayWindowViewDelegate *m_delegate = nullptr;
	const Config *const m_config;

	std::vector<boost::signals2::scoped_connection> m_connections;

	wil::com_ptr_nothrow<IImageList> m_systemImageList;
	int m_folderIconWidth;
	int m_folderIconHeight;
	std::optional<int> m_folderIconIndex;
	int m_defaultFolderIconIndex;

	wil::unique_hfont m_font;
	// Custom (preview pane): the name is drawn bolder than the details, and the type line dimmer.
	wil::unique_hfont m_fontBold;
	wil::unique_hfont m_fontSmall;

	// Custom (preview pane): where the preview image was drawn, so a click on it can open the file
	// (kept in client coordinates, like the rest of the hit testing here).
	RECT m_previewRect = {};
	RECT GetPreviewBox() const;


	/* Text buffers (for internal redrawing operations). */
	std::vector<std::wstring> m_lines;
	// Custom: bumped every time the buffer is cleared (see AppendTextIfBufferSize).
	UINT m_bufferGeneration = 0;
	std::wstring m_thumbnailImageFile;
	BOOL m_bSizing;

	int m_iImageWidth;
	int m_iImageHeight;

	/* Thumbnails. */
	CRITICAL_SECTION m_csDWThumbnails;
	HBITMAP m_hbmThumbnail;
	BOOL m_bShowThumbnail;
	BOOL m_bThumbnailExtracted;
	BOOL m_bThumbnailExtractionFailed;
	std::vector<ThumbnailEntry> m_thumbnailEntries;

	ResizeRequestedCallback m_resizeRequestedCallback;
};
