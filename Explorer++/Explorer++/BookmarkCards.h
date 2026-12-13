// Custom (Surya fork): the left panel shows bookmark "cards" instead of the folder tree.
// Header-only on purpose (no vcxproj change -> fewer upstream merge conflicts).
//
// Every bookmark folder is a rounded card with its bookmarks inside (like OneCommander's
// bookmarks panel). Click a bookmark = open in the current tab, Ctrl+click or middle click = new
// tab. "+" adds the current folder to the card, "..." has rename / delete, "New group" adds a card.
// Right click on a bookmark: open / open in new tab / remove. Bookmarks are the normal Explorer++
// bookmarks (Bookmarks menu / manager).

#pragma once

#include "AppServices.h"
#include "BrowserWindow.h"
#include "ColorProvider.h"
#include "Config.h"
#include "ThemeManager.h"
#include "Bookmarks/BookmarkHelper.h"
#include "Bookmarks/BookmarkItem.h"
#include "Bookmarks/BookmarkTree.h"
#include "NavigationHelper.h"
#include "ShellBrowser/ShellBrowser.h"
#include <shlobj.h>
#include <wil/com.h>
#include <boost/signals2.hpp>
#include <commctrl.h>
#include <shellapi.h>
#include <windowsx.h>
#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

namespace BookmarkCardsInternal
{

inline constexpr wchar_t CLASS_NAME[] = L"Explorer++BookmarkCards";

struct PromptState
{
	std::wstring title;
	std::wstring text;
	bool accepted = false;
};

inline INT_PTR CALLBACK PromptProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	auto *state = reinterpret_cast<PromptState *>(GetWindowLongPtrW(hwnd, DWLP_USER));

	switch (msg)
	{
	case WM_INITDIALOG:
	{
		state = reinterpret_cast<PromptState *>(lParam);
		SetWindowLongPtrW(hwnd, DWLP_USER, reinterpret_cast<LONG_PTR>(state));
		SetWindowTextW(hwnd, state->title.c_str());

		RECT rect = { 0, 0, 320, 90 };
		AdjustWindowRectEx(&rect, static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE)), FALSE,
			static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE)));
		SetWindowPos(hwnd, nullptr, 0, 0, rect.right - rect.left, rect.bottom - rect.top,
			SWP_NOMOVE | SWP_NOZORDER);

		auto font = reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT));
		HWND edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", state->text.c_str(),
			WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 10, 12, 300, 24, hwnd,
			reinterpret_cast<HMENU>(1001), GetModuleHandle(nullptr), nullptr);
		HWND ok = CreateWindowExW(0, L"BUTTON", L"OK",
			WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 150, 50, 75, 26, hwnd,
			reinterpret_cast<HMENU>(IDOK), GetModuleHandle(nullptr), nullptr);
		HWND cancel = CreateWindowExW(0, L"BUTTON", L"Cancel",
			WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 235, 50, 75, 26, hwnd,
			reinterpret_cast<HMENU>(IDCANCEL), GetModuleHandle(nullptr), nullptr);
		SendMessageW(edit, WM_SETFONT, font, TRUE);
		SendMessageW(ok, WM_SETFONT, font, TRUE);
		SendMessageW(cancel, WM_SETFONT, font, TRUE);
		SendMessageW(edit, EM_SETSEL, 0, -1);
		SetFocus(edit);
		return FALSE;
	}

	case WM_COMMAND:
		if (LOWORD(wParam) == IDOK)
		{
			wchar_t buffer[256] = {};
			GetDlgItemTextW(hwnd, 1001, buffer, static_cast<int>(std::size(buffer)));
			state->text = buffer;
			state->accepted = true;
			EndDialog(hwnd, IDOK);
			return TRUE;
		}
		else if (LOWORD(wParam) == IDCANCEL)
		{
			EndDialog(hwnd, IDCANCEL);
			return TRUE;
		}
		break;

	case WM_CLOSE:
		EndDialog(hwnd, IDCANCEL);
		return TRUE;
	}

	return FALSE;
}

// A small "type a name" dialog. Returns the text if OK was pressed.
inline bool PromptText(HWND parent, const std::wstring &title, std::wstring &text)
{
	PromptState state;
	state.title = title;
	state.text = text;

	alignas(DWORD) BYTE buffer[64] = {};
	auto *dialogTemplate = reinterpret_cast<DLGTEMPLATE *>(buffer);
	dialogTemplate->style = DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU;
	dialogTemplate->cx = 100;
	dialogTemplate->cy = 50;

	DialogBoxIndirectParamW(GetModuleHandle(nullptr), dialogTemplate, parent, PromptProc,
		reinterpret_cast<LPARAM>(&state));

	if (state.accepted && !state.text.empty())
	{
		text = state.text;
		return true;
	}

	return false;
}

}

class BookmarkCards
{
public:
	// The returned window owns this object (it deletes itself when the window is destroyed).
	static HWND Create(HWND parent, BrowserWindow *browser, AppServices *appServices)
	{
		RegisterWindowClass();

		auto *cards = new BookmarkCards(browser, appServices);
		cards->m_hwnd = CreateWindowExW(0, BookmarkCardsInternal::CLASS_NAME, L"",
			WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_VSCROLL, 0, 0, 100, 100, parent, nullptr,
			GetModuleHandle(nullptr), cards);
		return cards->m_hwnd;
	}

private:
	struct ItemEntry
	{
		std::wstring guid;
		std::wstring name;
		int indent = 0;
		bool clickable = true;
		RECT rect = {};
	};

	struct Card
	{
		std::wstring guid;
		std::wstring title;
		bool isPermanent = false;
		std::vector<ItemEntry> items;
		RECT rect = {};
		RECT dotsRect = {};
		RECT plusRect = {};
	};

	enum class HitType
	{
		None,
		Item,
		Dots,
		Plus,
		NewGroup
	};

	struct Hit
	{
		HitType type = HitType::None;
		int card = -1;
		int item = -1;
	};

	enum MenuId
	{
		MENU_OPEN = 1,
		MENU_OPEN_NEW_TAB,
		MENU_REMOVE,
		MENU_RENAME,
		MENU_DELETE_CARD,
		MENU_ADD_CURRENT
	};

	BookmarkCards(BrowserWindow *browser, AppServices *appServices) :
		m_browser(browser),
		m_tree(appServices->GetBookmarkTree()),
		m_themeManager(appServices->GetThemeManager())
	{
		// Custom: keep the bookmark panel fonts in sync with the main font (Ctrl +/-).
		m_connections.push_back(appServices->GetConfig()->mainFont.addObserver(
			[this] { CreateFonts(); Rebuild(); }));

		// Any change to the bookmarks simply rebuilds the cards.
		auto rebuild = [this](auto &&...) { Rebuild(); };
		m_connections.push_back(m_tree->bookmarkItemAddedSignal.AddObserver(rebuild));
		m_connections.push_back(m_tree->bookmarkItemUpdatedSignal.AddObserver(rebuild));
		m_connections.push_back(m_tree->bookmarkItemMovedSignal.AddObserver(rebuild));
		m_connections.push_back(m_tree->bookmarkItemRemovedSignal.AddObserver(rebuild));
	}

	~BookmarkCards()
	{
		if (m_font)
		{
			DeleteObject(m_font);
		}

		if (m_boldFont)
		{
			DeleteObject(m_boldFont);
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
		windowClass.style = CS_DBLCLKS;
		windowClass.lpfnWndProc = WndProc;
		windowClass.hInstance = GetModuleHandle(nullptr);
		windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
		windowClass.lpszClassName = BookmarkCardsInternal::CLASS_NAME;
		RegisterClassExW(&windowClass);
	}

	static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		BookmarkCards *self = nullptr;

		if (msg == WM_NCCREATE)
		{
			self = reinterpret_cast<BookmarkCards *>(
				reinterpret_cast<CREATESTRUCTW *>(lParam)->lpCreateParams);
			self->m_hwnd = hwnd;
			SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
		}
		else
		{
			self = reinterpret_cast<BookmarkCards *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
		}

		if (!self)
		{
			return DefWindowProcW(hwnd, msg, wParam, lParam);
		}

		switch (msg)
		{
		case WM_CREATE:
			self->CreateFonts();
			self->Rebuild();
			return 0;

		case WM_ERASEBKGND:
			return 1;

		case WM_PAINT:
			self->OnPaint();
			return 0;

		case WM_SIZE:
			self->UpdateLayout();
			InvalidateRect(hwnd, nullptr, FALSE);
			return 0;

		case WM_MOUSEMOVE:
			self->OnMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
			return 0;

		case WM_MOUSELEAVE:
			self->m_tracking = false;
			self->SetHot({});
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

		case WM_CONTEXTMENU:
			self->OnContextMenu(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
			return 0;

		case WM_MOUSEWHEEL:
			self->ScrollTo(self->m_scrollY
				- GET_WHEEL_DELTA_WPARAM(wParam) * self->Scale(40) / WHEEL_DELTA);
			return 0;

		case WM_VSCROLL:
			self->OnVScroll(LOWORD(wParam));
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

	// ---- Metrics and colors -------------------------------------------------------------------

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
		if (m_font)
		{
			DeleteObject(m_font);
			m_font = nullptr;
		}

		if (m_boldFont)
		{
			DeleteObject(m_boldFont);
			m_boldFont = nullptr;
		}

		LOGFONTW logFont = {};
		GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(logFont), &logFont);
		logFont.lfHeight = -Scale(13);
		m_font = CreateFontIndirectW(&logFont);

		logFont.lfWeight = FW_BOLD;
		m_boldFont = CreateFontIndirectW(&logFont);
	}

	struct Colors
	{
		COLORREF background;
		COLORREF card;
		COLORREF hover;
		COLORREF text;
	};

	static COLORREF Adjust(COLORREF color, int amount)
	{
		auto clamp = [](int value) { return std::clamp(value, 0, 255); };
		return RGB(clamp(GetRValue(color) + amount), clamp(GetGValue(color) + amount),
			clamp(GetBValue(color) + amount));
	}

	Colors GetColors() const
	{
		COLORREF background;
		COLORREF text;

		const ColorProvider *provider = m_themeManager->GetCurrentColorProvider();
		background = provider->GetBackgroundColor();
		text = provider->GetTextColor();

		int luminance =
			(GetRValue(background) * 299 + GetGValue(background) * 587 + GetBValue(background) * 114)
			/ 1000;
		bool dark = luminance < 128;

		Colors colors;
		colors.background = background;
		colors.card = Adjust(background, dark ? 14 : -10);
		colors.hover = Adjust(background, dark ? 34 : -28);
		colors.text = text;
		return colors;
	}

	// ---- Model --------------------------------------------------------------------------------

	void Rebuild()
	{
		m_cards.clear();

		const BookmarkItem *permanentFolders[] = { m_tree->GetBookmarksToolbarFolder(),
			m_tree->GetBookmarksMenuFolder(), m_tree->GetOtherBookmarksFolder() };

		for (const BookmarkItem *permanent : permanentFolders)
		{
			// Bookmarks directly inside a permanent folder form one card (only if there are any)...
			Card directCard;
			directCard.guid = permanent->GetGUID();
			directCard.title = permanent->GetName();
			directCard.isPermanent = true;

			for (const auto &child : permanent->GetChildren())
			{
				if (child->IsBookmark())
				{
					directCard.items.push_back({ child->GetGUID(), child->GetName(), 0, true });
				}
			}

			if (!directCard.items.empty())
			{
				m_cards.push_back(std::move(directCard));
			}

			// ...and every folder inside it is a card of its own.
			for (const auto &child : permanent->GetChildren())
			{
				if (child->IsFolder())
				{
					Card card;
					card.guid = child->GetGUID();
					card.title = child->GetName();
					AddFolderContents(card, child.get(), 0);
					m_cards.push_back(std::move(card));
				}
			}
		}

		if (m_hwnd)
		{
			UpdateLayout();
			InvalidateRect(m_hwnd, nullptr, FALSE);
		}
	}

	void AddFolderContents(Card &card, const BookmarkItem *folder, int indent)
	{
		for (const auto &child : folder->GetChildren())
		{
			if (child->IsBookmark())
			{
				card.items.push_back({ child->GetGUID(), child->GetName(), indent, true });
			}
			else
			{
				card.items.push_back({ child->GetGUID(), child->GetName() + L" \u25B8", indent, false });
				AddFolderContents(card, child.get(), indent + 1);
			}
		}
	}

	// ---- Layout -------------------------------------------------------------------------------

	int MarginSize() const
	{
		return Scale(10);
	}

	int HeaderHeight() const
	{
		return Scale(32);
	}

	int ItemHeight() const
	{
		return Scale(26);
	}

	void UpdateLayout()
	{
		if (!m_hwnd)
		{
			return;
		}

		RECT client;
		GetClientRect(m_hwnd, &client);

		int margin = MarginSize();
		int width = client.right - client.left;
		int y = margin;
		int buttonSize = Scale(22);

		for (auto &card : m_cards)
		{
			int cardHeight = HeaderHeight() + static_cast<int>(card.items.size()) * ItemHeight()
				+ Scale(6);
			card.rect = { margin, y, width - margin, y + cardHeight };

			card.plusRect = { card.rect.right - Scale(8) - buttonSize,
				card.rect.top + (HeaderHeight() - buttonSize) / 2, card.rect.right - Scale(8),
				card.rect.top + (HeaderHeight() + buttonSize) / 2 };
			card.dotsRect = { card.plusRect.left - Scale(4) - buttonSize, card.plusRect.top,
				card.plusRect.left - Scale(4), card.plusRect.bottom };

			int itemY = card.rect.top + HeaderHeight();

			for (auto &item : card.items)
			{
				item.rect = { card.rect.left + Scale(6), itemY, card.rect.right - Scale(6),
					itemY + ItemHeight() };
				itemY += ItemHeight();
			}

			y += cardHeight + margin;
		}

		m_newGroupRect = { margin, y, width - margin, y + Scale(34) };
		m_contentHeight = y + Scale(34) + margin;

		int viewHeight = client.bottom - client.top;
		m_scrollY = std::clamp<int>(m_scrollY, 0, std::max<int>(0, m_contentHeight - viewHeight));

		SCROLLINFO scrollInfo = {};
		scrollInfo.cbSize = sizeof(scrollInfo);
		scrollInfo.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
		scrollInfo.nMin = 0;
		scrollInfo.nMax = m_contentHeight;
		scrollInfo.nPage = viewHeight;
		scrollInfo.nPos = m_scrollY;
		SetScrollInfo(m_hwnd, SB_VERT, &scrollInfo, TRUE);
	}

	void ScrollTo(int newY)
	{
		RECT client;
		GetClientRect(m_hwnd, &client);
		int maxScroll = std::max<int>(0, m_contentHeight - static_cast<int>(client.bottom - client.top));
		newY = std::clamp(newY, 0, maxScroll);

		if (newY != m_scrollY)
		{
			m_scrollY = newY;
			SetScrollPos(m_hwnd, SB_VERT, m_scrollY, TRUE);
			InvalidateRect(m_hwnd, nullptr, FALSE);
		}
	}

	void OnVScroll(int code)
	{
		RECT client;
		GetClientRect(m_hwnd, &client);
		int page = client.bottom - client.top;

		switch (code)
		{
		case SB_LINEUP:
			ScrollTo(m_scrollY - Scale(30));
			break;

		case SB_LINEDOWN:
			ScrollTo(m_scrollY + Scale(30));
			break;

		case SB_PAGEUP:
			ScrollTo(m_scrollY - page);
			break;

		case SB_PAGEDOWN:
			ScrollTo(m_scrollY + page);
			break;

		case SB_THUMBTRACK:
		case SB_THUMBPOSITION:
		{
			SCROLLINFO scrollInfo = {};
			scrollInfo.cbSize = sizeof(scrollInfo);
			scrollInfo.fMask = SIF_TRACKPOS;
			GetScrollInfo(m_hwnd, SB_VERT, &scrollInfo);
			ScrollTo(scrollInfo.nTrackPos);
		}
		break;
		}
	}

	// ---- Hit testing --------------------------------------------------------------------------

	static bool Inside(const RECT &rect, int x, int y)
	{
		POINT point = { x, y };
		return PtInRect(&rect, point) != FALSE;
	}

	Hit HitTest(int clientX, int clientY) const
	{
		int x = clientX;
		int y = clientY + m_scrollY;
		Hit hit;

		for (size_t cardIndex = 0; cardIndex < m_cards.size(); cardIndex++)
		{
			const Card &card = m_cards[cardIndex];

			if (!Inside(card.rect, x, y))
			{
				continue;
			}

			hit.card = static_cast<int>(cardIndex);

			if (Inside(card.plusRect, x, y))
			{
				hit.type = HitType::Plus;
				return hit;
			}

			if (Inside(card.dotsRect, x, y))
			{
				hit.type = HitType::Dots;
				return hit;
			}

			for (size_t itemIndex = 0; itemIndex < card.items.size(); itemIndex++)
			{
				if (Inside(card.items[itemIndex].rect, x, y))
				{
					hit.type = HitType::Item;
					hit.item = static_cast<int>(itemIndex);
					return hit;
				}
			}

			return hit;
		}

		if (Inside(m_newGroupRect, x, y))
		{
			hit.type = HitType::NewGroup;
		}

		return hit;
	}

	static bool SameHit(const Hit &a, const Hit &b)
	{
		return a.type == b.type && a.card == b.card && a.item == b.item;
	}

	void SetHot(const Hit &hit)
	{
		if (!SameHit(hit, m_hot))
		{
			m_hot = hit;
			InvalidateRect(m_hwnd, nullptr, FALSE);
		}
	}

	void OnMouseMove(int x, int y)
	{
		if (!m_tracking)
		{
			TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE, m_hwnd, 0 };
			TrackMouseEvent(&track);
			m_tracking = true;
		}

		SetHot(HitTest(x, y));
	}

	// ---- Painting -----------------------------------------------------------------------------

	void FillRounded(HDC hdc, const RECT &rect, COLORREF color, int radius)
	{
		HBRUSH brush = CreateSolidBrush(color);
		HGDIOBJ oldBrush = SelectObject(hdc, brush);
		HGDIOBJ oldPen = SelectObject(hdc, GetStockObject(NULL_PEN));
		RoundRect(hdc, rect.left, rect.top, rect.right + 1, rect.bottom + 1, radius, radius);
		SelectObject(hdc, oldPen);
		SelectObject(hdc, oldBrush);
		DeleteObject(brush);
	}

	void DrawGlyphs(HDC hdc, const RECT &dotsRect, const RECT &plusRect, COLORREF color)
	{
		HBRUSH brush = CreateSolidBrush(color);
		HPEN pen = CreatePen(PS_SOLID, std::max(1, Scale(2)), color);
		HGDIOBJ oldPen = SelectObject(hdc, pen);

		// "..." (three dots)
		int centerY = (dotsRect.top + dotsRect.bottom) / 2;
		int centerX = (dotsRect.left + dotsRect.right) / 2;
		int dot = std::max(1, Scale(2));

		for (int i = -1; i <= 1; i++)
		{
			RECT dotRect = { centerX + i * Scale(6) - dot, centerY - dot,
				centerX + i * Scale(6) + dot, centerY + dot };
			FillRect(hdc, &dotRect, brush);
		}

		// "+"
		int plusX = (plusRect.left + plusRect.right) / 2;
		int plusY = (plusRect.top + plusRect.bottom) / 2;
		int arm = Scale(6);
		MoveToEx(hdc, plusX - arm, plusY, nullptr);
		LineTo(hdc, plusX + arm + 1, plusY);
		MoveToEx(hdc, plusX, plusY - arm, nullptr);
		LineTo(hdc, plusX, plusY + arm + 1);

		SelectObject(hdc, oldPen);
		DeleteObject(pen);
		DeleteObject(brush);
	}

	void OnPaint()
	{
		PAINTSTRUCT ps;
		HDC screenDc = BeginPaint(m_hwnd, &ps);

		RECT client;
		GetClientRect(m_hwnd, &client);

		HDC hdc = CreateCompatibleDC(screenDc);
		HBITMAP bitmap = CreateCompatibleBitmap(screenDc, client.right, client.bottom);
		HGDIOBJ oldBitmap = SelectObject(hdc, bitmap);

		Colors colors = GetColors();

		HBRUSH backgroundBrush = CreateSolidBrush(colors.background);
		FillRect(hdc, &client, backgroundBrush);
		DeleteObject(backgroundBrush);

		SetBkMode(hdc, TRANSPARENT);
		SetTextColor(hdc, colors.text);
		OffsetViewportOrgEx(hdc, 0, -m_scrollY, nullptr);

		int radius = Scale(10);

		// System small image list for item icons.
		wil::com_ptr_nothrow<IImageList> imageList;
		SHGetImageList(SHIL_SMALL, IID_PPV_ARGS(&imageList));

		for (size_t cardIndex = 0; cardIndex < m_cards.size(); cardIndex++)
		{
			const Card &card = m_cards[cardIndex];

			FillRounded(hdc, card.rect, colors.card, radius);

			// Header.
			SelectObject(hdc, m_boldFont);
			RECT titleRect = { card.rect.left + Scale(12), card.rect.top, card.dotsRect.left,
				card.rect.top + HeaderHeight() };
			DrawTextW(hdc, card.title.c_str(), -1, &titleRect,
				DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);

			bool dotsHot = m_hot.type == HitType::Dots && m_hot.card == static_cast<int>(cardIndex);
			bool plusHot = m_hot.type == HitType::Plus && m_hot.card == static_cast<int>(cardIndex);

			if (dotsHot)
			{
				FillRounded(hdc, card.dotsRect, colors.hover, Scale(6));
			}

			if (plusHot)
			{
				FillRounded(hdc, card.plusRect, colors.hover, Scale(6));
			}

			DrawGlyphs(hdc, card.dotsRect, card.plusRect, colors.text);

			// Items.
			SelectObject(hdc, m_font);

			for (size_t itemIndex = 0; itemIndex < card.items.size(); itemIndex++)
			{
				const ItemEntry &item = card.items[itemIndex];

				if (item.clickable && m_hot.type == HitType::Item
					&& m_hot.card == static_cast<int>(cardIndex)
					&& m_hot.item == static_cast<int>(itemIndex))
				{
					FillRounded(hdc, item.rect, colors.hover, Scale(6));
				}

				int iconSize = Scale(16);
				int textLeft = item.rect.left + Scale(8) + item.indent * Scale(14);

				if (imageList && item.clickable)
				{
					// Custom: use the item's own path icon instead of a generic folder icon,
					// so Dropbox/Recycle Bin/etc. folders show their real icons.
					int iconIndex = -1;

					if (const auto *bookmarkItem =
							m_tree->MaybeGetBookmarkItemById(item.guid))
					{
						SHFILEINFOW fileInfo = {};
						if (SHGetFileInfoW(bookmarkItem->GetLocation().c_str(),
								FILE_ATTRIBUTE_DIRECTORY, &fileInfo, sizeof(fileInfo),
								SHGFI_SYSICONINDEX | SHGFI_SMALLICON)
							!= 0)
						{
							iconIndex = fileInfo.iIcon;
						}
					}

					if (iconIndex >= 0)
					{
						imageList->Draw(iconIndex, hdc, textLeft,
							item.rect.top + (ItemHeight() - iconSize) / 2, ILD_TRANSPARENT);
					}
				}

				RECT textRect = { textLeft + iconSize + Scale(6), item.rect.top, item.rect.right - Scale(6),
					item.rect.bottom };

				if (!item.clickable)
				{
					textRect.left = textLeft;
				}

				DrawTextW(hdc, item.name.c_str(), -1, &textRect,
					DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
			}
		}

		// "New group" button.
		bool newGroupHot = m_hot.type == HitType::NewGroup;
		FillRounded(hdc, m_newGroupRect, newGroupHot ? colors.hover : colors.card, radius);
		SelectObject(hdc, m_font);
		DrawTextW(hdc, L"New group", -1, &m_newGroupRect,
			DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);

		SetViewportOrgEx(hdc, 0, 0, nullptr);
		BitBlt(screenDc, 0, 0, client.right, client.bottom, hdc, 0, 0, SRCCOPY);

		SelectObject(hdc, oldBitmap);
		DeleteObject(bitmap);
		DeleteDC(hdc);
		EndPaint(m_hwnd, &ps);
	}

	// ---- Actions ------------------------------------------------------------------------------

	BookmarkItem *FindItem(const std::wstring &guid) const
	{
		return m_tree->MaybeGetBookmarkItemById(guid);
	}

	void OnClick(int x, int y, OpenFolderDisposition disposition)
	{
		Hit hit = HitTest(x, y);

		switch (hit.type)
		{
		case HitType::Item:
		{
			const ItemEntry &item = m_cards[hit.card].items[hit.item];
			auto *bookmark = item.clickable ? FindItem(item.guid) : nullptr;

			if (bookmark && bookmark->IsBookmark())
			{
				BookmarkHelper::OpenBookmarkItemWithDisposition(bookmark, disposition, m_browser);
			}
		}
		break;

		case HitType::Plus:
			AddCurrentFolder(FindItem(m_cards[hit.card].guid));
			break;

		case HitType::Dots:
			ShowCardMenu(hit.card);
			break;

		case HitType::NewGroup:
			NewGroup();
			break;

		case HitType::None:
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

	void NewGroup()
	{
		std::wstring name = L"New group";

		if (BookmarkCardsInternal::PromptText(m_hwnd, L"New group", name))
		{
			m_tree->AddBookmarkItem(m_tree->GetBookmarksToolbarFolder(),
				std::make_unique<BookmarkItem>(std::wstring_view(name)));
		}
	}

	void ShowCardMenu(int cardIndex)
	{
		const Card &card = m_cards[cardIndex];
		POINT point = { card.dotsRect.left, card.dotsRect.bottom - m_scrollY };
		ClientToScreen(m_hwnd, &point);

		HMENU menu = CreatePopupMenu();
		AppendMenuW(menu, MF_STRING, MENU_ADD_CURRENT, L"Add current folder");

		if (!card.isPermanent)
		{
			AppendMenuW(menu, MF_STRING, MENU_RENAME, L"Rename group");
			AppendMenuW(menu, MF_STRING, MENU_DELETE_CARD, L"Delete group");
		}

		int command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0,
			m_hwnd, nullptr);
		DestroyMenu(menu);

		BookmarkItem *folder = FindItem(card.guid);

		if (!folder)
		{
			return;
		}

		if (command == MENU_ADD_CURRENT)
		{
			AddCurrentFolder(folder);
		}
		else if (command == MENU_RENAME)
		{
			std::wstring name = folder->GetName();

			if (BookmarkCardsInternal::PromptText(m_hwnd, L"Rename group", name))
			{
				folder->SetName(name);
			}
		}
		else if (command == MENU_DELETE_CARD)
		{
			if (MessageBoxW(m_hwnd, L"Delete this group and all bookmarks in it?", L"Delete group",
					MB_YESNO | MB_ICONQUESTION)
				== IDYES)
			{
				m_tree->RemoveBookmarkItem(folder);
			}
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

		ScreenToClient(m_hwnd, &clientPoint);
		Hit hit = HitTest(clientPoint.x, clientPoint.y);

		if (hit.type != HitType::Item)
		{
			return;
		}

		const ItemEntry &item = m_cards[hit.card].items[hit.item];
		BookmarkItem *bookmark = item.clickable ? FindItem(item.guid) : nullptr;

		if (!bookmark || !bookmark->IsBookmark())
		{
			return;
		}

		HMENU menu = CreatePopupMenu();
		AppendMenuW(menu, MF_STRING, MENU_OPEN, L"Open");
		AppendMenuW(menu, MF_STRING, MENU_OPEN_NEW_TAB, L"Open in new tab");
		AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
		AppendMenuW(menu, MF_STRING, MENU_REMOVE, L"Remove this bookmark");

		int command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenX, screenY, 0,
			m_hwnd, nullptr);
		DestroyMenu(menu);

		switch (command)
		{
		case MENU_OPEN:
			BookmarkHelper::OpenBookmarkItemWithDisposition(bookmark,
				OpenFolderDisposition::CurrentTab, m_browser);
			break;

		case MENU_OPEN_NEW_TAB:
			BookmarkHelper::OpenBookmarkItemWithDisposition(bookmark,
				OpenFolderDisposition::ForegroundTab, m_browser);
			break;

		case MENU_REMOVE:
			m_tree->RemoveBookmarkItem(bookmark);
			break;
		}
	}

	HWND m_hwnd = nullptr;
	BrowserWindow *m_browser;
	BookmarkTree *m_tree;
	const ThemeManager *m_themeManager;
	std::vector<Card> m_cards;
	RECT m_newGroupRect = {};
	int m_contentHeight = 0;
	int m_scrollY = 0;
	Hit m_hot;
	bool m_tracking = false;
	HFONT m_font = nullptr;
	HFONT m_boldFont = nullptr;
	std::vector<boost::signals2::scoped_connection> m_connections;
};
