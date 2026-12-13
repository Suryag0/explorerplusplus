// Custom (Surya fork): keyboard shortcuts edited directly inside the Options dialog.
// SPDX-License-Identifier: GPL-3.0-only

#include "stdafx.h"
#include "ShortcutsOptionsPage.h"
#include "AppServices.h"
#include "AcceleratorManager.h"
#include "AcceleratorMappings.h"
#include "Config.h"
#include "MainResource.h"
#include "ShortcutEditor.h"
#include "../Helper/ResizableDialogHelper.h"
#include <algorithm>
#include <commctrl.h>

ShortcutsOptionsPage::ShortcutsOptionsPage(HWND parent, const ResourceLoader *resourceLoader,
	Config *config, SettingChangedCallback settingChangedCallback, HWND tooltipWindow,
	AppServices *appServices) :
	OptionsPage(IDD_OPTIONS_SHORTCUTS, IDS_OPTIONS_SHORTCUTS_TITLE, parent, resourceLoader, config,
		settingChangedCallback, tooltipWindow),
	m_appServices(appServices)
{
}

std::unique_ptr<ResizableDialogHelper> ShortcutsOptionsPage::InitializeResizeDialogHelper()
{
	std::vector<ResizableDialogControl> controls;
	controls.emplace_back(GetDlgItem(GetDialog(), IDC_SC_LIST), MovingType::None,
		SizingType::Both);
	controls.emplace_back(GetDlgItem(GetDialog(), IDC_SC_HOTKEY), MovingType::Vertical,
		SizingType::Horizontal);
	controls.emplace_back(GetDlgItem(GetDialog(), IDC_SC_SET), MovingType::Both,
		SizingType::None);
	controls.emplace_back(GetDlgItem(GetDialog(), IDC_SC_REMOVE), MovingType::Both,
		SizingType::None);
	return std::make_unique<ResizableDialogHelper>(GetDialog(), controls);
}

void ShortcutsOptionsPage::InitializeControls()
{
	HWND list = GetDlgItem(GetDialog(), IDC_SC_LIST);
	ListView_SetExtendedListViewStyle(list,
		LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);

	LVCOLUMN column = {};
	column.mask = LVCF_TEXT | LVCF_WIDTH;
	column.pszText = const_cast<wchar_t *>(L"Command");
	column.cx = 130;
	ListView_InsertColumn(list, 0, &column);

	column.pszText = const_cast<wchar_t *>(L"Shortcut");
	column.cx = 80;
	ListView_InsertColumn(list, 1, &column);

	m_names.clear();

	for (const auto &entry : ACCELERATOR_MAPPINGS)
	{
		m_names.push_back(entry.first);
	}

	std::sort(m_names.begin(), m_names.end());

	for (const auto &name : m_names)
	{
		std::wstring pretty = ShortcutEditor::PrettyName(name);
		LVITEM item = {};
		item.mask = LVIF_TEXT;
		item.iItem = ListView_GetItemCount(list);
		item.pszText = pretty.data();
		ListView_InsertItem(list, &item);
	}

	RefreshRows();
	UpdateShortcutBox();

	// The shortcut box records the keys that are pressed while it has focus. A hotkey control can't
	// be themed, so a read-only edit box is used instead.
	SetWindowSubclass(GetDlgItem(GetDialog(), IDC_SC_HOTKEY), ShortcutBoxProc, 1,
		reinterpret_cast<DWORD_PTR>(this));

	SetStatus(L"Select a command from the list.");
}

void ShortcutsOptionsPage::RefreshRows()
{
	auto *manager = m_appServices->GetAcceleratorManager();
	HWND list = GetDlgItem(GetDialog(), IDC_SC_LIST);

	for (int i = 0; i < static_cast<int>(m_names.size()); i++)
	{
		auto itr = ACCELERATOR_MAPPINGS.find(m_names[i]);

		if (itr == ACCELERATOR_MAPPINGS.end())
		{
			continue;
		}

		WORD command = static_cast<WORD>(itr->second);
		std::wstring text;

		for (const auto &accel : manager->GetAccelerators())
		{
			if (accel.cmd == command)
			{
				if (!text.empty())
				{
					text += L", ";
				}

				text += BuildAcceleratorString(accel);
			}
		}

		ListView_SetItemText(list, i, 1, text.data());
	}
}

void ShortcutsOptionsPage::UpdateShortcutBox()
{
	std::wstring text = L"None";

	if (m_pendingKey != 0)
	{
		text = BuildAcceleratorString(ACCEL{ m_pendingFVirt, m_pendingKey, 0 });
	}

	SetDlgItemTextW(GetDialog(), IDC_SC_HOTKEY, text.c_str());
}

// Shows the shortcut the selected command currently has.
void ShortcutsOptionsPage::LoadSelectedShortcut()
{
	m_pendingFVirt = 0;
	m_pendingKey = 0;

	if (m_selectedIndex < 0 || m_selectedIndex >= static_cast<int>(m_names.size()))
	{
		UpdateShortcutBox();
		return;
	}

	auto itr = ACCELERATOR_MAPPINGS.find(m_names[m_selectedIndex]);

	if (itr != ACCELERATOR_MAPPINGS.end())
	{
		WORD command = static_cast<WORD>(itr->second);

		for (const auto &accel : m_appServices->GetAcceleratorManager()->GetAccelerators())
		{
			if (accel.cmd == command)
			{
				m_pendingFVirt = accel.fVirt;
				m_pendingKey = accel.key;
				break;
			}
		}
	}

	UpdateShortcutBox();
}

void ShortcutsOptionsPage::SetStatus(const wchar_t *text)
{
	SetDlgItemTextW(GetDialog(), IDC_SC_STATUS, text);
}

void ShortcutsOptionsPage::OnSet()
{
	if (m_selectedIndex < 0)
	{
		SetStatus(L"First select a command in the list.");
		return;
	}

	if (m_pendingKey == 0)
	{
		SetStatus(L"Click the shortcut box and press the keys you want first.");
		return;
	}

	auto *manager = m_appServices->GetAcceleratorManager();
	const std::wstring &name = m_names[m_selectedIndex];
	WORD command = static_cast<WORD>(ACCELERATOR_MAPPINGS.at(name));

	auto accelerators = manager->GetAccelerators();

	auto conflict = std::find_if(accelerators.begin(), accelerators.end(),
		[&](const ACCEL &accel)
		{
			return accel.fVirt == m_pendingFVirt && accel.key == m_pendingKey
				&& accel.cmd != command;
		});

	if (conflict != accelerators.end())
	{
		auto otherName = ShortcutEditor::NameForCommand(conflict->cmd);

		if (otherName.empty())
		{
			otherName = L"another command";
		}
		else
		{
			otherName = ShortcutEditor::PrettyName(otherName);
		}

		std::wstring question = BuildAcceleratorString(ACCEL{ m_pendingFVirt, m_pendingKey, 0 })
			+ L" is already used by \"" + otherName + L"\". Move it to \""
			+ ShortcutEditor::PrettyName(name) + L"\"?";

		if (MessageBoxW(GetDialog(), question.c_str(), L"Shortcut already in use",
				MB_YESNO | MB_ICONQUESTION)
			!= IDYES)
		{
			return;
		}
	}

	ShortcutEditor::SetShortcut(name, m_pendingFVirt, m_pendingKey);

	RefreshRows();
	SetStatus(L"Saved.");
	m_settingChangedCallback();
}

void ShortcutsOptionsPage::OnRemove()
{
	if (m_selectedIndex < 0)
	{
		SetStatus(L"First select a command in the list.");
		return;
	}

	const std::wstring &name = m_names[m_selectedIndex];

	ShortcutEditor::SetShortcut(name, 0, 0);

	m_pendingFVirt = 0;
	m_pendingKey = 0;
	UpdateShortcutBox();
	RefreshRows();

	SetStatus(L"Shortcut removed.");
	m_settingChangedCallback();
}

void ShortcutsOptionsPage::OnCommand(WPARAM wParam, LPARAM lParam)
{
	UNREFERENCED_PARAMETER(lParam);

	if (HIWORD(wParam) != 0)
	{
		return;
	}

	switch (LOWORD(wParam))
	{
	case IDC_SC_SET:
		OnSet();
		break;

	case IDC_SC_REMOVE:
		OnRemove();
		break;
	}
}

INT_PTR ShortcutsOptionsPage::OnNotify(WPARAM wParam, LPARAM lParam)
{
	UNREFERENCED_PARAMETER(wParam);

	auto *nmhdr = reinterpret_cast<NMHDR *>(lParam);

	if (!nmhdr || nmhdr->idFrom != IDC_SC_LIST)
	{
		return 0;
	}

	if (nmhdr->code == LVN_ITEMCHANGED)
	{
		auto *info = reinterpret_cast<NMLISTVIEW *>(lParam);

		if (WI_IsFlagClear(info->uOldState, LVIS_SELECTED)
			&& WI_IsFlagSet(info->uNewState, LVIS_SELECTED))
		{
			m_selectedIndex = info->iItem;
			LoadSelectedShortcut();
			SetStatus(L"Now click the shortcut box and press the new keys.");
		}
		else if (WI_IsFlagSet(info->uOldState, LVIS_SELECTED)
			&& WI_IsFlagClear(info->uNewState, LVIS_SELECTED))
		{
			m_selectedIndex = -1;
		}
	}

	return 0;
}

// Records the keys that are pressed while the shortcut box has the focus. Backspace / Delete
// clear the box.
LRESULT CALLBACK ShortcutsOptionsPage::ShortcutBoxProc(HWND hwnd, UINT msg, WPARAM wParam,
	LPARAM lParam, UINT_PTR subclassId, DWORD_PTR referenceData)
{
	auto *page = reinterpret_cast<ShortcutsOptionsPage *>(referenceData);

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
			page->m_pendingFVirt = 0;
			page->m_pendingKey = 0;
		}
		else if ((fVirt & FCONTROL) && (fVirt & FALT))
		{
			// Ctrl+Alt acts as AltGr on some keyboards.
			return 0;
		}
		else
		{
			page->m_pendingFVirt = fVirt;
			page->m_pendingKey = static_cast<WORD>(key);
		}

		page->UpdateShortcutBox();
		return 0;
	}

	case WM_NCDESTROY:
		RemoveWindowSubclass(hwnd, ShortcutBoxProc, subclassId);
		break;
	}

	return DefSubclassProc(hwnd, msg, wParam, lParam);
}

void ShortcutsOptionsPage::SaveSettings()
{
	// Shortcuts are written to shortcuts.txt as soon as they are changed, so there's nothing left
	// to save here.
}
