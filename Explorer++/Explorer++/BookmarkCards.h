// Custom (Surya fork): the left panel shows bookmark "cards" instead of the folder tree.
// Header-only on purpose (no vcxproj change -> fewer upstream merge conflicts).
//
// Each bookmark folder is a card (a collapsible group). Inside a card are its bookmarks (nested
// bookmark folders are shown indented). Click = open in the current tab, Ctrl+click or middle click
// = open in a new tab. Bookmarks are the normal Explorer++ bookmarks (Bookmarks menu / manager).

#pragma once

#include "AppServices.h"
#include "BrowserWindow.h"
#include "WindowThemeManager.h"
#include "Bookmarks/BookmarkHelper.h"
#include "Bookmarks/BookmarkItem.h"
#include "Bookmarks/BookmarkTree.h"
#include "NavigationHelper.h"
#include <boost/signals2.hpp>
#include <commctrl.h>
#include <windowsx.h>
#include <string>
#include <vector>

class BookmarkCards
{
public:
	// The returned window owns this object (it deletes itself when the window is destroyed).
	static HWND Create(HWND parent, BrowserWindow *browser, AppServices *appServices)
	{
		auto *cards = new BookmarkCards(parent, browser, appServices);
		return cards->m_list;
	}

private:
	BookmarkCards(HWND parent, BrowserWindow *browser, AppServices *appServices) :
		m_browser(browser),
		m_tree(appServices->GetBookmarkTree())
	{
		m_list = CreateWindowExW(0, WC_LISTVIEWW, L"",
			WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | LVS_REPORT | LVS_NOCOLUMNHEADER
				| LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
			0, 0, 100, 100, parent, nullptr, GetModuleHandle(nullptr), nullptr);

		SendMessageW(m_list, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)),
			TRUE);
		ListView_SetExtendedListViewStyle(m_list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);

		LVCOLUMNW column = {};
		column.mask = LVCF_WIDTH;
		column.cx = 200;
		ListView_InsertColumn(m_list, 0, &column);

		appServices->GetWindowThemeManager()->ApplyThemeToWindowAndChildren(m_list);

		SetWindowSubclass(m_list, SubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));

		// Any change to the bookmarks simply rebuilds the cards.
		auto rebuild = [this](auto &&...) { Rebuild(); };
		m_connections.push_back(m_tree->bookmarkItemAddedSignal.AddObserver(rebuild));
		m_connections.push_back(m_tree->bookmarkItemUpdatedSignal.AddObserver(rebuild));
		m_connections.push_back(m_tree->bookmarkItemMovedSignal.AddObserver(rebuild));
		m_connections.push_back(m_tree->bookmarkItemRemovedSignal.AddObserver(rebuild));

		Rebuild();
	}

	static LRESULT CALLBACK SubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
		UINT_PTR id, DWORD_PTR refData)
	{
		auto *self = reinterpret_cast<BookmarkCards *>(refData);

		switch (msg)
		{
		case WM_LBUTTONUP:
		{
			LRESULT result = DefSubclassProc(hwnd, msg, wParam, lParam);
			self->OnClick(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam),
				(GetKeyState(VK_CONTROL) & 0x8000) ? OpenFolderDisposition::ForegroundTab
												   : OpenFolderDisposition::CurrentTab);
			return result;
		}

		case WM_MBUTTONUP:
			self->OnClick(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam),
				OpenFolderDisposition::BackgroundTab);
			return 0;

		case WM_SIZE:
		{
			LRESULT result = DefSubclassProc(hwnd, msg, wParam, lParam);
			self->UpdateColumnWidth();
			return result;
		}

		case WM_NCDESTROY:
		{
			RemoveWindowSubclass(hwnd, SubclassProc, id);
			LRESULT result = DefSubclassProc(hwnd, msg, wParam, lParam);
			delete self;
			return result;
		}
		}

		return DefSubclassProc(hwnd, msg, wParam, lParam);
	}

	void UpdateColumnWidth()
	{
		RECT clientRect;
		GetClientRect(m_list, &clientRect);
		ListView_SetColumnWidth(m_list, 0, clientRect.right - clientRect.left);
	}

	void OnClick(int x, int y, OpenFolderDisposition disposition)
	{
		LVHITTESTINFO hitTest = {};
		hitTest.pt = { x, y };
		ListView_HitTest(m_list, &hitTest);

		if (hitTest.iItem < 0 || !(hitTest.flags & LVHT_ONITEM))
		{
			return;
		}

		LVITEMW item = {};
		item.mask = LVIF_PARAM;
		item.iItem = hitTest.iItem;
		ListView_GetItem(m_list, &item);

		if (item.lParam < 0 || item.lParam >= static_cast<LPARAM>(m_guids.size()))
		{
			return;
		}

		auto *bookmarkItem = m_tree->MaybeGetBookmarkItemById(m_guids[item.lParam]);

		if (bookmarkItem && bookmarkItem->IsBookmark())
		{
			BookmarkHelper::OpenBookmarkItemWithDisposition(bookmarkItem, disposition, m_browser);
		}
	}

	void Rebuild()
	{
		if (m_rebuilding)
		{
			return;
		}

		m_rebuilding = true;

		SendMessageW(m_list, WM_SETREDRAW, FALSE, 0);
		ListView_DeleteAllItems(m_list);
		ListView_RemoveAllGroups(m_list);
		ListView_EnableGroupView(m_list, TRUE);
		m_guids.clear();
		m_nextGroupId = 1;

		const BookmarkItem *permanentFolders[] = { m_tree->GetBookmarksToolbarFolder(),
			m_tree->GetBookmarksMenuFolder(), m_tree->GetOtherBookmarksFolder() };

		for (const BookmarkItem *permanent : permanentFolders)
		{
			// Bookmarks directly inside the permanent folder form one card...
			int groupId = AddGroup(permanent->GetName());
			int numAdded = 0;

			for (const auto &child : permanent->GetChildren())
			{
				if (child->IsBookmark())
				{
					AddBookmark(groupId, child.get(), 0);
					numAdded++;
				}
			}

			// ...and every folder inside it is a card of its own.
			for (const auto &child : permanent->GetChildren())
			{
				if (child->IsFolder())
				{
					int folderGroupId = AddGroup(child->GetName());
					AddFolderContents(folderGroupId, child.get(), 0);
				}
			}

			(void) numAdded;
		}

		UpdateColumnWidth();
		SendMessageW(m_list, WM_SETREDRAW, TRUE, 0);
		InvalidateRect(m_list, nullptr, TRUE);

		m_rebuilding = false;
	}

	int AddGroup(const std::wstring &title)
	{
		int groupId = m_nextGroupId++;

		std::wstring header = title;

		LVGROUP group = {};
		group.cbSize = sizeof(group);
		group.mask = LVGF_HEADER | LVGF_GROUPID | LVGF_STATE;
		group.pszHeader = header.data();
		group.iGroupId = groupId;
		group.stateMask = LVGS_COLLAPSIBLE;
		group.state = LVGS_COLLAPSIBLE;
		ListView_InsertGroup(m_list, -1, &group);

		return groupId;
	}

	void AddFolderContents(int groupId, const BookmarkItem *folder, int indent)
	{
		for (const auto &child : folder->GetChildren())
		{
			if (child->IsBookmark())
			{
				AddBookmark(groupId, child.get(), indent);
			}
			else
			{
				// Nested folder: a label, followed by its contents (indented).
				AddRow(groupId, child->GetName() + L" \u25B8", -1, indent);
				AddFolderContents(groupId, child.get(), indent + 1);
			}
		}
	}

	void AddBookmark(int groupId, const BookmarkItem *bookmark, int indent)
	{
		m_guids.push_back(bookmark->GetGUID());
		AddRow(groupId, bookmark->GetName(), static_cast<int>(m_guids.size()) - 1, indent);
	}

	void AddRow(int groupId, const std::wstring &text, int guidIndex, int indent)
	{
		std::wstring rowText = text;

		LVITEMW item = {};
		item.mask = LVIF_TEXT | LVIF_GROUPID | LVIF_PARAM | LVIF_INDENT;
		item.iItem = ListView_GetItemCount(m_list);
		item.iGroupId = groupId;
		item.pszText = rowText.data();
		item.lParam = guidIndex;
		item.iIndent = indent;
		ListView_InsertItem(m_list, &item);
	}

	HWND m_list = nullptr;
	BrowserWindow *m_browser;
	BookmarkTree *m_tree;
	std::vector<std::wstring> m_guids;
	int m_nextGroupId = 1;
	bool m_rebuilding = false;
	std::vector<boost::signals2::scoped_connection> m_connections;
};
