// Custom (Surya fork): manual "this path -> that path" mapping, read from "folderlinks.txt" (next to
// the exe). Header-only on purpose (no vcxproj change).
//
// Why: Everything indexes files by their real path. A folder that is opened through a junction
// (`mklink /j`) has no size of its own in Everything, and auto-detecting its target doesn't always
// work (the target can be an unindexed drive, an offline disk, etc.). This file lets the path be
// pointed at a folder Everything does know.
//
// The file is created with an example on first use. One mapping per line, "=" between them:
//
//   # link path = real path that Everything has indexed
//   D:\Work\OldProjects = E:\Projects
//
// Every junction below the link path is redirected as well (the rest of the path is appended), so a
// single line is enough for a whole junction tree.

#pragma once

#include "../Helper/ProcessHelper.h"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

class FolderLinkMap
{
public:
	static FolderLinkMap &Get()
	{
		static FolderLinkMap instance;
		return instance;
	}

	// The mapped path for `folderPath`, or an empty string when nothing matches. A link path matches
	// itself and everything below it.
	std::wstring MapPath(const std::wstring &folderPath) const
	{
		if (folderPath.empty())
		{
			return {};
		}

		std::wstring bestMatch;
		std::wstring bestTarget;

		for (const auto &entry : m_entries)
		{
			if (entry.link.size() > folderPath.size())
			{
				continue;
			}

			if (_wcsnicmp(entry.link.c_str(), folderPath.c_str(), entry.link.size()) != 0)
			{
				continue;
			}

			// Only a whole path component counts (so "C:\Work" doesn't match "C:\Workshop").
			if (entry.link.size() != folderPath.size() && folderPath[entry.link.size()] != L'\\'
				&& folderPath[entry.link.size()] != L'/')
			{
				continue;
			}

			// The longest (most specific) link wins.
			if (entry.link.size() < bestMatch.size())
			{
				continue;
			}

			bestMatch = entry.link;
			bestTarget = entry.target + folderPath.substr(entry.link.size());
		}

		return bestTarget;
	}

	void Reload()
	{
		m_entries.clear();
		Load();
	}

private:
	FolderLinkMap()
	{
		Load();
	}

	static std::filesystem::path GetFilePath()
	{
		std::filesystem::path filePath(GetCurrentProcessPath());
		filePath.replace_filename(L"folderlinks.txt");
		return filePath;
	}

	struct Entry
	{
		std::wstring link;
		std::wstring target;
	};

	// Decodes a line of the file (it's UTF-8 on disk) into the pair of paths.
	static std::wstring Decode(const std::string &line)
	{
		if (line.empty())
		{
			return {};
		}

		int length = MultiByteToWideChar(CP_UTF8, 0, line.c_str(), static_cast<int>(line.size()),
			nullptr, 0);

		if (length <= 0)
		{
			return {};
		}

		std::wstring text(static_cast<size_t>(length), L'\0');
		MultiByteToWideChar(CP_UTF8, 0, line.c_str(), static_cast<int>(line.size()), text.data(),
			length);

		return text;
	}

	static std::wstring Trim(const std::wstring &text)
	{
		size_t start = 0;
		size_t end = text.size();

		while (start < end && (text[start] == L' ' || text[start] == L'\t'))
		{
			start++;
		}

		while (end > start
			&& (text[end - 1] == L' ' || text[end - 1] == L'\t' || text[end - 1] == L'\r'))
		{
			end--;
		}

		std::wstring result = text.substr(start, end - start);

		// A trailing separator would break the prefix match ("C:\Work\" vs "C:\Work").
		while (result.size() > 3 && (result.back() == L'\\' || result.back() == L'/'))
		{
			result.pop_back();
		}

		return result;
	}

	void Load()
	{
		auto path = GetFilePath();

		if (!std::filesystem::exists(path))
		{
			std::ofstream output(path);

			if (output)
			{
				output << "# Custom: path mapping for Everything folder sizes (used when a junction\n"
						  "# isn't indexed). One mapping per line:  link path = real path\n"
						  "# Folders below the link path are redirected too.\n"
						  "# Example (remove the leading # to use):\n"
						  "# D:\\Work\\OldProjects = E:\\Projects\n";
			}
		}

		std::ifstream input(path);
		std::string line;

		while (std::getline(input, line))
		{
			if (line.empty() || line[0] == '#')
			{
				continue;
			}

			auto equals = line.find('=');

			if (equals == std::string::npos)
			{
				continue;
			}

			auto link = Trim(Decode(line.substr(0, equals)));
			auto target = Trim(Decode(line.substr(equals + 1)));

			if (link.empty() || target.empty())
			{
				continue;
			}

			m_entries.push_back({ link, target });
		}
	}

	std::vector<Entry> m_entries;
};
