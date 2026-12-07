// Custom (Surya fork): the left panel shows bookmark "cards" instead of the folder tree.
// Header-only on purpose (no vcxproj change -> fewer upstream merge conflicts).
//
// Each bookmark folder is a card (a collapsible group). Inside a card are its bookmarks (nested
// bookmark folders are shown indented). Click = open in the current tab, Ctrl+click or middle click
// = open in a new tab. Right click = add the current folder to a card / remove a bookmark / new
// card. Bookmarks are the normal Explorer++ bookmarks (Bookmarks menu / manager).

#pragma once

#include "AppServices.h"
#include "BrowserWindow.h"
#include "WindowThemeManager.h"
#include "Bookmarks/BookmarkHelper.h"
#include "Bookmarks/BookmarkItem.h"
#include "Bookmarks/BookmarkTree.h"
#include "NavigationHelper.h"
#include "OcTheme.h"
#include "ShellBrowser/ShellBrowser.h"
#include <boost/signals2.hpp>
#include <commctrl.h>
#include <windowsx.h>
#include <filesystem>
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
	enum MenuId
	{
		MENU_OPEN = 1,
		MENU_OPEN_NEW_TAB,
		MENU_ADD_CURRENT_FOLDER,
		MENU_REMOVE,
		MENU_NEW_CARD
	};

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
		OcTheme::ApplyToListView(m_list);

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

		case WM_CONTEXTMENU:
			self->OnContextMenu(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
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

	struct HitResult
	{
		int groupId = -1;
		BookmarkItem *bookmark = nullptr;
	};

	// What is at the (client) point: a bookmark row, an empty card row, or a card header.
	HitResult HitTest(int x, int y)
	{
		HitResult result;

		LVHITTESTINFO hitTest = {};
		hitTest.pt = { x, y };
		ListView_HitTest(m_list, &hitTest);

		if (hitTest.iItem >= 0 && (hitTest.flags & LVHT_ONITEM))
		{
			LVITEMW item = {};
			item.mask = LVIF_PARAM | LVIF_GROUPID;
			item.iItem = hitTest.iItem;
			ListView_GetItem(m_list, &item);

			result.groupId = item.iGroupId;

			if (item.lParam >= 0 && item.lParam < static_cast<LPARAM>(m_guids.size()))
			{
				auto *bookmarkItem = m_tree->MaybeGetBookmarkItemById(m_guids[item.lParam]);

				if (bookmarkItem && bookmarkItem->IsBookmark())
				{
					result.bookmark = bookmarkItem;
				}
			}
		}
		else if (hitTest.flags & LVHT_EX_GROUP_HEADER)
		{
			result.groupId = hitTest.iGroup;
		}

		return result;
	}

	void OnClick(int x, int y, OpenFolderDisposition disposition)
	{
		auto hit = HitTest(x, y);

		if (hit.bookmark)
		{
			BookmarkHelper::OpenBookmarkItemWithDisposition(hit.bookmark, disposition, m_browser);
		}
	}

	void OnContextMenu(int screenX, int screenY)
	{
		POINT clientPoint = { screenX, screenY };

		if (screenX == -1 && screenY == -1)
		{
			GetCursorPos(&clientPoint);
			screenX = clientPoint.x;
			screenY = clientPoint.y;
		}

		ScreenToClient(m_list, &clientPoint);
		auto hit = HitTest(clientPoint.x, clientPoint.y);

		BookmarkItem *card = nullptr;

		if (hit.groupId > 0 && hit.groupId < static_cast<int>(m_groupGuids.size()))
		{
			card = m_tree->MaybeGetBookmarkItemById(m_groupGuids[hit.groupId]);
		}

		HMENU menu = CreatePopupMenu();

		if (hit.bookmark)
		{
			AppendMenuW(menu, MF_STRING, MENU_OPEN, L"Open");
			AppendMenuW(menu, MF_STRING, MENU_OPEN_NEW_TAB, L"Open in new tab");
			AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
		}

		if (card)
		{
			AppendMenuW(menu, MF_STRING, MENU_ADD_CURRENT_FOLDER,
				L"Add current folder to this card");
		}

		if (hit.bookmark)
		{
			AppendMenuW(menu, MF_STRING, MENU_REMOVE, L"Remove this bookmark");
		}

		AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
		AppendMenuW(menu, MF_STRING, MENU_NEW_CARD, L"New card (rename it from Bookmarks > Manage)");

		int command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenX, screenY, 0,
			m_list, nullptr);
		DestroyMenu(menu);

		switch (command)
		{
		case MENU_OPEN:
			BookmarkHelper::OpenBookmarkItemWithDisposition(hit.bookmark,
				OpenFolderDisposition::CurrentTab, m_browser);
			break;

		case MENU_OPEN_NEW_TAB:
			BookmarkHelper::OpenBookmarkItemWithDisposition(hit.bookmark,
				OpenFolderDisposition::ForegroundTab, m_browser);
			break;

		case MENU_ADD_CURRENT_FOLDER:
			AddCurrentFolder(card);
			break;

		case MENU_REMOVE:
			m_tree->RemoveBookmarkItem(hit.bookmark);
			break;

		case MENU_NEW_CARD:
			m_tree->AddBookmarkItem(m_tree->GetBookmarksToolbarFolder(),
				std::make_unique<BookmarkItem>(std::wstring_view(L"New card")));
			break;
		}
	}

	void AddCurrentFolder(BookmarkItem *card)
	{
		auto *shellBrowser = m_browser->GetActiveShellBrowser();

		if (!card || !shellBrowser)
		{
			return;
		}

		std::wstring location = shellBrowser->GetDirectoryPath();
		std::wstring name = std::filesystem::path(location).filename().wstring();

		if (name.empty())
		{
			name = location;
		}

		m_tree->AddBookmarkItem(card, std::make_unique<BookmarkItem>(std::wstring_view(name),
										  std::wstring_view(location)));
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
		m_groupGuids.assign(1, L"");
		m_nextGroupId = 1;

		const BookmarkItem *toolbar = m_tree->GetBookmarksToolbarFolder();
		const BookmarkItem *permanentFolders[] = { toolbar, m_tree->GetBookmarksMenuFolder(),
			m_tree->GetOtherBookmarksFolder() };

		for (const BookmarkItem *permanent : permanentFolders)
		{
			bool hasDirectBookmarks = false;

			for (const auto &child : permanent->GetChildren())
			{
				if (child->IsBookmark())
				{
					hasDirectBookmarks = true;
				}
			}

			// Bookmarks directly inside the permanent folder form one card (the toolbar card is
			// always shown, so there is always somewhere to add bookmarks)...
			if (hasDirectBookmarks || permanent == toolbar)
			{
				int groupId = AddGroup(permanent->GetName(), permanent->GetGUID());
				int rowsBefore = ListView_GetItemCount(m_list);

				for (const auto &child : permanent->GetChildren())
				{
					if (child->IsBookmark())
					{
						AddBookmark(groupId, child.get(), 0);
					}
				}

				AddPlaceholderIfEmpty(groupId, rowsBefore);
			}

			// ...and every folder inside it is a card of its own.
			for (const auto &child : permanent->GetChildren())
			{
				if (child->IsFolder())
				{
					int folderGroupId = AddGroup(child->GetName(), child->GetGUID());
					int rowsBefore = ListView_GetItemCount(m_list);
					AddFolderContents(folderGroupId, child.get(), 0);
					AddPlaceholderIfEmpty(folderGroupId, rowsBefore);
				}
			}
		}

		UpdateColumnWidth();
		SendMessageW(m_list, WM_SETREDRAW, TRUE, 0);
		InvalidateRect(m_list, nullptr, TRUE);

		m_rebuilding = false;
	}

	int AddGroup(const std::wstring &title, const std::wstring &folderGuid)
	{
		int groupId = m_nextGroupId++;
		m_groupGuids.push_back(folderGuid);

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

	// A group without any item isn't shown by the listview, so an empty card gets a hint row.
	void AddPlaceholderIfEmpty(int groupId, int rowsBefore)
	{
		if (ListView_GetItemCount(m_list) == rowsBefore)
		{
			AddRow(groupId, L"(empty - right click to add the current folder)", -1, 0);
		}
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
	std::vector<std::wstring> m_groupGuids;
	int m_nextGroupId = 1;
	bool m_rebuilding = false;
	std::vector<boost::signals2::scoped_connection> m_connections;
};
