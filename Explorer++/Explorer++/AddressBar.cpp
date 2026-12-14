// Copyright (C) Explorer++ Project
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE in the top level directory

#include "stdafx.h"
#include "AddressBar.h"
#include "AddressBarAutoHide.h"
#include "BrowserWindow.h"
#include "Config.h"
#include "IconFetcher.h"
#include "NavigationHelper.h"
#include "RuntimeHelper.h"
#include "ShellBrowser/NavigateParams.h"
#include "ShellBrowser/NavigationEvents.h"
#include "ShellBrowser/ShellBrowser.h"
#include "ShellBrowser/ShellBrowserEvents.h"
#include "ShellBrowser/ShellNavigationController.h"
#include "Tab.h"
#include "TabEvents.h"
#include "TestHelper.h"
#include "Toast.h"
#include "../Helper/DragDropHelper.h"
#include "../Helper/Helper.h"
#include "../Helper/ShellHelper.h"
#include <glog/logging.h>
#include <wil/common.h>
#include <filesystem>

AddressBar::AddressBar(AddressBarView *view, BrowserWindow *browser, TabEvents *tabEvents,
	ShellBrowserEvents *shellBrowserEvents, NavigationEvents *navigationEvents,
	const Runtime *runtime, IconFetcher *iconFetcher, Config *config) :
	m_view(view),
	m_browser(browser),
	m_runtime(runtime),
	m_iconFetcher(iconFetcher),
	m_config(config),
	m_commandTarget(browser->GetCommandTargetManager(), this),
	m_weakPtrFactory(this)
{
	Initialize(tabEvents, shellBrowserEvents, navigationEvents);
}

AddressBar::~AddressBar()
{
	// Custom: these callbacks point to this object.
	AddressBarAutoHide::GotFocusCallback() = nullptr;
	AddressBarAutoHide::LostFocusCallback() = nullptr;
}

void AddressBar::Initialize(TabEvents *tabEvents, ShellBrowserEvents *shellBrowserEvents,
	NavigationEvents *navigationEvents)
{
	m_view->SetDelegate(this);
	m_view->EnableDropTarget(this);

	m_connections.push_back(tabEvents->AddSelectedObserver(
		std::bind_front(&AddressBar::OnTabSelected, this), TabEventScope::ForBrowser(*m_browser)));

	m_connections.push_back(shellBrowserEvents->AddDirectoryPropertiesChangedObserver(
		std::bind_front(&AddressBar::OnDirectoryPropertiesChanged, this),
		ShellBrowserEventScope::ForActiveShellBrowser(*m_browser)));

	m_connections.push_back(navigationEvents->AddCommittedObserver(
		std::bind_front(&AddressBar::OnNavigationCommitted, this),
		NavigationEventScope::ForActiveShellBrowser(*m_browser)));

	// Custom: breadcrumb (clickable path) on top of the text box. The text box (all text selected)
	// comes back with Ctrl+L / Alt+D, with a click on the empty part of the breadcrumb, or with the
	// drop-down; the breadcrumb returns when the text box loses the focus.
	m_breadcrumb = std::make_unique<Breadcrumb>(
		m_view->GetHWND(),
		[this](const std::wstring &path, bool newTab)
		{
			if (newTab)
			{
				m_browser->OpenItem(path, OpenFolderDisposition::ForegroundTab);
			}
			else
			{
				NavigateCurrentTab(path, L"");
			}

			m_browser->FocusActiveTab();
		},
		[this] { m_view->RequestEdit(); });

	AddressBarAutoHide::GotFocusCallback() = [this] { m_breadcrumb->SetShown(false); };
	AddressBarAutoHide::LostFocusCallback() = [this]
	{
		// Custom: the text is only put back when the user actually changed it, and never while the
		// focus is on its way to somewhere inside the app (that used to wipe a pasted path before it
		// could be used). Without this the address bar looked like it "flashed" and ignored the text.
		if (m_view->IsTextModified())
		{
			m_view->RevertText();
			m_view->ResetModifiedState();
		}

		m_breadcrumb->SetShown(true);
	};

	// Custom: the "Show breadcrumbs in the address bar" option (Appearance page).
	if (m_config)
	{
		m_breadcrumb->SetEnabled(m_config->showBreadcrumbs.get());

		m_connections.push_back(m_config->showBreadcrumbs.addObserver(
			[this](bool enabled) { m_breadcrumb->SetEnabled(enabled); }));
	}
}

// Custom: opens the folder in the current tab (the file is selected if given and it exists).
void AddressBar::NavigateCurrentTab(const std::wstring &folderPath, const std::wstring &fileToSelect)
{
	PidlAbsolute folderPidl;

	if (FAILED(SHParseDisplayName(folderPath.c_str(), nullptr, PidlOutParam(folderPidl), 0, nullptr)))
	{
		return;
	}

	auto navigateParams = NavigateParams::Normal(folderPidl.Raw());

	if (!fileToSelect.empty())
	{
		PidlAbsolute filePidl;

		if (SUCCEEDED(SHParseDisplayName(fileToSelect.c_str(), nullptr, PidlOutParam(filePidl), 0,
				nullptr)))
		{
			navigateParams.itemsToSelect = { filePidl };
		}
	}

	m_browser->GetActiveShellBrowser()->GetNavigationController()->Navigate(navigateParams);
}

AddressBarView *AddressBar::GetView()
{
	return m_view;
}

bool AddressBar::OnKeyPressed(UINT key)
{
	switch (key)
	{
	case VK_RETURN:
		OnEnterPressed();
		return true;

	case VK_ESCAPE:
		OnEscapePressed();
		return true;
	}

	return false;
}

void AddressBar::OnEnterPressed()
{
	std::wstring path = m_view->GetText();

	const auto *shellBrowser = m_browser->GetActiveShellBrowser();
	std::wstring currentDirectory = shellBrowser->GetDirectoryPath();

	// When entering a path in the address bar in Windows Explorer, environment variables will be
	// expanded. The behavior here is designed to match that.
	// Note that this does result in potential ambiguity. '%' is a valid character in a filename.
	// That means, for example, it's valid to have a file or folder called %windir%. In cases like
	// that, entering the text %windir% would be ambiguous - the path could refer either to the
	// file/folder or environment variable. Explorer treats it as an environment variable, which is
	// also the behavior here.
	// Additionally, it appears that Explorer doesn't normalize "." in paths (though ".." is
	// normalized). For example, entering "c:\windows\.\" results in an error. Whereas here, the
	// path is normalized before navigation, meaning entering "c:\windows\.\" will result in a
	// navigation to "c:\windows". That also means that entering the relative path ".\" works as
	// expected.
	auto absolutePath = TransformUserEnteredPathToAbsolutePathAndNormalize(path, currentDirectory,
		EnvVarsExpansion::Expand);

	if (!absolutePath)
	{
		// TODO: Should possibly display an error here (perhaps in the status bar).
		return;
	}

	/* TODO: Could keep text user has entered and only revert if navigation fails. */
	// Whether a file or folder is being opened, the address bar text should be reverted to the
	// original text. If the item being opened is a folder, the text will be updated once the
	// navigation commits.
	// Note that if the above call to TransformUserEnteredPathToAbsolutePathAndNormalize() fails,
	// the text won't be reverted. That gives the user the chance to update the text and try again.
	m_view->RevertText();

	// Custom: a path to a file opens the folder that contains the file. The file isn't opened; it is
	// selected in the folder (if the folder opens in the current tab).
	std::wstring pathToOpen = *absolutePath;
	std::wstring fileToSelect;
	DWORD attributes = GetFileAttributesW(pathToOpen.c_str());

	if (attributes != INVALID_FILE_ATTRIBUTES && WI_IsFlagClear(attributes, FILE_ATTRIBUTE_DIRECTORY))
	{
		std::filesystem::path parentPath = std::filesystem::path(pathToOpen).parent_path();

		if (!parentPath.empty())
		{
			fileToSelect = pathToOpen;
			pathToOpen = parentPath.wstring();
		}
	}

	// Custom: a path that doesn't exist. The closest folder that does exist is opened, and a message
	// says what was missing (for a missing file, the first item of its folder is selected, which
	// is what a normal navigation does).
	if (attributes == INVALID_FILE_ATTRIBUTES && pathToOpen.size() >= 3 && iswalpha(pathToOpen[0])
		&& pathToOpen[1] == L':')
	{
		namespace fs = std::filesystem;
		std::error_code error;
		fs::path typedPath(pathToOpen);
		fs::path existing = typedPath;
		std::wstring missingName;

		while (!existing.empty() && !fs::is_directory(existing, error))
		{
			fs::path parent = existing.parent_path();

			if (parent == existing)
			{
				// Not even the drive exists.
				existing.clear();
				break;
			}

			missingName = existing.filename().wstring();
			existing = parent;
		}

		if (existing.empty())
		{
			Toast::Show(L"Path not found: " + pathToOpen);
			m_browser->FocusActiveTab();
			return;
		}

		bool onlyFileMissing = (existing == typedPath.parent_path() && typedPath.has_extension());

		if (onlyFileMissing)
		{
			Toast::Show(L"File not found: " + pathToOpen);
		}
		else
		{
			Toast::Show(L"Folder \"" + missingName + L"\" not found");
		}

		pathToOpen = existing.wstring();
		fileToSelect.clear();
	}

	auto disposition = DetermineOpenDisposition(false, IsKeyDown(VK_CONTROL), IsKeyDown(VK_SHIFT));
	bool navigated = false;

	if (!fileToSelect.empty() && disposition == OpenFolderDisposition::CurrentTab)
	{
		PidlAbsolute folderPidl;
		PidlAbsolute filePidl;

		if (SUCCEEDED(SHParseDisplayName(pathToOpen.c_str(), nullptr, PidlOutParam(folderPidl), 0,
				nullptr))
			&& SUCCEEDED(SHParseDisplayName(fileToSelect.c_str(), nullptr, PidlOutParam(filePidl),
				0, nullptr)))
		{
			auto navigateParams = NavigateParams::Normal(folderPidl.Raw());
			navigateParams.itemsToSelect = { filePidl };
			m_browser->GetActiveShellBrowser()->GetNavigationController()->Navigate(navigateParams);
			navigated = true;
		}
	}

	if (!navigated)
	{
		m_browser->OpenItem(pathToOpen, disposition);
	}

	m_browser->FocusActiveTab();
}

void AddressBar::OnEscapePressed()
{
	if (m_view->IsTextModified())
	{
		m_view->RevertText();
		m_view->SelectAllText();
	}
	else
	{
		m_browser->FocusActiveTab();
	}
}

void AddressBar::OnBeginDrag()
{
	const auto *shellBrowser = m_browser->GetActiveShellBrowser();
	const auto &pidl = shellBrowser->GetDirectory();
	StartDragForShellItems({ pidl.Raw() }, DROPEFFECT_LINK);
}

void AddressBar::OnFocused()
{
	m_commandTarget.TargetFocused();
}

void AddressBar::OnTabSelected(const Tab &tab, const Tab *optPreviousTab)
{
	UNREFERENCED_PARAMETER(optPreviousTab);

	UpdateTextAndIcon(tab.GetShellBrowser());
}

void AddressBar::OnNavigationCommitted(const NavigationRequest *request)
{
	UpdateTextAndIcon(request->GetShellBrowser());
}

void AddressBar::OnDirectoryPropertiesChanged(const ShellBrowser *shellBrowser)
{
	// Since the directory properties have changed, it's possible that the icon has changed.
	// Therefore, the updated icon should always be retrieved.
	UpdateTextAndIcon(shellBrowser, IconUpdateType::AlwaysFetch);
}

void AddressBar::UpdateTextAndIcon(const ShellBrowser *shellBrowser, IconUpdateType iconUpdateType)
{
	// Resetting this here ensures that any previous icon requests that are still ongoing will be
	// ignored once they complete.
	m_scopedStopSource = std::make_unique<ScopedStopSource>();

	const auto &pidl = shellBrowser->GetDirectory();

	auto cachedIconIndex = m_iconFetcher->MaybeGetCachedIconIndex(pidl.Raw());
	int iconIndex;

	if (cachedIconIndex)
	{
		iconIndex = *cachedIconIndex;
	}
	else
	{
		iconIndex = m_iconFetcher->GetDefaultIconIndex(pidl.Raw());
	}

	if (iconUpdateType == IconUpdateType::AlwaysFetch || !cachedIconIndex)
	{
		RetrieveUpdatedIcon(m_weakPtrFactory.GetWeakPtr(), pidl);
	}

	auto fullPathForDisplay = GetFolderPathForDisplayWithFallback(pidl.Raw());
	m_view->UpdateTextAndIcon(fullPathForDisplay, iconIndex);

	if (m_breadcrumb)
	{
		m_breadcrumb->SetPath(fullPathForDisplay);
	}
}

concurrencpp::null_result AddressBar::RetrieveUpdatedIcon(WeakPtr<AddressBar> weakSelf,
	PidlAbsolute pidl)
{
	auto *runtime = weakSelf->m_runtime;
	auto iconFetcher = weakSelf->m_iconFetcher;
	auto stopToken = weakSelf->m_scopedStopSource->GetToken();

	auto iconInfo = co_await iconFetcher->GetIconIndexAsync(pidl.Raw(), stopToken);

	if (!iconInfo)
	{
		co_return;
	}

	co_await ResumeOnUiThread(runtime);

	if (stopToken.stop_requested() || !weakSelf)
	{
		co_return;
	}

	weakSelf->m_view->UpdateTextAndIcon(std::nullopt, iconInfo->iconIndex);
}

bool AddressBar::IsCommandEnabled(int command) const
{
	UNREFERENCED_PARAMETER(command);

	return false;
}

void AddressBar::ExecuteCommand(int command)
{
	UNREFERENCED_PARAMETER(command);
}

DWORD AddressBar::DragEnter(IDataObject *dataObject, DWORD keyState, POINT pt, DWORD effect)
{
	UNREFERENCED_PARAMETER(keyState);
	UNREFERENCED_PARAMETER(pt);

	CHECK(std::holds_alternative<std::monostate>(m_droppedData));
	m_droppedData = MaybeExtractDropData(dataObject);
	return GetDropEffect(effect);
}

DWORD AddressBar::DragOver(DWORD keyState, POINT pt, DWORD effect)
{
	UNREFERENCED_PARAMETER(keyState);
	UNREFERENCED_PARAMETER(pt);

	return GetDropEffect(effect);
}

void AddressBar::DragLeave()
{
	m_droppedData = {};
}

DWORD AddressBar::Drop(IDataObject *dataObject, DWORD keyState, POINT pt, DWORD effect)
{
	UNREFERENCED_PARAMETER(dataObject);
	UNREFERENCED_PARAMETER(keyState);
	UNREFERENCED_PARAMETER(pt);

	auto dropEffect = GetDropEffect(effect);
	auto droppedData = std::exchange(m_droppedData, DroppedData{});

	if (dropEffect == DROPEFFECT_NONE)
	{
		return DROPEFFECT_NONE;
	}

	if (const auto *pidl = std::get_if<PidlAbsolute>(&droppedData))
	{
		m_browser->OpenItem(pidl->Raw());
	}
	else if (const auto *text = std::get_if<std::wstring>(&droppedData))
	{
		m_view->SetUserText(*text);
		m_view->Focus();
		m_view->SelectAllText();
	}

	return dropEffect;
}

AddressBar::DroppedData AddressBar::MaybeExtractDropData(IDataObject *dataObject)
{
	PidlAbsolute pidl;
	HRESULT hr = MaybeExtractFirstPidlFromDataObject(dataObject, pidl);

	if (SUCCEEDED(hr))
	{
		return pidl;
	}

	std::wstring text;
	hr = GetTextFromDataObject(dataObject, text);

	if (SUCCEEDED(hr))
	{
		return text;
	}

	return {};
}

HRESULT AddressBar::MaybeExtractFirstPidlFromDataObject(IDataObject *dataObject,
	PidlAbsolute &outputPidl)
{
	wil::com_ptr_nothrow<IShellItemArray> shellItems;
	RETURN_IF_FAILED(SHCreateShellItemArrayFromDataObject(dataObject, IID_PPV_ARGS(&shellItems)));

	wil::com_ptr_nothrow<IShellItem> shellItem;
	RETURN_IF_FAILED(shellItems->GetItemAt(0, &shellItem));

	PidlAbsolute pidl;
	RETURN_IF_FAILED(SHGetIDListFromObject(shellItem.get(), PidlOutParam(pidl)));

	outputPidl = std::move(pidl);

	return S_OK;
}

DWORD AddressBar::GetDropEffect(DWORD allowedEffects) const
{
	if (std::holds_alternative<std::monostate>(m_droppedData))
	{
		return DROPEFFECT_NONE;
	}

	if (WI_IsFlagSet(allowedEffects, DROPEFFECT_COPY))
	{
		return DROPEFFECT_COPY;
	}

	if (WI_IsFlagSet(allowedEffects, DROPEFFECT_LINK))
	{
		return DROPEFFECT_LINK;
	}

	return DROPEFFECT_NONE;
}

DWORD AddressBar::SimulateDropForTest(IDataObject *dataObject, DWORD keyState, POINT pt,
	DWORD effect)
{
	CHECK(IsInTest());

	DragEnter(dataObject, keyState, pt, effect);
	return Drop(dataObject, keyState, pt, effect);
}
