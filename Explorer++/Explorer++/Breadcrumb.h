// Custom (Surya fork): breadcrumb path for the address bar.
//
// A window that sits on top of the address bar's text box and shows the current folder as clickable
// parts:  This PC > D: > Dropbox > Projects.  Click a part = open that folder (Ctrl / middle click =
// new tab). Click on the empty part (or Ctrl+L / Alt+D) = the normal text box comes back with all the
// text selected, and the breadcrumb returns when the text box loses the focus.
// Colors come from the current theme. Header-only on purpose (no vcxproj change).

#pragma once

#include "ColorProvider.h"
#include "ThemeManager.h"
#include <commctrl.h>
#include <windowsx.h>
#include <algorithm>
#include <cwctype>
#include <functional>
#include <string>
#include <vector>

class Breadcrumb
{
public:
	using NavigateCallback = std::function<void(const std::wstring &path, bool newTab)>;

	// The theme manager gives the colors. Call once at startup.
	static void SetThemeManager(const ThemeManager *themeManager)
	{
		ThemeManagerRef() = themeManager;
	}

	// `comboEx` is the address bar control. The breadcrumb window is created next to it (same
	// parent), above it in the z-order.
	Breadcrumb(HWND comboEx, NavigateCallback onNavigate, std::function<void()> onEditRequested) :
		m_comboEx(comboEx),
		m_onNavigate(std::move(onNavigate)),
		m_onEditRequested(std::move(onEditRequested))
	{
		RegisterWindowClass();

		m_hwnd = CreateWindowExW(0, CLASS_NAME, L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 10, 10,
			GetParent(comboEx), nullptr, GetModuleHandle(nullptr), this);

		SetWindowSubclass(m_comboEx, ComboSubclass, 1, reinterpret_cast<DWORD_PTR>(this));
		Reposition();
	}

	~Breadcrumb()
	{
		RemoveWindowSubclass(m_comboEx, ComboSubclass, 1);

		if (m_hwnd)
		{
			DestroyWindow(m_hwnd);
		}

		if (m_font)
		{
			// The font belongs to the combo box; nothing to delete.
			m_font = nullptr;
		}
	}

	Breadcrumb(const Breadcrumb &) = delete;
	Breadcrumb &operator=(const Breadcrumb &) = delete;

	// `displayPath` is the text the address bar would show ("D:\Dropbox\Projects" or "This PC").
	void SetPath(const std::wstring &displayPath)
	{
		m_crumbs.clear();

		if (displayPath.size() >= 2 && displayPath[1] == L':' && iswalpha(displayPath[0]))
		{
			m_crumbs.push_back({ L"This PC", THIS_PC_PATH, {} });

			std::wstring accumulated = displayPath.substr(0, 2) + SEP;
			m_crumbs.push_back({ displayPath.substr(0, 2), accumulated, {} });

			size_t pos = 2;

			while (pos < displayPath.size())
			{
				while (pos < displayPath.size() && displayPath[pos] == SEP)
				{
					pos++;
				}

				size_t end = displayPath.find(SEP, pos);

				if (end == std::wstring::npos)
				{
					end = displayPath.size();
				}

				if (end > pos)
				{
					std::wstring name = displayPath.substr(pos, end - pos);

					if (accumulated.back() != SEP)
					{
						accumulated += SEP;
					}

					accumulated += name;
					m_crumbs.push_back({ name, accumulated, {} });
				}

				pos = end;
			}
		}
		else if (!displayPath.empty())
		{
			// Virtual folders ("This PC", "Recycle Bin", ...) and network paths: one part.
			bool isThisPc = (displayPath == L"This PC");
			m_crumbs.push_back({ displayPath, isThisPc ? std::wstring(THIS_PC_PATH) : std::wstring(), {} });
		}

		m_hot = -1;
		Relayout();
		InvalidateRect(m_hwnd, nullptr, FALSE);
	}

	// Shows (true) or hides (false) the breadcrumb. It's hidden while the text box is used.
	void SetShown(bool shown)
	{
		m_shown = shown;
		Reposition();
	}

	// Custom: when the "Show breadcrumbs in the address bar" option is turned off, the normal text
	// box is used all the time (the breadcrumb window is hidden and never comes back on its own).
	void SetEnabled(bool enabled)
	{
		m_enabled = enabled;
		SetShown(enabled);
	}

private:
	struct Crumb
	{
		std::wstring text;
		std::wstring path; // empty = can't be opened
		RECT rect;
	};

	static constexpr wchar_t CLASS_NAME[] = L"Explorer++Breadcrumb";
	static constexpr wchar_t THIS_PC_PATH[] = L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}";
	// The path separator, written as a number so no tool can eat a backslash.
	static constexpr wchar_t SEP = static_cast<wchar_t>(92);

	static const ThemeManager *&ThemeManagerRef()
	{
		static const ThemeManager *themeManager = nullptr;
		return themeManager;
	}

	static void RegisterWindowClass()
	{
		static bool registered = false;

		if (registered)
		{
			return;
		}

		registered = true;

		WNDCLASSEXW windowClass = {};
		windowClass.cbSize = sizeof(windowClass);
		windowClass.lpfnWndProc = WndProc;
		windowClass.hInstance = GetModuleHandle(nullptr);
		windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
		windowClass.lpszClassName = CLASS_NAME;
		RegisterClassExW(&windowClass);
	}

	static LRESULT CALLBACK ComboSubclass(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
		UINT_PTR subclassId, DWORD_PTR referenceData)
	{
		auto *self = reinterpret_cast<Breadcrumb *>(referenceData);

		switch (msg)
		{
		case WM_SIZE:
		case WM_MOVE:
		case WM_WINDOWPOSCHANGED:
		case WM_SHOWWINDOW:
		case WM_SETFONT:
		{
			LRESULT result = DefSubclassProc(hwnd, msg, wParam, lParam);
			self->Reposition();
			return result;
		}

		case WM_NCDESTROY:
			RemoveWindowSubclass(hwnd, ComboSubclass, subclassId);
			break;
		}

		return DefSubclassProc(hwnd, msg, wParam, lParam);
	}

	static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		Breadcrumb *self = nullptr;

		if (msg == WM_NCCREATE)
		{
			self = reinterpret_cast<Breadcrumb *>(
				reinterpret_cast<CREATESTRUCTW *>(lParam)->lpCreateParams);
			self->m_hwnd = hwnd;
			SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
		}
		else
		{
			self = reinterpret_cast<Breadcrumb *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
		}

		if (!self)
		{
			return DefWindowProcW(hwnd, msg, wParam, lParam);
		}

		switch (msg)
		{
		case WM_ERASEBKGND:
			return 1;

		case WM_PAINT:
			self->OnPaint();
			return 0;

		case WM_SIZE:
			self->Relayout();
			InvalidateRect(hwnd, nullptr, FALSE);
			return 0;

		case WM_MOUSEMOVE:
			self->OnMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
			return 0;

		case WM_MOUSELEAVE:
			self->m_tracking = false;
			self->SetHot(-1);
			return 0;

		case WM_SETCURSOR:
			if (self->m_hot >= 0 && !self->m_crumbs[self->m_hot].path.empty())
			{
				SetCursor(LoadCursor(nullptr, IDC_HAND));
				return TRUE;
			}
			break;

		case WM_LBUTTONUP:
			self->OnClick(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam),
				(GetKeyState(VK_CONTROL) & 0x8000) != 0);
			return 0;

		case WM_MBUTTONUP:
			self->OnClick(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), true);
			return 0;

		case WM_NCDESTROY:
			self->m_hwnd = nullptr;
			break;
		}

		return DefWindowProcW(hwnd, msg, wParam, lParam);
	}

	static COLORREF Adjust(COLORREF color, int amount)
	{
		auto clamp = [](int value) { return std::clamp(value, 0, 255); };
		return RGB(clamp(GetRValue(color) + amount), clamp(GetGValue(color) + amount),
			clamp(GetBValue(color) + amount));
	}

	int Scale(int value) const
	{
		HDC screen = GetDC(m_hwnd);
		int dpi = screen ? GetDeviceCaps(screen, LOGPIXELSX) : 96;

		if (screen)
		{
			ReleaseDC(m_hwnd, screen);
		}

		return MulDiv(value, dpi, 96);
	}

	// Puts the window over the text box of the address bar (not over the icon at the left or the
	// drop-down button at the right).
	void Reposition()
	{
		if (!m_hwnd)
		{
			return;
		}

		bool visible = m_enabled && m_shown && IsWindowVisible(m_comboEx);

		if (!visible)
		{
			ShowWindow(m_hwnd, SW_HIDE);
			return;
		}

		HWND parent = GetParent(m_comboEx);
		RECT comboRect;
		GetWindowRect(m_comboEx, &comboRect);

		POINT topLeft = { comboRect.left, comboRect.top };
		ScreenToClient(parent, &topLeft);

		// Custom: the whole control is covered (icon included - it is drawn here instead). A smaller
		// inset left the combo's own icon and the first characters of its text visible next to the
		// breadcrumb, and a smaller height left a thin strip above and below.
		int rightInset = GetSystemMetrics(SM_CXVSCROLL) + Scale(2);
		int width = (comboRect.right - comboRect.left) - rightInset;
		int height = comboRect.bottom - comboRect.top;

		if (width < Scale(40) || height < 4)
		{
			ShowWindow(m_hwnd, SW_HIDE);
			return;
		}

		m_font = reinterpret_cast<HFONT>(SendMessageW(m_comboEx, WM_GETFONT, 0, 0));
		ReadComboIcon();

		SetWindowPos(m_hwnd, HWND_TOP, topLeft.x, topLeft.y, width, height,
			SWP_SHOWWINDOW | SWP_NOACTIVATE);
		Relayout();
		InvalidateRect(m_hwnd, nullptr, FALSE);
	}

	// Custom: the icon of the combo box (its image list and the image index of the item that is
	// shown), so that it can be drawn at the left of the breadcrumb.
	void ReadComboIcon()
	{
		m_comboImageList = reinterpret_cast<HIMAGELIST>(
			SendMessageW(m_comboEx, CBEM_GETIMAGELIST, 0, 0));

		COMBOBOXEXITEMW item = {};
		item.mask = CBEIF_IMAGE;
		item.iItem = static_cast<INT_PTR>(-1);
		m_comboIconIndex = SendMessageW(m_comboEx, CBEM_GETITEMW, 0,
			reinterpret_cast<LPARAM>(&item))
			? static_cast<int>(item.iImage)
			: -1;
	}

	// Custom: width taken at the left by the icon (0 when there is no icon).
	int IconWidth() const
	{
		if (!m_comboImageList || m_comboIconIndex < 0)
		{
			return 0;
		}

		int iconWidth = 0;
		int iconHeight = 0;
		ImageList_GetIconSize(m_comboImageList, &iconWidth, &iconHeight);
		return iconWidth + Scale(8);
	}

	// Custom: the icon of the combo box (image list + index), drawn at the left of the breadcrumb.
	HIMAGELIST m_comboImageList = nullptr;
	int m_comboIconIndex = -1;
	RECT m_iconRect = {};

	int MeasureText(HDC dc, const std::wstring &text) const
	{
		SIZE size = {};
		GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &size);
		return size.cx;
	}

	// Decides which parts are shown and where. If the path is too long, the first parts are replaced
	// by "..." (the last parts are the important ones).
	void Relayout()
	{
		if (!m_hwnd)
		{
			return;
		}

		RECT client;
		GetClientRect(m_hwnd, &client);

		HDC dc = GetDC(m_hwnd);
		HGDIOBJ oldFont = m_font ? SelectObject(dc, m_font) : nullptr;

		int padding = Scale(9);
		int separatorWidth = Scale(14);
		int ellipsisWidth = MeasureText(dc, L"...") + 2 * padding;

		// Custom: the combo's icon is drawn here, so its width is taken away from the room the
		// parts have.
		int iconWidth = IconWidth();
		m_iconRect = iconWidth > 0 ? RECT{ 0, 0, iconWidth, client.bottom } : RECT{};

		std::vector<int> widths;

		for (const auto &crumb : m_crumbs)
		{
			widths.push_back(MeasureText(dc, crumb.text) + 2 * padding);
		}

		// How many parts (from the end) fit.
		int available = client.right - iconWidth;
		int first = static_cast<int>(m_crumbs.size());
		int used = 0;

		while (first > 0)
		{
			int needed = widths[first - 1] + (first < static_cast<int>(m_crumbs.size()) ? separatorWidth : 0);

			if (used + needed > available - (first > 1 ? ellipsisWidth + separatorWidth : 0))
			{
				break;
			}

			used += needed;
			first--;
		}

		if (first == static_cast<int>(m_crumbs.size()) && !m_crumbs.empty())
		{
			// Even the last part alone is too wide: show it anyway (it is cut at the edge).
			first--;
		}

		m_firstShown = first;
		int x = iconWidth;

		if (first > 0)
		{
			m_ellipsisRect = { x, 0, x + ellipsisWidth, client.bottom };
			x += ellipsisWidth + separatorWidth;
		}
		else
		{
			m_ellipsisRect = {};
		}

		for (int i = 0; i < static_cast<int>(m_crumbs.size()); i++)
		{
			if (i < first)
			{
				m_crumbs[i].rect = {};
				continue;
			}

			m_crumbs[i].rect = { x, 0, x + widths[i], client.bottom };
			x += widths[i] + separatorWidth;
		}

		if (oldFont)
		{
			SelectObject(dc, oldFont);
		}

		ReleaseDC(m_hwnd, dc);
	}

	void OnPaint()
	{
		PAINTSTRUCT ps;
		HDC windowDc = BeginPaint(m_hwnd, &ps);

		RECT client;
		GetClientRect(m_hwnd, &client);

		HDC dc = CreateCompatibleDC(windowDc);
		HBITMAP bitmap = CreateCompatibleBitmap(windowDc, client.right, client.bottom);
		HGDIOBJ oldBitmap = SelectObject(dc, bitmap);

		const ThemeManager *themeManager = ThemeManagerRef();
		COLORREF background = themeManager ? themeManager->GetCurrentColorProvider()
												 ->GetComboBoxExBackgroundColor()
										   : GetSysColor(COLOR_WINDOW);
		COLORREF text = themeManager ? themeManager->GetCurrentColorProvider()->GetTextColor()
									 : GetSysColor(COLOR_WINDOWTEXT);
		COLORREF dim = themeManager ? themeManager->GetCurrentColorProvider()->GetBackgroundTextColor()
									: GetSysColor(COLOR_GRAYTEXT);
		int luminance =
			(GetRValue(background) * 299 + GetGValue(background) * 587 + GetBValue(background) * 114)
			/ 1000;
		bool dark = luminance < 128;

		// Every part looks like a light, slightly raised button: a bit lighter than the bar in the
		// dark theme, a bit darker in the light theme, with a thin border; brighter under the mouse.
		COLORREF buttonColor = Adjust(background, dark ? 20 : -9);
		COLORREF buttonHotColor = Adjust(background, dark ? 42 : -22);
		COLORREF buttonBorder = Adjust(background, dark ? 58 : -46);

		HBRUSH backgroundBrush = CreateSolidBrush(background);
		FillRect(dc, &client, backgroundBrush);
		DeleteObject(backgroundBrush);

		// Custom: the combo's folder icon, at the left (the combo itself is covered now).
		if (m_comboImageList && m_comboIconIndex >= 0 && m_iconRect.right > 0)
		{
			int iconW = 0;
			int iconH = 0;
			ImageList_GetIconSize(m_comboImageList, &iconW, &iconH);

			if (iconW > 0 && iconH > 0)
			{
				int iconY = (client.bottom - iconH) / 2;
				ImageList_Draw(m_comboImageList, m_comboIconIndex, dc, Scale(4), iconY, ILD_NORMAL);
			}
		}

		HGDIOBJ oldFont = m_font ? SelectObject(dc, m_font) : nullptr;
		SetBkMode(dc, TRANSPARENT);

		int separatorWidth = Scale(14);

		if (m_firstShown > 0)
		{
			SetTextColor(dc, dim);
			DrawTextW(dc, L"...", -1, &m_ellipsisRect,
				DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
			DrawSeparator(dc, m_ellipsisRect.right, separatorWidth, client.bottom, dim);
		}

		for (int i = m_firstShown; i < static_cast<int>(m_crumbs.size()); i++)
		{
			const Crumb &crumb = m_crumbs[i];

			{
				bool isHot = (i == m_hot && !crumb.path.empty());
				RECT buttonRect = crumb.rect;
				InflateRect(&buttonRect, 0, -Scale(3));

				HBRUSH buttonBrush = CreateSolidBrush(isHot ? buttonHotColor : buttonColor);
				HPEN buttonPen = CreatePen(PS_SOLID, 1, buttonBorder);
				HGDIOBJ oldBrush = SelectObject(dc, buttonBrush);
				HGDIOBJ oldPen = SelectObject(dc, buttonPen);
				int radius = Scale(7);
				RoundRect(dc, buttonRect.left, buttonRect.top, buttonRect.right, buttonRect.bottom,
					radius, radius);
				SelectObject(dc, oldPen);
				SelectObject(dc, oldBrush);
				DeleteObject(buttonPen);
				DeleteObject(buttonBrush);
			}

			RECT textRect = crumb.rect;
			SetTextColor(dc, text);
			DrawTextW(dc, crumb.text.c_str(), static_cast<int>(crumb.text.size()), &textRect,
				DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX | DT_END_ELLIPSIS);

			if (i + 1 < static_cast<int>(m_crumbs.size()))
			{
				DrawSeparator(dc, crumb.rect.right, separatorWidth, client.bottom, dim);
			}
		}

		if (oldFont)
		{
			SelectObject(dc, oldFont);
		}

		BitBlt(windowDc, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);

		SelectObject(dc, oldBitmap);
		DeleteObject(bitmap);
		DeleteDC(dc);
		EndPaint(m_hwnd, &ps);
	}

	// A small ">" between two parts.
	void DrawSeparator(HDC dc, int left, int width, int height, COLORREF color) const
	{
		int centerX = left + width / 2;
		int centerY = height / 2;
		int size = Scale(3);

		HPEN pen = CreatePen(PS_SOLID, 1, color);
		HGDIOBJ oldPen = SelectObject(dc, pen);
		MoveToEx(dc, centerX - size / 2, centerY - size, nullptr);
		LineTo(dc, centerX + size / 2 + 1, centerY);
		LineTo(dc, centerX - size / 2, centerY + size + 1);
		SelectObject(dc, oldPen);
		DeleteObject(pen);
	}

	int HitTest(int x, int y) const
	{
		POINT pt = { x, y };

		for (int i = m_firstShown; i < static_cast<int>(m_crumbs.size()); i++)
		{
			if (PtInRect(&m_crumbs[i].rect, pt))
			{
				return i;
			}
		}

		return -1;
	}

	void SetHot(int index)
	{
		if (index == m_hot)
		{
			return;
		}

		m_hot = index;
		InvalidateRect(m_hwnd, nullptr, FALSE);
	}

	void OnMouseMove(int x, int y)
	{
		if (!m_tracking)
		{
			TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, m_hwnd, 0 };
			TrackMouseEvent(&tme);
			m_tracking = true;
		}

		SetHot(HitTest(x, y));
	}

	void OnClick(int x, int y, bool newTab)
	{
		int index = HitTest(x, y);

		if (index >= 0 && !m_crumbs[index].path.empty())
		{
			if (m_onNavigate)
			{
				m_onNavigate(m_crumbs[index].path, newTab);
			}

			return;
		}

		// A click anywhere else: the text box comes back.
		if (m_onEditRequested)
		{
			m_onEditRequested();
		}
	}

	HWND m_hwnd = nullptr;
	HWND m_comboEx = nullptr;
	HFONT m_font = nullptr;
	NavigateCallback m_onNavigate;
	std::function<void()> m_onEditRequested;

	std::vector<Crumb> m_crumbs;
	int m_firstShown = 0;
	RECT m_ellipsisRect = {};
	int m_hot = -1;
	bool m_tracking = false;
	bool m_shown = true;
	bool m_enabled = true;
};
