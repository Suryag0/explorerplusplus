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
#include <algorithm>
#include <climits>
#include <cwctype>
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

	// Custom: the whole filter pass happens without a redraw. Deleting an item from a list view
	// repaints everything around it, so a folder of a few hundred items used to repaint hundreds of
	// times while typing. Now the list is redrawn once, at the end.
	SendMessage(m_listView, WM_SETREDRAW, FALSE, 0);

	// Custom: only the items that are on screen can be removed (the hidden ones are not in the list
	// view at all), so the loop runs over the visible list only.
	bool removedAny = false;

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
				removedAny = true;
			}
		}
	}

	SendMessage(m_listView, WM_SETREDRAW, TRUE, 0);

	if (removedAny)
	{
		// One invalidation for the whole pass (the old per-item erase made the redraw flicker).
		InvalidateRect(m_listView, nullptr, FALSE);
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

	// Custom: totalDirSize is unsigned, so a mismatch (for example a batch of removals after an
	// earlier failed insert) must not wrap around to a huge number.
	if (m_directoryState.totalDirSize >= ulFileSize.QuadPart)
	{
		m_directoryState.totalDirSize -= ulFileSize.QuadPart;
	}
	else
	{
		m_directoryState.totalDirSize = 0;
	}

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

	// Custom: the characters are collected and the list is filtered once, shortly after the last
	// key press. Filtering on every single keystroke made typing feel laggy in big folders.
	m_typeFilterBuffer += character;
	KillTimer(m_listView, TIMER_TYPE_FILTER);
	SetTimer(m_listView, TIMER_TYPE_FILTER, TYPE_FILTER_DELAY_MS, nullptr);
	return true;
}

// Custom: the debounce timer fired: apply everything that was typed.
void ShellBrowserImpl::FlushTypeFilterBuffer()
{
	KillTimer(m_listView, TIMER_TYPE_FILTER);

	if (m_typeFilterBuffer.empty())
	{
		return;
	}

	std::wstring filter = m_typeFilter + m_typeFilterBuffer;
	m_typeFilterBuffer.clear();
	SetTypeFilter(filter);
}

void ShellBrowserImpl::SetTypeFilter(const std::wstring &filter)
{
	if (filter == m_typeFilter)
	{
		return;
	}

	// Custom speed-up: when the new filter is the old one with characters added ("pd" -> "pdf"),
	// every item that is already hidden still fails the new filter. So nothing has to be restored
	// and re-inserted: only the items that are on screen now need to be checked. Before this, each
	// keystroke restored every hidden item into the list view and filtered the whole list again,
	// which is what made typing a filter slow in big folders.
	bool isNarrowing = !m_typeFilter.empty() && filter.size() > m_typeFilter.size()
		&& filter.compare(0, m_typeFilter.size(), m_typeFilter) == 0;

	// Custom selection rule: the items that are selected stay selected (if they are still shown).
	auto previousSelection = GetSelectedItemPidls();

	// The lower-cased form is made once here (see MatchesTypeFilter).
	auto setFilter = [this](const std::wstring &newFilter)
	{
		m_typeFilter = newFilter;
		m_typeFilterLower = newFilter;
		std::transform(m_typeFilterLower.begin(), m_typeFilterLower.end(),
			m_typeFilterLower.begin(), [](wchar_t c) { return static_cast<wchar_t>(::towlower(c)); });
	};

	if (isNarrowing)
	{
		// The dialog filter (Options > Filter) is untouched here, so the restore-then-filter dance
		// below isn't needed at all.
		setFilter(filter);
		RemoveFilteredItems();
	}
	else
	{
		// All hidden items have to be restored first, without any filter being active (restoring an
		// item checks the active filters, which would hide it again).
		bool dialogFilterWasEnabled = m_folderSettings.filterEnabled;
		m_folderSettings.filterEnabled = false;
		m_typeFilter.clear();
		m_typeFilterLower.clear();

		UnfilterAllItems();

		m_folderSettings.filterEnabled = dialogFilterWasEnabled;
		setFilter(filter);

		UpdateFiltering();
	}

	RestoreSelectionAfterFilter(previousSelection);

	// Custom: FALSE (no background erase). With TRUE the list view erased and repainted the whole
	// client area after every filter step, which is what still made typing feel sluggish.
	InvalidateRect(m_listView, nullptr, FALSE);
}

// Custom selection rule for the type-to-filter: the previously selected items that are still shown
// stay selected. If none of them is shown, the first item (if there is one) gets selected.
void ShellBrowserImpl::RestoreSelectionAfterFilter(
	const std::vector<PidlAbsolute> &previousSelection)
{
	ListViewHelper::SelectAllItems(m_listView, false);

	int firstSelected = INT_MAX;

	for (const auto &pidl : previousSelection)
	{
		auto index = GetItemIndexForPidl(pidl.Raw());

		if (!index)
		{
			continue;
		}

		ListViewHelper::SelectItem(m_listView, *index, true);
		firstSelected = std::min(firstSelected, *index);
	}

	if (firstSelected == INT_MAX && ListView_GetItemCount(m_listView) > 0)
	{
		firstSelected = 0;
		ListViewHelper::SelectItem(m_listView, 0, true);
	}

	if (firstSelected != INT_MAX)
	{
		ListViewHelper::FocusItem(m_listView, firstSelected, true);
		ListView_EnsureVisible(m_listView, firstSelected, FALSE);
	}
}

// Custom selection rule: when a folder is opened, the first item is selected (if nothing else is).
void ShellBrowserImpl::SelectFirstItemIfNothingSelected()
{
	if (ListView_GetSelectedCount(m_listView) > 0 || ListView_GetItemCount(m_listView) == 0)
	{
		return;
	}

	ListViewHelper::SelectItem(m_listView, 0, true);
	ListViewHelper::FocusItem(m_listView, 0, true);
}

// Space separated words. Every word has to match:
// - ".pdf" (a word starting with a dot): the file extension must be exactly "pdf".
// - anything else: the word must appear somewhere in the name (any order).
// Matching is case insensitive. Extra spaces at the start/end/middle are ignored.
bool ShellBrowserImpl::MatchesTypeFilter(const std::wstring &name) const
{
	// Custom: lower-cased in one pass; the filter half is prepared once in SetTypeFilter instead of
	// being lower-cased again for every item of the folder.
	std::wstring lowerName = name;
	std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(),
		[](wchar_t c) { return static_cast<wchar_t>(::towlower(c)); });

	std::wstring extension;
	auto dotPosition = lowerName.find_last_of(L'.');

	if (dotPosition != std::wstring::npos)
	{
		extension = lowerName.substr(dotPosition + 1);
	}

	// m_typeFilterLower is kept in step with m_typeFilter (see SetTypeFilter).
	const std::wstring &lowerFilter = m_typeFilterLower;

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
