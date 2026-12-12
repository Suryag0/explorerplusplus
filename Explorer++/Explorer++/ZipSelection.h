// Custom (Surya fork): Shift+Enter (default, can be changed in Options > Files and Folders) zips the
// selected items with 7-Zip, next to them.
//
// Same behaviour as the old OneCommanderBypass script:
//  - the zip is created in the parent folder of the selection,
//  - its name is "<name>_yymmdd_hhmmss.zip", where <name> is the first folder (natural sort order) if a
//    folder is selected, else the first file (without extension),
//  - the items are stored with their names relative to that folder, so the folder structure stays
//    inside the zip.
// 7-Zip runs in the background (no window), so the file list never freezes. The new zip shows up in
// the list by itself (folder watcher). Header-only on purpose (no vcxproj change).

#pragma once

#include "Toast.h"
#include <windows.h>
#include <shlwapi.h>
#include <algorithm>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

namespace ZipSelection
{

inline void ShowError(const std::wstring &text)
{
	MessageBoxW(nullptr, text.c_str(), L"Zip selected items", MB_OK | MB_ICONERROR | MB_TOPMOST);
}

inline std::string ToUtf8(const std::wstring &text)
{
	if (text.empty())
	{
		return {};
	}

	int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr,
		0, nullptr, nullptr);
	std::string result(static_cast<size_t>(size), '\0');
	WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size,
		nullptr, nullptr);
	return result;
}

inline std::wstring Stamp()
{
	SYSTEMTIME time;
	GetLocalTime(&time);

	wchar_t buffer[32];
	swprintf_s(buffer, L"%02d%02d%02d_%02d%02d%02d", time.wYear % 100, time.wMonth, time.wDay,
		time.wHour, time.wMinute, time.wSecond);
	return buffer;
}

// The 7z.exe to use: the configured one, else the usual install folders.
inline std::wstring FindSevenZip(const std::wstring &configured)
{
	std::vector<std::wstring> candidates = { configured, L"C:/Program Files/7-Zip/7z.exe",
		L"C:/Program Files (x86)/7-Zip/7z.exe" };

	for (const auto &candidate : candidates)
	{
		std::error_code error;

		if (!candidate.empty() && std::filesystem::is_regular_file(candidate, error))
		{
			return candidate;
		}
	}

	return {};
}

// Runs on a worker thread.
inline void Work(std::vector<std::wstring> rawItems, std::wstring sevenZip, HWND mainWindow,
	int refreshCommand)
{
	namespace fs = std::filesystem;
	std::error_code error;

	std::vector<fs::path> items;

	for (const auto &raw : rawItems)
	{
		fs::path item = fs::path(raw).lexically_normal();

		if (item.filename().empty())
		{
			item = item.parent_path();
		}

		// Drive roots can't be zipped like this.
		if (item.filename().empty())
		{
			continue;
		}

		items.push_back(item);
	}

	if (items.empty())
	{
		return;
	}

	// Natural (Explorer-like) order by name.
	std::sort(items.begin(), items.end(),
		[](const fs::path &a, const fs::path &b)
		{ return StrCmpLogicalW(a.filename().c_str(), b.filename().c_str()) < 0; });

	fs::path parent = items[0].parent_path();

	if (parent.empty())
	{
		ShowError(L"Can't find the folder of the selected items.");
		return;
	}

	fs::path first;
	bool firstIsFolder = false;

	for (const auto &item : items)
	{
		if (fs::is_directory(item, error))
		{
			first = item;
			firstIsFolder = true;
			break;
		}
	}

	if (!firstIsFolder)
	{
		first = items[0];
	}

	std::wstring baseName = firstIsFolder ? first.filename().wstring() : first.stem().wstring();

	if (baseName.empty())
	{
		baseName = first.filename().wstring();
	}

	std::wstring stamp = Stamp();
	fs::path zipPath = parent / (baseName + L"_" + stamp + L".zip");

	for (int n = 2; fs::exists(zipPath, error); n++)
	{
		zipPath = parent / (baseName + L"_" + stamp + L"_" + std::to_wstring(n) + L".zip");
	}

	// List file: names relative to the parent folder, so the folder structure is kept in the zip.
	wchar_t tempFolder[MAX_PATH + 1] = {};
	GetTempPathW(MAX_PATH, tempFolder);
	fs::path listPath = fs::path(tempFolder)
		/ (L"explorerpp_zip_" + std::to_wstring(GetTickCount64()) + L".txt");

	{
		std::ofstream list(listPath, std::ios::binary | std::ios::trunc);

		if (!list)
		{
			ShowError(L"Can't write the temporary file list for 7-Zip.");
			return;
		}

		for (const auto &item : items)
		{
			bool sameFolder = (_wcsicmp(item.parent_path().c_str(), parent.c_str()) == 0);
			list << ToUtf8(sameFolder ? item.filename().wstring() : item.wstring()) << "\n";
		}
	}

	std::wstring commandLine = L"\"" + sevenZip + L"\" a -tzip -mx=5 -spd -scsUTF-8 -bd -y \""
		+ zipPath.wstring() + L"\" \"@" + listPath.wstring() + L"\"";

	STARTUPINFOW startupInfo = {};
	startupInfo.cb = sizeof(startupInfo);
	PROCESS_INFORMATION processInfo = {};

	std::wstring parentString = parent.wstring();
	BOOL started = CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, FALSE,
		CREATE_NO_WINDOW, nullptr, parentString.c_str(), &startupInfo, &processInfo);

	if (!started)
	{
		fs::remove(listPath, error);
		ShowError(L"Can't start 7-Zip:\n" + sevenZip);
		return;
	}

	WaitForSingleObject(processInfo.hProcess, INFINITE);

	DWORD exitCode = 0;
	GetExitCodeProcess(processInfo.hProcess, &exitCode);
	CloseHandle(processInfo.hThread);
	CloseHandle(processInfo.hProcess);
	fs::remove(listPath, error);

	// 0 = ok, 1 = warning (for example a locked file was skipped).
	if (exitCode != 0 && exitCode != 1)
	{
		ShowError(L"7-Zip failed (error code " + std::to_wstring(exitCode) + L").");
		return;
	}

	Toast::Show(L"Done: " + zipPath.wstring(), Toast::LONG_DURATION_MS);

	// Refresh the folder, so the new zip is in the list right away.
	if (mainWindow && IsWindow(mainWindow))
	{
		PostMessageW(mainWindow, WM_COMMAND, MAKEWPARAM(refreshCommand, 0), 0);
	}
}

// Called for the "zip selected items" command.
template <typename ShellBrowserT>
inline void Run(HWND mainWindow, ShellBrowserT *shellBrowser, const std::wstring &configuredSevenZip,
	int refreshCommand)
{
	// While a name is being typed (rename box, address bar), Shift+Enter must stay a normal key.
	HWND focus = GetFocus();

	if (focus)
	{
		wchar_t className[32] = {};
		GetClassNameW(focus, className, static_cast<int>(std::size(className)));

		if (_wcsicmp(className, L"Edit") == 0)
		{
			return;
		}
	}

	std::vector<std::wstring> selected = shellBrowser->GetSelectedItemPaths();

	if (selected.empty())
	{
		return;
	}

	std::wstring sevenZip = FindSevenZip(configuredSevenZip);

	if (sevenZip.empty())
	{
		ShowError(L"7z.exe was not found.\nSet its path in Options > Files and Folders.");
		return;
	}

	Toast::Show(L"Creating zip...", Toast::LONG_DURATION_MS);

	try
	{
		std::thread(Work, std::move(selected), std::move(sevenZip), mainWindow, refreshCommand)
			.detach();
	}
	catch (...)
	{
		ShowError(L"Can't start the zip job.");
	}
}

}
