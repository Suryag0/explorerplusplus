// Copyright (C) Explorer++ Project
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE in the top level directory

#pragma once

#include "ViewBase.h"

class TabBarBackingViewDelegate;
class ThemeManager;

class TabBarBackingView : public ViewBase
{
public:
	TabBarBackingView(ViewBase *parent, const ThemeManager *themeManager);
	~TabBarBackingView();

	void SetDelegate(TabBarBackingViewDelegate *delegate);

	// Custom: the tab control, so the mouse wheel over the empty part of the tab bar can scroll the
	// tabs left / right (when there are too many to fit).
	void SetTabBarWindow(HWND tabBarWindow);

	// Custom (Surya fork): width of the fixed "+" (new tab) button at the right end of the tab bar.
	static constexpr int NEW_TAB_BUTTON_WIDTH = 34;

private:
	static constexpr wchar_t CLASS_NAME[] = L"Explorer++TabBackingWindowClass";

	// Custom: the "+" button is a real (very small) window of its own, next to the tab bar's
	// left / right arrows. Being a separate window, it can never be left behind at an old position
	// when the tab bar is resized (e.g. while the preview pane is being dragged).
	static constexpr wchar_t NEW_TAB_CLASS_NAME[] = L"Explorer++NewTabButtonClass";

	// The distance between the toolbar and the right edge of the window.
	static constexpr int TOOLBAR_X_OFFSET = 4;

	static HWND CreateBacking(ViewBase *parent);
	static ATOM RegisterBackingClass();
	static ATOM RegisterNewTabClass();

	LRESULT WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
	static LRESULT CALLBACK NewTabWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
	LRESULT NewTabProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

	void OnDoubleClick();
	void OnRButtonUp(const POINT &ptClient);
	void OnPaint();
	void OnPrintClient(HDC hdc);
	void PerformPaint(const PAINTSTRUCT &ps);
	void PositionNewTabButton();
	void PaintNewTabButton(HDC hdc, const RECT &rcPaint);
	void SetNewTabButtonHot(bool hot);

	const ThemeManager *const m_themeManager;
	TabBarBackingViewDelegate *m_delegate = nullptr;
	HWND m_newTabButton = nullptr;
	HWND m_tabBarWindow = nullptr;
	bool m_newTabHot = false;
	bool m_trackingMouse = false;
};
