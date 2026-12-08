# CUSTOMIZATIONS.md

Har custom feature: kya kiya, kaunsi files badli/judi, aur kyun.
(Naya code jitna ho sake nayi files me; purani Explorer++ files me chhote badlaav.)

## Build
- **`.github/workflows/custom-build.yml`** (nayi file): sirf Release x64 build, artifact upload, `v*` tag par GitHub Release. Upstream ki `build.yml` ko chheda nahi.

## V1
### Settings exe ke saath (registry nahi)
- `Explorer++/Explorer++/App.h`: `m_saveLocation` default `Registry` -> `ConfigFile`. Settings `config.xml` me (exe ke saath), file na ho to save par ban jaati hai.

### Default view = Details
- `Explorer++/Explorer++/ShellBrowser/FolderSettings.h`: `FolderSettings::viewMode` default `Icons` -> `Details`.

### Poori row select + gridlines off
- `Explorer++/Explorer++/Config.h`: `useFullRowSelect` default `false` -> `true`.
- `Explorer++/Explorer++/ShellBrowser/FolderSettings.h`: `showGridlines` default `true` -> `false`.

### View/sort yaad rakhna (V1-1)
- Nayi file `Explorer++/Explorer++/FolderViewMemory.h` (header-only): folder-wise view/sort `folderviews.txt` me (exe ke saath).
- `ShellBrowser/BrowsingHandler.cpp` (ChangeFolders me restore, `RememberFolderView()`), `ShellBrowserImpl.h/.cpp`, `ColumnManager.cpp` (header click par save). Naye tab ke liye `config.defaultFolderSettings` bhi update hota hai.
- `ConfigXmlStorage.cpp`: `SortModeGlobal` save/load.

### Type karte hi filter (V1-2)
- `ShellBrowser/Filtering.cpp` (`OnListViewChar`, `SetTypeFilter`, `MatchesTypeFilter`), `ListView.cpp` (WM_CHAR, Backspace/Esc, "Filter: ..." label), `BrowsingHandler.cpp`, `ShellBrowserImpl.h`.
- `.pdf` = sirf extension; baaki shabd naam me (kisi bhi order me). Folder bhi filter hote hain.

### Ago columns + % full (V1-4, V1-6)
- Nayi file `ShellBrowser/AgeColumns.h`; rang `agecolors.txt` (exe ke saath) se badal sakte hain.
- `Columns.h`, `ColumnXmlStorage.cpp`, `DefaultColumns.h`, `ColumnHelper.cpp`, `ColumnManager.cpp`, `ColumnDataRetrieval.cpp`, `ListView.cpp` (rang).
- % full ka sort abhi "free space" jaisa chalta hai.

### Arrow keys (V1-7)
- `ShellBrowser/ListView.cpp`: Details view me, kuch selected ho to Right = folder kholo, Left = parent.

### Folder size Everything se + selected size (V1-5, V1-9)
- Nayi file `EverythingClient.h` (Everything64.dll runtime pe load, "Everything not running" message). DLL build me download hoke zip me jaati hai.
- `ColumnDataRetrieval.cpp`, `FolderSettings.h` (`showFolderSizes` default ON), `StatusBar.cpp`, `ShellBrowserImpl.cpp/.h` (`GetSelectedFoldersSize`).

### Shortcut editor (V1-12)
- Nayi file `ShortcutEditor.h`; Tools menu me "Shortcuts..." (`ToolsMenu.cpp`), startup par apply (`App.cpp`). Settings `shortcuts.txt` (exe ke saath).

### Bookmark cards (V1-8)
- Nayi file `BookmarkCards.h`; `Explorer++.cpp` (`CreateFolderControls`) me folder tree ki jagah cards.

### Round 2 (testing ke baad)
- Ago columns ab rang ke box me (`AgeColumns.h` `DrawAgeCell`, `ListView.cpp` custom draw); `% full` progress bar (`DrawPercentBar`). `agecolors.txt` v2 (bar rang + `barthreshold`).
- Right arrow drives/virtual folders par bhi (`ListView.cpp`).
- Ctrl+T hamesha This PC (`TabHandler.cpp` `OnNewTab`).
- Copy path (`copy_file_paths`): kuch selected nahi to current folder ka path (`ShellBrowserImpl.cpp`).
- Settings registry se kabhi load nahi hoti (`App.cpp` `LoadSettings`).
- Bookmark cards: empty card ka hint row, right-click menu (add current folder / remove / new card) (`BookmarkCards.h`).

### Round 3
- Selection/rules: pehla item select (folder khulne par), filter me selection ka rule (`Filtering.cpp`, `BrowsingHandler.cpp`), gehra selection rang (`ListView.cpp` custom draw, `agecolors.txt`).
- Ago format: d / mo / y (`AgeColumns.h`).
- OneCommander themes: nayi file `OcTheme.h`, theme files `Themes/*_OC_theme.txt` (build me exe ke saath `themes` folder me), Tools > Themes... (`ToolsMenu.cpp`), `theme.txt`.
- Gridlines hamesha band (`App.cpp`).

### Round 4
- OneCommander themes (`OcTheme.h`, `Themes/`, Tools > Themes) aur custom selection rang HATA diye. Selection ab Explorer++ ka normal. Default theme = Dark (`Config.h`).
- Bookmark cards ka naya design: rounded cards, "..." / "+" buttons, New group (`BookmarkCards.h`, khud ki window).

### V2
- Ctrl+Shift+N: `NewFolderDialog.h`, `CustomCommandIds.h` (+ `DefaultAccelerators.cpp`, `AcceleratorMappings.h`, `MainWndSwitch.cpp`). Shift+Enter ke baad folder list manual reload hoti hai.
- Right side preview pane: purana "display window" ab default vertical (right side) (`Config.h`), aur usme folder/selected folder size Everything se (`DisplayWindow.cpp`).

### Round 5
- Fixed column widths + default columns Name, Type, Modified ago, Size (`ColumnWidths.h`, `columns.txt`; `DefaultColumns.h`, `ColumnManager.cpp`, `ListView.cpp`, `App.cpp`).
- Address bar hidden; Ctrl+L / Alt+D show it + select all, hides on focus loss (`AddressBarAutoHide.h`, `BrowserCommandController.cpp`, `AddressBarView.cpp`, `App.cpp`).
- Ctrl+F search uses Everything (`SearchDialog.cpp`, `EverythingClient.h` `Search`); fallback = purane search with `*text*`.

### V3 - folder columns
- Parent folders as name-only columns left of the open folder's list; the open list is pinned right with its fixed column widths; newest parent = Name column width (`columns.txt`), older ones 15% narrower each, then thin vertical strips (`FolderColumnsStrip.h`; `MsgHandler.cpp` layout, `Explorer++.cpp`, `TabHandler.cpp` re-layout on tab switch).
- Options > Appearance checkbox "Show parent folders as columns on the left" (`Config.h` `showFolderColumns`, `ConfigXmlStorage.cpp`, `AppearanceOptionsPage.cpp`, `Explorer++.rc`, `resource.h` `IDC_OPTIONS_FOLDER_COLUMNS`). Unchecked = only the open folder, like before.
- "Always open in new tab" forced off (`App.cpp`). Size label "B" instead of "bytes" (`StringHelper.cpp`).
- `get_build.py` (project root) downloads the latest build into `explorerpp_custom_x64`.
