// Custom (Surya fork): "Modified ago" / "Accessed ago" column text + age colors.
// Header-only on purpose (no vcxproj change -> fewer upstream merge conflicts).
//
// Colors can be changed in "agecolors.txt" (next to the exe). The file is created with defaults on
// first use. One line per age bucket: name=R,G,B

#pragma once

#include "../../Helper/ProcessHelper.h"
#include <windows.h>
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

inline const COLORREF DEFAULT_COLORS[Count] = { RGB(0, 140, 0), RGB(0, 120, 180), RGB(40, 90, 200),
	RGB(180, 110, 0), RGB(190, 70, 20), RGB(150, 150, 150) };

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

	if (days < 365)
	{
		return std::to_wstring(days) + L"d";
	}

	return std::to_wstring(days / 365) + L"y";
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

inline const COLORREF *GetColors()
{
	static COLORREF colors[Count];
	static bool loaded = false;

	if (loaded)
	{
		return colors;
	}

	loaded = true;

	for (int i = 0; i < Count; i++)
	{
		colors[i] = DEFAULT_COLORS[i];
	}

	auto path = GetColorFilePath();
	std::ifstream input(path);

	if (!input)
	{
		std::ofstream output(path);

		if (output)
		{
			output << "# Colors of the 'Modified ago' / 'Accessed ago' columns. Format: name=R,G,B\n";

			for (int i = 0; i < Count; i++)
			{
				output << BUCKET_NAMES[i] << "=" << static_cast<int>(GetRValue(DEFAULT_COLORS[i]))
					   << "," << static_cast<int>(GetGValue(DEFAULT_COLORS[i])) << ","
					   << static_cast<int>(GetBValue(DEFAULT_COLORS[i])) << "\n";
			}
		}

		return colors;
	}

	std::string line;

	while (std::getline(input, line))
	{
		auto equals = line.find('=');

		if (equals == std::string::npos || line.empty() || line[0] == '#')
		{
			continue;
		}

		std::string name = line.substr(0, equals);
		int r = 0;
		int g = 0;
		int b = 0;

		if (std::sscanf(line.c_str() + equals + 1, "%d , %d , %d", &r, &g, &b) != 3)
		{
			continue;
		}

		for (int i = 0; i < Count; i++)
		{
			if (name == BUCKET_NAMES[i])
			{
				colors[i] = RGB(r & 0xFF, g & 0xFF, b & 0xFF);
			}
		}
	}

	return colors;
}

inline COLORREF GetColor(const FILETIME &fileTime)
{
	return GetColors()[GetBucket(fileTime)];
}

}
