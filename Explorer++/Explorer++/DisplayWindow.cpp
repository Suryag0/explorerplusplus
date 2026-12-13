// Copyright (C) Explorer++ Project
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE in the top level directory

#include "stdafx.h"
#include "DisplayWindow.h"
#include "AppServices.h"
#include "BrowserPane.h"
#include "BrowserWindow.h"
#include "Config.h"
#include "DisplayWindowContextMenu.h"
#include "DisplayWindowView.h"
#include "EverythingClient.h"
#include "FolderLinkMap.h"
#include "FolderSizeResolver.h"
#include "FolderWalkHelper.h"
#include "IconFetcher.h"
#include "MainResource.h"
#include "PopupMenuView.h"
#include "ResourceLoader.h"
#include "ShellBrowser/NavigationEvents.h"
#include "ShellBrowser/ShellBrowser.h"
#include "ShellBrowser/ShellBrowserEvents.h"
#include "ShellBrowser/ShellBrowserImpl.h"
#include "ShellItemContextMenuHelper.h"
#include "StorageLinkHelper.h"
#include "Tab.h"
#include "TabBar.h"
#include "TabEvents.h"
#include "../Helper/Helper.h"
#include "../Helper/StringHelper.h"

#include <cstdio>
#include <sstream>

// Custom (diagnostics): appends one line to folder_size_log.txt next to the exe (portable, like the
// rest of the settings). The file is truncated at startup so it only ever holds the current run.
static void WriteSizeLog(const std::wstring &line)
{
	wchar_t modulePath[MAX_PATH];
	DWORD length = GetModuleFileNameW(nullptr, modulePath, std::size(modulePath));

	if (length == 0 || length >= std::size(modulePath))
	{
		return;
	}

	std::wstring logPath(modulePath, length);
	auto lastSeparator = logPath.find_last_of(L'\\');

	if (lastSeparator == std::wstring::npos)
	{
		return;
	}

	logPath.resize(lastSeparator + 1);
	logPath += L"folder_size_log.txt";

	HANDLE file = CreateFileW(logPath.c_str(), FILE_APPEND_DATA,
		FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

	if (file == INVALID_HANDLE_VALUE)
	{
		return;
	}

	SYSTEMTIME now = {};
	GetLocalTime(&now);

	wchar_t stamp[32];
	StringCchPrintf(stamp, std::size(stamp), L"[%02u:%02u:%02u] ", now.wHour, now.wMinute,
		now.wSecond);

	std::wstring text = std::wstring(stamp) + line + L"\r\n";

	DWORD written = 0;
	WriteFile(file, text.c_str(), static_cast<DWORD>(text.size() * sizeof(wchar_t)), &written,
		nullptr);
	CloseHandle(file);
}

// Custom: one worker thread per display window. It never touches the window itself: the results are
// picked up by the UI thread when the view posts WM_FOLDER_SIZES_READY.
static DWORD WINAPI FolderSizeThreadProc(LPVOID parameter)
{
	// The thread keeps its own reference to the shared state, so the state stays alive even if the
	// window is destroyed while an Everything query is still running.
	std::unique_ptr<std::shared_ptr<DisplayWindow::FolderSizeState>> owner(
		static_cast<std::shared_ptr<DisplayWindow::FolderSizeState> *>(parameter));
	std::shared_ptr<DisplayWindow::FolderSizeState> state = *owner;
	owner.reset();

	while (true)
	{
		DisplayWindow::FolderSizeRequest request;
		{
			std::unique_lock<std::mutex> lock(state->mutex);
			state->condition.wait(lock, [state] { return state->stop || !state->requests.empty(); });

			if (state->stop)
			{
				return 0;
			}

			request = std::move(state->requests.front());
			state->requests.pop_front();
			state->inFlightSignature = request.pathSignature;
		}

		// The selected files are already counted; only the folders have to be added here.
		uint64_t total = request.baseSize;
		bool failed = false;
		auto failureStatus = EverythingClient::Status::NotFound;
		std::wstring lastDiagnostic;

		for (const auto &path : request.paths)
		{
			// Custom: the same chain as the size column (FolderSizeResolver): Everything, then the
			// manual mapping from folderlinks.txt, then the junction target. Keeping both places on
			// one helper is what makes the preview and the list agree.
			auto resolved = FolderSizeResolver::Resolve(path);
			std::wstring diagnostic = L"resolve=" + EverythingClient::StatusText(resolved.status);

			if (resolved.status == EverythingClient::Status::Ok)
			{
				total += resolved.size;
				continue;
			}

			// Everything couldn't answer at all (no dll / app closed). Walking wouldn't help because
			// the message is about Everything, so it stays as it is.
			auto mappedPath = FolderLinkMap::Get().MapPath(path);

			// Last resort: count the files here. Only happens for folders Everything doesn't know, so
			// it's rare, and it runs on this thread (never on the UI thread).
			auto walkPath = mappedPath.empty() ? path : mappedPath;
			auto walkResult = FolderWalkHelper::GetFolderSize(walkPath);
			diagnostic += L" walk=" + std::to_wstring(walkResult.ok)
				+ L" walkPath=\"" + walkPath + L"\" walkErr=" + std::to_wstring(walkResult.lastError)
				+ L" walkSize=" + std::to_wstring(walkResult.size) + L"\n";

			if (walkResult.ok)
			{
				total += walkResult.size;
				continue;
			}

			// Nothing worked (no Everything and an unreadable folder): show why.
			failed = true;
			failureStatus = resolved.status;
			lastDiagnostic = L"path=\"" + path + L"\" " + diagnostic;
			break;
		}

		{
			std::lock_guard<std::mutex> lock(state->mutex);

			if (state->stop)
			{
				return 0;
			}

			state->results.push_back({ request.token, request.generation, request.expectedLineCount,
				request.totalSizeLine, total, failed, static_cast<int>(failureStatus),
				request.pathSignature, lastDiagnostic });

			state->inFlightSignature.clear();

			// Custom (diagnostics): only failures are logged, so the file stays small and only holds
			// the folders that actually failed.
			if (failed && !lastDiagnostic.empty())
			{
				WriteSizeLog(L"FAILED " + lastDiagnostic);
			}

			// Wake the UI thread; the result is picked up there (never touched from this thread).
			if (state->notifyWindow)
			{
				PostMessageW(state->notifyWindow, DisplayWindowView::WM_FOLDER_SIZES_READY, 0, 0);
			}
		}
	}
}

DisplayWindow::DisplayWindow(DisplayWindowView *view, BrowserWindow *browser,
	AppServices *appServices) :
	m_view(view),
	m_browser(browser),
	m_iconFetcher(appServices->GetIconFetcher()),
	m_config(appServices->GetConfig()),
	m_acceleratorManager(appServices->GetAcceleratorManager()),
	m_resourceLoader(appServices->GetResourceLoader())
{
	m_view->SetDelegate(this);

	// Custom (diagnostics): start every run with an empty log, so a stale failure can't be confused
	// with a fresh one.
	{
		wchar_t modulePath[MAX_PATH];
		DWORD length = GetModuleFileNameW(nullptr, modulePath, std::size(modulePath));

		if (length != 0 && length < std::size(modulePath))
		{
			std::wstring logPath(modulePath, length);
			auto lastSeparator = logPath.find_last_of(L'\\');

			if (lastSeparator != std::wstring::npos)
			{
				logPath.resize(lastSeparator + 1);
				logPath += L"folder_size_log.txt";
				DeleteFileW(logPath.c_str());
			}
		}
	}

	// Custom: one worker thread for the folder-size lookups (see FolderSizeThreadProc). It's stopped
	// in the destructor; it never touches the window, so it stays safe until then.
	m_sizeState = std::make_shared<FolderSizeState>();
	m_sizeState->notifyWindow = m_view->GetHWND();

	// The thread owns the extra reference (it is released when the thread ends).
	auto threadState = std::make_unique<std::shared_ptr<FolderSizeState>>(m_sizeState);
	m_sizeThread = CreateThread(nullptr, 0, FolderSizeThreadProc, threadState.get(), 0,
		&m_sizeThreadId);

	if (m_sizeThread)
	{
		threadState.release();
	}

	m_connections.push_back(appServices->GetNavigationEvents()->AddCommittedObserver(
		std::bind(&DisplayWindow::UpdateView, this),
		NavigationEventScope::ForActiveShellBrowser(*m_browser)));

	m_connections.push_back(appServices->GetShellBrowserEvents()->AddItemsChangedObserver(
		std::bind(&DisplayWindow::UpdateView, this),
		ShellBrowserEventScope::ForActiveShellBrowser(*m_browser)));
	m_connections.push_back(appServices->GetShellBrowserEvents()->AddSelectionChangedObserver(
		std::bind(&DisplayWindow::UpdateView, this),
		ShellBrowserEventScope::ForActiveShellBrowser(*m_browser)));
	m_connections.push_back(
		appServices->GetShellBrowserEvents()->AddDirectoryPropertiesChangedObserver(
			std::bind(&DisplayWindow::UpdateView, this),
			ShellBrowserEventScope::ForActiveShellBrowser(*m_browser)));

	m_connections.push_back(appServices->GetTabEvents()->AddSelectedObserver(
		std::bind(&DisplayWindow::UpdateView, this), TabEventScope::ForBrowser(*m_browser)));
}

DisplayWindow::~DisplayWindow()
{
	m_view->SetDelegate(nullptr);

	if (!m_sizeThread)
	{
		return;
	}

	{
		std::lock_guard<std::mutex> lock(m_sizeState->mutex);
		m_sizeState->stop = true;
		m_sizeState->notifyWindow = nullptr;
		m_sizeState->requests.clear();
		m_sizeState->results.clear();
	}

	m_sizeState->condition.notify_all();

	// The thread can be in the middle of an Everything query, so don't wait forever (the window is
	// closing anyway and the thread no longer touches anything that belongs to it).
	WaitForSingleObject(m_sizeThread, 3000);
	CloseHandle(m_sizeThread);
	m_sizeThread = nullptr;
}

void DisplayWindow::UpdateView()
{
	auto *shellBrowser =
		m_browser->GetActivePane()->GetTabBar()->GetSelectedTab().GetShellBrowserImpl();

	m_view->ClearBuffer();
	m_view->SetFolderIconIndex(
		m_iconFetcher->GetCachedIconIndexOrDefault(shellBrowser->GetDirectory().Raw()));

	int nSelected = shellBrowser->GetNumSelected();

	if (nSelected == 0)
	{
		UpdateViewForZeroFiles(shellBrowser);
	}
	else if (nSelected == 1)
	{
		UpdateViewForOneFile(shellBrowser);
	}
	else if (nSelected > 1)
	{
		UpdateViewForMultipleFiles(shellBrowser);
	}
}

void DisplayWindow::UpdateViewForZeroFiles(const ShellBrowser *shellBrowser)
{
	m_view->ClearBuffer();
	m_view->ClearThumbnail();

	std::wstring currentDirectory = shellBrowser->GetDirectoryPath();
	const auto &pidlDirectory = shellBrowser->GetDirectory();

	unique_pidl_absolute pidlComputer;
	SHGetFolderLocation(nullptr, CSIDL_DRIVES, nullptr, 0, wil::out_param(pidlComputer));

	if (ArePidlsEquivalent(pidlDirectory.Raw(), pidlComputer.get()))
	{
		TCHAR szDisplay[512];
		DWORD dwSize = std::size(szDisplay);
		GetComputerName(szDisplay, &dwSize);
		m_view->BufferText(szDisplay);

		std::wstring cpuBrand;
		HRESULT hr = GetCPUBrandString(cpuBrand);

		if (SUCCEEDED(hr))
		{
			auto processorTemplate =
				m_resourceLoader->LoadString(IDS_GENERAL_DISPLAY_WINDOW_PROCESSOR);
			StringCchPrintf(szDisplay, std::size(szDisplay), processorTemplate.c_str(),
				cpuBrand.c_str());
			m_view->BufferText(szDisplay);
		}

		MEMORYSTATUSEX memoryStatus = {};
		memoryStatus.dwLength = sizeof(memoryStatus);
		GlobalMemoryStatusEx(&memoryStatus);

		auto memorySizeText = FormatSizeString(memoryStatus.ullTotalPhys);
		auto memoryTemplate = m_resourceLoader->LoadString(IDS_GENERAL_DISPLAY_WINDOW_MEMORY);
		StringCchPrintf(szDisplay, std::size(szDisplay), memoryTemplate.c_str(),
			memorySizeText.c_str());
		m_view->BufferText(szDisplay);
	}
	else
	{
		/* Folder name. */
		std::wstring folderName;
		GetDisplayName(currentDirectory.c_str(), SHGDN_INFOLDER, folderName);
		m_view->BufferText(folderName.c_str());

		/* Folder type. */
		SHFILEINFO shfi;
		SHGetFileInfo(reinterpret_cast<LPCTSTR>(pidlDirectory.Raw()), 0, &shfi, sizeof(shfi),
			SHGFI_PIDL | SHGFI_TYPENAME);
		m_view->BufferText(shfi.szTypeName);

		/* Custom: folder size (Everything, looked up in the background). */
		if (PathIsDirectory(currentDirectory.c_str()))
		{
			MaybeRequestFolderSize({ currentDirectory });

			// Custom: show top-level file / folder counts for the current directory.
			int numFiles = 0;
			int numFolders = 0;

			WIN32_FIND_DATAW findData;
			std::wstring pattern = currentDirectory;
			if (!pattern.empty() && pattern.back() != L'\\' && pattern.back() != L'/')
			{
				pattern += L'\\';
			}
			pattern += L'*';

			HANDLE findHandle = FindFirstFileW(pattern.c_str(), &findData);

			if (findHandle != INVALID_HANDLE_VALUE)
			{
				do
				{
					if (wcscmp(findData.cFileName, L".") == 0 ||
						wcscmp(findData.cFileName, L"..") == 0)
					{
						continue;
					}

					if (findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
					{
						numFolders++;
					}
					else
					{
						numFiles++;
					}
				} while (FindNextFileW(findHandle, &findData));

				FindClose(findHandle);
			}

			// Custom: show top-level file / folder counts for the current directory.
			TCHAR szCounts[128] = L"";
			StringCchPrintf(szCounts, std::size(szCounts),
				L"Folders: %d, Files: %d, Total: %d", numFolders, numFiles,
				numFolders + numFiles);
			m_view->BufferText(std::wstring(L"\x01") + szCounts);
		}
	}
}

void DisplayWindow::UpdateViewForOneFile(const ShellBrowserImpl *shellBrowser)
{
	WIN32_FIND_DATA wfd;
	SHFILEINFO shfi;
	TCHAR szFileDate[256];
	TCHAR szDisplayDate[512];
	int iSelected;

	iSelected = ListView_GetNextItem(shellBrowser->GetListView(), -1, LVNI_SELECTED);

	if (iSelected != -1)
	{
		std::wstring filename = shellBrowser->GetItemName(iSelected);

		/* File name. */
		m_view->BufferText(filename.c_str());

		std::wstring fullItemName = shellBrowser->GetItemFullName(iSelected);

		if (!shellBrowser->InVirtualFolder())
		{
			wfd = shellBrowser->GetItemFileFindData(iSelected);

			DWORD dwAttributes = GetFileAttributes(fullItemName.c_str());

			SHGetFileInfo(fullItemName.c_str(), wfd.dwFileAttributes, &shfi, sizeof(shfi),
				SHGFI_TYPENAME | SHGFI_USEFILEATTRIBUTES);

			m_view->BufferText(shfi.szTypeName);

			CreateFileTimeString(&wfd.ftLastWriteTime, szFileDate, std::size(szFileDate),
				m_config->globalFolderSettings.showFriendlyDates);

			auto dateModifiedText = m_resourceLoader->LoadString(IDS_GENERAL_DATEMODIFIED);
			StringCchPrintf(szDisplayDate, std::size(szDisplayDate), _T("%s: %s"),
				dateModifiedText.c_str(), szFileDate);

			/* File (modified) date. */
			m_view->BufferText(szDisplayDate);

			/* Custom: size of a selected folder (Everything, looked up in the background). */
			if (WI_IsFlagSet(wfd.dwFileAttributes, FILE_ATTRIBUTE_DIRECTORY))
			{
				MaybeRequestFolderSize({ fullItemName });
			}
			else
			{
				// Custom: show the file size for a selected file.
				ULARGE_INTEGER fileSize;
				fileSize.LowPart = wfd.nFileSizeLow;
				fileSize.HighPart = wfd.nFileSizeHigh;
				auto sizeText = m_resourceLoader->LoadString(IDS_GENERAL_TOTALFILESIZE);
				TCHAR szSize[64] = L"";
				StringCchPrintf(szSize, std::size(szSize), _T("%s: %s"), sizeText.c_str(),
					FormatSizeString(fileSize.QuadPart).c_str());
				m_view->BufferText(std::wstring(L"\x01") + szSize);
			}

			// Custom: text file preview for .txt, .md, .csv (and similar plain-text files).
			if (!WI_IsFlagSet(wfd.dwFileAttributes, FILE_ATTRIBUTE_DIRECTORY))
			{
				std::wstring ext = fullItemName;
				auto dot = ext.find_last_of(L'.');
				if (dot != std::wstring::npos)
				{
					ext = ext.substr(dot + 1);
				}

				if (_wcsicmp(ext.c_str(), L"txt") == 0 ||
					_wcsicmp(ext.c_str(), L"md") == 0 ||
					_wcsicmp(ext.c_str(), L"csv") == 0 ||
					_wcsicmp(ext.c_str(), L"log") == 0 ||
					_wcsicmp(ext.c_str(), L"ini") == 0)
				{
					std::wstring previewText;
					constexpr size_t MAX_PREVIEW_CHARS = 2000;

					FILE *file = nullptr;
					_wfopen_s(&file, fullItemName.c_str(), L"r, ccs=UTF-8");

					if (!file)
					{
						_wfopen_s(&file, fullItemName.c_str(), L"r");
					}

					if (file)
					{
						std::vector<char> buffer(MAX_PREVIEW_CHARS + 1);
						size_t bytesRead = fread(buffer.data(), 1, MAX_PREVIEW_CHARS, file);
						buffer[bytesRead] = '\0';
						fclose(file);

						// Convert to wide string.
						int wideLen = MultiByteToWideChar(CP_UTF8, 0, buffer.data(),
							static_cast<int>(bytesRead), nullptr, 0);
						if (wideLen > 0)
						{
							previewText.resize(wideLen);
							MultiByteToWideChar(CP_UTF8, 0, buffer.data(),
								static_cast<int>(bytesRead), previewText.data(), wideLen);
						}
					}

					if (!previewText.empty())
					{
						// Split into lines and cap the number of lines shown.
						std::wstring line;
						std::wstringstream ss(previewText);
						int lineCount = 0;
						constexpr int MAX_PREVIEW_LINES = 40;

						while (std::getline(ss, line) && lineCount < MAX_PREVIEW_LINES)
						{
							if (!line.empty() && line.back() == L'\r')
							{
								line.pop_back();
							}
							m_view->BufferText(line.c_str());
							lineCount++;
						}

						if (lineCount >= MAX_PREVIEW_LINES)
						{
							m_view->BufferText(L"...");
						}
					}
					else
					{
						m_view->BufferText(L"(empty or unreadable file)");
					}
				}
			}

			/* Only attempt to show file previews for files (not folders). Also, only
			attempt to show a preview if the display window is actually active. */
			if (((dwAttributes & FILE_ATTRIBUTE_DIRECTORY) != FILE_ATTRIBUTE_DIRECTORY)
				&& m_config->showFilePreviews && m_config->showDisplayWindow.get())
			{
				m_view->SetThumbnail(fullItemName);
			}
			else
			{
				m_view->ClearThumbnail();
			}
		}
		else
		{
			if (PathIsRoot(fullItemName.c_str()))
			{
				TCHAR szMsg[64];
				ULARGE_INTEGER ulTotalNumberOfBytes;
				ULARGE_INTEGER ulTotalNumberOfFreeBytes;
				BOOL bRet = GetDiskFreeSpaceEx(fullItemName.c_str(), nullptr, &ulTotalNumberOfBytes,
					&ulTotalNumberOfFreeBytes);

				if (bRet)
				{
					auto sizeText = FormatSizeString(ulTotalNumberOfFreeBytes.QuadPart);
					auto freeSpaceTemplate =
						m_resourceLoader->LoadString(IDS_GENERAL_DISPLAY_WINDOW_FREE_SPACE);
					StringCchPrintf(szMsg, std::size(szMsg), freeSpaceTemplate.c_str(),
						sizeText.c_str());
					m_view->BufferText(szMsg);

					sizeText = FormatSizeString(ulTotalNumberOfBytes.QuadPart);
					auto totalSizeTemplate =
						m_resourceLoader->LoadString(IDS_GENERAL_DISPLAY_WINDOW_TOTAL_SIZE);
					StringCchPrintf(szMsg, std::size(szMsg), totalSizeTemplate.c_str(),
						sizeText.c_str());
					m_view->BufferText(szMsg);
				}

				TCHAR szFileSystem[MAX_PATH + 1];
				bRet = GetVolumeInformation(fullItemName.c_str(), nullptr, 0, nullptr, nullptr,
					nullptr, szFileSystem, std::size(szFileSystem));

				if (bRet)
				{
					auto fileSystemTemplate =
						m_resourceLoader->LoadString(IDS_GENERAL_DISPLAY_WINDOW_FILE_SYSTEM);
					StringCchPrintf(szMsg, std::size(szMsg), fileSystemTemplate.c_str(),
						szFileSystem);
					m_view->BufferText(szMsg);
				}
			}
		}
	}
}

void DisplayWindow::UpdateViewForMultipleFiles(const ShellBrowserImpl *shellBrowser)
{
	TCHAR szNumSelected[64] = L"";
	TCHAR szTotalSize[64] = L"";
	int nSelected;

	m_view->ClearThumbnail();

	nSelected = shellBrowser->GetNumSelected();

	auto multipleItemsText = m_resourceLoader->LoadString(IDS_GENERAL_SELECTED_MULTIPLE_ITEMS);
	StringCchPrintf(szNumSelected, std::size(szNumSelected), _T("%d %s"), nSelected,
		multipleItemsText.c_str());

	m_view->BufferText(std::wstring(L"\x01") + szNumSelected);

	if (!shellBrowser->InVirtualFolder())
	{
		// Custom: the selected folders are counted too (Everything). The folder sizes are looked up
		// in the background; the line is brought up to date when the result arrives (at most 25
		// folders at a time, so the lookup stays quick).
		auto folderPaths = shellBrowser->GetSelectedFolderPaths();

		uint64_t fileOnlySize = shellBrowser->GetSelectionSize();
		auto displayFormat = m_config->globalFolderSettings.forceSize
			? m_config->globalFolderSettings.sizeDisplayFormat
			: SizeDisplayFormat::None;
		auto sizeText = m_resourceLoader->LoadString(IDS_GENERAL_TOTALFILESIZE);

		if (folderPaths.empty())
		{
			auto selectionSizeText = FormatSizeString(fileOnlySize, displayFormat);
			StringCchPrintf(szTotalSize, std::size(szTotalSize), _T("%s: %s"), sizeText.c_str(),
				selectionSizeText.c_str());
		}
		else
		{
			StringCchPrintf(szTotalSize, std::size(szTotalSize), _T("%s: %s"), sizeText.c_str(),
				L"...");
			MaybeRequestFolderSize(folderPaths, fileOnlySize, true);
		}
	}

	m_view->BufferText(std::wstring(L"\x01") + szTotalSize);
}

// Custom: asks the worker thread for the size of these folders. The result is only used if the
// preview (and the text length) is still the same when it comes back.
void DisplayWindow::MaybeRequestFolderSize(const std::vector<std::wstring> &paths, uint64_t baseSize,
	bool totalSizeLine)
{
	if (paths.empty() || !m_sizeThread || !m_sizeState)
	{
		return;
	}

	// The text as it is right now is the base the size line is added to; if the preview changes
	// before the result arrives (a different item, or more lines such as image details), the result
	// is dropped instead of being placed in a spot it doesn't belong to.
	FolderSizeRequest request;
	request.token = ++m_sizeToken;
	request.generation = m_view->GetBufferGeneration();
	request.expectedLineCount = m_view->GetBufferLineCount();
	request.baseSize = baseSize;
	request.totalSizeLine = totalSizeLine;
	request.paths = paths;

	// Custom: the signature is what the result is matched against later. Using the folders instead of
	// the token means a repaint for the same selection can no longer throw away a size that has just
	// been calculated (which is what made a big OneDrive folder stay on "not indexed": the third
	// request invalidated the two finished ones).
	for (const auto &path : paths)
	{
		request.pathSignature += path;
		request.pathSignature += L'|';
	}

	m_sizeSignature = request.pathSignature;

	{
		std::lock_guard<std::mutex> lock(m_sizeState->mutex);

		// Custom: the same folders are already queued or being counted - keep that one instead of
		// starting the (slow) count again from zero.
		bool alreadyPending = m_sizeState->inFlightSignature == request.pathSignature;

		if (!alreadyPending)
		{
			alreadyPending = !m_sizeState->requests.empty()
				&& m_sizeState->requests.back().pathSignature == request.pathSignature;
		}

		if (alreadyPending)
		{
			return;
		}

		// Only the newest request matters: an outdated one would just waste an Everything query.
		m_sizeState->requests.clear();
		m_sizeState->requests.push_back(request);
	}

	m_sizeState->condition.notify_one();
}

// Custom: called on the UI thread (the worker posted WM_FOLDER_SIZES_READY) to put the finished
// sizes into the preview.
void DisplayWindow::ApplyReadyFolderSizes()
{
	std::vector<FolderSizeResult> results;

	{
		std::lock_guard<std::mutex> lock(m_sizeState->mutex);
		results.swap(m_sizeState->results);
	}

	for (const auto &result : results)
	{
		// Custom: a result is applied when the preview still shows the same folders. The token and the
		// buffer generation are deliberately not used: a repaint for the same selection used to bump
		// them and throw away a size that had just been counted (that was why a big OneDrive folder
		// stayed on "not indexed" forever).
		if (result.pathSignature != m_sizeSignature)
		{
			// Custom (diagnostics): a dropped result is the other way a size can go missing.
			WriteSizeLog(L"DROPPED signature=\"" + result.pathSignature + L"\" current=\""
				+ m_sizeSignature + L"\" failed=" + std::to_wstring(result.failed) + L" "
				+ result.diagnostic);
			continue;
		}

		auto displayFormat = m_config->globalFolderSettings.forceSize
			? m_config->globalFolderSettings.sizeDisplayFormat
			: SizeDisplayFormat::None;

		// Custom: a folder that couldn't be added up shows the reason (a junction whose target isn't
		// indexed says "not indexed" instead of a number).
		std::wstring sizeText;

		if (result.failed)
		{
			sizeText = EverythingClient::StatusText(
				static_cast<EverythingClient::Status>(result.failureStatus));
		}
		else
		{
			sizeText = FormatSizeString(result.size, displayFormat);
		}

		if (result.totalSizeLine)
		{
			// Multiple selection: the "Total size: ..." line is the last one and is replaced. The
			// buffer has to be one line longer, because the placeholder was added after the request
			// was made.
			auto totalLabel = m_resourceLoader->LoadString(IDS_GENERAL_TOTALFILESIZE);
			TCHAR szLine[64] = L"";
			StringCchPrintf(szLine, std::size(szLine), _T("%s: %s"), totalLabel.c_str(),
				sizeText.c_str());
			m_view->ReplaceTextIfBufferSize(result.expectedLineCount + 1,
				result.expectedLineCount, std::wstring(L"\x01") + szLine);
			// Custom: one size per preview. Clearing this also stops a second (still running) result
			// from adding the same line twice; the next repaint sets it again.
			m_sizeSignature.clear();
			continue;
		}

		m_view->AppendTextIfBufferSize(result.expectedLineCount,
			std::wstring(L"\x01") + L"Total size: " + sizeText);
		m_sizeSignature.clear();
	}
}

void DisplayWindow::OnFolderSizesReady()
{
	ApplyReadyFolderSizes();
}

void DisplayWindow::OnThumbnailImageClicked(const std::wstring &filePath)
{
	m_browser->OpenFileItem(filePath, L"");
}

void DisplayWindow::OnShowIconContextMenu(const POINT &ptScreen)
{
	ShellItemContextMenu::Flags flags = ShellItemContextMenu::Flags::None;

	if (IsKeyDown(VK_SHIFT))
	{
		WI_SetFlag(flags, ShellItemContextMenu::Flags::ExtendedVerbs);
	}

	ShowShellContextMenuForItem(m_browser->GetActiveShellBrowser()->GetDirectory(),
		m_view->GetHWND(), ptScreen, flags, m_browser, m_acceleratorManager, m_resourceLoader);
}

void DisplayWindow::OnShowBackgroundContextMenu(const POINT &ptScreen)
{
	PopupMenuView popupMenu(m_view->GetHWND(), m_browser);
	DisplayWindowContextMenu contextMenu(&popupMenu, m_acceleratorManager, m_browser, m_config,
		m_resourceLoader);
	popupMenu.Show(ptScreen);
}
