// Copyright (C) Explorer++ Project
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE in the top level directory

#include "stdafx.h"
#include "TabBarBackingView.h"
#include "TabBarBackingViewDelegate.h"
#include "ColorProvider.h"
#include "ThemeManager.h"
#include "../Helper/WindowSubclass.h"
#include <algorithm>
#include <memory>

TabBarBackingView::TabBarBackingView(ViewBase *parent, const ThemeManager *themeManager) :
	ViewBase(CreateBacking(parent)),
	m_themeManager(themeManager)
{
	// Custom: the "+" button is a window of its own (see the header for why).
	RegisterNewTabClass();
	m_newTabButton = CreateWindowExW(0, NEW_TAB_CLASS_NAME, L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0,
		0, 0, GetHWND(), nullptr, GetModuleHandle(nullptr), this);

	if (m_newTabButton)
	{
		SetWindowLongPtrW(m_newTabButton, GWLP_USERDATA,
			reinterpret_cast<LONG_PTR>(this));
	}

	AddSubclass(std::make_unique<WindowSubclass>(GetHWND(),
		std::bind_front(&TabBarBackingView::WndProc, this)));
}

TabBarBackingView::~TabBarBackingView() = default;

HWND TabBarBackingView::CreateBacking(ViewBase *parent)
{
	static bool classRegistered = false;

	if (!classRegistered)
	{
		auto res = RegisterBackingClass();
		CHECK_NE(res, 0);

		classRegistered = true;
	}

	HWND hwnd = CreateWindow(CLASS_NAME, L"", WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, 0,
		0, parent->GetHWND(), nullptr, GetModuleHandle(nullptr), nullptr);
	CHECK(hwnd);
	return hwnd;
}

ATOM TabBarBackingView::RegisterBackingClass()
{
	WNDCLASS windowClass = {};
	windowClass.lpfnWndProc = DefWindowProc;
	windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
	windowClass.lpszClassName = CLASS_NAME;
	windowClass.hInstance = GetModuleHandle(nullptr);
	windowClass.style = CS_DBLCLKS;
	return RegisterClass(&windowClass);
}

ATOM TabBarBackingView::RegisterNewTabClass()
{
	static ATOM atom = 0;

	if (atom != 0)
	{
		return atom;
	}

	WNDCLASS windowClass = {};
	windowClass.lpfnWndProc = NewTabWndProc;
	windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
	windowClass.lpszClassName = NEW_TAB_CLASS_NAME;
	windowClass.hInstance = GetModuleHandle(nullptr);
	atom = RegisterClass(&windowClass);
	return atom;
}

void TabBarBackingView::SetDelegate(TabBarBackingViewDelegate *delegate)
{
	m_delegate = delegate;
}

void TabBarBackingView::SetTabBarWindow(HWND tabBarWindow)
{
	m_tabBarWindow = tabBarWindow;
	PositionNewTabButton();
}

LRESULT TabBarBackingView::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg)
	{
	case WM_LBUTTONDBLCLK:
		OnDoubleClick();
		break;

	case WM_RBUTTONUP:
		OnRButtonUp({ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) });
		break;

	case WM_MOUSEWHEEL:
		// Custom: the pointer is over the empty part of the tab bar (next to the last tab). Scrolling
		// here scrolls the tabs, so the user doesn't have to aim at the tabs themselves.
		if (m_tabBarWindow)
		{
			SendMessageW(m_tabBarWindow, WM_MOUSEWHEEL, wParam, lParam);
			return 0;
		}
		break;

	case WM_ERASEBKGND:
		return 1;

	case WM_SIZE:
		PositionNewTabButton();
		return 0;

	case WM_PAINT:
		OnPaint();
		return 0;

	case WM_PRINTCLIENT:
		OnPrintClient(reinterpret_cast<HDC>(wParam));
		return 0;
	}

	return DefSubclassProc(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK TabBarBackingView::NewTabWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	auto *self = reinterpret_cast<TabBarBackingView *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

	if (msg == WM_NCCREATE)
	{
		auto *createStruct = reinterpret_cast<CREATESTRUCT *>(lParam);
		self = reinterpret_cast<TabBarBackingView *>(createStruct->lpCreateParams);
		SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
	}

	if (!self)
	{
		return DefWindowProcW(hwnd, msg, wParam, lParam);
	}

	return self->NewTabProc(hwnd, msg, wParam, lParam);
}

LRESULT TabBarBackingView::NewTabProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg)
	{
	case WM_LBUTTONDBLCLK:
	case WM_LBUTTONDOWN:
		if (m_delegate)
		{
			m_delegate->OnDoubleClicked();
		}
		return 0;

	case WM_MOUSEMOVE:
		if (!m_trackingMouse)
		{
			TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
			TrackMouseEvent(&tme);
			m_trackingMouse = true;
		}

		SetNewTabButtonHot(true);
		return 0;

	case WM_MOUSELEAVE:
		m_trackingMouse = false;
		SetNewTabButtonHot(false);
		return 0;

	case WM_MOUSEWHEEL:
		// Custom: the wheel over the "+" button scrolls the tabs as well.
		if (m_tabBarWindow)
		{
			SendMessageW(m_tabBarWindow, WM_MOUSEWHEEL, wParam, lParam);
		}
		return 0;

	case WM_ERASEBKGND:
	{
		HDC hdc = reinterpret_cast<HDC>(wParam);
		RECT rc;
		GetClientRect(hwnd, &rc);

		const ColorProvider *colorProvider = m_themeManager->GetCurrentColorProvider();
		HBRUSH brush = colorProvider->GetTabBarBackgroundBrush();
		FillRect(hdc, &rc, brush);
		return 1;
	}

	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		HDC hdc = BeginPaint(hwnd, &ps);

		RECT client;
		GetClientRect(hwnd, &client);
		PaintNewTabButton(hdc, client);

		EndPaint(hwnd, &ps);
		return 0;
	}

	case WM_PRINTCLIENT:
	{
		HDC hdc = reinterpret_cast<HDC>(wParam);
		RECT client;
		GetClientRect(hwnd, &client);
		PaintNewTabButton(hdc, client);
		return 0;
	}

	case WM_NCDESTROY:
		m_newTabButton = nullptr;
		return DefWindowProcW(hwnd, msg, wParam, lParam);
	}

	return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void TabBarBackingView::PositionNewTabButton()
{
	if (!m_newTabButton)
	{
		return;
	}

	RECT client;
	GetClientRect(GetHWND(), &client);

	int width = NEW_TAB_BUTTON_WIDTH;

	if (client.right <= 0)
	{
		ShowWindow(m_newTabButton, SW_HIDE);
		return;
	}

	width = std::min<int>(width, static_cast<int>(client.right));

	// Custom: right next to the tab bar (which includes the left / right arrows), at the right end of
	// the window.
	int left = client.right - width;

	SetWindowPos(m_newTabButton, HWND_TOP, left, 0, width, client.bottom,
		SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void TabBarBackingView::PaintNewTabButton(HDC hdc, const RECT &rcPaint)
{
	const ColorProvider *colorProvider = m_themeManager->GetCurrentColorProvider();

	FillRect(hdc, &rcPaint, colorProvider->GetTabBarBackgroundBrush());

	if (m_newTabHot)
	{
		FillRect(hdc, &rcPaint, colorProvider->GetHotItemBackgroundBrush());
	}

	// A "+" in the middle of the button.
	int width = rcPaint.right - rcPaint.left;
	int height = rcPaint.bottom - rcPaint.top;
	int size = std::min(width, height);
	int arm = std::max(3, size / 4);

	int centerX = rcPaint.left + width / 2;
	int centerY = rcPaint.top + height / 2;

	HPEN pen = CreatePen(PS_SOLID, 2, colorProvider->GetTextColor());
	HGDIOBJ oldPen = SelectObject(hdc, pen);

	MoveToEx(hdc, centerX - arm, centerY, nullptr);
	LineTo(hdc, centerX + arm + 1, centerY);
	MoveToEx(hdc, centerX, centerY - arm, nullptr);
	LineTo(hdc, centerX, centerY + arm + 1);

	SelectObject(hdc, oldPen);
	DeleteObject(pen);
}

void TabBarBackingView::OnDoubleClick()
{
	if (!m_delegate)
	{
		return;
	}

	m_delegate->OnDoubleClicked();
}

void TabBarBackingView::OnRButtonUp(const POINT &ptClient)
{
	if (!m_delegate)
	{
		return;
	}

	POINT ptScreen = ptClient;
	auto res = ClientToScreen(GetHWND(), &ptScreen);
	CHECK(res);

	m_delegate->OnShowContextMenu(ptScreen);
}

void TabBarBackingView::OnPaint()
{
	PAINTSTRUCT ps;
	BeginPaint(GetHWND(), &ps);
	PerformPaint(ps);
	EndPaint(GetHWND(), &ps);
}

void TabBarBackingView::OnPrintClient(HDC hdc)
{
	PAINTSTRUCT ps = {};
	ps.hdc = hdc;
	auto res = GetClientRect(GetHWND(), &ps.rcPaint);
	CHECK(res);
	PerformPaint(ps);
}

void TabBarBackingView::SetNewTabButtonHot(bool hot)
{
	if (hot == m_newTabHot)
	{
		return;
	}

	m_newTabHot = hot;

	if (m_newTabButton)
	{
		InvalidateRect(m_newTabButton, nullptr, FALSE);
	}
}

void TabBarBackingView::PerformPaint(const PAINTSTRUCT &ps)
{
	const ColorProvider *colorProvider = m_themeManager->GetCurrentColorProvider();

	// Custom: the "+" button paints itself, so it is left out here.
	auto res = FillRect(ps.hdc, &ps.rcPaint, colorProvider->GetTabBarBackgroundBrush());
	DCHECK(res);
}
