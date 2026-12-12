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
	AddSubclass(std::make_unique<WindowSubclass>(GetHWND(),
		std::bind_front(&TabBarBackingView::WndProc, this)));
}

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

void TabBarBackingView::SetDelegate(TabBarBackingViewDelegate *delegate)
{
	m_delegate = delegate;
}

LRESULT TabBarBackingView::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg)
	{
	case WM_LBUTTONDBLCLK:
	case WM_LBUTTONDOWN:
	{
		POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
		RECT button = GetNewTabButtonRect();

		if (PtInRect(&button, pt))
		{
			if (m_delegate)
			{
				m_delegate->OnDoubleClicked();
			}

			return 0;
		}

		if (msg == WM_LBUTTONDBLCLK)
		{
			OnDoubleClick();
		}
	}
	break;

	case WM_MOUSEMOVE:
	{
		POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
		RECT button = GetNewTabButtonRect();

		if (!m_trackingMouse)
		{
			TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, GetHWND(), 0 };
			TrackMouseEvent(&tme);
			m_trackingMouse = true;
		}

		SetNewTabButtonHot(PtInRect(&button, pt));
	}
	break;

	case WM_MOUSELEAVE:
		m_trackingMouse = false;
		SetNewTabButtonHot(false);
		break;

	case WM_RBUTTONUP:
		OnRButtonUp({ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) });
		break;

	case WM_ERASEBKGND:
		return 1;

	case WM_PAINT:
		OnPaint();
		return 0;

	case WM_PRINTCLIENT:
		OnPrintClient(reinterpret_cast<HDC>(wParam));
		return 0;
	}

	return DefSubclassProc(hwnd, msg, wParam, lParam);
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

RECT TabBarBackingView::GetNewTabButtonRect() const
{
	RECT client;
	GetClientRect(GetHWND(), &client);

	// Square-ish button, centered vertically, fixed at the right end.
	int size = std::min<int>(client.bottom - client.top - 6, NEW_TAB_BUTTON_WIDTH - 6);
	size = std::max(size, 10);

	RECT rect;
	rect.right = client.right - 4;
	rect.left = rect.right - size;
	rect.top = (client.bottom - size) / 2;
	rect.bottom = rect.top + size;
	return rect;
}

void TabBarBackingView::SetNewTabButtonHot(bool hot)
{
	if (hot == m_newTabHot)
	{
		return;
	}

	m_newTabHot = hot;
	RECT button = GetNewTabButtonRect();
	InvalidateRect(GetHWND(), &button, FALSE);
}

void TabBarBackingView::PerformPaint(const PAINTSTRUCT &ps)
{
	const ColorProvider *colorProvider = m_themeManager->GetCurrentColorProvider();

	auto res = FillRect(ps.hdc, &ps.rcPaint, colorProvider->GetTabBarBackgroundBrush());
	DCHECK(res);

	// Fixed "+" button (new tab).
	RECT button = GetNewTabButtonRect();

	if (m_newTabHot)
	{
		FillRect(ps.hdc, &button, colorProvider->GetHotItemBackgroundBrush());
	}

	HPEN pen = CreatePen(PS_SOLID, 2, colorProvider->GetTextColor());
	HGDIOBJ oldPen = SelectObject(ps.hdc, pen);

	int centerX = (button.left + button.right) / 2;
	int centerY = (button.top + button.bottom) / 2;
	int arm = (button.right - button.left) / 4;

	MoveToEx(ps.hdc, centerX - arm, centerY, nullptr);
	LineTo(ps.hdc, centerX + arm + 1, centerY);
	MoveToEx(ps.hdc, centerX, centerY - arm, nullptr);
	LineTo(ps.hdc, centerX, centerY + arm + 1);

	SelectObject(ps.hdc, oldPen);
	DeleteObject(pen);
}
