// Copyright (C) Explorer++ Project
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE in the top level directory

#pragma once

#include "DisplayWindowViewDelegate.h"
#include <boost/signals2.hpp>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <memory>
#include <vector>

class AcceleratorManager;
class AppServices;
class BrowserWindow;
struct Config;
class DisplayWindowView;
class IconFetcher;
class ResourceLoader;
class ShellBrowser;
class ShellBrowserImpl;

class DisplayWindow : private DisplayWindowViewDelegate
{
public:
	DisplayWindow(DisplayWindowView *view, BrowserWindow *browser, AppServices *appServices);
	~DisplayWindow();

	// Custom: the data shared with the folder-size worker thread (public so the thread procedure can
	// use it without reaching into DisplayWindow).
	struct FolderSizeRequest
	{
		uint64_t token = 0;
		UINT generation = 0;
		size_t expectedLineCount = 0;
		// Already known size that the folder sizes are added to (the selected files).
		uint64_t baseSize = 0;
		// True for the "Total size" line of a multiple selection (replaces the line), false for the
		// "Folder size" line (added at the end).
		bool totalSizeLine = false;
		std::vector<std::wstring> paths;
		// Custom: identifies these folders, and is copied into the result so the UI thread can tell
		// whether it is still showing the same folders when the size arrives.
		std::wstring pathSignature;
	};

	struct FolderSizeResult
	{
		uint64_t token = 0;
		UINT generation = 0;
		size_t expectedLineCount = 0;
		bool totalSizeLine = false;
		uint64_t size = 0;
		// Custom: a folder that couldn't be added up shows the reason instead of a number (for
		// example a junction whose target isn't indexed).
		bool failed = false;
		int failureStatus = 0;
		// Custom: identifies the folders this result belongs to. A result is only applied when the
		// preview is still asking for the same folders, so a second update for the same selection can
		// no longer throw the size away.
		std::wstring pathSignature;
		// Custom (diagnostics): why the size could not be produced, and the Win32 error of the walk.
		// Written to folder_size_log.txt so a folder that shows "not indexed" can be explained
		// instead of guessed at.
		std::wstring diagnostic;
	};

	struct FolderSizeState
	{
		std::mutex mutex;
		std::condition_variable condition;
		bool stop = false;
		// Window that is told when a result is ready (cleared when the window goes away).
		HWND notifyWindow = nullptr;
		std::deque<FolderSizeRequest> requests;
		std::vector<FolderSizeResult> results;
		// Custom: the folders the worker is counting right now. Asking for the same folders again
		// while that is running would only restart the (slow) walk.
		std::wstring inFlightSignature;
	};

private:
	void UpdateView();
	void UpdateViewForZeroFiles(const ShellBrowser *shellBrowser);
	void UpdateViewForOneFile(const ShellBrowserImpl *shellBrowser);
	void UpdateViewForMultipleFiles(const ShellBrowserImpl *shellBrowser);

	// Custom: a folder size is looked up on a worker thread (the Everything query blocks). The
	// finished result is only used when the text is still the same length as when the lookup was
	// started, so the size line always lands in the right place.
	//
	// The worker state is shared, so the thread never touches this object directly (the window can
	// be destroyed while a lookup is still running).
	void MaybeRequestFolderSize(const std::vector<std::wstring> &paths, uint64_t baseSize = 0,
		bool totalSizeLine = false);
	void ApplyReadyFolderSizes();

	// DisplayWindowViewDelegate
	void OnThumbnailImageClicked(const std::wstring &filePath) override;
	void OnShowIconContextMenu(const POINT &ptScreen) override;
	void OnShowBackgroundContextMenu(const POINT &ptScreen) override;
	void OnFolderSizesReady() override;

	DisplayWindowView *const m_view;
	BrowserWindow *const m_browser;
	IconFetcher *const m_iconFetcher;
	Config *const m_config;
	const AcceleratorManager *const m_acceleratorManager;
	const ResourceLoader *const m_resourceLoader;
	std::vector<boost::signals2::scoped_connection> m_connections;

	// Custom folder-size worker (one thread, woken up by a request).
	std::shared_ptr<FolderSizeState> m_sizeState;
	HANDLE m_sizeThread = nullptr;
	DWORD m_sizeThreadId = 0;
	uint64_t m_sizeToken = 0;
	// Custom: the folders the preview is currently showing the size for. A finished size is only
	// applied when this still matches, so a repaint of the same selection can't discard it.
	std::wstring m_sizeSignature;
};
