// Custom (Surya fork): keyboard shortcut editor (Tools > Shortcuts...).
// Header-only on purpose (no vcxproj/.rc change -> fewer upstream merge conflicts).
//
// Changed shortcuts are saved next to the exe in "shortcuts.txt" (portable, no registry) and are
// applied again on startup. Line format: command_name<TAB>fVirt:key,fVirt:key   (empty list = no
// shortcut). Command names are the ones from AcceleratorMappings.h.

#pragma once

#include "WindowThemeManager.h"

#include "AcceleratorManager.h"
#include "AcceleratorHelper.h"
#include "AcceleratorMappings.h"
#include "../Helper/ProcessHelper.h"
#include "../Helper/StringHelper.h"
#include <commctrl.h>
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

namespace ShortcutEditor
{

inline std::filesystem::path GetFilePath()
{
	std::filesystem::path filePath(GetCurrentProcessPath());
	filePath.replace_filename(L"shortcuts.txt");
	return filePath;
}

// Names of the commands whose shortcuts were changed by the user (they are the ones saved).
inline std::set<std::wstring> &TouchedNames()
{
	static std::set<std::wstring> names;
	return names;
}

inline std::wstring PrettyName(const std::wstring &name)
{
	std::wstring pretty = name;
	std::replace(pretty.begin(), pretty.end(), L'_', L' ');

	if (!pretty.empty())
	{
		pretty[0] = static_cast<wchar_t>(std::towupper(pretty[0]));
	}

	return pretty;
}

inline std::wstring NameForCommand(WORD command)
{
	for (const auto &[name, id] : ACCELERATOR_MAPPINGS)
	{
		if (static_cast<WORD>(id) == command)
		{
			return name;
		}
	}

	return L"";
}

inline void RemoveCommand(std::vector<ACCEL> &accelerators, WORD command)
{
	std::erase_if(accelerators, [command](const ACCEL &accel) { return accel.cmd == command; });
}

// Removes any accelerator (of another command) that uses the same key combination. Returns the
// commands that lost a shortcut.
inline std::set<WORD> RemoveConflicts(std::vector<ACCEL> &accelerators, BYTE fVirt, WORD key,
	WORD command)
{
	std::set<WORD> affected;

	std::erase_if(accelerators,
		[&](const ACCEL &accel)
		{
			if (accel.fVirt == fVirt && accel.key == key && accel.cmd != command)
			{
				affected.insert(accel.cmd);
				return true;
			}

			return false;
		});

	return affected;
}

inline std::string Serialize(const std::vector<ACCEL> &accelerators, WORD command)
{
	std::string text;

	for (const auto &accel : accelerators)
	{
		if (accel.cmd == command)
		{
			if (!text.empty())
			{
				text += ",";
			}

			text += std::to_string(static_cast<int>(accel.fVirt)) + ":"
				+ std::to_string(static_cast<int>(accel.key));
		}
	}

	return text;
}

inline void Save(const AcceleratorManager *manager)
{
	std::ofstream file(GetFilePath(), std::ios::binary | std::ios::trunc);

	if (!file)
	{
		return;
	}

	for (const auto &name : TouchedNames())
	{
		auto itr = ACCELERATOR_MAPPINGS.find(name);

		if (itr == ACCELERATOR_MAPPINGS.end())
		{
			continue;
		}

		file << wstrToUtf8Str(name) << '\t'
			 << Serialize(manager->GetAccelerators(), static_cast<WORD>(itr->second)) << '\n';
	}
}

// The window theme manager of the running app (set once at startup), so that controls added to
// dialogs later can be themed like the rest.
inline WindowThemeManager *&GlobalWindowThemeManager()
{
	static WindowThemeManager *manager = nullptr;
	return manager;
}

// The accelerator manager of the running app (set once at startup), for code outside the editor.
inline AcceleratorManager *&GlobalManager()
{
	static AcceleratorManager *manager = nullptr;
	return manager;
}

// The first shortcut of a command. Returns false if it has none.
inline bool GetShortcut(const std::wstring &name, BYTE &fVirt, WORD &key)
{
	auto *manager = GlobalManager();
	auto itr = ACCELERATOR_MAPPINGS.find(name);

	if (!manager || itr == ACCELERATOR_MAPPINGS.end())
	{
		return false;
	}

	for (const auto &accel : manager->GetAccelerators())
	{
		if (accel.cmd == static_cast<WORD>(itr->second))
		{
			fVirt = accel.fVirt;
			key = accel.key;
			return true;
		}
	}

	return false;
}

// Makes this the only shortcut of the command (key = 0 removes the shortcut). Another command that
// used the same keys loses them. The result is saved in shortcuts.txt.
inline void SetShortcut(const std::wstring &name, BYTE fVirt, WORD key)
{
	auto *manager = GlobalManager();
	auto itr = ACCELERATOR_MAPPINGS.find(name);

	if (!manager || itr == ACCELERATOR_MAPPINGS.end())
	{
		return;
	}

	WORD command = static_cast<WORD>(itr->second);
	auto accelerators = manager->GetAccelerators();

	if (key != 0)
	{
		for (WORD affected : RemoveConflicts(accelerators, fVirt, key, command))
		{
			auto affectedName = NameForCommand(affected);

			if (!affectedName.empty())
			{
				TouchedNames().insert(affectedName);
			}
		}
	}

	RemoveCommand(accelerators, command);

	if (key != 0)
	{
		accelerators.push_back(ACCEL{ fVirt, key, command });
	}

	manager->SetAccelerators(accelerators);
	TouchedNames().insert(name);
	Save(manager);
}

// Called once at startup: applies the shortcuts saved by the user.
inline void ApplySavedShortcuts(AcceleratorManager *manager)
{
	std::ifstream file(GetFilePath(), std::ios::binary);

	if (!file)
	{
		return;
	}

	auto accelerators = manager->GetAccelerators();
	std::string line;

	while (std::getline(file, line))
	{
		if (!line.empty() && line.back() == '\r')
		{
			line.pop_back();
		}

		auto tab = line.find('\t');

		if (tab == std::string::npos)
		{
			continue;
		}

		std::wstring name = utf8StrToWstr(line.substr(0, tab));
		auto itr = ACCELERATOR_MAPPINGS.find(name);

		if (itr == ACCELERATOR_MAPPINGS.end())
		{
			continue;
		}

		WORD command = static_cast<WORD>(itr->second);
		RemoveCommand(accelerators, command);
		TouchedNames().insert(name);

		std::string list = line.substr(tab + 1);
		size_t position = 0;

		while (position < list.size())
		{
			size_t end = list.find(',', position);

			if (end == std::string::npos)
			{
				end = list.size();
			}

			std::string entry = list.substr(position, end - position);
			position = end + 1;

			auto colon = entry.find(':');

			if (colon == std::string::npos)
			{
				continue;
			}

			BYTE fVirt = static_cast<BYTE>(std::atoi(entry.substr(0, colon).c_str()));
			WORD key = static_cast<WORD>(std::atoi(entry.substr(colon + 1).c_str()));

			// Same rules as the editor: no Ctrl+Alt, and a key combination belongs to one command.
			if (key == 0 || ((fVirt & FCONTROL) && (fVirt & FALT)))
			{
				continue;
			}

			RemoveConflicts(accelerators, fVirt, key, command);
			accelerators.push_back(ACCEL{ fVirt, key, command });
		}
	}

	manager->SetAccelerators(accelerators);
}

// ---------------------------------------------------------------------------------------------
// The dialog (built in code, so no resource file is needed).
// ---------------------------------------------------------------------------------------------

constexpr int IDC_SC_LIST = 2001;
constexpr int IDC_SC_HOTKEY = 2002;
constexpr int IDC_SC_SET = 2003;
constexpr int IDC_SC_REMOVE = 2004;
constexpr int IDC_SC_STATUS = 2005;

struct DialogState
{
	AcceleratorManager *manager = nullptr;
	std::vector<std::wstring> names;
	HWND list = nullptr;
	HWND hotkey = nullptr;
	HWND status = nullptr;
};

inline std::wstring ShortcutsText(const AcceleratorManager *manager, WORD command)
{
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

	return text;
}

inline void RefreshRows(DialogState *state)
{
	for (int i = 0; i < static_cast<int>(state->names.size()); i++)
	{
		WORD command = static_cast<WORD>(ACCELERATOR_MAPPINGS.at(state->names[i]));
		std::wstring text = ShortcutsText(state->manager, command);
		ListView_SetItemText(state->list, i, 1, text.data());
	}
}

inline void SetStatus(DialogState *state, const wchar_t *text)
{
	SetWindowTextW(state->status, text);
}

inline void OnSet(HWND hwnd, DialogState *state)
{
	int selected = ListView_GetNextItem(state->list, -1, LVNI_SELECTED);

	if (selected < 0)
	{
		SetStatus(state, L"First select a command in the list.");
		return;
	}

	LRESULT hotkeyValue = SendMessageW(state->hotkey, HKM_GETHOTKEY, 0, 0);
	BYTE key = LOBYTE(hotkeyValue);
	BYTE modifiers = HIBYTE(hotkeyValue);

	if (key == 0)
	{
		SetStatus(state, L"Click the shortcut box and press the keys you want first.");
		return;
	}

	BYTE fVirt = FVIRTKEY;

	if (modifiers & HOTKEYF_CONTROL)
	{
		fVirt |= FCONTROL;
	}

	if (modifiers & HOTKEYF_SHIFT)
	{
		fVirt |= FSHIFT;
	}

	if (modifiers & HOTKEYF_ALT)
	{
		fVirt |= FALT;
	}

	if ((fVirt & FCONTROL) && (fVirt & FALT))
	{
		SetStatus(state, L"Ctrl+Alt can't be used (it acts as AltGr on some keyboards).");
		return;
	}

	const std::wstring &name = state->names[selected];
	WORD command = static_cast<WORD>(ACCELERATOR_MAPPINGS.at(name));
	auto accelerators = state->manager->GetAccelerators();

	auto conflict = std::find_if(accelerators.begin(), accelerators.end(),
		[&](const ACCEL &accel)
		{ return accel.fVirt == fVirt && accel.key == key && accel.cmd != command; });

	if (conflict != accelerators.end())
	{
		std::wstring otherName = PrettyName(NameForCommand(conflict->cmd));

		if (otherName.empty())
		{
			otherName = L"another command";
		}

		std::wstring question = BuildAcceleratorString(ACCEL{ fVirt, key, command })
			+ L" is already used by \"" + otherName + L"\". Move it to \"" + PrettyName(name)
			+ L"\"?";

		if (MessageBoxW(hwnd, question.c_str(), L"Shortcut already in use",
				MB_YESNO | MB_ICONQUESTION)
			!= IDYES)
		{
			return;
		}
	}

	for (WORD affected : RemoveConflicts(accelerators, fVirt, key, command))
	{
		auto affectedName = NameForCommand(affected);

		if (!affectedName.empty())
		{
			TouchedNames().insert(affectedName);
		}
	}

	RemoveCommand(accelerators, command);
	accelerators.push_back(ACCEL{ fVirt, key, command });
	state->manager->SetAccelerators(accelerators);

	TouchedNames().insert(name);
	Save(state->manager);
	RefreshRows(state);

	SetStatus(state, L"Saved.");
}

inline void OnRemove(DialogState *state)
{
	int selected = ListView_GetNextItem(state->list, -1, LVNI_SELECTED);

	if (selected < 0)
	{
		SetStatus(state, L"First select a command in the list.");
		return;
	}

	const std::wstring &name = state->names[selected];
	WORD command = static_cast<WORD>(ACCELERATOR_MAPPINGS.at(name));
	auto accelerators = state->manager->GetAccelerators();
	RemoveCommand(accelerators, command);
	state->manager->SetAccelerators(accelerators);

	TouchedNames().insert(name);
	Save(state->manager);
	RefreshRows(state);

	SetStatus(state, L"Shortcut removed.");
}

inline HWND CreateChild(HWND parent, const wchar_t *className, const wchar_t *text, DWORD style,
	DWORD exStyle, int x, int y, int width, int height, int id)
{
	HWND child = CreateWindowExW(exStyle, className, text, WS_CHILD | WS_VISIBLE | style, x, y,
		width, height, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
		GetModuleHandle(nullptr), nullptr);
	SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
	return child;
}

inline INT_PTR CALLBACK DialogProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg)
	{
	case WM_INITDIALOG:
	{
		auto *state = reinterpret_cast<DialogState *>(lParam);
		SetWindowLongPtrW(hwnd, DWLP_USER, reinterpret_cast<LONG_PTR>(state));

		// Custom: apply the window theme so the shortcut editor matches the app's dark/light mode.
		if (auto *themeManager = GlobalWindowThemeManager())
		{
			themeManager->ApplyThemeToWindowAndChildren(hwnd);
		}

		INITCOMMONCONTROLSEX controls = { sizeof(controls), ICC_HOTKEY_CLASS | ICC_LISTVIEW_CLASSES };
		InitCommonControlsEx(&controls);

		// Size the window so the client area is 580 x 440.
		RECT rect = { 0, 0, 580, 440 };
		AdjustWindowRectEx(&rect, static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE)), FALSE,
			static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE)));
		SetWindowPos(hwnd, nullptr, 0, 0, rect.right - rect.left, rect.bottom - rect.top,
			SWP_NOMOVE | SWP_NOZORDER);

		RECT ownerRect;
		HWND owner = GetWindow(hwnd, GW_OWNER);

		if (owner && GetWindowRect(owner, &ownerRect))
		{
			int width = rect.right - rect.left;
			int height = rect.bottom - rect.top;
			SetWindowPos(hwnd, nullptr,
				ownerRect.left + ((ownerRect.right - ownerRect.left) - width) / 2,
				ownerRect.top + ((ownerRect.bottom - ownerRect.top) - height) / 2, 0, 0,
				SWP_NOSIZE | SWP_NOZORDER);
		}

		state->list = CreateChild(hwnd, WC_LISTVIEWW, L"",
			WS_BORDER | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS, 0, 10, 10, 560,
			340, IDC_SC_LIST);
		ListView_SetExtendedListViewStyle(state->list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);

		LVCOLUMNW column = {};
		column.mask = LVCF_TEXT | LVCF_WIDTH;
		column.pszText = const_cast<wchar_t *>(L"Command");
		column.cx = 330;
		ListView_InsertColumn(state->list, 0, &column);
		column.pszText = const_cast<wchar_t *>(L"Shortcut");
		column.cx = 200;
		ListView_InsertColumn(state->list, 1, &column);

		for (int i = 0; i < static_cast<int>(state->names.size()); i++)
		{
			std::wstring pretty = PrettyName(state->names[i]);
			LVITEMW item = {};
			item.mask = LVIF_TEXT;
			item.iItem = i;
			item.pszText = pretty.data();
			ListView_InsertItem(state->list, &item);
		}

		RefreshRows(state);

		CreateChild(hwnd, L"STATIC", L"New shortcut (click the box, then press the keys):", 0, 0, 10,
			360, 400, 18, -1);
		state->hotkey = CreateChild(hwnd, HOTKEY_CLASSW, L"", WS_TABSTOP, WS_EX_CLIENTEDGE, 10, 382,
			220, 26, IDC_SC_HOTKEY);
		CreateChild(hwnd, L"BUTTON", L"Set", WS_TABSTOP | BS_PUSHBUTTON, 0, 240, 380, 80, 30,
			IDC_SC_SET);
		CreateChild(hwnd, L"BUTTON", L"Remove", WS_TABSTOP | BS_PUSHBUTTON, 0, 328, 380, 80, 30,
			IDC_SC_REMOVE);
		CreateChild(hwnd, L"BUTTON", L"Close", WS_TABSTOP | BS_PUSHBUTTON, 0, 490, 380, 80, 30,
			IDCANCEL);
		state->status = CreateChild(hwnd, L"STATIC", L"", 0, 0, 10, 416, 560, 18, IDC_SC_STATUS);

		SetFocus(state->list);
		return FALSE;
	}

	case WM_COMMAND:
	{
		auto *state = reinterpret_cast<DialogState *>(GetWindowLongPtrW(hwnd, DWLP_USER));

		switch (LOWORD(wParam))
		{
		case IDC_SC_SET:
			OnSet(hwnd, state);
			return TRUE;

		case IDC_SC_REMOVE:
			OnRemove(state);
			return TRUE;

		case IDCANCEL:
			EndDialog(hwnd, 0);
			return TRUE;
		}
	}
	break;

	case WM_CLOSE:
		EndDialog(hwnd, 0);
		return TRUE;
	}

	return FALSE;
}

inline void Show(HWND parent, AcceleratorManager *manager)
{
	DialogState state;
	state.manager = manager;

	for (const auto &entry : ACCELERATOR_MAPPINGS)
	{
		state.names.push_back(entry.first);
	}

	std::sort(state.names.begin(), state.names.end());

	// Empty dialog template; the controls are created in WM_INITDIALOG.
	alignas(DWORD) BYTE buffer[256] = {};
	auto *dialogTemplate = reinterpret_cast<DLGTEMPLATE *>(buffer);
	dialogTemplate->style = DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU;
	dialogTemplate->cx = 200;
	dialogTemplate->cy = 100;

	auto *extra = reinterpret_cast<WORD *>(dialogTemplate + 1);
	*extra++ = 0; // No menu.
	*extra++ = 0; // Default dialog class.

	const wchar_t title[] = L"Keyboard shortcuts";
	memcpy(extra, title, sizeof(title));

	DialogBoxIndirectParamW(GetModuleHandle(nullptr), dialogTemplate, parent, DialogProc,
		reinterpret_cast<LPARAM>(&state));
}

}
