// Copyright (C) Explorer++ Project
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE in the top level directory

#pragma once

#include "MainFontSetter.h"
#include "RebarBandView.h"
#include "ViewBase.h"
#include <optional>
#include <string>

class AddressBarViewDelegate;
struct Config;

class AddressBarView : public ViewBase, public RebarBandView
{
public:
	struct TextSelection
	{
		DWORD start;
		DWORD end;

		bool operator==(const TextSelection &) const = default;
	};

	AddressBarView(ViewBase *parent, const Config *config);

	void SetDelegate(AddressBarViewDelegate *delegate);

	// RebarBandView
	HWND GetHWND() const override;
	int GetHeight() const override;

	void Focus();

	// Custom: Ctrl+L / Alt+D: the text box with all the text selected (the breadcrumb goes away).
	void RequestEdit();
	std::wstring GetText() const;
	bool IsTextModified() const;
	void SelectAllText();
	TextSelection GetSelection() const;
	void UpdateTextAndIcon(const std::optional<std::wstring> &optionalText, int iconIndex);
	void SetUserText(const std::wstring &text);
	void RevertText();
	void ShowDropDown();

	// Custom: the text the address bar currently shows for the folder (not what the user typed).
	std::wstring GetCurrentText() const;
	// Custom: a text that was put there by the app shouldn't count as "modified by the user".
	void ResetModifiedState();

	AddressBarViewDelegate *GetDelegateForTesting();
	void SetTextForTesting(const std::wstring &text);

private:
	static HWND CreateAddressBar(ViewBase *parent);

	LRESULT ComboBoxExSubclass(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
	LRESULT EditSubclass(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
	LRESULT ParentSubclass(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

	HWND GetEditControl() const;
	void OnFontOrDpiUpdated();

	AddressBarViewDelegate *m_delegate = nullptr;
	MainFontSetter m_fontSetter;
	std::wstring m_currentText;
};
