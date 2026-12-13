// Custom (Surya fork): folder size walk, used when Everything can't answer.
//
// Everything only knows folders it has indexed. A junction (`mklink /j`) or a OneDrive folder often
// has neither the link nor its target indexed, so there is nothing to ask. In that case the folder is
// walked here with FindFirstFileW, which follows junctions normally.
//
// Two things that this has to get right (both were why the size used to be missing):
// - Long paths. Files below a deep folder (OneDrive is a good example) easily pass 260 characters,
//   and a plain path stops working there. The walk therefore uses the "\\?\" form internally.
// - Unreadable / looping subfolders. A subfolder that can't be opened, or a link that points back to
//   a parent, must not throw away the size of everything that was already counted.
//
// This is slow on big folders, so it only runs on the background worker thread (see DisplayWindow).
// Header-only on purpose (no vcxproj change -> fewer upstream merge conflicts).

#pragma once

#include <windows.h>
#include <cstdint>
#include <string>

class FolderWalkHelper
{
public:
	struct Result
	{
		bool ok = false;
		std::uint64_t size = 0;
		// The Win32 error of the failed attempt (0 when the walk worked). Only used for the log.
		std::uint32_t lastError = 0;
	};

	// Adds up the size of every file below `folderPath` (recursively). `ok` is false only when the
	// top-level folder itself couldn't be read.
	static Result GetFolderSize(const std::wstring &folderPath)
	{
		Result result;

		if (folderPath.empty())
		{
			return result;
		}

		std::wstring root = folderPath;

		while (root.size() > 3 && (root.back() == L'\\' || root.back() == L'/'))
		{
			root.pop_back();
		}

		result.ok = Walk(root, result.size, 0, result.lastError);

		if (!result.ok)
		{
			// Custom: some folder redirections / cloud filters reject the "\\?\" form. Retrying with
			// the plain path costs nothing and fixes those folders.
			result.size = 0;
			result.ok = Walk(root, result.size, 0, result.lastError, /*useExtendedPath=*/false);
		}

		return result;
	}

private:
	// A real folder tree is never this deep. The limit also stops a link loop that points down and
	// back up again.
	static constexpr int MAX_DEPTH = 96;

	// Turns a normal path into the "\\?\" form, which has no 260-character limit. Already-prefixed
	// paths (and UNC paths) are left as they are.
	static std::wstring ToExtendedPath(const std::wstring &path)
	{
		if (path.rfind(L"\\\\?\\", 0) == 0)
		{
			return path;
		}

		if (path.rfind(L"\\\\", 0) == 0)
		{
			// \\server\share -> \\?\UNC\server\share
			return L"\\\\?\\UNC\\" + path.substr(2);
		}

		return L"\\\\?\\" + path;
	}

	// `lastError` is only filled in for the folder that was asked for (depth 0), so the caller can
	// report why a folder couldn't be read.
	static bool Walk(const std::wstring &folderPath, std::uint64_t &total, int depth,
		std::uint32_t &lastError, bool useExtendedPath = true)
	{
		if (depth > MAX_DEPTH)
		{
			return true;
		}

		if (useExtendedPath)
		{
			std::wstring pattern = ToExtendedPath(folderPath);

			while (!pattern.empty() && (pattern.back() == L'\\' || pattern.back() == L'/'))
			{
				pattern.pop_back();
			}

			pattern += L"\\*";

			return WalkPattern(folderPath, pattern, total, depth, lastError, useExtendedPath);
		}

		// Plain path: FindFirstFileW needs a trailing "*", not a trailing separator.
		std::wstring pattern = folderPath;

		if (!pattern.empty() && pattern.back() == L'\\' && pattern.size() > 3)
		{
			pattern.pop_back();
		}

		pattern += L"\\*";

		return WalkPattern(folderPath, pattern, total, depth, lastError, useExtendedPath);
	}

	static bool WalkPattern(const std::wstring &folderPath, const std::wstring &pattern,
		std::uint64_t &total, int depth, std::uint32_t &lastError, bool useExtendedPath)
	{
		WIN32_FIND_DATAW findData;
		HANDLE findHandle = FindFirstFileW(pattern.c_str(), &findData);

		if (findHandle == INVALID_HANDLE_VALUE)
		{
			// Custom: the folder that was asked for has to be readable; a subfolder that can't be
			// opened is skipped so the rest of the count isn't thrown away.
			if (depth == 0)
			{
				lastError = GetLastError();
			}

			return depth != 0;
		}

		do
		{
			if (wcscmp(findData.cFileName, L".") == 0 || wcscmp(findData.cFileName, L"..") == 0)
			{
				continue;
			}

			std::wstring child = folderPath;

			if (!child.empty() && child.back() != L'\\' && child.back() != L'/')
			{
				child += L'\\';
			}

			child += findData.cFileName;

			if (findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			{
				// Reparse points (junctions, OneDrive cloud folders) are followed: their contents are
				// part of this folder as far as the size is concerned. MAX_DEPTH keeps a loop from
				// running forever.
				Walk(child, total, depth + 1, lastError, useExtendedPath);
				continue;
			}

			ULARGE_INTEGER fileSize;
			fileSize.LowPart = findData.nFileSizeLow;
			fileSize.HighPart = findData.nFileSizeHigh;
			total += fileSize.QuadPart;
		} while (FindNextFileW(findHandle, &findData));

		FindClose(findHandle);
		return true;
	}
};
