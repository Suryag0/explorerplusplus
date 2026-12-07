// Copyright (C) Explorer++ Project
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE in the top level directory

#include "stdafx.h"
#include "ShellBrowserImpl.h"
#include "AppServices.h"
#include "FilterDialog.h"
#include "MainResource.h"
#include "ShellBrowserEvents.h"
#include "../Helper/Helper.h"
#include "../Helper/ListViewHelper.h"

std::wstring ShellBrowserImpl::GetFilterText() const
{
	return m_folderSettings.filter;
}

void ShellBrowserImpl::SetFilterText(const std::wstring &filter)
{
	if (filter == m_folderSettings.filter)
	{
		return;
	}

	m_folderSettings.filter = filter;

	if (m_folderSettings.filterEnabled)
	{
		UnfilterAllItems();
		UpdateFiltering();
	}
}

bool ShellBrowserImpl::IsFilterCaseSensitive() const
{
	return m_folderSettings.filterCaseSensitive;
}

void ShellBrowserImpl::SetFilterCaseSensitive(bool caseSensitive)
{
	if (caseSensitive == m_folderSettings.filterCaseSensitive)
	{
		return;
	}

	m_folderSettings.filterCaseSensitive = caseSensitive;

	if (m_folderSettings.filterEnabled)
	{
		UnfilterAllItems();
		UpdateFiltering();
	}
}

bool ShellBrowserImpl::IsFilterEnabled() const
{
	return m_folderSettings.filterEnabled;
}

void ShellBrowserImpl::SetFilterEnabled(bool enabled)
{
	if (enabled == m_folderSettings.filterEnabled)
	{
		return;
	}

	m_folderSettings.filterEnabled = enabled;

	UpdateFiltering();
}

void ShellBrowserImpl::UpdateFiltering()
{
	if (m_folderSettings.filterEnabled || !m_typeFilter.empty())
	{
		RemoveFilteredItems();
	}
	else
	{
		UnfilterAllItems();
	}
}

void ShellBrowserImpl::RemoveFilteredItems()
{
	if (!m_folderSettings.filterEnabled && m_typeFilter.empty())
	{
		return;
	}

	int nItems = ListView_GetItemCount(m_listView);

	for (int i = nItems - 1; i >= 0; i--)
	{
		int internalIndex = GetItemInternalIndex(i);

		// Custom: the type-to-filter also filters folders (the old filter only filtered files).
		if (!m_typeFilter.empty()
			|| !((m_itemInfoMap.at(internalIndex).wfd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
				== FILE_ATTRIBUTE_DIRECTORY))
		{
			if (IsFilenameFiltered(m_itemInfoMap.at(internalIndex).displayName.c_str()))
			{
				RemoveFilteredItem(i, internalIndex);
			}
		}
	}

	m_shellBrowserEvents->NotifyItemsChanged(this);
}

void ShellBrowserImpl::RemoveFilteredItem(int iItem, int iItemInternal)
{
	ULARGE_INTEGER ulFileSize;

	const auto &item = m_itemInfoMap.at(iItemInternal);

	if (ListView_GetItemState(m_listView, iItem, LVIS_SELECTED) == LVIS_SELECTED)
	{
		ulFileSize.LowPart = item.wfd.nFileSizeLow;
		ulFileSize.HighPart = item.wfd.nFileSizeHigh;

		m_directoryState.fileSelectionSize -= ulFileSize.QuadPart;
	}

	/* Take the file size of the removed file away from the total
	directory size. */
	ulFileSize.LowPart = item.wfd.nFileSizeLow;
	ulFileSize.HighPart = item.wfd.nFileSizeHigh;

	m_directoryState.totalDirSize -= ulFileSize.QuadPart;

	/* Remove the item from the m_hListView. */
	ListView_DeleteItem(m_listView, iItem);

	m_directoryState.numItems--;

	assert(m_directoryState.filteredItemsList.count(iItemInternal) == 0);
	m_directoryState.filteredItemsList.insert(iItemInternal);
}

BOOL ShellBrowserImpl::IsFilenameFiltered(const TCHAR *FileName) const
{
	if (!m_typeFilter.empty())
	{
		return MatchesTypeFilter(FileName) ? FALSE : TRUE;
	}

	if (CheckWildcardMatch(m_folderSettings.filter.c_str(), FileName,
			m_folderSettings.filterCaseSensitive))
	{
		return FALSE;
	}

	return TRUE;
}

void ShellBrowserImpl::UnfilterAllItems()
{
	for (int internalIndex : m_directoryState.filteredItemsList)
	{
		RestoreFilteredItem(internalIndex);
	}

	m_directoryState.filteredItemsList.clear();
	m_shellBrowserEvents->NotifyItemsChanged(this);
}

void ShellBrowserImpl::UnfilterItem(int internalIndex)
{
	assert(m_directoryState.filteredItemsList.count(internalIndex) == 1);

	RestoreFilteredItem(internalIndex);
	m_directoryState.filteredItemsList.erase(internalIndex);
	m_shellBrowserEvents->NotifyItemsChanged(this);
}

void ShellBrowserImpl::RestoreFilteredItem(int internalIndex)
{
	int sortedPosition = DetermineItemSortedPosition(internalIndex);

	AwaitingAdd_t awaitingAdd;
	awaitingAdd.iItem = sortedPosition;
	awaitingAdd.bPosition = TRUE;
	awaitingAdd.iAfter = sortedPosition - 1;
	awaitingAdd.iItemInternal = internalIndex;
	m_directoryState.awaitingAddList.push_back(awaitingAdd);

	InsertAwaitingItems();
}

bool ShellBrowserImpl::OnListViewChar(wchar_t character)
{
	if (IsKeyDown(VK_CONTROL) || IsKeyDown(VK_MENU))
	{
		return false;
	}

	// Control characters (backspace, escape, enter, tab etc.) are handled elsewhere.
	if (character < 32 || character == 127)
	{
		return false;
	}

	// A leading space isn't part of a filter (it keeps the normal space behavior).
	if (character == L' ' && m_typeFilter.empty())
	{
		return false;
	}

	SetTypeFilter(m_typeFilter + character);
	return true;
}

void ShellBrowserImpl::SetTypeFilter(const std::wstring &filter)
{
	if (filter == m_typeFilter)
	{
		return;
	}

	// All hidden items have to be restored first, without any filter being active (restoring an
	// item checks the active filters, which would hide it again).
	bool dialogFilterWasEnabled = m_folderSettings.filterEnabled;
	m_folderSettings.filterEnabled = false;
	m_typeFilter.clear();

	UnfilterAllItems();

	m_folderSettings.filterEnabled = dialogFilterWasEnabled;
	m_typeFilter = filter;

	UpdateFiltering();

	InvalidateRect(m_listView, nullptr, TRUE);
}

// Space separated words. Every word has to match:
// - ".pdf" (a word starting with a dot): the file extension must be exactly "pdf".
// - anything else: the word must appear somewhere in the name (any order).
// Matching is case insensitive. Extra spaces at the start/end/middle are ignored.
bool ShellBrowserImpl::MatchesTypeFilter(const std::wstring &name) const
{
	std::wstring lowerName = name;
	CharLowerBuffW(lowerName.data(), static_cast<DWORD>(lowerName.size()));

	std::wstring extension;
	auto dotPosition = lowerName.find_last_of(L'.');

	if (dotPosition != std::wstring::npos)
	{
		extension = lowerName.substr(dotPosition + 1);
	}

	std::wstring lowerFilter = m_typeFilter;
	CharLowerBuffW(lowerFilter.data(), static_cast<DWORD>(lowerFilter.size()));

	size_t position = 0;

	while (position < lowerFilter.size())
	{
		while (position < lowerFilter.size() && lowerFilter[position] == L' ')
		{
			position++;
		}

		if (position >= lowerFilter.size())
		{
			break;
		}

		size_t end = lowerFilter.find(L' ', position);

		if (end == std::wstring::npos)
		{
			end = lowerFilter.size();
		}

		std::wstring word = lowerFilter.substr(position, end - position);
		position = end;

		if (word.size() > 1 && word[0] == L'.')
		{
			if (extension != word.substr(1))
			{
				return false;
			}
		}
		else if (lowerName.find(word) == std::wstring::npos)
		{
			return false;
		}
	}

	return true;
}

void ShellBrowserImpl::EditFilterSettings()
{
	auto *filterDialog = FilterDialog::Create(m_resourceLoader, m_owner, this);
	filterDialog->ShowModalDialog();
}
