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

### Round 6 - UI polish (pehla pass)
- Breadcrumb poora address bar cover karta hai; combo ka folder icon khud draw hota hai (`Breadcrumb.h` `Reposition`, `ReadComboIcon`, `IconWidth`). Pehle icon + text ka hissa aur upar-neeche ki patli strip dikh rahi thi.
- In-app toast: window ke bottom-center me (`parentRect.bottom - height - 64`), 0.5 sec me gayab (`Toast.h` `HIDE_AFTER_MS` 3500 -> 500).
- Naya dark palette (`DarkModeColorProvider.h`): background 32 -> 28, border 120 -> 48, selected grey 100 -> accent tint `RGB(48,76,126)`, hot row 71 -> 38, tab bar/background thoda gehra.
- Light theme me selected row ka halka accent tint `RGB(214,230,253)` (`LightModeColorProvider.cpp`).
- Selected row ke left edge par 3 px accent bar, saare view modes me (`ListView.cpp` `CDDS_ITEMPOSTPAINT` + `CDRF_NOTIFYPOSTPAINT` har `ITEMPREPAINT` return path me).
- Roomier rows: font ke hisaab se height + thoda room (`ListView.cpp` `SetCustomRowHeight`, `ShellBrowserImpl.h`); `WM_SETFONT` / `WM_DPICHANGED` par refresh.
- `build_and_get.py` (project root): commit + push + build wait + exe download `D:\Temp\Explore++`.

### Round 7 - speed (filter) + toast polish
- Type-to-filter ka lag khatam: typing ab buffer me jaati hai aur list ek hi baar filter hoti hai (120 ms debounce, `Filtering.cpp` `OnListViewChar`, `ListView.cpp` `WM_TIMER`). Naya filter purane ka extension ho (jaise "pd" -> "pdf") to sirf dikh rahe items check hote hain, saare hidden items dobara insert nahi hote (`SetTypeFilter`). Filter ka lowercase ek baar banta hai, har item par nahi (`m_typeFilterLower`). Folder badalne par buffer bhi saaf (`BrowsingHandler.cpp`).
- "Filter: ..." label typed characters turant dikhata hai (apply delay ke baad bhi).
- Folder size ab UI thread par block nahi karta: ek background thread Everything se poochta hai, result aane par preview me jud jaata hai (`DisplayWindow.cpp`, `DisplayWindowView.h` generation + line count guard, `DisplayWindowViewDelegate.h`). Preview badal jaaye to purana result chup-chaap chhod diya jaata hai.
- Status bar ab sirf selected files ka size deta hai (folder size ke liye UI block nahi hota); selected folders ka total preview pane me dikhta hai (`StatusBar.cpp`, `ShellBrowserImpl.cpp` `GetSelectedFolderPaths`).
- Toast: zip ke do messages 2 sec, baaki sab 1 sec (`Toast.h` `SHORT_DURATION_MS` / `LONG_DURATION_MS`). Toast ki height kam aur width text ke hisaab se (`Toast.h` `ShowText`).
- `totalDirSize` underflow se bacha (`Filtering.cpp`).

### Round 8 - filter smooth + junction folder size
- Filter ab bilkul smooth: poora filter pass `WM_SETREDRAW` ke saath chalta hai (ek hi repaint), aur `InvalidateRect(..., FALSE)` se background erase band (`Filtering.cpp` `RemoveFilteredItems`, `SetTypeFilter`). Pehle har delete/step par list view poora erase + repaint karti thi.
- `mklink /j` junction folder ka size bhi aata hai: Everything me junction ka apna size nahi hota (files real folder ke neeche index hoti hain), isliye worker `StorageLinkHelper::GetLinkTarget()` se target nikal ke us path ka size poochhta hai (`StorageLinkHelper.h` nayi file, `DisplayWindow.cpp` worker). Target bhi indexed na ho to "not indexed" likha aata hai.

### Round 9 - junction / mapped folder size
- Folder size ab teen tarah se: (1) Everything, (2) `folderlinks.txt` me manual mapping, (3) khud folder walk (`FolderWalkHelper.h` nayi file, background thread me).
- `folderlinks.txt` (exe ke saath, pehli baar khud ban jaati hai): `link path = real path`. Us path aur uske neeche ke saare folders redirect ho jaate hain. Manually likhne se kaam chalega jab auto-detect fail ho (`FolderLinkMap.h` nayi file).
- Auto junction detect pehle jaisa: `StorageLinkHelper.h` se target nikal ke Everything se poochha jaata hai.
- Walk fallback junction ke aar-paar bhi chalta hai (FindFirstFileW), depth limit se loop nahi hota.

### Round 11 - address bar paste / focus fix
- Paste karte hi auto-navigate hataya (`AddressBarView.cpp` `WM_PASTE` + `WM_APP+61`). Wo pasted path ko turant Enter ki tarah khol deta tha, focus list par chala jaata tha aur text purana ho jaata tha. Ab paste sirf text bharta hai, Enter se khulta hai.
- Text box se focus hatne par text sirf tab revert hota hai jab user ne waqai badla ho (`AddressBar.cpp` LostFocusCallback + `AddressBarView::IsTextModified` / `ResetModifiedState`). Pehle har blur par revert hota tha, jisse pasted path mit jaata tha.
- `TextEqualsClipboard` helper hata diya (ab use nahi hota).

### Round 12 - folder size diagnostics + walk retry
- Walk ab `\\?\` form fail hone par plain path se dobara koshish karta hai (kuch cloud/redirect filters extended path reject karte hain). Purana result throw nahi hota (`FolderWalkHelper.h` `GetFolderSize`, `Walk`, `WalkPattern`).
- Walk fail hone par Win32 error number bhi return hota hai (`Result::lastError`).
- "not indexed" ka kaaran ab likha jaata hai: `folder_size_log.txt` (exe ke saath, har run pe saaf). Har fallback ka status, walk ka error, aur drop hone ka kaaran log hota hai (`DisplayWindow.cpp` `WriteSizeLog`, `diagnostic` field).

### Round 13 - folder size drop hone ka asli fix
- Log se pata chala: size ban raha tha par **drop** ho raha tha. Ek hi folder ke liye update 3 baar aata tha (repaint), har baar token badhta tha, aur purane 2 results phenk diye jaate the. Aakhri baar bhi walk chal raha hota tha, isliye "not indexed" dikhta tha.
- Ab result token/generation se nahi, **folders ke path signature** se match hota hai (`DisplayWindow.h` `FolderSizeRequest::pathSignature`, `m_sizeSignature`). Same selection ka repaint ab size nahi phenkta.
- Same folders pehle se queue me ya gin rahe hon to naya request nahi bhejta (`FolderSizeState::inFlightSignature`) — dobara slow walk shuru nahi hota.
- Ek preview me ek hi size line judti hai (apply ke baad signature clear).
- `folder_size_log.txt` reh gaya hai (round 12) — bug report karne me kaam aayega.

### Round 14 - "not indexed" asli fix (size column)
- Wajah: list ka **size column** (`ColumnDataRetrieval.cpp` `GetFolderSizeColumnText`) sirf Everything se seedha poochta tha. `folderlinks.txt` ka mapping aur junction target wo use hi nahi karta tha, isliye OneDrive/junction folders par hamesha "not indexed" aata tha (preview theek tha).
- Naya `FolderSizeResolver.h`: ek hi jagah se size — Everything → `folderlinks.txt` mapping → junction target → (mapping ka junction target). Preview worker aur size column dono ab yahi use karte hain, isliye dono kabhi alag jawab nahi denge.
- `folderlinks.txt` example line theek ki (`link path = real path`).
- Column pehle se background thread pool par chalta hai, isliye UI block nahi hota.

### Round 15 - preview pane rebuild (drawing)
- Pane pehle se right side me docked tha (`DisplayWindowVertical`), par drawing purani thi: fixed 80 px indent, text do column me bah raha tha, koi header nahi. Ab teen hisse hain (`DisplayWindowView.cpp`):
  - **Header:** chhota icon (40 px), bold naam, uske neeche dim type line, aur ek hairline separator (`DrawHeader`).
  - **Preview block:** thumbnail aspect ratio ke saath box me fit (stretch nahi), `HALFTONE`; thumbnail na ho to ek centred 72 px icon (`DrawPreviewBlock`).
  - **Details:** har line `Key: value` par toot ke ek hi column me aligned, key dim aur value normal colour, overflow par ellipsis. Do column wala flow gaya (`DrawDetails`).
- Kuch select na ho to pane me dim "Select a file or folder to see it here" (`DrawEmptyState`).
- Naam ke liye bold aur type/keys ke liye small font (`CreateVariationFonts`, `m_fontBold`, `m_fontSmall`).
- Preview par click se file khulti hai — ab hit area naya preview box hai (`m_previewRect`, `GetPreviewBox`), purana `m_xColumnFinal` gaya.
- Dead code hataya: `PaintText`, `TransparentTextOut`, `DrawThumbnail`, `m_LeftIndent`, `m_LineSpacing`, `m_xColumnFinal`.

### Round 16 - preview pane content + defaults + shortcuts
- **Preview pane content** (`DisplayWindow.cpp`):
  - Image detail lines (width, height, bit depth, resolution) hata diye — user ko nahi chahiye.
  - Text file preview joda: `.txt`, `.md`, `.csv`, `.log`, `.ini` ka pehla ~2000 character dikhta hai preview pane me.
  - Single file select pe size line ab dikhti hai (pehle nahi dikhti thi).
  - Folder select pe "Folder size" pehle ki tarah background Everything se aata hai.
  - Kuch na select ho (zero files) to directory counts dikhte hain: "Folders: X, Files: Y, Total: Z" (top-level count, fast FindFirstFileW).
- **Defaults badle** (`Config.h`, `LayoutDefaults.h`):
  - `showStatusBar` default `true` -> `false` (status bar chhupata hai).
  - `showDrivesToolbar` default `true` -> `false` (drives toolbar chhupata hai).
  - `showMainToolbar` default `true` -> `false` (ribbon/menu bar chhupata hai).
  - `DEFAULT_DISPLAY_WINDOW_WIDTH` 300 -> 350 (preview pane zyada chauda, OneCommander jaisa).
- **Shortcuts** (`DefaultAccelerators.cpp`, `AcceleratorMappings.h` pehle se):
  - `Ctrl+Shift+C` = copy file paths (`IDM_FILE_COPYITEMPATH`).
  - `F11` = command prompt (`IDM_FILE_OPENCOMMANDPROMPT`).
  - `Shift+F11` = command prompt as admin (`IDM_FILE_OPENCOMMANDPROMPTADMINISTRATOR`).
  - `Ctrl+P` = options dialog (`IDM_TOOLS_OPTIONS`).
- **Shortcut editor move** (`ToolsMenu.cpp`, `FilesFoldersOptionsPage.*`, `OptionsDialog.*`, `BrowserCommandController.cpp`):
  - Shortcut editor `Tools` menu se hata diya.
  - `FilesFoldersOptionsPage` me "Keyboard shortcuts..." button joda — `ShortcutEditor::Show` kholta hai.
  - `AppServices` parameter `FilesFoldersOptionsPage` aur `OptionsDialog` me joda taaki `AcceleratorManager` mil sake.
  - ShortcutEditor window me theme apply hota hai (`GlobalWindowThemeManager()->ApplyThemeToWindowAndChildren`).
- **Bookmark panel** (`BookmarkCards.h`, `FoldersPaneView.*`, `Explorer++.rc`):
  - Left panel label "Folders" -> "Bookmarks" (`IDS_FOLDERS_WINDOW_TEXT`).
  - Label ke saath "..." (manage bookmarks) button joda — click par `Ctrl+B` wala Manage Bookmarks dialog khulta hai.
  - Bookmark folders ka apna icon dikhta hai (Recycle Bin, Dropbox etc.) — generic folder icon nahi (`SHGetFileInfoW` item ke path pe).
  - Ctrl +/- se bookmark panel ka font bhi badalta hai (`mainFont` observer + `CreateFonts` + `Rebuild`).
- **Appearance options** (`AppearanceOptionsPage.cpp`, `Explorer++.rc`, `resource.h`):
  - "Show ribbon / menu bar" checkbox joda — `showMenuBar` (naya config, default OFF) control karta hai; `BrowserViewImpl::ApplyMenuBarVisibility` `SetMenu` se File/Edit menu bar attach/detach karta hai (handle pehle capture hota hai, menu destroy nahi hota). Settings XML + registry dono me save hota hai (`ShowMenuBar`).
  - `IDC_OPTIONS_SHORTCUTS` (1996) aur `IDC_OPTIONS_SHOW_RIBBON` (1997) command IDs jode.
- **History disabled** (`HistoryTracker.cpp`): `OnNavigationCommitted` me `AddHistoryItem` comment kiya — history ab save nahi hoti.
- **Crash safety**: Font/image paths ko defensive banaya (null checks, valid handle checks) taaki Ctrl +/- se crash na ho.
- **Size upar fixed** (`DisplayWindowView.cpp` `DrawSummary`, `DisplayWindow.cpp`): summary lines (Total size, selection count, directory counts) ab `'\x01'` marker se header ke neeche, preview block se upar draw hoti hain — pehle single-select me size preview ke neeche (centre) aata tha. Folder select pe label ab "Total size:" hai ("Folder size:" nahi).

### Round 16d/e - launch crash fix
- `BrowserViewImpl.h/.cpp`: `ApplyMenuBarVisibility` called from `Show()` after window is visible (not in constructor), using `DrawMenuBar` instead of `RedrawWindow(RDW_FRAME)`. Constructor only captures `m_mainMenuHandle` and registers observer on `showMenuBar`. Fixes the launch crash (CHECK/DebugBreak on hidden window).
- `AppearanceOptionsPage.cpp`: `showMenuBar` checkbox wired up — checked/unchecked in `InitializeControls()`, saved in `SaveSettings()`, click calls `m_settingChangedCallback()`.
- `Explorer++.rc`: Fixed spelling `"Show &amp;ribbon / menu bar"` → `"Show ribbon / menu bar"`.

### Round 17 - bookmark section cross button replace + cleanup
- `FoldersPaneToolbar.cpp`: `CloseButton` (cross/X button jo folders pane hide karne ke liye `showFolders = false` karta tha) hata diya. Uski jagah `ManageBookmarksButton` joda — `Icon::Bookmarks` icon, tooltip "Manage Bookmarks", click par `IDM_BOOKMARKS_MANAGE_BOOKMARKS` post hota hai jisse `ManageBookmarksDialog` khulta hai.
- `FoldersPaneView.h/.cpp`: Purana "..." (manage bookmarks) button hata diya (`m_manageButton`, `OnManageBookmarksClicked`, WM_COMMAND id 1001). Ab sirf toolbar ka naya button raha.
### Round 18 - menu bar crash fix (real cause)
- `WindowThemeManagerImpl.cpp`: dark mode ka `WM_NCPAINT`/`WM_NCACTIVATE` handler `GetMenuBarInfo()` + `CHECK(res)` karta tha. Jab menu bar detach hota hai (`SetMenu(hwnd, nullptr)`), `GetMenuBarInfo` fail hota hai -> CHECK fail -> `DebugBreak` -> launch crash (dump code `0x80000003`). Ab menu na hone par handler `break` karta hai (ya `GetMenu()` null ho to return).
- `WindowThemeManagerImpl.cpp` (`WM_MEASUREITEM`): `GetMenu()` null ho to `CHECK` ki jagah `break`.
- `WindowThemeManagerImpl.cpp` (`ApplyThemeToMainWindow`): menu na ho to owner-draw setup skip (subclass phir bhi lagta hai, taaki menu wapas aane par dark theme kaam kare).
- `BrowserViewImpl.cpp` (`RedrawMenuBar`): menu detached ho to `DrawMenuBar` skip (warna CHECK fail).
- `BrowserViewImpl.cpp` (`ApplyMenuBarVisibility`): `SetMenu` ke baad `SWP_FRAMECHANGED` se non-client area recalculate hota hai, taaki menu hide/show par layout theek rahe.
- `BrowserViewImpl.h/.cpp`: `static bool applied` (jo saari windows ke liye ek hi tha) hata kar member `m_menuBarVisibilityApplied` kiya — ab har window apna menu bar independently apply karti hai.
### Round 19 - shortcut editor Options page ke andar
- Naya `ShortcutsOptionsPage.h/.cpp` (`OptionsPage` subclass). Options dialog ke left list me `Default Settings` aur `Advanced` ke **neeche** "Shortcuts" page aata hai - alag dialog nahi khulta, wahi Options window ke andar dikhta hai.
- Page me: commands ki list (Command | Shortcut columns), "New shortcut" box (read-only edit jo dabaye gaye keys record karta hai), `Set` / `Remove` buttons, aur neeche ek status line.
- Conflict par warning: jo keys pehle se kisi aur command ki hain to "already in use, move it?" poocha jata hai; haan par wo shortcut purane command se hat jata hai.
- `ShortcutEditor.h`: purana runtime dialog UI (`Show`, `DialogState`, `CreateChild` waghaira) hata diya. Ab ye header sirf save/load/apply logic (`GetShortcut`, `SetShortcut`, `Save`, `ApplySavedShortcuts`, `PrettyName`, `NameForCommand`) rakhta hai, jo naye page aur Files/Folders page dono use karte hain.
- `FilesFoldersOptionsPage`: "Keyboard shortcuts..." button aur uska handler hata diya (ab left side ka page hi kaafi hai). Zip shortcut edit box jaisa hi rehta hai.
- Dark theme: page ke saare controls banne ke baad `ApplyThemeToWindowAndChildren` call hota hai. Aur `WindowThemeManagerImpl` ka `DialogSubclass` (WM_CTLCOLORDLG / WM_CTLCOLORSTATIC / WM_CTLCOLOREDIT / WM_CTLCOLORLISTBOX / WM_CTLCOLORBTN) page ke controls ko dark background/text deta hai - is liye list view, edit box, buttons, static labels sab dark dikhte hain (pehle shortcut window safed dikh rahi thi).
- `Explorer++.rc`/`resource.h`: `IDD_OPTIONS_SHORTCUTS` (666), `IDS_OPTIONS_SHORTCUTS_TITLE` (1377), `IDC_SC_LIST` (2020), `IDC_SC_HOTKEY` (2021), `IDC_SC_SET` (2022), `IDC_SC_REMOVE` (2023), `IDC_SC_STATUS` (2024).
### Round 20 - address bar breadcrumbs optional, "+" button, single strip, gap 0
- **Breadcrumbs optional** (`Config.h`, `ConfigXmlStorage.cpp`, `ConfigRegistryStorage.cpp`, `AppearanceOptionsPage.*`, `Breadcrumb.h`, `AddressBar.*`, `Explorer++.rc`, `resource.h`): naya `showBreadcrumbs` (default ON, XML/registry me save). Appearance page me checkbox "Show breadcrumbs in the address bar". Off karne par address bar me normal text box hi rehta hai. `Breadcrumb::SetEnabled` + `Config` observer se turant lagta hai.
- **Address bar hidden par bhi Ctrl+L / Alt+D** (`BrowserCommandController.cpp`): `IDA_ADDRESSBAR` par agar `showAddressBar` off hai to pehle `true` karta hai (band wapas dikhta hai), fir text box focus + select-all.
- **"+" (new tab) ab apna chhota window hai** (`TabBarBackingView.h/.cpp`): pehle "+" backing window ke paint me draw hota tha, aur resize par sirf naya hissa repaint hone se purani jagah par reh jata tha (preview pane chhota/bada karne par gayab). Ab `Explorer++NewTabButtonClass` naam ka chhota child button window hai jo tabs ke left/right arrows ke bilkul saath, right end par baithta hai; apna paint/hover khud karta hai. Purana `WM_SIZE`-par-`InvalidateRect` fix rakh diya (backing window ke liye).
- **Tabs par mouse wheel** (`TabBarBacking.h/.cpp`, `BrowserPane.cpp`, `TabView`): tab bar ke khali hisse par wheel ghumane se tabs left/right scroll hote hain (`SetTabBarWindow` + `WM_MOUSEWHEEL` forward).
- **Ek hi patli vertical strip** (`FolderColumnsStrip.h`): pehle har purane parent ki 26px strip thi; ab sab purane parents **ek hi 20px strip** me neeche se upar bands me (upar sabse purana, neeche nearest parent), har band ka naam vertical likha, band par click = wo folder khule. `ComputeRects` me ek `stripRect` + per-level `band`; `OnStripClick` band-wise hit test.
- **List aur preview ke beech gap 0** (`MsgHandler.cpp`): `pinnedListWidth` me extra 8px gap hata diya; ab sirf `SM_CXVSCROLL` jitni jagah (scrollbar last column ke upar).
