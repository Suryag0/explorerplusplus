// Custom (Surya fork): "Modified ago" / "Accessed ago" cells (colored boxes) and the "% full" bar.
// Header-only on purpose (no vcxproj change -> fewer upstream merge conflicts).
//
// Colors can be changed in "agecolors.txt" (next to the exe). The file is created with defaults on
// first use. Format: name=R,G,B (the age names are the box colors). "barthreshold" is the percent
// from which the "% full" bar uses the "barfull" color.

#pragma once

#include "../../Helper/ProcessHelper.h"
#include "../OcTheme.h"
#include <windows.h>
#include <commctrl.h>
#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace AgeColumns
{

// Age buckets, from newest to oldest.
enum Bucket
{
	Minutes = 0, // < 1 hour
	Hours,       // < 1 day
	Days,        // < 7 days
	Weeks,       // < 30 days
	Months,      // < 1 year
	Years,       // older
	Count
};

inline const char *const BUCKET_NAMES[Count] = { "minutes", "hours", "days", "weeks", "months",
	"years" };

inline const COLORREF DEFAULT_COLORS[Count] = { RGB(120, 200, 120), RGB(130, 200, 230),
	RGB(170, 190, 240), RGB(240, 200, 130), RGB(240, 160, 150), RGB(200, 200, 200) };

inline const char *const FILE_MARKER = "# agecolors v2 (box colors of the ago columns, % full bar)";

struct Settings
{
	COLORREF colors[Count];
	COLORREF bar = RGB(0, 120, 215);
	COLORREF barFull = RGB(215, 60, 60);
	int barThreshold = 90;
	COLORREF selection = RGB(0, 95, 184);
	COLORREF selectionText = RGB(255, 255, 255);
};

inline ULONGLONG GetAgeInSeconds(const FILETIME &fileTime)
{
	FILETIME now;
	GetSystemTimeAsFileTime(&now);

	ULARGE_INTEGER nowValue;
	nowValue.LowPart = now.dwLowDateTime;
	nowValue.HighPart = now.dwHighDateTime;

	ULARGE_INTEGER timeValue;
	timeValue.LowPart = fileTime.dwLowDateTime;
	timeValue.HighPart = fileTime.dwHighDateTime;

	if (timeValue.QuadPart == 0 || timeValue.QuadPart >= nowValue.QuadPart)
	{
		return 0;
	}

	return (nowValue.QuadPart - timeValue.QuadPart) / 10000000ULL;
}

// Examples: 49' (minutes), 5h (hours), 8d (days), 2y (years).
inline std::wstring FormatAgo(const FILETIME &fileTime)
{
	ULONGLONG seconds = GetAgeInSeconds(fileTime);
	ULONGLONG minutes = seconds / 60;
	ULONGLONG hours = minutes / 60;
	ULONGLONG days = hours / 24;

	if (minutes < 60)
	{
		return std::to_wstring(minutes) + L"'";
	}

	if (hours < 24)
	{
		return std::to_wstring(hours) + L"h";
	}

	// Days up to 29, then months up to 11, then years.
	if (days < 30)
	{
		return std::to_wstring(days) + L"d";
	}

	if (days < 360)
	{
		return std::to_wstring(days / 30) + L"mo";
	}

	return std::to_wstring(std::max<ULONGLONG>(1, days / 365)) + L"y";
}

inline Bucket GetBucket(const FILETIME &fileTime)
{
	ULONGLONG hours = GetAgeInSeconds(fileTime) / 3600;
	ULONGLONG days = hours / 24;

	if (hours < 1)
	{
		return Minutes;
	}

	if (days < 1)
	{
		return Hours;
	}

	if (days < 7)
	{
		return Days;
	}

	if (days < 30)
	{
		return Weeks;
	}

	if (days < 365)
	{
		return Months;
	}

	return Years;
}

inline std::filesystem::path GetColorFilePath()
{
	std::filesystem::path filePath(GetCurrentProcessPath());
	filePath.replace_filename(L"agecolors.txt");
	return filePath;
}

inline void WriteColor(std::ofstream &output, const char *name, COLORREF color)
{
	output << name << "=" << static_cast<int>(GetRValue(color)) << ","
		   << static_cast<int>(GetGValue(color)) << "," << static_cast<int>(GetBValue(color))
		   << "\n";
}

inline const Settings &GetSettings()
{
	static Settings settings;
	static bool loaded = false;

	if (loaded)
	{
		return settings;
	}

	loaded = true;

	for (int i = 0; i < Count; i++)
	{
		settings.colors[i] = DEFAULT_COLORS[i];
	}

	auto path = GetColorFilePath();

	bool currentVersion = false;

	{
		std::ifstream input(path);
		std::string firstLine;

		if (input && std::getline(input, firstLine))
		{
			if (!firstLine.empty() && firstLine.back() == '\r')
			{
				firstLine.pop_back();
			}

			currentVersion = (firstLine == FILE_MARKER);
		}
	}

	if (!currentVersion)
	{
		// Missing (or an older format): write the defaults.
		std::ofstream output(path);

		if (output)
		{
			output << FILE_MARKER << "\n";

			for (int i = 0; i < Count; i++)
			{
				WriteColor(output, BUCKET_NAMES[i], DEFAULT_COLORS[i]);
			}

			WriteColor(output, "bar", settings.bar);
			WriteColor(output, "barfull", settings.barFull);
			WriteColor(output, "selection", settings.selection);
			WriteColor(output, "selectiontext", settings.selectionText);
			output << "barthreshold=" << settings.barThreshold << "\n";
		}

		return settings;
	}

	std::ifstream input(path);
	std::string line;
	bool foundSelection = false;

	while (std::getline(input, line))
	{
		auto equals = line.find('=');

		if (equals == std::string::npos || line.empty() || line[0] == '#')
		{
			continue;
		}

		std::string name = line.substr(0, equals);

		if (name == "barthreshold")
		{
			settings.barThreshold = std::atoi(line.c_str() + equals + 1);
			continue;
		}

		int r = 0;
		int g = 0;
		int b = 0;

		if (sscanf_s(line.c_str() + equals + 1, "%d , %d , %d", &r, &g, &b) != 3)
		{
			continue;
		}

		COLORREF color = RGB(r & 0xFF, g & 0xFF, b & 0xFF);

		if (name == "selection")
		{
			settings.selection = color;
			foundSelection = true;
		}
		else if (name == "selectiontext")
		{
			settings.selectionText = color;
		}
		else if (name == "bar")
		{
			settings.bar = color;
		}
		else if (name == "barfull")
		{
			settings.barFull = color;
		}
		else
		{
			for (int i = 0; i < Count; i++)
			{
				if (name == BUCKET_NAMES[i])
				{
					settings.colors[i] = color;
				}
			}
		}
	}

	input.close();

	// Older settings file without the selection colors: add them (existing lines stay).
	if (!foundSelection)
	{
		std::ofstream output(path, std::ios::app);

		if (output)
		{
			WriteColor(output, "selection", settings.selection);
			WriteColor(output, "selectiontext", settings.selectionText);
		}
	}

	return settings;
}

// The selected row colors: from the active OneCommander theme, else from agecolors.txt.
inline COLORREF SelectionColor()
{
	auto theme = OcTheme::Active();
	return theme ? theme->selection : GetSettings().selection;
}

inline COLORREF SelectionTextColor()
{
	auto theme = OcTheme::Active();
	return theme ? theme->selectionText : GetSettings().selectionText;
}

inline COLORREF GetColor(const FILETIME &fileTime)
{
	return GetSettings().colors[GetBucket(fileTime)];
}

inline bool IsDark(COLORREF color)
{
	int luminance = (GetRValue(color) * 299 + GetGValue(color) * 587 + GetBValue(color) * 114) / 1000;
	return luminance < 128;
}

// Paints the background of a cell (selection color for selected rows). Returns the cell rect.
inline RECT PaintCellBackground(HWND list, NMLVCUSTOMDRAW *customDraw)
{
	HDC hdc = customDraw->nmcd.hdc;
	int item = static_cast<int>(customDraw->nmcd.dwItemSpec);

	RECT cellRect = {};
	ListView_GetSubItemRect(list, item, customDraw->iSubItem,
		customDraw->iSubItem == 0 ? LVIR_LABEL : LVIR_BOUNDS, &cellRect);

	COLORREF background = ListView_GetBkColor(list);

	if (ListView_GetItemState(list, item, LVIS_SELECTED) & LVIS_SELECTED)
	{
		background = SelectionColor();
	}

	HBRUSH brush = CreateSolidBrush(background);
	FillRect(hdc, &cellRect, brush);
	DeleteObject(brush);

	return cellRect;
}

// "7'" in a colored box.
inline void DrawAgeCell(HWND list, NMLVCUSTOMDRAW *customDraw, const FILETIME &fileTime)
{
	HDC hdc = customDraw->nmcd.hdc;
	RECT cellRect = PaintCellBackground(list, customDraw);

	RECT box = cellRect;
	InflateRect(&box, -3, -1);

	COLORREF fill = GetColor(fileTime);
	HBRUSH brush = CreateSolidBrush(fill);
	FillRect(hdc, &box, brush);
	DeleteObject(brush);

	std::wstring text = FormatAgo(fileTime);
	SetBkMode(hdc, TRANSPARENT);
	SetTextColor(hdc, IsDark(fill) ? RGB(255, 255, 255) : RGB(0, 0, 0));
	DrawTextW(hdc, text.c_str(), -1, &box, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
}

// "% full" progress bar with the percentage in it.
inline void DrawPercentBar(HWND list, NMLVCUSTOMDRAW *customDraw, int percent)
{
	HDC hdc = customDraw->nmcd.hdc;
	RECT cellRect = PaintCellBackground(list, customDraw);
	const Settings &settings = GetSettings();

	if (percent < 0)
	{
		percent = 0;
	}

	if (percent > 100)
	{
		percent = 100;
	}

	RECT track = cellRect;
	InflateRect(&track, -4, -2);

	bool darkBackground = IsDark(ListView_GetBkColor(list));
	COLORREF trackColor = darkBackground ? RGB(70, 70, 70) : RGB(215, 215, 215);

	HBRUSH trackBrush = CreateSolidBrush(trackColor);
	FillRect(hdc, &track, trackBrush);
	DeleteObject(trackBrush);

	RECT fillRect = track;
	fillRect.right = track.left + (track.right - track.left) * percent / 100;

	HBRUSH fillBrush =
		CreateSolidBrush(percent >= settings.barThreshold ? settings.barFull : settings.bar);
	FillRect(hdc, &fillRect, fillBrush);
	DeleteObject(fillBrush);

	std::wstring text = std::to_wstring(percent) + L"%";
	SetBkMode(hdc, TRANSPARENT);
	SetTextColor(hdc, darkBackground ? RGB(255, 255, 255) : RGB(0, 0, 0));
	DrawTextW(hdc, text.c_str(), -1, &track, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
}

}
