// Custom (Surya fork): remembers view mode + sort per folder.
// Header-only on purpose (no vcxproj change -> fewer upstream merge conflicts).
// Data is stored next to the exe in "folderviews.txt" (portable, no registry).

#pragma once

#include "ShellBrowser/SortModes.h"
#include "ShellBrowser/ViewModes.h"
#include "../Helper/ProcessHelper.h"
#include "../Helper/SortDirection.h"
#include "../Helper/StringHelper.h"
#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <unordered_map>

class FolderViewMemory
{
public:
	struct Entry
	{
		ViewMode viewMode;
		SortMode sortMode;
		SortDirection sortDirection;
	};

	static FolderViewMemory &Get()
	{
		static FolderViewMemory instance;
		return instance;
	}

	std::optional<Entry> Find(const std::wstring &path)
	{
		auto itr = m_entries.find(MakeKey(path));

		if (itr == m_entries.end())
		{
			return std::nullopt;
		}

		return itr->second;
	}

	void Store(const std::wstring &path, const Entry &entry)
	{
		if (path.empty())
		{
			return;
		}

		m_entries[MakeKey(path)] = entry;
		Save();
	}

private:
	FolderViewMemory()
	{
		Load();
	}

	static std::wstring MakeKey(const std::wstring &path)
	{
		std::wstring key = path;
		std::transform(key.begin(), key.end(), key.begin(),
			[](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });

		while (key.size() > 3 && (key.back() == L'\\' || key.back() == L'/'))
		{
			key.pop_back();
		}

		return key;
	}

	static std::filesystem::path GetFilePath()
	{
		std::filesystem::path filePath(GetCurrentProcessPath());
		filePath.replace_filename(L"folderviews.txt");
		return filePath;
	}

	// Line format: viewMode<TAB>sortMode<TAB>sortDirection<TAB>path (UTF-8)
	void Load()
	{
		std::ifstream file(GetFilePath(), std::ios::binary);

		if (!file)
		{
			return;
		}

		std::string line;

		while (std::getline(file, line))
		{
			if (!line.empty() && line.back() == '\r')
			{
				line.pop_back();
			}

			size_t p1 = line.find('\t');
			size_t p2 = (p1 == std::string::npos) ? p1 : line.find('\t', p1 + 1);
			size_t p3 = (p2 == std::string::npos) ? p2 : line.find('\t', p2 + 1);

			if (p3 == std::string::npos)
			{
				continue;
			}

			int viewMode = std::atoi(line.substr(0, p1).c_str());
			int sortMode = std::atoi(line.substr(p1 + 1, p2 - p1 - 1).c_str());
			int sortDirection = std::atoi(line.substr(p2 + 1, p3 - p2 - 1).c_str());

			if (viewMode < 1 || viewMode > 10 || sortMode < 1)
			{
				continue;
			}

			Entry entry;
			entry.viewMode = static_cast<ViewMode>(viewMode);
			entry.sortMode = static_cast<SortMode>(sortMode);
			entry.sortDirection =
				sortDirection == 1 ? SortDirection::Descending : SortDirection::Ascending;

			m_entries[MakeKey(utf8StrToWstr(line.substr(p3 + 1)))] = entry;
		}
	}

	void Save()
	{
		std::ofstream file(GetFilePath(), std::ios::binary | std::ios::trunc);

		if (!file)
		{
			return;
		}

		for (const auto &[key, entry] : m_entries)
		{
			file << static_cast<int>(entry.viewMode) << '\t' << static_cast<int>(entry.sortMode)
				 << '\t' << static_cast<int>(entry.sortDirection) << '\t' << wstrToUtf8Str(key)
				 << '\n';
		}
	}

	std::unordered_map<std::wstring, Entry> m_entries;
};
