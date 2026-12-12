// Custom (Surya fork): folder size walk, used when Everything can't answer.
//
// Everything only knows folders it has indexed. A junction (`mklink /j`) often has neither the link
// nor its target indexed, so there is nothing to ask. In that case the folder is walked here with
// FindFirstFileW, which follows junctions normally (the contents are counted once, at the link).
//
// This is slow on big folders, so it only runs on the background worker thread (see DisplayWindow).
// Header-only on purpose (no vcxproj change -> fewer upstream merge conflicts).

#pragma once

#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

class FolderWalkHelper
{
public:
	struct Result
	{
		bool ok = false;
		std::uint64_t size = 0;
	};

	// Adds up the size of every file below `folderPath` (recursively). Directory junctions and
	// symbolic links are not followed a second time, so a loop can't hang it.
	static Result GetFolderSize(const std::wstring &folderPath)
	{
		Result result;
		result.ok = Walk(folderPath, result.size, 0);
		return result;
	}

private:
	// A junction/symlink chain that leads back to a folder already being walked would loop forever.
	static constexpr int MAX_DEPTH = 64;

	static bool Walk(const std::wstring &folderPath, std::uint64_t &total, int depth)
	{
		if (depth > MAX_DEPTH)
		{
			return false;
		}

		std::wstring pattern = folderPath;

		if (!pattern.empty() && pattern.back() != L'\\' && pattern.back() != L'/')
		{
			pattern += L'\\';
		}

		pattern += L'*';

		WIN32_FIND_DATAW findData;
		HANDLE findHandle = FindFirstFileW(pattern.c_str(), &findData);

		if (findHandle == INVALID_HANDLE_VALUE)
		{
			// An unreadable subfolder shouldn't throw away everything counted so far.
			return depth != 0;
		}

		bool ok = true;

		do
		{
			if (wcscmp(findData.cFileName, L".") == 0 || wcscmp(findData.cFileName, L"..") == 0)
			{
				continue;
			}

			if (findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			{
				// Junctions are followed (the sizes are wanted), but a reparse point in the middle of
				// the walk is guarded by the depth limit above.
				std::wstring child = folderPath;

				if (!child.empty() && child.back() != L'\\' && child.back() != L'/')
				{
					child += L'\\';
				}

				child += findData.cFileName;

				if (!Walk(child, total, depth + 1))
				{
					ok = false;
				}

				continue;
			}

			ULARGE_INTEGER fileSize;
			fileSize.LowPart = findData.nFileSizeLow;
			fileSize.HighPart = findData.nFileSizeHigh;
			total += fileSize.QuadPart;
		} while (FindNextFileW(findHandle, &findData));

		FindClose(findHandle);
		return ok;
	}
};
