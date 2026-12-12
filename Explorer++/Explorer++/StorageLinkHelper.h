// Custom (Surya fork): junction / symbolic-link targets, so the preview pane can ask Everything for
// the real folder.
//
// Everything indexes files by their real path. A folder that is opened through a junction
// (`mklink /j`) therefore has no size of its own in Everything: the contents are indexed under the
// target folder. Asking Everything for the junction path gives nothing, so the target is resolved
// here first (by opening the folder and asking Windows where it really points).
//
// Header-only on purpose (no vcxproj change -> fewer upstream merge conflicts).

#pragma once

#include <windows.h>
#include <string>

class StorageLinkHelper
{
public:
	// The real path behind a junction / symlink, or an empty string when the folder isn't a link
	// (or can't be resolved). Safe to call from a background thread.
	static std::wstring GetLinkTarget(const std::wstring &folderPath)
	{
		if (folderPath.empty())
		{
			return {};
		}

		// FILE_FLAG_BACKUP_SEMANTICS is needed to open a directory at all.
		HANDLE handle = CreateFileW(folderPath.c_str(), FILE_READ_ATTRIBUTES,
			FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
			FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);

		if (handle == INVALID_HANDLE_VALUE)
		{
			return {};
		}

		// With FILE_FLAG_OPEN_REPARSE_POINT the handle is the link itself. Asking for the final name
		// without that flag is what reveals the target, so the handle is re-opened normally below.
		CloseHandle(handle);

		handle = CreateFileW(folderPath.c_str(), FILE_READ_ATTRIBUTES,
			FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
			FILE_FLAG_BACKUP_SEMANTICS, nullptr);

		if (handle == INVALID_HANDLE_VALUE)
		{
			return {};
		}

		std::wstring target;

		// The path can be longer than MAX_PATH, so grow the buffer until it fits.
		for (DWORD size = MAX_PATH; size <= 32768; size *= 2)
		{
			std::wstring buffer(size, L'\0');
			DWORD length =
				GetFinalPathNameByHandleW(handle, buffer.data(), size, FILE_NAME_NORMALIZED);

			if (length == 0 || length >= size)
			{
				continue;
			}

			buffer.resize(length);
			target = buffer;
			break;
		}

		CloseHandle(handle);

		if (target.empty())
		{
			return {};
		}

		// The API can return the \\?\ (and \\?\UNC\) prefixes, which Everything doesn't store.
		if (target.rfind(L"\\\\?\\UNC\\", 0) == 0)
		{
			target = L"\\\\" + target.substr(8);
		}
		else if (target.rfind(L"\\\\?\\", 0) == 0)
		{
			target = target.substr(4);
		}

		if (_wcsicmp(target.c_str(), folderPath.c_str()) == 0)
		{
			// Not a link: the resolved path is the folder itself.
			return {};
		}

		return target;
	}
};
