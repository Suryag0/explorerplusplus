// Custom (Surya fork): folder sizes from voidtools Everything.
// Header-only on purpose (no vcxproj change -> fewer upstream merge conflicts).
//
// Everything64.dll (Everything SDK) is loaded at runtime from the exe folder. It talks to the
// running Everything app. If the app (or the dll) isn't there, the callers show a message instead
// of a size. Everything must have "Index file size" + folder sizes enabled.

#pragma once

#include <windows.h>
#include <cstdint>
#include <cwchar>
#include <mutex>
#include <optional>
#include <vector>
#include <string>

class EverythingClient
{
public:
	enum class Status
	{
		Ok,
		DllMissing,
		NotRunning,
		NotFound
	};

	struct Result
	{
		Status status = Status::NotRunning;
		std::uint64_t size = 0;
	};

	// Size of a folder (sum of everything inside it), as known to Everything.
	static Result GetFolderSize(const std::wstring &folderPath)
	{
		return Get().QueryFolderSize(folderPath);
	}

	struct SearchResult
	{
		std::wstring path;
		bool isFolder = false;
	};

	// Runs an Everything search. Returns nothing if Everything (or the dll) isn't available, so the
	// caller can fall back to its own search.
	static std::optional<std::vector<SearchResult>> Search(const std::wstring &query,
		DWORD maxResults)
	{
		return Get().RunSearch(query, maxResults);
	}

	static std::wstring StatusText(Status status)
	{
		switch (status)
		{
		case Status::DllMissing:
			return L"Everything64.dll missing";

		case Status::NotRunning:
			return L"Everything not running";

		case Status::NotFound:
			return L"not indexed";

		default:
			return L"";
		}
	}

private:
	using SetSearchWFn = void(__stdcall *)(LPCWSTR);
	using SetRequestFlagsFn = void(__stdcall *)(DWORD);
	using SetSortFn = void(__stdcall *)(DWORD);
	using SetMaxFn = void(__stdcall *)(DWORD);
	using QueryWFn = BOOL(__stdcall *)(BOOL);
	using GetNumResultsFn = DWORD(__stdcall *)();
	using GetResultFileNameWFn = LPCWSTR(__stdcall *)(DWORD);
	using GetResultPathWFn = LPCWSTR(__stdcall *)(DWORD);
	using GetResultSizeFn = BOOL(__stdcall *)(DWORD, LARGE_INTEGER *);
	using GetResultFullPathNameWFn = DWORD(__stdcall *)(DWORD, LPWSTR, DWORD);
	using IsFolderResultFn = BOOL(__stdcall *)(DWORD);

	static constexpr DWORD REQUEST_FILE_NAME = 0x00000001;
	static constexpr DWORD REQUEST_PATH = 0x00000002;
	static constexpr DWORD REQUEST_SIZE = 0x00000010;
	static constexpr DWORD SORT_PATH_ASCENDING = 3;

	static EverythingClient &Get()
	{
		static EverythingClient instance;
		return instance;
	}

	EverythingClient()
	{
		// Only the exe folder + system folders are searched.
		m_module = LoadLibraryExW(L"Everything64.dll", nullptr,
			LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);

		if (!m_module)
		{
			return;
		}

		m_setSearch = reinterpret_cast<SetSearchWFn>(GetProcAddress(m_module, "Everything_SetSearchW"));
		m_setRequestFlags =
			reinterpret_cast<SetRequestFlagsFn>(GetProcAddress(m_module, "Everything_SetRequestFlags"));
		m_setSort = reinterpret_cast<SetSortFn>(GetProcAddress(m_module, "Everything_SetSort"));
		m_setMax = reinterpret_cast<SetMaxFn>(GetProcAddress(m_module, "Everything_SetMax"));
		m_query = reinterpret_cast<QueryWFn>(GetProcAddress(m_module, "Everything_QueryW"));
		m_getNumResults =
			reinterpret_cast<GetNumResultsFn>(GetProcAddress(m_module, "Everything_GetNumResults"));
		m_getFileName = reinterpret_cast<GetResultFileNameWFn>(
			GetProcAddress(m_module, "Everything_GetResultFileNameW"));
		m_getPath =
			reinterpret_cast<GetResultPathWFn>(GetProcAddress(m_module, "Everything_GetResultPathW"));
		m_getSize =
			reinterpret_cast<GetResultSizeFn>(GetProcAddress(m_module, "Everything_GetResultSize"));
		m_getFullPath = reinterpret_cast<GetResultFullPathNameWFn>(
			GetProcAddress(m_module, "Everything_GetResultFullPathNameW"));
		m_isFolder =
			reinterpret_cast<IsFolderResultFn>(GetProcAddress(m_module, "Everything_IsFolderResult"));
	}

	bool IsLoaded() const
	{
		return m_module && m_setSearch && m_setRequestFlags && m_query && m_getNumResults
			&& m_getFileName && m_getPath && m_getSize;
	}

	std::optional<std::vector<SearchResult>> RunSearch(const std::wstring &query, DWORD maxResults)
	{
		if (!IsLoaded())
		{
			return std::nullopt;
		}

		std::lock_guard<std::mutex> lock(m_mutex);

		m_setSearch(query.c_str());
		m_setRequestFlags(REQUEST_FILE_NAME | REQUEST_PATH);

		if (m_setSort)
		{
			m_setSort(1); // Name, ascending.
		}

		if (m_setMax)
		{
			m_setMax(maxResults);
		}

		if (!m_query(TRUE))
		{
			return std::nullopt;
		}

		std::vector<SearchResult> results;
		DWORD numResults = m_getNumResults();
		results.reserve(numResults);

		const wchar_t separator = static_cast<wchar_t>(92);

		for (DWORD i = 0; i < numResults; i++)
		{
			// The full path is built from the path and the file name (the same way as for the
			// folder size lookup, which is known to work).
			LPCWSTR resultPath = m_getPath(i);
			LPCWSTR resultName = m_getFileName(i);

			if (!resultPath || !resultName)
			{
				continue;
			}

			std::wstring fullPath = resultPath;

			if (!fullPath.empty() && fullPath.back() != separator)
			{
				fullPath += separator;
			}

			fullPath += resultName;

			bool isFolder = m_isFolder ? (m_isFolder(i) != FALSE) : false;
			results.push_back({ fullPath, isFolder });
		}

		return results;
	}

	Result QueryFolderSize(const std::wstring &folderPath)
	{
		Result result;

		if (!IsLoaded())
		{
			result.status = Status::DllMissing;
			return result;
		}

		std::wstring path = folderPath;

		while (path.size() > 3 && (path.back() == L'\\' || path.back() == L'/'))
		{
			path.pop_back();
		}

		// The Everything SDK keeps global state, so only one query can run at a time.
		std::lock_guard<std::mutex> lock(m_mutex);

		std::wstring search = L"folder: \"" + path + L"\"";
		m_setSearch(search.c_str());
		m_setRequestFlags(REQUEST_FILE_NAME | REQUEST_PATH | REQUEST_SIZE);

		if (m_setSort)
		{
			m_setSort(SORT_PATH_ASCENDING);
		}

		if (m_setMax)
		{
			m_setMax(20);
		}

		if (!m_query(TRUE))
		{
			// Everything isn't running (or its IPC window couldn't be found).
			result.status = Status::NotRunning;
			return result;
		}

		result.status = Status::NotFound;
		DWORD numResults = m_getNumResults();

		for (DWORD i = 0; i < numResults; i++)
		{
			LPCWSTR resultPath = m_getPath(i);
			LPCWSTR resultName = m_getFileName(i);

			if (!resultPath || !resultName)
			{
				continue;
			}

			std::wstring fullPath = std::wstring(resultPath) + L"\\" + resultName;

			if (_wcsicmp(fullPath.c_str(), path.c_str()) != 0)
			{
				continue;
			}

			LARGE_INTEGER size;

			if (m_getSize(i, &size) && size.QuadPart >= 0)
			{
				result.status = Status::Ok;
				result.size = static_cast<std::uint64_t>(size.QuadPart);
			}

			break;
		}

		return result;
	}

	HMODULE m_module = nullptr;
	SetSearchWFn m_setSearch = nullptr;
	SetRequestFlagsFn m_setRequestFlags = nullptr;
	SetSortFn m_setSort = nullptr;
	SetMaxFn m_setMax = nullptr;
	QueryWFn m_query = nullptr;
	GetNumResultsFn m_getNumResults = nullptr;
	GetResultFileNameWFn m_getFileName = nullptr;
	GetResultPathWFn m_getPath = nullptr;
	GetResultSizeFn m_getSize = nullptr;
	GetResultFullPathNameWFn m_getFullPath = nullptr;
	IsFolderResultFn m_isFolder = nullptr;
	std::mutex m_mutex;
};
