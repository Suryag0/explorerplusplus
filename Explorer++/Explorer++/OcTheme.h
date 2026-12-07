// Custom (Surya fork): color themes taken from OneCommander ("<Name>_OC_theme.txt" files in the
// "themes" folder next to the exe). Header-only on purpose (no vcxproj change).
//
// The active theme name is stored in "theme.txt" (next to the exe): theme=Nord_OC_theme
// A theme changes the colors of the file list (background, text, selected row) and the bookmark
// cards. Switch themes from Tools > Themes...

#pragma once

#include "../Helper/ProcessHelper.h"
#include "../Helper/StringHelper.h"
#include <windows.h>
#include <commctrl.h>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

namespace OcTheme
{

struct Theme
{
	COLORREF background = RGB(32, 32, 32);
	COLORREF text = RGB(255, 255, 255);
	COLORREF selection = RGB(0, 95, 184);
	COLORREF selectionText = RGB(255, 255, 255);
};

inline std::filesystem::path ExeDirectory()
{
	return std::filesystem::path(GetCurrentProcessPath()).parent_path();
}

inline std::filesystem::path ThemesDirectory()
{
	return ExeDirectory() / L"themes";
}

inline std::filesystem::path ActiveFile()
{
	return ExeDirectory() / L"theme.txt";
}

inline std::vector<std::wstring> ListThemes()
{
	std::vector<std::wstring> names;
	std::error_code error;

	for (const auto &entry : std::filesystem::directory_iterator(ThemesDirectory(), error))
	{
		if (entry.path().extension() == L".txt")
		{
			names.push_back(entry.path().stem().wstring());
		}
	}

	std::sort(names.begin(), names.end());
	return names;
}

inline std::optional<Theme> LoadTheme(const std::wstring &name)
{
	std::ifstream input(ThemesDirectory() / (name + L".txt"));

	if (!input)
	{
		return std::nullopt;
	}

	Theme theme;
	std::string line;

	while (std::getline(input, line))
	{
		auto equals = line.find('=');

		if (equals == std::string::npos || line.empty() || line[0] == '#')
		{
			continue;
		}

		std::string key = line.substr(0, equals);
		int r = 0;
		int g = 0;
		int b = 0;

		if (sscanf_s(line.c_str() + equals + 1, "%d , %d , %d", &r, &g, &b) != 3)
		{
			continue;
		}

		COLORREF color = RGB(r & 0xFF, g & 0xFF, b & 0xFF);

		if (key == "background")
		{
			theme.background = color;
		}
		else if (key == "text")
		{
			theme.text = color;
		}
		else if (key == "selection")
		{
			theme.selection = color;
		}
		else if (key == "selectiontext")
		{
			theme.selectionText = color;
		}
	}

	return theme;
}

struct State
{
	std::wstring name;
	std::optional<Theme> theme;
};

inline State &GetState()
{
	static State state;
	static bool loaded = false;

	if (!loaded)
	{
		loaded = true;

		std::ifstream input(ActiveFile());
		std::string line;

		while (input && std::getline(input, line))
		{
			if (line.rfind("theme=", 0) == 0)
			{
				while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
				{
					line.pop_back();
				}

				state.name = std::wstring(line.begin() + 6, line.end());
			}
		}

		if (!state.name.empty())
		{
			state.theme = LoadTheme(state.name);
		}
	}

	return state;
}

inline std::optional<Theme> Active()
{
	return GetState().theme;
}

inline const std::wstring &ActiveName()
{
	return GetState().name;
}

inline void SetActive(const std::wstring &name)
{
	auto &state = GetState();
	state.name = name;
	state.theme = name.empty() ? std::nullopt : LoadTheme(name);

	std::ofstream output(ActiveFile(), std::ios::trunc);

	if (output)
	{
		output << "theme=" << wstrToUtf8Str(name) << "\n";
	}
}

inline void ApplyToListView(HWND list)
{
	auto theme = Active();

	if (!theme)
	{
		return;
	}

	ListView_SetBkColor(list, theme->background);
	ListView_SetTextBkColor(list, theme->background);
	ListView_SetTextColor(list, theme->text);
	InvalidateRect(list, nullptr, TRUE);
}

inline BOOL CALLBACK ApplyEnumProc(HWND hwnd, LPARAM)
{
	wchar_t className[64] = {};
	GetClassNameW(hwnd, className, static_cast<int>(std::size(className)));

	if (wcscmp(className, L"SysListView32") == 0)
	{
		ApplyToListView(hwnd);
	}

	return TRUE;
}

// Applies the active theme to every listview inside the window.
inline void ApplyToAll(HWND root)
{
	EnumChildWindows(root, ApplyEnumProc, 0);
}

}
