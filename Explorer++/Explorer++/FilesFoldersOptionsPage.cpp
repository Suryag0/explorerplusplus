// Copyright (C) Explorer++ Project
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE in the top level directory

#include "stdafx.h"
#include "FilesFoldersOptionsPage.h"
#include "AppServices.h"
#include "Config.h"
#include "MainResource.h"
#include "ResourceLoader.h"
#include "ShortcutEditor.h"
#include "ShellBrowser/ShellBrowser.h"
#include "ShellBrowser/ShellNavigationController.h"
#include "Tab.h"
#include "TabList.h"
#include "../Helper/Controls.h"
#include "../Helper/ResizableDialogHelper.h"
#include <commdlg.h>
#include <glog/logging.h>
#include <magic_enum/magic_enum.hpp>

#pragma comment(lib, "comdlg32.lib")

FilesFoldersOptionsPage::FilesFoldersOptionsPage(HWND parent, const ResourceLoader *resourceLoader,
	TabList *tabList, Config *config, SettingChangedCallback settingChangedCallback,
	HWND tooltipWindow, AppServices *appServices) :
	OptionsPage(IDD_OPTIONS_FILES_FOLDERS, IDS_OPTIONS_FILES_FOLDERS_TITLE, parent, resourceLoader,
		config, settingChangedCallback, tooltipWindow),
	m_tabList(tabList),
	m_appServices(appServices)
{
}

std::unique_ptr<ResizableDialogHelper> FilesFoldersOptionsPage::InitializeResizeDialogHelper()
{
	std::vector<ResizableDialogControl> controls;
	controls.emplace_back(GetDlgItem(GetDialog(), IDC_SETTINGS_CHECK_SYSTEMFILES), MovingType::None,
		SizingType::Horizontal);
	controls.emplace_back(GetDlgItem(GetDialog(), IDC_SETTINGS_CHECK_EXTENSIONS), MovingType::None,
		SizingType::Horizontal);
	controls.emplace_back(GetDlgItem(GetDialog(), IDC_SETTINGS_CHECK_LINK), MovingType::None,
		SizingType::Horizontal);
	controls.emplace_back(GetDlgItem(GetDialog(), IDC_SETTINGS_CHECK_INSERTSORTED),
		MovingType::None, SizingType::Horizontal);
	controls.emplace_back(GetDlgItem(GetDialog(), IDC_SETTINGS_CHECK_SINGLECLICK), MovingType::None,
		SizingType::Horizontal);
	controls.emplace_back(GetDlgItem(GetDialog(), IDC_SETTINGS_CHECK_EXISTINGFILESCONFIRMATION),
		MovingType::None, SizingType::Horizontal);
	controls.emplace_back(GetDlgItem(GetDialog(), IDC_SETTINGS_CHECK_FOLDERSIZES), MovingType::None,
		SizingType::Horizontal);
	controls.emplace_back(GetDlgItem(GetDialog(), IDC_SETTINGS_CHECK_FOLDERSIZESNETWORKREMOVABLE),
		MovingType::None, SizingType::Horizontal);
	controls.emplace_back(GetDlgItem(GetDialog(), IDC_SETTINGS_CHECK_CONTAINER_FILES),
		MovingType::None, SizingType::Horizontal);
	controls.emplace_back(GetDlgItem(GetDialog(), IDC_SETTINGS_CHECK_FRIENDLYDATES),
		MovingType::None, SizingType::Horizontal);
	controls.emplace_back(GetDlgItem(GetDialog(), IDC_OPTIONS_CHECK_SHOWINFOTIPS), MovingType::None,
		SizingType::Horizontal);
	controls.emplace_back(GetDlgItem(GetDialog(), IDC_OPTIONS_RADIO_SYSTEMINFOTIPS),
		MovingType::None, SizingType::Horizontal);
	controls.emplace_back(GetDlgItem(GetDialog(), IDC_OPTIONS_RADIO_CUSTOMINFOTIPS),
		MovingType::None, SizingType::Horizontal);
	controls.emplace_back(GetDlgItem(GetDialog(), IDC_DISPLAY_MIXED_FILES_AND_FOLDERS),
		MovingType::None, SizingType::Horizontal);
	controls.emplace_back(GetDlgItem(GetDialog(), IDC_USE_NATURAL_SORT_ORDER), MovingType::None,
		SizingType::Horizontal);
	return std::make_unique<ResizableDialogHelper>(GetDialog(), controls);
}

void FilesFoldersOptionsPage::InitializeControls()
{
	if (m_config->globalFolderSettings.hideSystemFiles)
	{
		CheckDlgButton(GetDialog(), IDC_SETTINGS_CHECK_SYSTEMFILES, BST_CHECKED);
	}

	if (!m_config->globalFolderSettings.showExtensions)
	{
		CheckDlgButton(GetDialog(), IDC_SETTINGS_CHECK_EXTENSIONS, BST_CHECKED);
	}

	if (m_config->globalFolderSettings.hideLinkExtension)
	{
		CheckDlgButton(GetDialog(), IDC_SETTINGS_CHECK_LINK, BST_CHECKED);
	}

	if (m_config->globalFolderSettings.insertSorted)
	{
		CheckDlgButton(GetDialog(), IDC_SETTINGS_CHECK_INSERTSORTED, BST_CHECKED);
	}

	if (m_config->globalFolderSettings.oneClickActivate.get())
	{
		CheckDlgButton(GetDialog(), IDC_SETTINGS_CHECK_SINGLECLICK, BST_CHECKED);
	}

	SetDlgItemInt(GetDialog(), IDC_OPTIONS_HOVER_TIME,
		m_config->globalFolderSettings.oneClickActivateHoverTime.get(), FALSE);
	EnableWindow(GetDlgItem(GetDialog(), IDC_OPTIONS_HOVER_TIME),
		m_config->globalFolderSettings.oneClickActivate.get());
	EnableWindow(GetDlgItem(GetDialog(), IDC_LABEL_HOVER_TIME),
		m_config->globalFolderSettings.oneClickActivate.get());

	if (m_config->overwriteExistingFilesConfirmation)
	{
		CheckDlgButton(GetDialog(), IDC_SETTINGS_CHECK_EXISTINGFILESCONFIRMATION, BST_CHECKED);
	}

	if (m_config->globalFolderSettings.showFolderSizes)
	{
		CheckDlgButton(GetDialog(), IDC_SETTINGS_CHECK_FOLDERSIZES, BST_CHECKED);
	}

	if (m_config->globalFolderSettings.disableFolderSizesNetworkRemovable)
	{
		CheckDlgButton(GetDialog(), IDC_SETTINGS_CHECK_FOLDERSIZESNETWORKREMOVABLE, BST_CHECKED);
	}

	if (m_config->globalFolderSettings.forceSize)
	{
		CheckDlgButton(GetDialog(), IDC_SETTINGS_CHECK_FORCESIZE, BST_CHECKED);
	}

	if (m_config->openContainerFiles)
	{
		CheckDlgButton(GetDialog(), IDC_SETTINGS_CHECK_CONTAINER_FILES, BST_CHECKED);
	}

	if (m_config->globalFolderSettings.showFriendlyDates)
	{
		CheckDlgButton(GetDialog(), IDC_SETTINGS_CHECK_FRIENDLYDATES, BST_CHECKED);
	}

	if (m_config->showInfoTips)
	{
		CheckDlgButton(GetDialog(), IDC_OPTIONS_CHECK_SHOWINFOTIPS, BST_CHECKED);
	}

	if (m_config->infoTipType == InfoTipType::System)
	{
		CheckDlgButton(GetDialog(), IDC_OPTIONS_RADIO_SYSTEMINFOTIPS, BST_CHECKED);
	}
	else
	{
		CheckDlgButton(GetDialog(), IDC_OPTIONS_RADIO_CUSTOMINFOTIPS, BST_CHECKED);
	}

	if (m_config->globalFolderSettings.displayMixedFilesAndFolders)
	{
		CheckDlgButton(GetDialog(), IDC_DISPLAY_MIXED_FILES_AND_FOLDERS, BST_CHECKED);
	}

	if (m_config->globalFolderSettings.useNaturalSortOrder)
	{
		CheckDlgButton(GetDialog(), IDC_USE_NATURAL_SORT_ORDER, BST_CHECKED);
	}

	AddTooltipForControl(m_tooltipWindow, GetDlgItem(GetDialog(), IDC_USE_NATURAL_SORT_ORDER),
		m_resourceLoader->LoadString(IDS_USE_NATURAL_SORT_ORDER_TOOLTIP));

	HWND fileSizesComboBox = GetDlgItem(GetDialog(), IDC_COMBO_FILESIZES);
	std::vector<ComboBoxItem> fileSizeItems;

	for (auto size : magic_enum::enum_values<SizeDisplayFormat>())
	{
		if (size == SizeDisplayFormat::None)
		{
			continue;
		}

		fileSizeItems.emplace_back(static_cast<int>(size), GetSizeDisplayFormatText(size));
	}

	AddItemsToComboBox(fileSizesComboBox, fileSizeItems,
		static_cast<int>(m_config->globalFolderSettings.sizeDisplayFormat));

	EnableWindow(fileSizesComboBox, m_config->globalFolderSettings.forceSize);

	// Custom: zip selected items (7-Zip path + shortcut).
	SetDlgItemTextW(GetDialog(), IDC_OPTIONS_SEVENZIP_PATH, m_config->sevenZipPath.c_str());

	if (!ShortcutEditor::GetShortcut(L"zip_selected_items", m_zipFVirt, m_zipKey))
	{
		m_zipFVirt = 0;
		m_zipKey = 0;
	}

	HWND zipShortcutEdit = GetDlgItem(GetDialog(), IDC_OPTIONS_ZIP_HOTKEY);
	SetWindowSubclass(zipShortcutEdit, ZipShortcutProc, 1, reinterpret_cast<DWORD_PTR>(this));
	UpdateZipShortcutText();

	// These controls are created after the dialog was themed, so they are themed here.
	if (auto *windowThemeManager = ShortcutEditor::GlobalWindowThemeManager())
	{
		windowThemeManager->ApplyThemeToWindowAndChildren(
			GetDlgItem(GetDialog(), IDC_OPTIONS_SEVENZIP_PATH));
		windowThemeManager->ApplyThemeToWindowAndChildren(
			GetDlgItem(GetDialog(), IDC_OPTIONS_SEVENZIP_BROWSE));
		windowThemeManager->ApplyThemeToWindowAndChildren(zipShortcutEdit);
	}

	SetInfoTipControlStates();
	SetFolderSizeControlState();
}

void FilesFoldersOptionsPage::OnCommand(WPARAM wParam, LPARAM lParam)
{
	UNREFERENCED_PARAMETER(lParam);

	if (HIWORD(wParam) != 0)
	{
		switch (HIWORD(wParam))
		{
		case EN_CHANGE:
		case CBN_SELCHANGE:
			m_settingChangedCallback();
			break;
		}
	}
	else
	{
		switch (LOWORD(wParam))
		{
		case IDC_SETTINGS_CHECK_SYSTEMFILES:
		case IDC_SETTINGS_CHECK_EXTENSIONS:
		case IDC_SETTINGS_CHECK_LINK:
		case IDC_SETTINGS_CHECK_INSERTSORTED:
		case IDC_SETTINGS_CHECK_EXISTINGFILESCONFIRMATION:
		case IDC_SETTINGS_CHECK_FOLDERSIZESNETWORKREMOVABLE:
		case IDC_SETTINGS_CHECK_CONTAINER_FILES:
		case IDC_SETTINGS_CHECK_FRIENDLYDATES:
		case IDC_OPTIONS_HOVER_TIME:
		case IDC_DISPLAY_MIXED_FILES_AND_FOLDERS:
		case IDC_USE_NATURAL_SORT_ORDER:
			m_settingChangedCallback();
			break;

		case IDC_SETTINGS_CHECK_FORCESIZE:
			EnableWindow(GetDlgItem(GetDialog(), IDC_COMBO_FILESIZES),
				IsDlgButtonChecked(GetDialog(), LOWORD(wParam)) == BST_CHECKED);
			m_settingChangedCallback();
			break;

		case IDC_OPTIONS_RADIO_SYSTEMINFOTIPS:
		case IDC_OPTIONS_RADIO_CUSTOMINFOTIPS:
			if (IsDlgButtonChecked(GetDialog(), LOWORD(wParam)) == BST_CHECKED)
			{
				m_settingChangedCallback();
			}
			break;

		case IDC_OPTIONS_CHECK_SHOWINFOTIPS:
			SetInfoTipControlStates();
			m_settingChangedCallback();
			break;

		case IDC_SETTINGS_CHECK_FOLDERSIZES:
			SetFolderSizeControlState();
			m_settingChangedCallback();
			break;

		case IDC_OPTIONS_SEVENZIP_BROWSE:
		{
			wchar_t fileName[MAX_PATH] = {};
			GetDlgItemTextW(GetDialog(), IDC_OPTIONS_SEVENZIP_PATH, fileName,
				static_cast<int>(std::size(fileName)));

			OPENFILENAMEW openFileName = {};
			openFileName.lStructSize = sizeof(openFileName);
			openFileName.hwndOwner = GetDialog();
			openFileName.lpstrFilter = L"7z.exe\0" L"7z.exe\0" L"Programs (*.exe)\0" L"*.exe\0";
			openFileName.lpstrFile = fileName;
			openFileName.nMaxFile = static_cast<DWORD>(std::size(fileName));
			openFileName.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

			if (GetOpenFileNameW(&openFileName))
			{
				SetDlgItemTextW(GetDialog(), IDC_OPTIONS_SEVENZIP_PATH, fileName);
			}
		}
		break;

		case IDC_OPTIONS_SHORTCUTS:
		{
			ShortcutEditor::Show(GetDialog(),
				m_appServices->GetAcceleratorManager());
		}
		break;

		case IDC_SETTINGS_CHECK_SINGLECLICK:
			EnableWindow(GetDlgItem(GetDialog(), IDC_OPTIONS_HOVER_TIME),
				IsDlgButtonChecked(GetDialog(), LOWORD(wParam)) == BST_CHECKED);
			EnableWindow(GetDlgItem(GetDialog(), IDC_LABEL_HOVER_TIME),
				IsDlgButtonChecked(GetDialog(), LOWORD(wParam)) == BST_CHECKED);
			m_settingChangedCallback();
			break;
		}
	}
}

void FilesFoldersOptionsPage::SetInfoTipControlStates()
{
	HWND systemInfoTipsCheckBox = GetDlgItem(GetDialog(), IDC_OPTIONS_RADIO_SYSTEMINFOTIPS);
	HWND customInfoTipsCheckBox = GetDlgItem(GetDialog(), IDC_OPTIONS_RADIO_CUSTOMINFOTIPS);

	BOOL enable = (IsDlgButtonChecked(GetDialog(), IDC_OPTIONS_CHECK_SHOWINFOTIPS) == BST_CHECKED);

	EnableWindow(systemInfoTipsCheckBox, enable);
	EnableWindow(customInfoTipsCheckBox, enable);
}

void FilesFoldersOptionsPage::SetFolderSizeControlState()
{
	HWND folderSizesNetworkRemovable =
		GetDlgItem(GetDialog(), IDC_SETTINGS_CHECK_FOLDERSIZESNETWORKREMOVABLE);

	BOOL enable = (IsDlgButtonChecked(GetDialog(), IDC_SETTINGS_CHECK_FOLDERSIZES) == BST_CHECKED);

	EnableWindow(folderSizesNetworkRemovable, enable);
}

std::wstring FilesFoldersOptionsPage::GetSizeDisplayFormatText(SizeDisplayFormat sizeDisplayFormat)
{
	UINT stringId;

	switch (sizeDisplayFormat)
	{
	case SizeDisplayFormat::Bytes:
		stringId = IDS_OPTIONS_DIALOG_FILE_SIZE_BYTES;
		break;

	case SizeDisplayFormat::KB:
		stringId = IDS_OPTIONS_DIALOG_FILE_SIZE_KB;
		break;

	case SizeDisplayFormat::MB:
		stringId = IDS_OPTIONS_DIALOG_FILE_SIZE_MB;
		break;

	case SizeDisplayFormat::GB:
		stringId = IDS_OPTIONS_DIALOG_FILE_SIZE_GB;
		break;

	case SizeDisplayFormat::TB:
		stringId = IDS_OPTIONS_DIALOG_FILE_SIZE_TB;
		break;

	case SizeDisplayFormat::PB:
		stringId = IDS_OPTIONS_DIALOG_FILE_SIZE_PB;
		break;

	// SizeDisplayFormat::None isn't an option that's displayed to the user, so there should never
	// be a string lookup for that item.
	case SizeDisplayFormat::None:
	default:
		LOG(FATAL) << "SizeDisplayFormat value not found or invalid";
		__assume(0);
	}

	return m_resourceLoader->LoadString(stringId);
}

void FilesFoldersOptionsPage::UpdateZipShortcutText()
{
	std::wstring text = L"None";

	if (m_zipKey != 0)
	{
		text = BuildAcceleratorString(ACCEL{ m_zipFVirt, m_zipKey, 0 });
	}

	SetDlgItemTextW(GetDialog(), IDC_OPTIONS_ZIP_HOTKEY, text.c_str());
}

// Records the shortcut that is pressed while the box has the focus. Backspace / Delete clear it.
LRESULT CALLBACK FilesFoldersOptionsPage::ZipShortcutProc(HWND hwnd, UINT msg, WPARAM wParam,
	LPARAM lParam, UINT_PTR subclassId, DWORD_PTR referenceData)
{
	auto *page = reinterpret_cast<FilesFoldersOptionsPage *>(referenceData);

	switch (msg)
	{
	case WM_GETDLGCODE:
		return DLGC_WANTALLKEYS;

	case WM_CHAR:
	case WM_SYSCHAR:
	case WM_KEYUP:
	case WM_SYSKEYUP:
		return 0;

	case WM_KEYDOWN:
	case WM_SYSKEYDOWN:
	{
		UINT key = static_cast<UINT>(wParam);

		// A modifier on its own is not a shortcut yet.
		if (key == VK_SHIFT || key == VK_CONTROL || key == VK_MENU || key == VK_LWIN
			|| key == VK_RWIN)
		{
			return 0;
		}

		BYTE fVirt = FVIRTKEY;

		if (GetKeyState(VK_SHIFT) & 0x8000)
		{
			fVirt |= FSHIFT;
		}

		if (GetKeyState(VK_CONTROL) & 0x8000)
		{
			fVirt |= FCONTROL;
		}

		if (GetKeyState(VK_MENU) & 0x8000)
		{
			fVirt |= FALT;
		}

		if ((key == VK_BACK || key == VK_DELETE) && fVirt == FVIRTKEY)
		{
			page->m_zipFVirt = 0;
			page->m_zipKey = 0;
		}
		else if ((fVirt & FCONTROL) && (fVirt & FALT))
		{
			// Ctrl+Alt acts as AltGr on some keyboards.
			return 0;
		}
		else
		{
			page->m_zipFVirt = fVirt;
			page->m_zipKey = static_cast<WORD>(key);
		}

		page->UpdateZipShortcutText();
		page->m_settingChangedCallback();
		return 0;
	}

	case WM_NCDESTROY:
		RemoveWindowSubclass(hwnd, ZipShortcutProc, subclassId);
		break;
	}

	return DefSubclassProc(hwnd, msg, wParam, lParam);
}

void FilesFoldersOptionsPage::SaveSettings()
{
	// Custom: zip selected items (7-Zip path + shortcut).
	wchar_t sevenZipPath[MAX_PATH] = {};
	GetDlgItemTextW(GetDialog(), IDC_OPTIONS_SEVENZIP_PATH, sevenZipPath,
		static_cast<int>(std::size(sevenZipPath)));
	m_config->sevenZipPath = sevenZipPath;

	// An empty shortcut box (key = 0) removes the shortcut.
	ShortcutEditor::SetShortcut(L"zip_selected_items", m_zipFVirt, m_zipKey);

	HWND hCBSize;
	int iSel;

	m_config->globalFolderSettings.hideSystemFiles =
		(IsDlgButtonChecked(GetDialog(), IDC_SETTINGS_CHECK_SYSTEMFILES) == BST_CHECKED);

	m_config->globalFolderSettings.showExtensions =
		!(IsDlgButtonChecked(GetDialog(), IDC_SETTINGS_CHECK_EXTENSIONS) == BST_CHECKED);

	m_config->globalFolderSettings.hideLinkExtension =
		(IsDlgButtonChecked(GetDialog(), IDC_SETTINGS_CHECK_LINK) == BST_CHECKED);

	m_config->globalFolderSettings.insertSorted =
		(IsDlgButtonChecked(GetDialog(), IDC_SETTINGS_CHECK_INSERTSORTED) == BST_CHECKED);

	m_config->globalFolderSettings.oneClickActivate =
		(IsDlgButtonChecked(GetDialog(), IDC_SETTINGS_CHECK_SINGLECLICK) == BST_CHECKED);

	m_config->globalFolderSettings.oneClickActivateHoverTime =
		GetDlgItemInt(GetDialog(), IDC_OPTIONS_HOVER_TIME, nullptr, FALSE);

	m_config->overwriteExistingFilesConfirmation =
		(IsDlgButtonChecked(GetDialog(), IDC_SETTINGS_CHECK_EXISTINGFILESCONFIRMATION)
			== BST_CHECKED);

	m_config->globalFolderSettings.showFolderSizes =
		(IsDlgButtonChecked(GetDialog(), IDC_SETTINGS_CHECK_FOLDERSIZES) == BST_CHECKED);

	m_config->globalFolderSettings.disableFolderSizesNetworkRemovable =
		(IsDlgButtonChecked(GetDialog(), IDC_SETTINGS_CHECK_FOLDERSIZESNETWORKREMOVABLE)
			== BST_CHECKED);

	m_config->globalFolderSettings.forceSize =
		(IsDlgButtonChecked(GetDialog(), IDC_SETTINGS_CHECK_FORCESIZE) == BST_CHECKED);

	m_config->openContainerFiles =
		(IsDlgButtonChecked(GetDialog(), IDC_SETTINGS_CHECK_CONTAINER_FILES) == BST_CHECKED);

	m_config->globalFolderSettings.showFriendlyDates =
		(IsDlgButtonChecked(GetDialog(), IDC_SETTINGS_CHECK_FRIENDLYDATES) == BST_CHECKED);

	m_config->showInfoTips =
		(IsDlgButtonChecked(GetDialog(), IDC_OPTIONS_CHECK_SHOWINFOTIPS) == BST_CHECKED);

	if (IsDlgButtonChecked(GetDialog(), IDC_OPTIONS_RADIO_SYSTEMINFOTIPS) == BST_CHECKED)
	{
		m_config->infoTipType = InfoTipType::System;
	}
	else
	{
		m_config->infoTipType = InfoTipType::Custom;
	}

	m_config->globalFolderSettings.displayMixedFilesAndFolders =
		(IsDlgButtonChecked(GetDialog(), IDC_DISPLAY_MIXED_FILES_AND_FOLDERS) == BST_CHECKED);

	m_config->globalFolderSettings.useNaturalSortOrder =
		(IsDlgButtonChecked(GetDialog(), IDC_USE_NATURAL_SORT_ORDER) == BST_CHECKED);

	hCBSize = GetDlgItem(GetDialog(), IDC_COMBO_FILESIZES);

	iSel = (int) SendMessage(hCBSize, CB_GETCURSEL, 0, 0);
	auto sizeDisplayFormat = magic_enum::enum_cast<SizeDisplayFormat>(
		static_cast<std::underlying_type_t<SizeDisplayFormat>>(
			SendMessage(hCBSize, CB_GETITEMDATA, iSel, 0)));
	CHECK(sizeDisplayFormat);
	m_config->globalFolderSettings.sizeDisplayFormat = *sizeDisplayFormat;

	for (auto *tab : m_tabList->GetAll())
	{
		tab->GetShellBrowser()->GetNavigationController()->Refresh();
	}
}
