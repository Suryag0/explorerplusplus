// Custom (Surya fork, V3): "folder columns" strip, left of the file list.
//
// For the folder that is open, every parent folder is shown as a column that has only the names of
// the folders + files inside it (the folder we came from is highlighted). The newest parents are
// full columns, older ones are thin vertical strips with only the folder name. Clicking a name opens
// it (in the same tab). The folder that is open is the normal file list on the right.
//
// Every full column is a real list view that takes the font, icons and colors of the main file
// list, so it looks the same (and follows font zoom). Header-only on purpose (no vcxproj change ->
// fewer upstream merge conflicts). Folder contents are read on a background thread, so the UI never
// waits for the disk.

#pragma once

#include "AppServices.h"
#include "BrowserWindow.h"
#include "ColorProvider.h"
#include "FolderViewMemory.h"
#include "Config.h"
#include "NavigationHelper.h"
#include "ThemeManager.h"
#include "WindowThemeManager.h"
#include "ShellBrowser/NavigateParams.h"
#include "ShellBrowser/NavigationEvents.h"
#include "ShellBrowser/ShellBrowser.h"
#include "ShellBrowser/ShellNavigationController.h"
#include "../Helper/Pidl.h"
#include "../Helper/ShellHelper.h"
#include <boost/signals2.hpp>
#include <commctrl.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <uxtheme.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace FolderColumnsStripInternal
{

inline constexpr wchar_t CLASS_NAME[] = L"Explorer++FolderColumnsStrip";
inline constexpr UINT WM_LEVEL_LOADED = WM_APP + 41;
inline constexpr UINT WM_RESYNC = WM_APP + 42;
inline constexpr wchar_t THIS_PC_PATH[] = L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}";
inline constexpr UINT_PTR LIST_ID_BASE = 5000;

// The path separator, written as a number so no tool can eat a backslash.
inline constexpr wchar_t SEP = static_cast<wchar_t>(92);

struct Entry
{
	std::wstring display;
	std::wstring key; // Name used to build the path (for drives: "D:\")
	bool isDir = false;
	bool hidden = false; // hidden / system: drawn dimmed, like in the main list
	int iconIndex = -1;

	// What the sort orders need.
	unsigned long long size = 0;
	FILETIME modified = {};
	FILETIME created = {};
	FILETIME accessed = {};
	std::wstring extension;
};

// How a folder is sorted: the same rules as the file list (the sort the user chose for that folder,
// natural order, folders first unless files and folders are mixed).
struct SortParams
{
	int sortMode = 1; // SortMode::Name
	bool descending = false;
	bool natural = true;
	bool mixed = false;
};

using EntryList = std::vector<Entry>;

struct LoadResult
{
	HWND hwnd = nullptr;
	unsigned generation = 0;
	int level = 0;
	std::wstring path; // empty = This PC (drives)
	SortParams sort;
	EntryList entries;
};

inline std::wstring Lower(std::wstring text)
{
	std::transform(text.begin(), text.end(), text.begin(), [](wchar_t c) { return towlower(c); });
	return text;
}

inline int GetIconIndex(const std::wstring &path, DWORD attributes, bool useAttributesOnly)
{
	SHFILEINFOW info = {};
	UINT flags = SHGFI_SYSICONINDEX | SHGFI_SMALLICON;

	if (useAttributesOnly)
	{
		flags |= SHGFI_USEFILEATTRIBUTES;
	}

	if (SHGetFileInfoW(path.c_str(), attributes, &info, sizeof(info), flags))
	{
		return info.iIcon;
	}

	return -1;
}

inline int CompareNames(const std::wstring &a, const std::wstring &b, bool natural)
{
	return natural ? StrCmpLogicalW(a.c_str(), b.c_str()) : lstrcmpiW(a.c_str(), b.c_str());
}

// < 0: a before b. The direction of the folder's sort is applied here; ties are ordered by name.
inline int CompareEntries(const Entry &a, const Entry &b, const SortParams &sort)
{
	int result = 0;

	switch (static_cast<SortMode>(sort.sortMode))
	{
	case SortMode::DateModified:
		result = CompareFileTime(&a.modified, &b.modified);
		break;

	case SortMode::Created:
		result = CompareFileTime(&a.created, &b.created);
		break;

	case SortMode::Accessed:
		result = CompareFileTime(&a.accessed, &b.accessed);
		break;

	case SortMode::Size:
	case SortMode::RealSize:
		// The size of a folder isn't known here (it counts as 0), so folders stay in name order.
		result = (a.size < b.size) ? -1 : (a.size > b.size) ? 1 : 0;
		break;

	case SortMode::Type:
	case SortMode::Extension:
		// (A folder has no extension.)
		result = CompareNames(a.extension, b.extension, sort.natural);
		break;

	default:
		result = CompareNames(a.display, b.display, sort.natural);
		break;
	}

	if (result != 0)
	{
		return sort.descending ? -result : result;
	}

	// Same value: by name, always ascending (like the file list).
	return CompareNames(a.display, b.display, sort.natural);
}

// Files whose icon is inside the file (or the shortcut), not decided by the extension.
inline bool HasOwnIcon(const std::wstring &name)
{
	size_t dot = name.find_last_of(L'.');

	if (dot == std::wstring::npos)
	{
		return false;
	}

	std::wstring extension = Lower(name.substr(dot));
	return extension == L".exe" || extension == L".lnk" || extension == L".ico"
		|| extension == L".url" || extension == L".scr" || extension == L".msi"
		|| extension == L".cur" || extension == L".ani";
}

// Runs on a worker thread.
inline void LoadEntries(LoadResult *result)
{
	if (result->path.empty())
	{
		DWORD drives = GetLogicalDrives();

		for (int i = 0; i < 26; i++)
		{
			if (!(drives & (1u << i)))
			{
				continue;
			}

			std::wstring root;
			root += static_cast<wchar_t>(L'A' + i);
			root += L':';
			root += SEP;

			wchar_t label[MAX_PATH + 1] = {};
			UINT type = GetDriveTypeW(root.c_str());

			// Asking a disconnected network drive for its label can block, so it is skipped.
			if (type != DRIVE_REMOTE)
			{
				GetVolumeInformationW(root.c_str(), label, MAX_PATH, nullptr, nullptr, nullptr, nullptr,
					0);
			}

			Entry entry;
			entry.key = root;
			entry.display = root.substr(0, 2);

			if (label[0])
			{
				entry.display = std::wstring(label) + L" (" + root.substr(0, 2) + L")";
			}

			entry.isDir = true;
			entry.iconIndex = GetIconIndex(root, FILE_ATTRIBUTE_DIRECTORY, true);
			result->entries.push_back(std::move(entry));
		}

		return;
	}

	std::wstring pattern = result->path;

	if (pattern.back() != SEP)
	{
		pattern += SEP;
	}

	pattern += L'*';

	WIN32_FIND_DATAW data;
	HANDLE find = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &data, FindExSearchNameMatch,
		nullptr, FIND_FIRST_EX_LARGE_FETCH);

	if (find == INVALID_HANDLE_VALUE)
	{
		return;
	}

	int folderIcon = -1;

	do
	{
		std::wstring name = data.cFileName;

		if (name == L"." || name == L"..")
		{
			continue;
		}

		Entry entry;
		entry.display = name;
		entry.key = name;
		entry.isDir = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
		entry.hidden =
			(data.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0;
		entry.size = (static_cast<unsigned long long>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
		entry.modified = data.ftLastWriteTime;
		entry.created = data.ftCreationTime;
		entry.accessed = data.ftLastAccessTime;

		if (!entry.isDir)
		{
			size_t dot = name.find_last_of(L'.');

			if (dot != std::wstring::npos)
			{
				entry.extension = Lower(name.substr(dot));
			}
		}

		std::wstring fullPath = result->path;

		if (fullPath.back() != SEP)
		{
			fullPath += SEP;
		}

		fullPath += name;

		if (entry.isDir)
		{
			// Folders can have their own icon (Dropbox, desktop.ini, ...), so ask the shell.
			entry.iconIndex = GetIconIndex(fullPath, 0, false);

			if (entry.iconIndex < 0)
			{
				if (folderIcon < 0)
				{
					folderIcon = GetIconIndex(L"folder", FILE_ATTRIBUTE_DIRECTORY, true);
				}

				entry.iconIndex = folderIcon;
			}
		}
		else if (HasOwnIcon(name))
		{
			entry.iconIndex = GetIconIndex(fullPath, 0, false);
		}
		else
		{
			// Looks the icon up from the extension only, so no file is opened.
			entry.iconIndex = GetIconIndex(name, FILE_ATTRIBUTE_NORMAL, true);
		}

		result->entries.push_back(std::move(entry));
	} while (FindNextFileW(find, &data));

	FindClose(find);

	const SortParams &sort = result->sort;

	std::stable_sort(result->entries.begin(), result->entries.end(),
		[&sort](const Entry &a, const Entry &b)
		{
			// Folders first (unless files and folders are mixed), whatever the direction.
			if (!sort.mixed && a.isDir != b.isDir)
			{
				return a.isDir;
			}

			return CompareEntries(a, b, sort) < 0;
		});
}

}

class FolderColumnsStrip
{
public:
	// The strip window is a child of `parent`. It is owned by that window (deleted with it).
	static HWND Create(HWND parent, BrowserWindow *browser, AppServices *appServices,
		std::function<void()> layoutRequested)
	{
		RegisterWindowClass();

		auto *strip = new FolderColumnsStrip(browser, appServices, std::move(layoutRequested));
		strip->m_hwnd = CreateWindowExW(0, FolderColumnsStripInternal::CLASS_NAME, L"",
			WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, 10, 10, parent, nullptr,
			GetModuleHandle(nullptr), strip);
		s_instance = strip;
		return strip->m_hwnd;
	}

	static FolderColumnsStrip *Get()
	{
		return s_instance;
	}

	HWND GetHWND() const
	{
		return m_hwnd;
	}

	// Called by the main layout. `currentPath` is the folder of the selected tab, `mainList` is that
	// tab's file list (font, icons and colors are copied from it). Returns how wide the strip wants
	// to be, given the most it may use.
	int GetDesiredWidth(int maxWidth, const std::wstring &currentPath, HWND mainList)
	{
		m_mainList = mainList;

		if (!m_haveCurrent || currentPath != m_currentPath)
		{
			m_haveCurrent = true;
			m_currentPath = currentPath;
			Rebuild(SplitPath(currentPath));
		}

		SyncLook();

		int levels = static_cast<int>(m_levels.size());

		if (levels == 0)
		{
			m_fullCount = 0;
			m_contentWidth = 0;
			return 0;
		}

		int stripWidth = Scale(STRIP_WIDTH);

		// The newest parent is as wide as the Name column of the open folder (columns.txt); every
		// older one is a bit narrower than the one after it.
		int nameWidth = Scale(COLUMN_WIDTH);

		if (m_mainList && IsWindow(m_mainList))
		{
			int mainNameWidth = ListView_GetColumnWidth(m_mainList, 0);

			if (mainNameWidth >= Scale(100))
			{
				nameWidth = mainNameWidth;
			}
		}

		int minWidth = Scale(120);

		for (int i = 0; i < levels; i++)
		{
			double factor = std::pow(NARROWING_FACTOR, levels - 1 - i);
			m_levels[i].columnWidth = std::max(minWidth, static_cast<int>(nameWidth * factor));
		}

		auto totalFor = [&](int fullColumns)
		{
			// Custom: all older parents share one single vertical strip now, so its width is added
			// once (before, every one of them had a strip of its own).
			int total = (levels - fullColumns) > 0 ? stripWidth : 0;

			for (int i = levels - fullColumns; i < levels; i++)
			{
				total += m_levels[i].columnWidth;
			}

			return total;
		};

		int full = levels;

		while (full > 0 && totalFor(full) > maxWidth)
		{
			full--;
		}

		m_fullCount = full;
		m_contentWidth = std::min(totalFor(full), std::max(maxWidth, 0));

		return m_contentWidth;
	}

	// Called by the main layout after the strip window has been moved/resized.
	void LayoutChildren()
	{
		RECT client;
		GetClientRect(m_hwnd, &client);
		ComputeRects(client);

		for (size_t i = 0; i < m_lists.size(); i++)
		{
			HWND list = m_lists[i];

			if (i < m_levels.size() && !m_levels[i].isStrip)
			{
				const RECT &rect = m_levels[i].rect;
				SetWindowPos(list, nullptr, rect.left, rect.top, rect.right - rect.left - 1,
					rect.bottom - rect.top, SWP_NOZORDER | SWP_SHOWWINDOW);
				FitColumn(list);
			}
			else
			{
				ShowWindow(list, SW_HIDE);
			}
		}

		InvalidateRect(m_hwnd, nullptr, FALSE);
	}

private:
	static constexpr int COLUMN_WIDTH = 230;
	// Every parent column is this much of the width of the column on its right (0.85 = 15% narrower).
	static constexpr double NARROWING_FACTOR = 0.85;
	// Custom: the older parents share one single thin strip (was 26 px per parent). The name is
	// written from the top down in it, so it stays readable.
	static constexpr int STRIP_WIDTH = 20;

	using Entry = FolderColumnsStripInternal::Entry;

	struct Level
	{
		std::wstring path; // empty = This PC
		std::wstring title;
		std::wstring highlightKey;
		FolderColumnsStripInternal::EntryList entries;
		bool loaded = false;
		int highlightIndex = -1;
		RECT rect = {};
		// Custom: for parents that are only shown in the single shared strip, the part of the strip
		// that belongs to this parent (for drawing its name and for clicks).
		RECT band = {};
		bool isStrip = false;
		int columnWidth = 0;
	};

	FolderColumnsStrip(BrowserWindow *browser, AppServices *appServices,
		std::function<void()> layoutRequested) :
		m_browser(browser),
		m_themeManager(appServices->GetThemeManager()),
		m_appServices(appServices),
		m_layoutRequested(std::move(layoutRequested))
	{
		m_connections.push_back(appServices->GetNavigationEvents()->AddCommittedObserver(
			[this](const NavigationRequest *) { RequestLayout(); },
			NavigationEventScope::ForActiveShellBrowser(*browser)));

		// Font zoom / font change: look again at the main list (after its own font has been set).
		m_connections.push_back(appServices->GetConfig()->mainFont.addObserver(
			[this](auto &&...)
			{
				if (m_hwnd)
				{
					PostMessageW(m_hwnd, FolderColumnsStripInternal::WM_RESYNC, 0, 0);
				}
			}));
	}

	~FolderColumnsStrip()
	{
		if (s_instance == this)
		{
			s_instance = nullptr;
		}

		if (m_verticalFont)
		{
			DeleteObject(m_verticalFont);
		}
	}

	void RequestLayout()
	{
		if (m_layoutRequested)
		{
			m_layoutRequested();
		}
	}

	static void RegisterWindowClass()
	{
		static bool registered = false;

		if (registered)
		{
			return;
		}

		registered = true;

		WNDCLASSEXW windowClass = {};
		windowClass.cbSize = sizeof(windowClass);
		windowClass.lpfnWndProc = WndProc;
		windowClass.hInstance = GetModuleHandle(nullptr);
		windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
		windowClass.lpszClassName = FolderColumnsStripInternal::CLASS_NAME;
		RegisterClassExW(&windowClass);
	}

	static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		FolderColumnsStrip *self = nullptr;

		if (msg == WM_NCCREATE)
		{
			self = reinterpret_cast<FolderColumnsStrip *>(
				reinterpret_cast<CREATESTRUCTW *>(lParam)->lpCreateParams);
			self->m_hwnd = hwnd;
			SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
		}
		else
		{
			self = reinterpret_cast<FolderColumnsStrip *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
		}

		if (!self)
		{
			return DefWindowProcW(hwnd, msg, wParam, lParam);
		}

		switch (msg)
		{
		case WM_ERASEBKGND:
			return 1;

		case WM_PAINT:
			self->OnPaint();
			return 0;

		case WM_SIZE:
			self->LayoutChildren();
			return 0;

		case WM_LBUTTONUP:
			self->OnStripClick(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam),
				(GetKeyState(VK_CONTROL) & 0x8000) ? OpenFolderDisposition::ForegroundTab
												   : OpenFolderDisposition::CurrentTab);
			return 0;

		case WM_MBUTTONUP:
			self->OnStripClick(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam),
				OpenFolderDisposition::BackgroundTab);
			return 0;

		case WM_NOTIFY:
			return self->OnNotify(reinterpret_cast<NMHDR *>(lParam));

		case FolderColumnsStripInternal::WM_LEVEL_LOADED:
			self->OnLevelLoaded(
				reinterpret_cast<FolderColumnsStripInternal::LoadResult *>(lParam));
			return 0;

		case FolderColumnsStripInternal::WM_RESYNC:
			self->SyncLook();
			self->RequestLayout();
			return 0;

		case WM_NCDESTROY:
		{
			LRESULT result = DefWindowProcW(hwnd, msg, wParam, lParam);
			delete self;
			return result;
		}
		}

		return DefWindowProcW(hwnd, msg, wParam, lParam);
	}

	// ---- Metrics, fonts, colors ---------------------------------------------------------------

	int Scale(int value) const
	{
		HDC screen = GetDC(m_hwnd);
		int dpi = screen ? GetDeviceCaps(screen, LOGPIXELSX) : 96;

		if (screen)
		{
			ReleaseDC(m_hwnd, screen);
		}

		return MulDiv(value, dpi, 96);
	}

	static COLORREF Adjust(COLORREF color, int amount)
	{
		auto clamp = [](int value) { return std::clamp(value, 0, 255); };
		return RGB(clamp(GetRValue(color) + amount), clamp(GetGValue(color) + amount),
			clamp(GetBValue(color) + amount));
	}

	// Copies font, icons and colors from the main file list to the column lists (if they changed).
	void SyncLook()
	{
		for (size_t i = 0; i < m_lists.size(); i++)
		{
			ApplyTheme(i);
		}

		if (!m_mainList || !IsWindow(m_mainList))
		{
			return;
		}

		auto font = reinterpret_cast<HFONT>(SendMessageW(m_mainList, WM_GETFONT, 0, 0));
		auto imageList = reinterpret_cast<HIMAGELIST>(
			SendMessageW(m_mainList, LVM_GETIMAGELIST, LVSIL_SMALL, 0));
		COLORREF background = ListView_GetBkColor(m_mainList);
		COLORREF text = ListView_GetTextColor(m_mainList);

		bool changed = (font != m_lastFont || imageList != m_lastImageList
			|| background != m_lastBackground || text != m_lastText);

		m_lastFont = font;
		m_lastImageList = imageList;
		m_lastBackground = background;
		m_lastText = text;

		if (font != m_verticalSourceFont)
		{
			m_verticalSourceFont = font;

			if (m_verticalFont)
			{
				DeleteObject(m_verticalFont);
				m_verticalFont = nullptr;
			}

			LOGFONTW logFont = {};

			if (font && GetObjectW(font, sizeof(logFont), &logFont))
			{
				logFont.lfEscapement = 900;
				logFont.lfOrientation = 900;
				m_verticalFont = CreateFontIndirectW(&logFont);
			}
		}

		if (changed)
		{
			for (HWND list : m_lists)
			{
				ApplyLook(list);
			}

			InvalidateRect(m_hwnd, nullptr, FALSE);
		}
	}

	void ApplyLook(HWND list)
	{
		HWND header = ListView_GetHeader(list);

		if (header)
		{
			// The width of the column is not user-resizable.
			SetWindowLongPtrW(header, GWL_STYLE,
				GetWindowLongPtrW(header, GWL_STYLE) | HDS_NOSIZING);
		}

		SendMessageW(list, WM_SETFONT, reinterpret_cast<WPARAM>(m_lastFont), TRUE);
		SendMessageW(list, LVM_SETIMAGELIST, LVSIL_SMALL, reinterpret_cast<LPARAM>(m_lastImageList));
		ListView_SetBkColor(list, m_lastBackground);
		ListView_SetTextBkColor(list, m_lastBackground);
		ListView_SetTextColor(list, m_lastText);
		FitColumn(list);
	}

	// Dark / light theme (header, scroll bars, ...) exactly like the main list. The theme manager may
	// not exist yet when the first list is made (at start-up), so this is tried again later.
	void ApplyTheme(size_t index)
	{
		if (m_listThemed[index])
		{
			return;
		}

		if (auto *windowThemeManager = m_appServices->GetWindowThemeManager())
		{
			windowThemeManager->ApplyThemeToWindowAndChildren(m_lists[index]);
			m_listThemed[index] = true;
		}
	}

	// The single column always has exactly the width of the list: no sideways scrolling, so only
	// up / down scrolling is possible.
	void FitColumn(HWND list)
	{
		for (int attempt = 0; attempt < 2; attempt++)
		{
			RECT client;
			GetClientRect(list, &client);

			if (client.right > 0 && ListView_GetColumnWidth(list, 0) != client.right)
			{
				ListView_SetColumnWidth(list, 0, client.right);
			}

			ShowScrollBar(list, SB_HORZ, FALSE);
		}
	}

	HWND EnsureList(size_t index)
	{
		while (m_lists.size() <= index)
		{
			UINT_PTR id = FolderColumnsStripInternal::LIST_ID_BASE + m_lists.size();

			HWND list = CreateWindowExW(0, WC_LISTVIEWW, L"",
				WS_CHILD | WS_CLIPSIBLINGS | LVS_REPORT | LVS_OWNERDATA | LVS_SINGLESEL
					| LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
				0, 0, 10, 10, m_hwnd, reinterpret_cast<HMENU>(id), GetModuleHandle(nullptr),
				nullptr);

			ListView_SetExtendedListViewStyle(list,
				LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);

			LVCOLUMNW column = {};
			// Same "Name" header as the main list, so the rows of all columns start at the same height.
			wchar_t headerText[] = L"Name";
			column.mask = LVCF_WIDTH | LVCF_TEXT;
			column.cx = Scale(COLUMN_WIDTH);
			column.pszText = headerText;
			SendMessageW(list, LVM_INSERTCOLUMNW, 0, reinterpret_cast<LPARAM>(&column));

			m_lists.push_back(list);
			m_listThemed.push_back(false);
			ApplyTheme(m_lists.size() - 1);
			ApplyLook(list);
		}

		return m_lists[index];
	}

	// ---- Data ---------------------------------------------------------------------------------

	// Splits "D:\a\b" into { "D:\", "a", "b" }. Only normal drive paths are handled; everything else
	// (This PC itself, network paths, ...) gives an empty list, so the strip stays hidden.
	static std::vector<std::wstring> SplitPath(const std::wstring &path)
	{
		using FolderColumnsStripInternal::SEP;

		std::vector<std::wstring> parts;

		if (path.size() < 2 || path[1] != L':' || !iswalpha(path[0]))
		{
			return parts;
		}

		parts.push_back(path.substr(0, 2) + SEP);

		size_t pos = 2;

		while (pos < path.size())
		{
			while (pos < path.size() && path[pos] == SEP)
			{
				pos++;
			}

			size_t end = path.find(SEP, pos);

			if (end == std::wstring::npos)
			{
				end = path.size();
			}

			if (end > pos)
			{
				parts.push_back(path.substr(pos, end - pos));
			}

			pos = end;
		}

		return parts;
	}

	static std::wstring JoinPath(const std::wstring &parent, const std::wstring &key)
	{
		using FolderColumnsStripInternal::SEP;

		if (parent.empty())
		{
			return key;
		}

		if (parent.back() == SEP)
		{
			return parent + key;
		}

		return parent + SEP + key;
	}

	void Rebuild(const std::vector<std::wstring> &parts)
	{
		using namespace FolderColumnsStripInternal;

		std::vector<Level> levels;
		std::wstring containerPath;

		for (size_t i = 0; i < parts.size(); i++)
		{
			Level level;
			level.path = containerPath;
			level.highlightKey = parts[i];

			if (i == 0)
			{
				level.title = L"This PC";
			}
			else
			{
				level.title = parts[i - 1];

				if (level.title.size() > 1 && level.title.back() == SEP)
				{
					level.title.pop_back();
				}
			}

			// Reuse what is already known, so nothing flickers while the fresh data is read.
			for (auto &old : m_levels)
			{
				if (old.loaded && Lower(old.path) == Lower(level.path))
				{
					level.entries = old.entries;
					level.loaded = true;
					break;
				}
			}

			levels.push_back(std::move(level));
			containerPath = JoinPath(containerPath, parts[i]);
		}

		m_levels = std::move(levels);
		m_generation++;

		for (size_t i = 0; i < m_levels.size(); i++)
		{
			ShowLevelInList(static_cast<int>(i), true);

			// Parents that are already loaded are kept; the nearest one is always read again, because
			// it is the one that changes (new folder, delete, ...).
			bool nearest = (i + 1 == m_levels.size());

			if (!m_levels[i].loaded || nearest)
			{
				StartLoad(static_cast<int>(i));
			}
		}

		// Lists that are no longer used.
		for (size_t i = m_levels.size(); i < m_lists.size(); i++)
		{
			ListView_SetItemCount(m_lists[i], 0);
		}
	}

	void StartLoad(int level)
	{
		using namespace FolderColumnsStripInternal;

		auto *result = new LoadResult();
		result->hwnd = m_hwnd;
		result->generation = m_generation;
		result->level = level;
		result->path = m_levels[level].path;

		// The sort the user chose for this folder (Name, ascending if it was never changed).
		if (!result->path.empty())
		{
			if (auto remembered = FolderViewMemory::Get().Find(result->path))
			{
				result->sort.sortMode = static_cast<int>(remembered->sortMode);
				result->sort.descending = (remembered->sortDirection == SortDirection::Descending);
			}
		}

		const auto &folderSettings = m_appServices->GetConfig()->globalFolderSettings;
		result->sort.natural = folderSettings.useNaturalSortOrder;
		result->sort.mixed = folderSettings.displayMixedFilesAndFolders;

		try
		{
			std::thread(
				[result]()
				{
					CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
					LoadEntries(result);
					CoUninitialize();

					if (!IsWindow(result->hwnd)
						|| !PostMessageW(result->hwnd, WM_LEVEL_LOADED, 0,
							reinterpret_cast<LPARAM>(result)))
					{
						delete result;
					}
				})
				.detach();
		}
		catch (...)
		{
			delete result;
		}
	}

	void OnLevelLoaded(FolderColumnsStripInternal::LoadResult *rawResult)
	{
		std::unique_ptr<FolderColumnsStripInternal::LoadResult> result(rawResult);

		if (result->generation != m_generation || result->level < 0
			|| result->level >= static_cast<int>(m_levels.size()))
		{
			return;
		}

		Level &level = m_levels[result->level];
		bool firstTime = !level.loaded;
		level.entries = std::move(result->entries);
		level.loaded = true;
		ShowLevelInList(result->level, firstTime);
	}

	// Puts the entries of a level into its list and selects (+ scrolls to) the highlighted entry.
	void ShowLevelInList(int index, bool center)
	{
		Level &level = m_levels[index];
		HWND list = EnsureList(static_cast<size_t>(index));

		level.highlightIndex = -1;
		std::wstring wanted = FolderColumnsStripInternal::Lower(level.highlightKey);

		for (size_t i = 0; i < level.entries.size(); i++)
		{
			if (FolderColumnsStripInternal::Lower(level.entries[i].key) == wanted)
			{
				level.highlightIndex = static_cast<int>(i);
				break;
			}
		}

		int count = static_cast<int>(level.entries.size());
		ListView_SetItemCount(list, count);
		ListView_SetItemState(list, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);

		if (level.highlightIndex >= 0)
		{
			ListView_SetItemState(list, level.highlightIndex, LVIS_SELECTED | LVIS_FOCUSED,
				LVIS_SELECTED | LVIS_FOCUSED);

			if (center)
			{
				int perPage = std::max(ListView_GetCountPerPage(list), 1);
				int below = std::min(count - 1, level.highlightIndex + perPage / 2);
				ListView_EnsureVisible(list, below, FALSE);
			}

			ListView_EnsureVisible(list, level.highlightIndex, FALSE);
		}

		FitColumn(list);
		InvalidateRect(m_hwnd, nullptr, FALSE);
	}

	// ---- Painting (only the thin vertical strips and the separators) --------------------------

	void ComputeRects(const RECT &client)
	{
		int stripWidth = Scale(STRIP_WIDTH);
		int levels = static_cast<int>(m_levels.size());
		int stripCount = levels - m_fullCount;

		// The columns are flush with the right edge (next to the open folder's list); the window is
		// wider than the columns, and the empty part on the left is just background.
		int x = std::max(0, static_cast<int>(client.right) - m_contentWidth);

		// Custom: all older parents share one single thin strip (instead of one strip each).
		RECT stripRect = {};

		if (stripCount > 0)
		{
			stripRect = { x, 0, x + stripWidth, client.bottom };
			x += stripWidth;
		}

		for (int i = 0; i < levels; i++)
		{
			bool isStrip = i < stripCount;
			m_levels[i].isStrip = isStrip;

			if (isStrip)
			{
				m_levels[i].rect = stripRect;
			}
			else
			{
				m_levels[i].rect = { x, 0, x + m_levels[i].columnWidth, client.bottom };
				m_levels[i].band = {};
				x += m_levels[i].columnWidth;
			}
		}

		// Inside the single strip every parent gets a band of its own (the oldest one on top, the
		// nearest parent at the bottom, so the path reads from the top down to where we are now).
		if (stripCount > 0)
		{
			int bandHeight = std::max(1, static_cast<int>(client.bottom) / stripCount);

			for (int i = 0; i < stripCount; i++)
			{
				m_levels[i].band = { stripRect.left, i * bandHeight, stripRect.right,
					(i + 1 == stripCount) ? static_cast<int>(client.bottom)
										  : (i + 1) * bandHeight };
			}

			// There is no room to write anything in that strip.
			if (stripWidth < Scale(12))
			{
				for (int i = 0; i < stripCount; i++)
				{
					m_levels[i].band = {};
				}
			}
		}
	}

	void OnPaint()
	{
		PAINTSTRUCT ps;
		HDC windowDc = BeginPaint(m_hwnd, &ps);

		RECT client;
		GetClientRect(m_hwnd, &client);

		HDC dc = CreateCompatibleDC(windowDc);
		HBITMAP bitmap = CreateCompatibleBitmap(windowDc, client.right, client.bottom);
		HGDIOBJ oldBitmap = SelectObject(dc, bitmap);

		const ColorProvider *provider = m_themeManager->GetCurrentColorProvider();
		COLORREF background = m_mainList ? m_lastBackground : provider->GetBackgroundColor();
		COLORREF text = m_mainList ? m_lastText : provider->GetTextColor();
		int luminance =
			(GetRValue(background) * 299 + GetGValue(background) * 587 + GetBValue(background) * 114)
			/ 1000;
		bool dark = luminance < 128;
		COLORREF separator = Adjust(background, dark ? 28 : -30);
		COLORREF dimText = Adjust(text, dark ? -70 : 70);

		HBRUSH backgroundBrush = CreateSolidBrush(background);
		FillRect(dc, &client, backgroundBrush);
		DeleteObject(backgroundBrush);

		ComputeRects(client);
		SetBkMode(dc, TRANSPARENT);
		SetTextColor(dc, dimText);

		HGDIOBJ oldFont = SelectObject(dc, m_verticalFont);

		for (size_t i = 0; i < m_levels.size(); i++)
		{
			const Level &level = m_levels[i];

			if (level.isStrip && m_verticalFont && level.band.right > level.band.left)
			{
				// Custom: every parent in the single strip gets its own band, with its name written
				// from the top down.
				SIZE size = {};
				GetTextExtentPoint32W(dc, level.title.c_str(),
					static_cast<int>(level.title.size()), &size);

				int bandLeft = level.band.left;
				int bandRight = level.band.right;
				int bandTop = level.band.top;

				int x = bandLeft + (bandRight - bandLeft - size.cy) / 2;
				// Rotated 90 degrees, the text runs upwards from the point it is written at, so the
				// point is put at the top of the band plus the length of the text.
				int y = bandTop + Scale(6) + static_cast<int>(size.cx);

				RECT clipRect = { bandLeft, bandTop, bandRight, level.band.bottom };
				int savedDc = SaveDC(dc);
				IntersectClipRect(dc, clipRect.left, clipRect.top, clipRect.right, clipRect.bottom);
				TextOutW(dc, x, y, level.title.c_str(), static_cast<int>(level.title.size()));
				RestoreDC(dc, savedDc);
			}

			if (level.isStrip)
			{
				continue;
			}

			// Separator on the right edge of every full column.
			HPEN pen = CreatePen(PS_SOLID, 1, separator);
			HGDIOBJ oldPen = SelectObject(dc, pen);
			MoveToEx(dc, level.rect.right - 1, 0, nullptr);
			LineTo(dc, level.rect.right - 1, client.bottom);
			SelectObject(dc, oldPen);
			DeleteObject(pen);
		}

		// Separator between the shared strip and the first full column.
		if (static_cast<int>(m_levels.size()) > m_fullCount && !m_levels.empty())
		{
			HPEN pen = CreatePen(PS_SOLID, 1, separator);
			HGDIOBJ oldPen = SelectObject(dc, pen);
			MoveToEx(dc, m_levels[0].rect.right - 1, 0, nullptr);
			LineTo(dc, m_levels[0].rect.right - 1, client.bottom);
			SelectObject(dc, oldPen);
			DeleteObject(pen);
		}

		SelectObject(dc, oldFont);

		BitBlt(windowDc, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);

		SelectObject(dc, oldBitmap);
		DeleteObject(bitmap);
		DeleteDC(dc);
		EndPaint(m_hwnd, &ps);
	}

	// ---- Notifications and clicks -------------------------------------------------------------

	LRESULT OnNotify(NMHDR *header)
	{
		if (header->idFrom < FolderColumnsStripInternal::LIST_ID_BASE)
		{
			return 0;
		}

		size_t levelIndex = header->idFrom - FolderColumnsStripInternal::LIST_ID_BASE;

		if (levelIndex >= m_levels.size())
		{
			return 0;
		}

		Level &level = m_levels[levelIndex];

		switch (header->code)
		{
		case LVN_GETDISPINFOW:
		{
			auto *info = reinterpret_cast<NMLVDISPINFOW *>(header);
			int item = info->item.iItem;

			if (item < 0 || item >= static_cast<int>(level.entries.size()))
			{
				return 0;
			}

			const Entry &entry = level.entries[item];

			if (info->item.mask & LVIF_TEXT)
			{
				info->item.pszText = const_cast<wchar_t *>(entry.display.c_str());
			}

			if (info->item.mask & LVIF_IMAGE)
			{
				info->item.iImage = entry.iconIndex;
			}

			return 0;
		}

		case NM_CUSTOMDRAW:
		{
			auto *draw = reinterpret_cast<NMLVCUSTOMDRAW *>(header);

			if (draw->nmcd.dwDrawStage == CDDS_PREPAINT)
			{
				return CDRF_NOTIFYITEMDRAW;
			}

			if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT)
			{
				size_t item = draw->nmcd.dwItemSpec;

				if (item < level.entries.size() && level.entries[item].hidden)
				{
					// Hidden / system items are dimmed (half way between text and background).
					draw->clrText = RGB((GetRValue(m_lastText) + GetRValue(m_lastBackground)) / 2,
						(GetGValue(m_lastText) + GetGValue(m_lastBackground)) / 2,
						(GetBValue(m_lastText) + GetBValue(m_lastBackground)) / 2);
				}
			}

			return CDRF_DODEFAULT;
		}

		case NM_CLICK:
		{
			auto *activate = reinterpret_cast<NMITEMACTIVATE *>(header);
			int item = activate->iItem;

			if (item >= 0 && item < static_cast<int>(level.entries.size()))
			{
				const Entry &entry = level.entries[item];
				NavigateTo(JoinPath(level.path, entry.key), entry.isDir,
					(GetKeyState(VK_CONTROL) & 0x8000) ? OpenFolderDisposition::ForegroundTab
													   : OpenFolderDisposition::CurrentTab);
			}

			return 0;
		}
		}

		return 0;
	}

	void OnStripClick(int x, int y, OpenFolderDisposition disposition)
	{
		for (const Level &level : m_levels)
		{
			if (!level.isStrip)
			{
				continue;
			}

			// Custom: the parents share one strip now, so the vertical position decides which one was
			// clicked (band), and the whole height of the strip works if the bands are empty.
			bool hit;

			if (level.band.right > level.band.left)
			{
				hit = x >= level.band.left && x < level.band.right && y >= level.band.top
					&& y < level.band.bottom;
			}
			else
			{
				hit = x >= level.rect.left && x < level.rect.right && y >= 0;
			}

			if (!hit)
			{
				continue;
			}

			// The strip stands for the folder that is the container of that level.
			std::wstring target = level.path.empty()
				? std::wstring(FolderColumnsStripInternal::THIS_PC_PATH)
				: level.path;
			NavigateTo(target, true, disposition);
			return;
		}
	}

	// Folders open in the same tab (never a new one, whatever the "always open in new tab" option
	// says), unless Ctrl / middle click asks for a new tab.
	void NavigateTo(const std::wstring &target, bool isFolder, OpenFolderDisposition disposition)
	{
		if (disposition != OpenFolderDisposition::CurrentTab || !isFolder)
		{
			m_browser->OpenItem(target, disposition);
			return;
		}

		auto *shellBrowser = m_browser->GetActiveShellBrowser();
		PidlAbsolute pidl;

		if (shellBrowser
			&& SUCCEEDED(SHParseDisplayName(target.c_str(), nullptr, PidlOutParam(pidl), 0, nullptr)))
		{
			auto navigateParams = NavigateParams::Normal(pidl.Raw());
			shellBrowser->GetNavigationController()->Navigate(navigateParams);
		}

		m_browser->FocusActiveTab();
	}

	inline static FolderColumnsStrip *s_instance = nullptr;

	HWND m_hwnd = nullptr;
	HWND m_mainList = nullptr;
	BrowserWindow *const m_browser;
	const ThemeManager *const m_themeManager;
	AppServices *const m_appServices;
	std::function<void()> m_layoutRequested;
	std::vector<boost::signals2::scoped_connection> m_connections;

	std::vector<HWND> m_lists;
	std::vector<bool> m_listThemed;
	HFONT m_verticalFont = nullptr;
	HFONT m_verticalSourceFont = nullptr;
	HFONT m_lastFont = nullptr;
	HIMAGELIST m_lastImageList = nullptr;
	COLORREF m_lastBackground = 0;
	COLORREF m_lastText = 0;

	bool m_haveCurrent = false;
	std::wstring m_currentPath;
	std::vector<Level> m_levels;
	int m_fullCount = 0;
	int m_contentWidth = 0;
	unsigned m_generation = 0;
};
