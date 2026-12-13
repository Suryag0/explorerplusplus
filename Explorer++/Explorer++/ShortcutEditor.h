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

} // namespace ShortcutEditor
