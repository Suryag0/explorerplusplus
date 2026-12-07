// Custom (Surya fork): fixed column widths for normal folders, read from "columns.txt" (next to the
// exe). Header-only on purpose (no vcxproj change). The file is created with defaults on first use:
//
//   name=300
//   type=120
//   modifiedago=80
//   size=90
//   locked=yes
//
// locked=yes: the widths can't be changed by dragging the column dividers (or auto-size). Columns that
// aren't in the file keep their normal width. "This PC" and other virtual folders are not affected.

#pragma once

#include "ShellBrowser/Columns.h"
#include "../Helper/ProcessHelper.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>

class ColumnWidths
{
public:
	static ColumnWidths &Get()
	{
		static ColumnWidths instance;
		return instance;
	}

	std::optional<int> GetWidth(ColumnType columnType) const
	{
		auto itr = m_widths.find(columnType);

		if (itr == m_widths.end())
		{
			return std::nullopt;
		}

		return itr->second;
	}

	bool IsLocked() const
	{
		return m_locked;
	}

private:
	ColumnWidths()
	{
		Load();
	}

	static std::filesystem::path GetFilePath()
	{
		std::filesystem::path filePath(GetCurrentProcessPath());
		filePath.replace_filename(L"columns.txt");
		return filePath;
	}

	static std::optional<ColumnType> NameToColumn(const std::string &name)
	{
		static const std::map<std::string, ColumnType> columns = {
			{ "name", ColumnType::Name },
			{ "type", ColumnType::Type },
			{ "size", ColumnType::Size },
			{ "datemodified", ColumnType::DateModified },
			{ "modifiedago", ColumnType::ModifiedAgo },
			{ "accessedago", ColumnType::AccessedAgo },
			{ "created", ColumnType::Created },
			{ "accessed", ColumnType::Accessed },
			{ "extension", ColumnType::Extension },
			{ "attributes", ColumnType::Attributes },
		};

		auto itr = columns.find(name);

		if (itr == columns.end())
		{
			return std::nullopt;
		}

		return itr->second;
	}

	void Load()
	{
		auto path = GetFilePath();

		if (!std::filesystem::exists(path))
		{
			std::ofstream output(path);

			if (output)
			{
				output << "# Fixed column widths (pixels) for normal folders. Not used for This PC.\n"
						  "# locked=yes: widths can't be changed by dragging. locked=no: they can.\n"
						  "name=300\n"
						  "type=120\n"
						  "modifiedago=80\n"
						  "size=90\n"
						  "locked=yes\n";
			}
		}

		std::ifstream input(path);
		std::string line;

		while (std::getline(input, line))
		{
			auto equals = line.find('=');

			if (equals == std::string::npos || line.empty() || line[0] == '#')
			{
				continue;
			}

			std::string key = line.substr(0, equals);
			std::string value = line.substr(equals + 1);

			while (!value.empty() && (value.back() == '\r' || value.back() == ' '))
			{
				value.pop_back();
			}

			std::transform(key.begin(), key.end(), key.begin(),
				[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			std::transform(value.begin(), value.end(), value.begin(),
				[](unsigned char c) { return static_cast<char>(std::tolower(c)); });

			if (key == "locked")
			{
				m_locked = (value == "yes" || value == "true" || value == "1");
				continue;
			}

			auto column = NameToColumn(key);
			int width = std::atoi(value.c_str());

			if (column && width > 10)
			{
				m_widths[*column] = width;
			}
		}
	}

	std::map<ColumnType, int> m_widths;
	bool m_locked = true;
};
