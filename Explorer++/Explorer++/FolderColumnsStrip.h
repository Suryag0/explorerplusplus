// Custom (Surya fork, V3): "folder columns" strip, left of the file list.
//
// For the folder that is open, every parent folder is shown as a column that has only the names of
// the folders + files inside it (the folder we came from is highlighted). The newest parents are
// full columns, older ones are thin vertical strips with only the folder name. Clicking a name opens
// it. The folder that is open is the normal file list on the right (with Name / Type / Modified ago /
// Size).
//
// Header-only on purpose (no vcxproj change -> fewer upstream merge conflicts). Folder contents are
// read on a background thread, so the UI never waits for the disk.

#pragma once

#include "AppServices.h"
#include "BrowserWindow.h"
#include "ColorProvider.h"
#include "ThemeManager.h"
#include "NavigationHelper.h"
#include "ShellBrowser/NavigationEvents.h"
#include "ShellBrowser/ShellBrowser.h"
#include <boost/signals2.hpp>
#include <commctrl.h>
#include <shellapi.h>
#include <windowsx.h>
#include <algorithm>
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
inline constexpr wchar_t THIS_PC_PATH[] = L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}";

// The path separator, written as a number so no tool can eat a backslash.
inline constexpr wchar_t SEP = static_cast<wchar_t>(92);

struct Entry
{
	std::wstring display;
	std::wstring key; // Name used to build the path (for drives: "D:\")
	bool isDir = false;
	int iconIndex = -1;
};

using EntryList = std::vector<Entry>;

struct LoadResult
{
	HWND hwnd = nullptr;
	unsigned generation = 0;
	int level = 0;
	std::wstring path; // empty = This PC (drives)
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

		if (entry.isDir)
		{
			if (folderIcon < 0)
			{
				folderIcon = GetIconIndex(L"folder", FILE_ATTRIBUTE_DIRECTORY, true);
			}

			entry.iconIndex = folderIcon;
		}
		else
		{
			// Looks the icon up from the extension only, so no file is opened.
			entry.iconIndex = GetIconIndex(name, FILE_ATTRIBUTE_NORMAL, true);
		}

		result->entries.push_back(std::move(entry));
	} while (FindNextFileW(find, &data));

	FindClose(find);

	std::sort(result->entries.begin(), result->entries.end(),
		[](const Entry &a, const Entry &b)
		{
			if (a.isDir != b.isDir)
			{
				return a.isDir;
			}

			return CompareStringOrdinal(a.display.c_str(), -1, b.display.c_str(), -1, TRUE)
				== CSTR_LESS_THAN;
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
			WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 10, 10, parent, nullptr, GetModuleHandle(nullptr),
			strip);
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

	// Called by the main layout: how wide the strip wants to be, given the most it may use.
	int GetDesiredWidth(int maxWidth)
	{
		EnsureCurrent();

		int levels = static_cast<int>(m_levels.size());

		if (levels == 0)
		{
			m_fullCount = 0;
			return 0;
		}

		int columnWidth = Scale(COLUMN_WIDTH);
		int stripWidth = Scale(STRIP_WIDTH);

		int full = levels;

		while (full > 0 && (levels - full) * stripWidth + full * columnWidth > maxWidth)
		{
			full--;
		}

		m_fullCount = full;
		int width = (levels - full) * stripWidth + full * columnWidth;

		return std::min(width, std::max(maxWidth, 0));
	}

private:
	static constexpr int COLUMN_WIDTH = 230;
	static constexpr int STRIP_WIDTH = 26;
	static constexpr int ROW_HEIGHT = 26;

	using Entry = FolderColumnsStripInternal::Entry;

	struct Level
	{
		std::wstring path; // empty = This PC
		std::wstring title;
		std::wstring highlightKey;
		FolderColumnsStripInternal::EntryList entries;
		bool loaded = false;
		int scrollY = 0;
		int highlightIndex = -1;
		RECT rect = {};
		bool isStrip = false;
	};

	struct Colors
	{
		COLORREF background;
		COLORREF separator;
		COLORREF hover;
		COLORREF text;
		COLORREF dimText;
		COLORREF selected;
		COLORREF selectedOld;
		COLORREF selectedText;
	};

	FolderColumnsStrip(BrowserWindow *browser, AppServices *appServices,
		std::function<void()> layoutRequested) :
		m_browser(browser),
		m_themeManager(appServices->GetThemeManager()),
		m_layoutRequested(std::move(layoutRequested))
	{
		m_connections.push_back(appServices->GetNavigationEvents()->AddCommittedObserver(
			[this](const NavigationRequest *)
			{
				if (m_layoutRequested)
				{
					m_layoutRequested();
				}
			},
			NavigationEventScope::ForActiveShellBrowser(*browser)));
	}

	~FolderColumnsStrip()
	{
		if (s_instance == this)
		{
			s_instance = nullptr;
		}

		if (m_font)
		{
			DeleteObject(m_font);
		}

		if (m_verticalFont)
		{
			DeleteObject(m_verticalFont);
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
		case WM_CREATE:
			self->CreateFonts();
			return 0;

		case WM_ERASEBKGND:
			return 1;

		case WM_PAINT:
			self->OnPaint();
			return 0;

		case WM_SIZE:
			InvalidateRect(hwnd, nullptr, FALSE);
			return 0;

		case WM_MOUSEMOVE:
			self->OnMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
			return 0;

		case WM_MOUSELEAVE:
			self->m_tracking = false;
			self->SetHot(-1, -1);
			return 0;

		case WM_LBUTTONUP:
			self->OnClick(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam),
				(GetKeyState(VK_CONTROL) & 0x8000) ? OpenFolderDisposition::ForegroundTab
												   : OpenFolderDisposition::CurrentTab);
			return 0;

		case WM_MBUTTONUP:
			self->OnClick(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam),
				OpenFolderDisposition::BackgroundTab);
			return 0;

		case WM_MOUSEWHEEL:
		{
			POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
			ScreenToClient(hwnd, &pt);
			self->OnWheel(pt.x, pt.y, GET_WHEEL_DELTA_WPARAM(wParam));
			return 0;
		}

		case FolderColumnsStripInternal::WM_LEVEL_LOADED:
			self->OnLevelLoaded(
				reinterpret_cast<FolderColumnsStripInternal::LoadResult *>(lParam));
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

	void CreateFonts()
	{
		LOGFONTW logFont = {};
		GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(logFont), &logFont);
		logFont.lfHeight = -Scale(14);
		m_font = CreateFontIndirectW(&logFont);

		logFont.lfEscapement = 900;
		logFont.lfOrientation = 900;
		m_verticalFont = CreateFontIndirectW(&logFont);
	}

	static COLORREF Adjust(COLORREF color, int amount)
	{
		auto clamp = [](int value) { return std::clamp(value, 0, 255); };
		return RGB(clamp(GetRValue(color) + amount), clamp(GetGValue(color) + amount),
			clamp(GetBValue(color) + amount));
	}

	Colors GetColors() const
	{
		const ColorProvider *provider = m_themeManager->GetCurrentColorProvider();
		COLORREF background = provider->GetBackgroundColor();
		COLORREF text = provider->GetTextColor();

		int luminance =
			(GetRValue(background) * 299 + GetGValue(background) * 587 + GetBValue(background) * 114)
			/ 1000;
		bool dark = luminance < 128;

		Colors colors;
		colors.background = background;
		colors.separator = Adjust(background, dark ? 28 : -30);
		colors.hover = Adjust(background, dark ? 24 : -18);
		colors.text = text;
		colors.dimText = Adjust(text, dark ? -70 : 70);
		colors.selected = GetSysColor(COLOR_HIGHLIGHT);
		colors.selectedOld = Adjust(background, dark ? 50 : -40);
		colors.selectedText = GetSysColor(COLOR_HIGHLIGHTTEXT);
		return colors;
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

	void EnsureCurrent()
	{
		auto *shellBrowser = m_browser->GetActiveShellBrowser();

		if (!shellBrowser)
		{
			return;
		}

		std::wstring path = shellBrowser->GetDirectoryPath();

		if (m_haveCurrent && path == m_currentPath)
		{
			return;
		}

		m_haveCurrent = true;
		m_currentPath = path;
		Rebuild(SplitPath(path));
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
					level.scrollY = old.scrollY;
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
			UpdateHighlight(m_levels[i], false);

			// Parents that are already loaded are kept; the nearest one is always read again, because
			// it is the one that changes (new folder, delete, ...).
			bool nearest = (i + 1 == m_levels.size());

			if (!m_levels[i].loaded || nearest)
			{
				StartLoad(static_cast<int>(i));
			}
		}

		m_hotLevel = -1;
		m_hotRow = -1;

		if (m_hwnd)
		{
			InvalidateRect(m_hwnd, nullptr, FALSE);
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
		UpdateHighlight(level, firstTime);
		InvalidateRect(m_hwnd, nullptr, FALSE);
	}

	void UpdateHighlight(Level &level, bool centerOnIt)
	{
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

		if (level.highlightIndex >= 0 && (centerOnIt || level.scrollY == 0))
		{
			RECT client;
			GetClientRect(m_hwnd, &client);
			int rowHeight = Scale(ROW_HEIGHT);
			level.scrollY = level.highlightIndex * rowHeight - (client.bottom - rowHeight) / 2;
			ClampScroll(level, client.bottom);
		}
	}

	void ClampScroll(Level &level, int viewHeight) const
	{
		int contentHeight = static_cast<int>(level.entries.size()) * Scale(ROW_HEIGHT);
		level.scrollY = std::clamp(level.scrollY, 0, std::max(0, contentHeight - viewHeight));
	}

	// ---- Painting -----------------------------------------------------------------------------

	void ComputeRects(const RECT &client)
	{
		int columnWidth = Scale(COLUMN_WIDTH);
		int stripWidth = Scale(STRIP_WIDTH);
		int levels = static_cast<int>(m_levels.size());
		int x = 0;

		for (int i = 0; i < levels; i++)
		{
			bool isStrip = i < levels - m_fullCount;
			int width = isStrip ? stripWidth : columnWidth;
			m_levels[i].isStrip = isStrip;
			m_levels[i].rect = { x, 0, x + width, client.bottom };
			x += width;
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

		Colors colors = GetColors();
		HBRUSH background = CreateSolidBrush(colors.background);
		FillRect(dc, &client, background);
		DeleteObject(background);

		ComputeRects(client);
		SetBkMode(dc, TRANSPARENT);

		SHFILEINFOW info = {};
		std::wstring sampleName = L"x";
		HIMAGELIST imageList = reinterpret_cast<HIMAGELIST>(SHGetFileInfoW(sampleName.c_str(), 0,
			&info, sizeof(info), SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES));

		HGDIOBJ oldFont = SelectObject(dc, m_font);

		for (size_t i = 0; i < m_levels.size(); i++)
		{
			const Level &level = m_levels[i];
			bool nearest = (i + 1 == m_levels.size());

			if (level.isStrip)
			{
				PaintStrip(dc, level, colors, static_cast<int>(i));
			}
			else
			{
				PaintColumn(dc, level, colors, nearest, imageList, static_cast<int>(i));
			}

			// Separator on the right edge of every column.
			HPEN pen = CreatePen(PS_SOLID, 1, colors.separator);
			HGDIOBJ oldPen = SelectObject(dc, pen);
			MoveToEx(dc, level.rect.right - 1, 0, nullptr);
			LineTo(dc, level.rect.right - 1, client.bottom);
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

	void PaintStrip(HDC dc, const Level &level, const Colors &colors, int index)
	{
		if (m_hotLevel == index && m_hotRow == STRIP_ROW)
		{
			HBRUSH brush = CreateSolidBrush(colors.hover);
			RECT rect = level.rect;
			rect.right -= 1;
			FillRect(dc, &rect, brush);
			DeleteObject(brush);
		}

		// Text reads from the bottom to the top, starting near the top of the strip.
		HGDIOBJ oldFont = SelectObject(dc, m_verticalFont);
		SetTextColor(dc, colors.dimText);

		SIZE size = {};
		GetTextExtentPoint32W(dc, level.title.c_str(), static_cast<int>(level.title.size()), &size);

		int x = level.rect.left + (level.rect.right - level.rect.left - size.cy) / 2;
		int y = std::min(static_cast<int>(level.rect.bottom) - 8,
			static_cast<int>(level.rect.top) + 12 + static_cast<int>(size.cx));

		TextOutW(dc, x, y, level.title.c_str(), static_cast<int>(level.title.size()));
		SelectObject(dc, oldFont);
	}

	void PaintColumn(HDC dc, const Level &level, const Colors &colors, bool nearest,
		HIMAGELIST imageList, int index)
	{
		int rowHeight = Scale(ROW_HEIGHT);
		int iconSize = Scale(16);
		int padding = Scale(8);

		int firstRow = std::max(0, level.scrollY / rowHeight);
		int count = static_cast<int>(level.entries.size());

		IntersectClipRect(dc, level.rect.left, level.rect.top, level.rect.right - 1,
			level.rect.bottom);

		for (int row = firstRow; row < count; row++)
		{
			int top = level.rect.top + row * rowHeight - level.scrollY;

			if (top >= level.rect.bottom)
			{
				break;
			}

			RECT rowRect = { level.rect.left + 2, top, level.rect.right - 3, top + rowHeight };
			bool highlighted = (row == level.highlightIndex);
			bool hot = (m_hotLevel == index && m_hotRow == row);

			if (highlighted || hot)
			{
				COLORREF fill = highlighted ? (nearest ? colors.selected : colors.selectedOld)
											: colors.hover;
				HBRUSH brush = CreateSolidBrush(fill);
				FillRect(dc, &rowRect, brush);
				DeleteObject(brush);
			}

			const Entry &entry = level.entries[row];
			int textLeft = rowRect.left + padding;

			if (imageList && entry.iconIndex >= 0)
			{
				ImageList_DrawEx(imageList, entry.iconIndex, dc, textLeft,
					top + (rowHeight - iconSize) / 2, iconSize, iconSize, CLR_NONE, CLR_NONE,
					ILD_NORMAL);
			}

			textLeft += iconSize + padding;

			SetTextColor(dc,
				highlighted && nearest ? colors.selectedText : colors.text);

			RECT textRect = { textLeft, top, rowRect.right - padding, top + rowHeight };
			DrawTextW(dc, entry.display.c_str(), static_cast<int>(entry.display.size()), &textRect,
				DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
		}
	}

	// ---- Mouse --------------------------------------------------------------------------------

	static constexpr int STRIP_ROW = -2;

	void HitTest(int x, int y, int &levelOut, int &rowOut) const
	{
		levelOut = -1;
		rowOut = -1;

		for (size_t i = 0; i < m_levels.size(); i++)
		{
			const Level &level = m_levels[i];

			if (x < level.rect.left || x >= level.rect.right)
			{
				continue;
			}

			levelOut = static_cast<int>(i);

			if (level.isStrip)
			{
				rowOut = STRIP_ROW;
			}
			else
			{
				int row = (y + level.scrollY) / Scale(ROW_HEIGHT);

				if (y >= 0 && row >= 0 && row < static_cast<int>(level.entries.size()))
				{
					rowOut = row;
				}
			}

			return;
		}
	}

	void SetHot(int level, int row)
	{
		if (level == m_hotLevel && row == m_hotRow)
		{
			return;
		}

		m_hotLevel = level;
		m_hotRow = row;
		InvalidateRect(m_hwnd, nullptr, FALSE);
	}

	void OnMouseMove(int x, int y)
	{
		if (!m_tracking)
		{
			TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, m_hwnd, 0 };
			TrackMouseEvent(&tme);
			m_tracking = true;
		}

		int level;
		int row;
		HitTest(x, y, level, row);
		SetHot(level, row);
	}

	void OnWheel(int x, int y, int delta)
	{
		int levelIndex;
		int row;
		HitTest(x, y, levelIndex, row);

		if (levelIndex < 0 || m_levels[levelIndex].isStrip)
		{
			return;
		}

		RECT client;
		GetClientRect(m_hwnd, &client);

		Level &level = m_levels[levelIndex];
		level.scrollY -= delta * Scale(ROW_HEIGHT) * 3 / WHEEL_DELTA;
		ClampScroll(level, client.bottom);
		InvalidateRect(m_hwnd, nullptr, FALSE);
	}

	void OnClick(int x, int y, OpenFolderDisposition disposition)
	{
		int levelIndex;
		int row;
		HitTest(x, y, levelIndex, row);

		if (levelIndex < 0 || row == -1)
		{
			return;
		}

		const Level &level = m_levels[levelIndex];
		std::wstring target;

		if (row == STRIP_ROW)
		{
			// The strip stands for the folder that is the container of that level.
			target = level.path.empty() ? std::wstring(FolderColumnsStripInternal::THIS_PC_PATH)
										: level.path;
		}
		else
		{
			target = JoinPath(level.path, level.entries[row].key);
		}

		m_browser->OpenItem(target, disposition);

		if (disposition == OpenFolderDisposition::CurrentTab)
		{
			m_browser->FocusActiveTab();
		}
	}

	inline static FolderColumnsStrip *s_instance = nullptr;

	HWND m_hwnd = nullptr;
	BrowserWindow *const m_browser;
	const ThemeManager *const m_themeManager;
	std::function<void()> m_layoutRequested;
	std::vector<boost::signals2::scoped_connection> m_connections;

	HFONT m_font = nullptr;
	HFONT m_verticalFont = nullptr;

	bool m_haveCurrent = false;
	std::wstring m_currentPath;
	std::vector<Level> m_levels;
	int m_fullCount = 0;
	unsigned m_generation = 0;

	bool m_tracking = false;
	int m_hotLevel = -1;
	int m_hotRow = -1;
};
