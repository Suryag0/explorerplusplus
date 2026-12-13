// Custom (Surya fork): keyboard shortcuts edited directly inside the Options dialog.
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "OptionsPage.h"
#include <string>
#include <vector>

class AppServices;

class ShortcutsOptionsPage : public OptionsPage
{
public:
	ShortcutsOptionsPage(HWND parent, const ResourceLoader *resourceLoader, Config *config,
		SettingChangedCallback settingChangedCallback, HWND tooltipWindow,
		AppServices *appServices);

	void SaveSettings() override;

private:
	std::unique_ptr<ResizableDialogHelper> InitializeResizeDialogHelper() override;
	void InitializeControls() override;
	void OnCommand(WPARAM wParam, LPARAM lParam) override;
	INT_PTR OnNotify(WPARAM wParam, LPARAM lParam) override;

	void RefreshRows();
	void UpdateShortcutBox();
	void LoadSelectedShortcut();
	void OnSet();
	void OnRemove();
	void SetStatus(const wchar_t *text);

	static LRESULT CALLBACK ShortcutBoxProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
		UINT_PTR subclassId, DWORD_PTR referenceData);

	// The command list is shown in this order (sorted by command name).
	std::vector<std::wstring> m_names;
	int m_selectedIndex = -1;
	BYTE m_pendingFVirt = 0;
	WORD m_pendingKey = 0;

	AppServices *const m_appServices;
};
