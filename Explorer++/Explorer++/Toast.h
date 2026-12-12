// Custom (Surya fork): small in-app notification ("toast") in the middle of the Explorer++
// window. It's drawn by the app itself (not a Windows notification). It looks at the current theme
// and picks colors that stand out from it (lighter card on the dark theme, darker card on the light
// theme), so it's always visible.
//
// Toast::Show() can be called from any thread (the text is posted to the UI thread). A new toast
// replaces the one that is still visible. A click closes it, otherwise it disappears after a few
// seconds. Header-only on purpose (no vcxproj change).

#pragma once

#include "ColorProvider.h"
#include "ThemeManager.h"
#include <windows.h>
#include <windowsx.h>
#include <algorithm>
#include <memory>
#include <string>

class Toast
{
public:
	// Creates the toast window (hidden) as a child of the main window. Call once.
	static void Create(HWND parent, const ThemeManager *themeManager)
	{
		RegisterWindowClass();

		auto *toast = new Toast(themeManager);
		toast->m_parent = parent;
		toast->m_hwnd = CreateWindowExW(0, CLASS_NAME, L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 10, 10,
			parent, nullptr, GetModuleHandle(nullptr), toast);
		s_instance = toast;
	}

	// Shows the text. Safe to call from any thread. `durationMs` is how long it stays on screen.
	static void Show(const std::wstring &text, UINT durationMs = DEFAULT_DURATION_MS)
	{
		Toast *toast = s_instance;

		if (!toast || !toast->m_hwnd)
		{
			return;
		}

		auto *copy = new std::wstring(text);

		if (!PostMessageW(toast->m_hwnd, WM_SHOW_TOAST, durationMs, reinterpret_cast<LPARAM>(copy)))
		{
			delete copy;
		}
	}

	// Zip creation takes a while to read, so it stays a little longer than the rest.
	static constexpr UINT SHORT_DURATION_MS = 1000;
	static constexpr UINT LONG_DURATION_MS = 2000;

private:
	static constexpr wchar_t CLASS_NAME[] = L"Explorer++Toast";
	static constexpr UINT WM_SHOW_TOAST = WM_APP + 51;
	static constexpr UINT_PTR HIDE_TIMER = 1;
	static constexpr UINT DEFAULT_DURATION_MS = SHORT_DURATION_MS;

	explicit Toast(const ThemeManager *themeManager) : m_themeManager(themeManager)
	{
	}

	~Toast()
	{
		if (s_instance == this)
		{
			s_instance = nullptr;
		}

		if (m_font)
		{
			DeleteObject(m_font);
		}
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

	static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		Toast *self = nullptr;

		if (msg == WM_NCCREATE)
		{
			self = reinterpret_cast<Toast *>(
				reinterpret_cast<CREATESTRUCTW *>(lParam)->lpCreateParams);
			self->m_hwnd = hwnd;
			SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
		}
		else
		{
			self = reinterpret_cast<Toast *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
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

		case WM_SHOW_TOAST:
		{
			std::unique_ptr<std::wstring> text(reinterpret_cast<std::wstring *>(lParam));
			self->ShowText(*text, static_cast<UINT>(wParam));
			return 0;
		}

		case WM_TIMER:
			if (wParam == HIDE_TIMER)
			{
				KillTimer(hwnd, HIDE_TIMER);
				ShowWindow(hwnd, SW_HIDE);
			}
			return 0;

		case WM_LBUTTONUP:
			KillTimer(hwnd, HIDE_TIMER);
			ShowWindow(hwnd, SW_HIDE);
			return 0;

		case WM_NCDESTROY:
		{
			LRESULT result = DefWindowProcW(hwnd, msg, wParam, lParam);
			delete self;
			return result;
		}
		}

		return DefWindowProcW(hwnd, msg, wParam, lParam);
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

	static COLORREF Adjust(COLORREF color, int amount)
	{
		auto clamp = [](int value) { return std::clamp(value, 0, 255); };
		return RGB(clamp(GetRValue(color) + amount), clamp(GetGValue(color) + amount),
			clamp(GetBValue(color) + amount));
	}

	void EnsureFont()
	{
		if (m_font)
		{
			return;
		}

		LOGFONTW logFont = {};
		GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(logFont), &logFont);
		logFont.lfHeight = -Scale(14);
		m_font = CreateFontIndirectW(&logFont);
	}

	void ShowText(const std::wstring &text, UINT durationMs)
	{
		m_text = text;
		EnsureFont();

		RECT parentRect;
		GetClientRect(m_parent, &parentRect);

		HDC dc = GetDC(m_hwnd);
		HGDIOBJ oldFont = SelectObject(dc, m_font);
		SIZE textSize = {};
		GetTextExtentPoint32W(dc, m_text.c_str(), static_cast<int>(m_text.size()), &textSize);
		SelectObject(dc, oldFont);
		ReleaseDC(m_hwnd, dc);

		int padding = Scale(16);
		int maxWidth = std::max(Scale(240), static_cast<int>(parentRect.right * 7 / 10));
		// Custom: the width follows the text (a short message no longer gets a wide card). The old
		// minimum of 220 px was wider than most messages need.
		int width = std::clamp(static_cast<int>(textSize.cx) + 2 * padding + Scale(6),
			Scale(120), maxWidth);
		// Custom: less height (was text height + 22 px).
		int height = static_cast<int>(textSize.cy) + 2 * Scale(7);

		// Custom: horizontally in the middle, but near the bottom of the window (was the exact
		// middle, which covered the file list).
		int x = (static_cast<int>(parentRect.right) - width) / 2;
		int y = static_cast<int>(parentRect.bottom) - height - Scale(64);

		SetWindowRgn(m_hwnd, CreateRoundRectRgn(0, 0, width + 1, height + 1, Scale(12), Scale(12)),
			TRUE);
		SetWindowPos(m_hwnd, HWND_TOP, x, y, width, height, SWP_SHOWWINDOW | SWP_NOACTIVATE);
		InvalidateRect(m_hwnd, nullptr, FALSE);
		// A new toast replaces the one that is showing, so the old timer has to go first.
		KillTimer(m_hwnd, HIDE_TIMER);
		SetTimer(m_hwnd, HIDE_TIMER, durationMs, nullptr);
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

		const ColorProvider *provider = m_themeManager->GetCurrentColorProvider();
		COLORREF background = provider->GetBackgroundColor();
		COLORREF text = provider->GetTextColor();
		int luminance =
			(GetRValue(background) * 299 + GetGValue(background) * 587 + GetBValue(background) * 114)
			/ 1000;
		bool dark = luminance < 128;

		// The card has to stand out from the window, in both themes: clearly lighter than a dark
		// background, clearly darker than a light one, with a strong border.
		COLORREF card = Adjust(background, dark ? 62 : -48);
		COLORREF border = Adjust(background, dark ? 130 : -110);

		HBRUSH cardBrush = CreateSolidBrush(card);
		FillRect(dc, &client, cardBrush);
		DeleteObject(cardBrush);

		// Thin border.
		HBRUSH borderBrush = CreateSolidBrush(border);
		FrameRect(dc, &client, borderBrush);
		DeleteObject(borderBrush);

		// Accent bar at the left.
		RECT accent = { Scale(8), Scale(8), Scale(8) + Scale(3), client.bottom - Scale(8) };
		HBRUSH accentBrush = CreateSolidBrush(GetSysColor(COLOR_HIGHLIGHT));
		FillRect(dc, &accent, accentBrush);
		DeleteObject(accentBrush);

		HGDIOBJ oldFont = SelectObject(dc, m_font);
		SetBkMode(dc, TRANSPARENT);
		SetTextColor(dc, text);

		RECT textRect = { Scale(22), 0, client.right - Scale(12), client.bottom };
		DrawTextW(dc, m_text.c_str(), static_cast<int>(m_text.size()), &textRect,
			DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
		SelectObject(dc, oldFont);

		BitBlt(windowDc, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);

		SelectObject(dc, oldBitmap);
		DeleteObject(bitmap);
		DeleteDC(dc);
		EndPaint(m_hwnd, &ps);
	}

	inline static Toast *s_instance = nullptr;

	HWND m_hwnd = nullptr;
	HWND m_parent = nullptr;
	const ThemeManager *const m_themeManager;
	HFONT m_font = nullptr;
	std::wstring m_text;
};
