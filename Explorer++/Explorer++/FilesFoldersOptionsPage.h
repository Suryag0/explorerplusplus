// Copyright (C) Explorer++ Project
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE in the top level directory

#pragma once

#include "OptionsPage.h"
#include "../Helper/StringHelper.h"

class AppServices;
class TabList;

class FilesFoldersOptionsPage : public OptionsPage
{
public:
	FilesFoldersOptionsPage(HWND parent, const ResourceLoader *resourceLoader, TabList *tabList,
		Config *config, SettingChangedCallback settingChangedCallback, HWND tooltipWindow,
		AppServices *appServices);

	void SaveSettings() override;

private:
	std::unique_ptr<ResizableDialogHelper> InitializeResizeDialogHelper() override;
	void InitializeControls() override;

	void OnCommand(WPARAM wParam, LPARAM lParam) override;

	void SetInfoTipControlStates();
	void SetFolderSizeControlState();
	std::wstring GetSizeDisplayFormatText(SizeDisplayFormat sizeDisplayFormat);

	// Custom: the shortcut of the "zip selected items" command is typed into a (dark-themeable) edit
	// box that records the pressed keys, not into a hotkey control (which can't be themed).
	static LRESULT CALLBACK ZipShortcutProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
		UINT_PTR subclassId, DWORD_PTR referenceData);
	void UpdateZipShortcutText();

	BYTE m_zipFVirt = 0;
	WORD m_zipKey = 0;

	TabList *const m_tabList;
	AppServices *const m_appServices;
};
