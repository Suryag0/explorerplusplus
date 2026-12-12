// Custom (Surya fork): "Modified ago" / "Accessed ago" cells (colored boxes) and the "% full" bar.
// Header-only on purpose (no vcxproj change -> fewer upstream merge conflicts).
//
// Colors can be changed in "agecolors.txt" (next to the exe). The file is created with defaults on
// first use. Box colors are a smooth gradient between "stop" lines:
//   stop=<age>,R,G,B        age = number + unit: min, h, d, mo (30 days), y.  Example: stop=10min,240,160,150
// Between two stops the color is blended smoothly; before the first / after the last stop it stays
// the same. Add, remove or change stops freely (they are sorted by age).
// Other lines: name=R,G,B for bar, barfull, selection, selectiontext; "barthreshold" is the percent
// from which the "% full" bar uses the "barfull" color.

#pragma once

#include "../../Helper/ProcessHelper.h"
#include <windows.h>
#include <commctrl.h>
#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace AgeColumns
{

struct Stop
{
	ULONGLONG seconds;
	COLORREF color;
};

// Default gradient: red (<=10 min) -> green (1 to 10 days) -> yellow (30 days) -> grey (1 year+).
inline const char *const DEFAULT_STOPS[] = {
	"0min,240,160,150",  // newest: red
	"10min,240,160,150", // red until 10 minutes
	"30min,240,175,148", // 2 slots up to 1 hour
	"1h,240,190,145",
	"3h,238,205,140",    // 2 slots up to a day
	"5h,225,212,138",
	"10h,190,212,140",
	"1d,150,208,140",    // green
	"10d,140,205,140",   // green stays 1 - 10 days
	"20d,190,210,130",   // 3 slots up to a month
	"30d,240,215,120",   // yellow
	"3mo,230,208,125",   // 4 slots up to a year, yellow slowly to grey
	"6mo,218,200,140",
	"9mo,208,198,165",
	"12mo,200,200,200",  // grey
};

inline const char *const FILE_MARKER = "# agecolors v3 (smooth gradient stops of the ago columns, % full bar)";

struct Settings
{
	std::vector<Stop> stops;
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
		return std::to_wstring(days / 30) + L"m";
	}

	return std::to_wstring(std::max<ULONGLONG>(1, days / 365)) + L"y";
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

// "10min", "5h", "3mo" ... -> seconds. Returns false if it can't be read.
inline bool ParseAge(const std::string &text, ULONGLONG &seconds)
{
	char *end = nullptr;
	double number = std::strtod(text.c_str(), &end);

	if (end == text.c_str() || number < 0)
	{
		return false;
	}

	std::string unit(end);
	unit.erase(std::remove_if(unit.begin(), unit.end(), [](char c) { return c == ' ' || c == '\t'; }),
		unit.end());

	double factor = 0;

	if (unit == "min" || unit == "m" || unit == "'")
	{
		factor = 60;
	}
	else if (unit == "h")
	{
		factor = 3600;
	}
	else if (unit == "d")
	{
		factor = 86400;
	}
	else if (unit == "mo")
	{
		factor = 86400.0 * 30;
	}
	else if (unit == "y")
	{
		factor = 86400.0 * 365;
	}
	else
	{
		return false;
	}

	seconds = static_cast<ULONGLONG>(number * factor);
	return true;
}

// "10min,240,160,150" -> Stop.
inline bool ParseStop(const std::string &text, Stop &stop)
{
	auto comma = text.find(',');

	if (comma == std::string::npos)
	{
		return false;
	}

	int r = 0;
	int g = 0;
	int b = 0;

	if (!ParseAge(text.substr(0, comma), stop.seconds)
		|| sscanf_s(text.c_str() + comma + 1, "%d , %d , %d", &r, &g, &b) != 3)
	{
		return false;
	}

	stop.color = RGB(r & 0xFF, g & 0xFF, b & 0xFF);
	return true;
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

	for (const char *text : DEFAULT_STOPS)
	{
		Stop stop;

		if (ParseStop(text, stop))
		{
			settings.stops.push_back(stop);
		}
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

			for (const char *text : DEFAULT_STOPS)
			{
				output << "stop=" << text << "\n";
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
	std::vector<Stop> fileStops;

	while (std::getline(input, line))
	{
		auto equals = line.find('=');

		if (equals == std::string::npos || line.empty() || line[0] == '#')
		{
			continue;
		}

		std::string name = line.substr(0, equals);

		if (name == "stop")
		{
			Stop stop;

			if (ParseStop(line.substr(equals + 1), stop))
			{
				fileStops.push_back(stop);
			}

			continue;
		}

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
	}

	if (!fileStops.empty())
	{
		std::stable_sort(fileStops.begin(), fileStops.end(),
			[](const Stop &a, const Stop &b) { return a.seconds < b.seconds; });
		settings.stops = fileStops;
	}

	return settings;
}

inline COLORREF GetColor(const FILETIME &fileTime)
{
	const auto &stops = GetSettings().stops;
	ULONGLONG age = GetAgeInSeconds(fileTime);

	if (stops.empty())
	{
		return RGB(200, 200, 200);
	}

	if (age <= stops.front().seconds)
	{
		return stops.front().color;
	}

	for (size_t i = 1; i < stops.size(); i++)
	{
		if (age <= stops[i].seconds)
		{
			const Stop &a = stops[i - 1];
			const Stop &b = stops[i];
			double span = static_cast<double>(b.seconds - a.seconds);
			double t = span > 0 ? static_cast<double>(age - a.seconds) / span : 1.0;

			auto mix = [t](int x, int y) { return static_cast<int>(x + (y - x) * t + 0.5); };

			return RGB(mix(GetRValue(a.color), GetRValue(b.color)),
				mix(GetGValue(a.color), GetGValue(b.color)),
				mix(GetBValue(a.color), GetBValue(b.color)));
		}
	}

	return stops.back().color;
}

inline bool IsDark(COLORREF color)
{
	int luminance = (GetRValue(color) * 299 + GetGValue(color) * 587 + GetBValue(color) * 114) / 1000;
	return luminance < 128;
}

// "7'" in a colored box. cellBackground = what is behind the box (list or selection color).
inline void DrawAgeBox(HDC hdc, const RECT &cellRect, const FILETIME &fileTime,
	COLORREF cellBackground)
{
	HBRUSH backgroundBrush = CreateSolidBrush(cellBackground);
	FillRect(hdc, &cellRect, backgroundBrush);
	DeleteObject(backgroundBrush);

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
inline void DrawPercentBarCell(HDC hdc, const RECT &cellRect, int percent, COLORREF cellBackground)
{
	const Settings &settings = GetSettings();

	HBRUSH backgroundBrush = CreateSolidBrush(cellBackground);
	FillRect(hdc, &cellRect, backgroundBrush);
	DeleteObject(backgroundBrush);

	percent = std::clamp(percent, 0, 100);

	RECT track = cellRect;
	InflateRect(&track, -4, -2);

	bool darkBackground = IsDark(cellBackground);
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
