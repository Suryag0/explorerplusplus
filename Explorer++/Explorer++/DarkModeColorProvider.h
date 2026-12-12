// Copyright (C) Explorer++ Project
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE in the top level directory

#pragma once

#include "ColorProvider.h"
#include <wil/resource.h>

class DarkModeColorProvider : public ColorProvider
{
public:
	DarkModeColorProvider();

	COLORREF GetBackgroundColor() const override;
	COLORREF GetTextColor() const override;
	COLORREF GetBackgroundTextColor() const override;
	COLORREF GetDisabledTextColor() const override;
	COLORREF GetForegroundColor() const override;
	COLORREF GetSelectedItemBackgroundColor() const override;
	COLORREF GetHotItemBackgroundColor() const override;
	COLORREF GetToolbarCheckedBackgroundColor() const override;
	COLORREF GetBorderColor() const override;
	COLORREF GetComboBoxExBackgroundColor() const override;
	COLORREF GetTabBarBackgroundColor() const override;
	COLORREF GetTabBackgroundColor() const override;

	HBRUSH GetBackgroundBrush() const override;
	HBRUSH GetSelectedItemBackgroundBrush() const override;
	HBRUSH GetHotItemBackgroundBrush() const override;
	HBRUSH GetBorderBrush() const override;
	HBRUSH GetComboBoxExBackgroundBrush() const override;
	HBRUSH GetTabBarBackgroundBrush() const override;
	HBRUSH GetTabBackgroundBrush() const override;

private:
	// Custom: a slightly deeper background, and a selection that is a muted accent blue instead of
	// plain grey (which made the list look old). The borders were much too bright.
	static constexpr COLORREF BACKGROUND_COLOR = RGB(28, 28, 28);
	static constexpr COLORREF TEXT_COLOR = RGB(255, 255, 255);
	static constexpr COLORREF BACKGROUND_TEXT_COLOR = RGB(176, 176, 176);
	static constexpr COLORREF DISABLED_TEXT_COLOR = RGB(118, 118, 118);

	static constexpr COLORREF FOREGROUND_COLOR = RGB(255, 255, 255);

	// Custom: ~35% of the accent color (RGB(76, 141, 255)) over the background.
	static constexpr COLORREF SELECTED_ITEM_BACKGROUND_COLOR = RGB(48, 76, 126);
	static constexpr COLORREF HOT_ITEM_BACKGROUND_COLOR = RGB(38, 38, 38);

	static constexpr COLORREF TOOLBAR_CHECKED_BACKGROUND_COLOR = RGB(56, 62, 74);

	static constexpr COLORREF BORDER_COLOR = RGB(48, 48, 48);

	// This is the same background color as used in the Explorer address bar.
	static constexpr COLORREF COMBO_BOX_EX_BACKGROUND_COLOR = RGB(22, 22, 22);

	static constexpr COLORREF TAB_BAR_BACKGROUND_COLOR = RGB(22, 22, 22);
	static constexpr COLORREF TAB_BACKGROUND_COLOR = RGB(34, 34, 34);

	const wil::unique_hbrush m_backgroundBrush;
	const wil::unique_hbrush m_selectedItemBackgroundBrush;
	const wil::unique_hbrush m_hotItemBackgroundBrush;
	const wil::unique_hbrush m_borderBrush;
	const wil::unique_hbrush m_comboBoxExBackgroundBrush;
	const wil::unique_hbrush m_tabBarBackgroundBrush;
	const wil::unique_hbrush m_tabBackgroundBrush;
};
