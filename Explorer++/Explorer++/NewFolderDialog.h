// Custom (Surya fork): Ctrl+Shift+N. Asks for a folder name and creates the folder in the current
// folder. If items are selected: Enter = just create the folder, Shift+Enter = create the folder and
// move the selected files/folders into it (a normal shell move, so files in use are handled by
// Windows). Header-only on purpose (no vcxproj/.rc change).

#pragma once

#include "CustomCommandIds.h"
#include "ShellBrowser/NavigateParams.h"
#include "ShellBrowser/ShellBrowserImpl.h"
#include "ShellBrowser/ShellNavigationController.h"
#include "../Helper/Pidl.h"
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <string>
#include <vector>

namespace NewFolderDialog
{

constexpr int IDC_NF_NAME = 3001;
constexpr int IDC_NF_CREATE_AND_MOVE = 3002;

struct State
{
	std::wstring name = L"New folder";
	size_t numSelected = 0;
	bool accepted = false;
	bool move = false;
};

inline HWND AddChild(HWND parent, const wchar_t *className, const wchar_t *text, DWORD style,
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
	auto *state = reinterpret_cast<State *>(GetWindowLongPtrW(hwnd, DWLP_USER));

	switch (msg)
	{
	case WM_INITDIALOG:
	{
		state = reinterpret_cast<State *>(lParam);
		SetWindowLongPtrW(hwnd, DWLP_USER, reinterpret_cast<LONG_PTR>(state));
		SetWindowTextW(hwnd, L"New folder");

		RECT rect = { 0, 0, 420, 150 };
		AdjustWindowRectEx(&rect, static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE)), FALSE,
			static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE)));
		SetWindowPos(hwnd, nullptr, 0, 0, rect.right - rect.left, rect.bottom - rect.top,
			SWP_NOMOVE | SWP_NOZORDER);

		AddChild(hwnd, L"STATIC", L"Folder name:", 0, 0, 10, 10, 400, 18, -1);
		HWND edit = AddChild(hwnd, L"EDIT", state->name.c_str(), WS_TABSTOP | ES_AUTOHSCROLL,
			WS_EX_CLIENTEDGE, 10, 30, 400, 24, IDC_NF_NAME);

		AddChild(hwnd, L"BUTTON", L"Create", WS_TABSTOP | BS_DEFPUSHBUTTON, 0, 10, 70, 90, 28,
			IDOK);

		HWND moveButton = AddChild(hwnd, L"BUTTON", L"Create and move selected here",
			WS_TABSTOP | BS_PUSHBUTTON, 0, 108, 70, 200, 28, IDC_NF_CREATE_AND_MOVE);
		EnableWindow(moveButton, state->numSelected > 0);

		AddChild(hwnd, L"BUTTON", L"Cancel", WS_TABSTOP | BS_PUSHBUTTON, 0, 316, 70, 94, 28,
			IDCANCEL);

		std::wstring hint = state->numSelected > 0
			? L"Enter = create the folder.   Shift+Enter = create it and move the "
				+ std::to_wstring(state->numSelected) + L" selected item(s) into it."
			: L"Enter = create the folder.";
		AddChild(hwnd, L"STATIC", hint.c_str(), 0, 0, 10, 108, 400, 34, -1);

		SendMessageW(edit, EM_SETSEL, 0, -1);
		SetFocus(edit);

		// The owner is centered manually (the dialog was resized above).
		HWND owner = GetWindow(hwnd, GW_OWNER);
		RECT ownerRect;

		if (owner && GetWindowRect(owner, &ownerRect))
		{
			int width = rect.right - rect.left;
			int height = rect.bottom - rect.top;
			SetWindowPos(hwnd, nullptr,
				ownerRect.left + ((ownerRect.right - ownerRect.left) - width) / 2,
				ownerRect.top + ((ownerRect.bottom - ownerRect.top) - height) / 2, 0, 0,
				SWP_NOSIZE | SWP_NOZORDER);
		}

		return FALSE;
	}

	case WM_COMMAND:
	{
		int id = LOWORD(wParam);

		if (id == IDOK || id == IDC_NF_CREATE_AND_MOVE)
		{
			wchar_t buffer[256] = {};
			GetDlgItemTextW(hwnd, IDC_NF_NAME, buffer, static_cast<int>(std::size(buffer)));
			state->name = buffer;
			state->accepted = true;

			// Enter is the default button; Shift+Enter means "and move the selected items".
			bool shiftHeld = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
			state->move = state->numSelected > 0 && (id == IDC_NF_CREATE_AND_MOVE || shiftHeld);

			EndDialog(hwnd, IDOK);
			return TRUE;
		}
		else if (id == IDCANCEL)
		{
			EndDialog(hwnd, IDCANCEL);
			return TRUE;
		}
	}
	break;

	case WM_CLOSE:
		EndDialog(hwnd, IDCANCEL);
		return TRUE;
	}

	return FALSE;
}

inline bool ShowDialog(HWND parent, State &state)
{
	alignas(DWORD) BYTE buffer[64] = {};
	auto *dialogTemplate = reinterpret_cast<DLGTEMPLATE *>(buffer);
	dialogTemplate->style = DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU;
	dialogTemplate->cx = 100;
	dialogTemplate->cy = 50;

	DialogBoxIndirectParamW(GetModuleHandle(nullptr), dialogTemplate, parent, DialogProc,
		reinterpret_cast<LPARAM>(&state));

	return state.accepted;
}

inline bool IsValidName(const std::wstring &name)
{
	if (name.empty() || name == L"." || name == L"..")
	{
		return false;
	}

	return name.find_first_of(L"\\/:*?\"<>|") == std::wstring::npos;
}

// Finds a folder path that doesn't exist yet ("name", "name (2)", "name (3)" ...).
inline std::wstring GetFreePath(const std::wstring &directory, const std::wstring &name)
{
	std::wstring base = directory;

	if (!base.empty() && base.back() != L'\\')
	{
		base += L'\\';
	}

	std::wstring candidate = base + name;

	for (int i = 2; PathFileExistsW(candidate.c_str()); i++)
	{
		candidate = base + name + L" (" + std::to_wstring(i) + L")";
	}

	return candidate;
}

inline void Run(HWND parent, ShellBrowserImpl *shellBrowser)
{
	if (!shellBrowser)
	{
		return;
	}

	std::wstring directory = shellBrowser->GetDirectoryPath();

	if (!PathIsDirectoryW(directory.c_str()))
	{
		MessageBoxW(parent, L"A new folder can only be created inside a normal folder.",
			L"New folder", MB_OK | MB_ICONINFORMATION);
		return;
	}

	std::vector<std::wstring> selectedPaths = shellBrowser->GetSelectedItemPaths();

	State state;
	state.numSelected = selectedPaths.size();

	if (!ShowDialog(parent, state))
	{
		return;
	}

	if (!IsValidName(state.name))
	{
		MessageBoxW(parent, L"That folder name isn't valid. It can't be empty and can't contain "
							L"any of these characters: \\ / : * ? \" < > |",
			L"New folder", MB_OK | MB_ICONWARNING);
		return;
	}

	std::wstring newFolderPath = GetFreePath(directory, state.name);

	if (!CreateDirectoryW(newFolderPath.c_str(), nullptr))
	{
		MessageBoxW(parent, L"The folder couldn't be created.", L"New folder",
			MB_OK | MB_ICONERROR);
		return;
	}

	if (state.move && !selectedPaths.empty())
	{
		// A normal shell move: Windows shows its own progress / conflict / "file in use" dialogs.
		std::wstring from;

		for (const auto &path : selectedPaths)
		{
			from += path;
			from += L'\0';
		}

		from += L'\0';

		std::wstring to = newFolderPath;
		to += L'\0';

		SHFILEOPSTRUCTW operation = {};
		operation.hwnd = parent;
		operation.wFunc = FO_MOVE;
		operation.pFrom = from.c_str();
		operation.pTo = to.c_str();
		operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMMKDIR;
		SHFileOperationW(&operation);
	}

	// Select the new folder (it may show up in the list a moment later).
	PIDLIST_ABSOLUTE pidl = nullptr;

	bool havePidl = SUCCEEDED(SHParseDisplayName(newFolderPath.c_str(), nullptr, &pidl, 0, nullptr))
		&& pidl;

	if (state.move)
	{
		// After a move, the folder listing is reloaded by hand (the change notifications that
		// arrive during a big move can leave the list empty), and the new folder is selected.
		auto *controller = shellBrowser->GetNavigationController();

		if (controller && controller->GetCurrentEntry())
		{
			auto navigateParams = NavigateParams::History(controller->GetCurrentEntry());

			if (havePidl)
			{
				navigateParams.itemsToSelect = { PidlAbsolute(pidl) };
			}

			controller->Navigate(navigateParams);
		}
	}
	else if (havePidl)
	{
		shellBrowser->SelectItems({ PidlAbsolute(pidl) });
	}

	if (pidl)
	{
		CoTaskMemFree(pidl);
	}
}

}
