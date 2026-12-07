// Copyright (C) Explorer++ Project
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE in the top level directory

#include "stdafx.h"
#include "ToolsMenu.h"
#include "BrowserCommandController.h"
#include "BrowserView.h"
#include "BrowserWindow.h"
#include "FeatureList.h"
#include "Icon.h"
#include "MainResource.h"
#include "MenuView.h"
#include "Plugins/PluginItemsMenu.h"
#include "Plugins/PluginMenuItemsRegistry.h"
#include "ResourceIconModel.h"
#include "ResourceLoader.h"
#include "OcTheme.h"
#include "ShortcutEditor.h"

ToolsMenu::ToolsMenu(MenuView *menuView, const AcceleratorManager *acceleratorManager,
	BrowserWindow *browser, const FeatureList *featureList,
	Plugins::PluginMenuItemsRegistry *pluginMenuItemsRegistry,
	const ResourceLoader *resourceLoader) :
	MenuBase(menuView, acceleratorManager),
	m_browser(browser),
	m_featureList(featureList),
	m_pluginMenuItemsRegistry(pluginMenuItemsRegistry),
	m_resourceLoader(resourceLoader)
{
	BuildMenu();

	m_connections.push_back(
		m_pluginMenuItemsRegistry->itemsChangedSignal.AddObserver([this] { RebuildMenu(); }));
}

void ToolsMenu::RebuildMenu()
{
	m_rootMenuView->ClearMenu();
	m_pluginsMenu.reset();
	BuildMenu();
}

void ToolsMenu::BuildMenu()
{
	m_rootMenuView->AppendItem(MenuItemParams(m_resourceLoader->LoadString(IDS_TOOLS_SEARCH))
			.SetIconModel(std::make_unique<ResourceIconModel>(Icon::Search, IconSize::Small,
				m_resourceLoader))
			.SetHelpText(m_resourceLoader->LoadString(IDS_TOOLS_SEARCH_HELP_TEXT))
			.SetAcceleratorText(GetAcceleratorTextForId(IDM_TOOLS_SEARCH))
			.SetSelectedCallback([this] { ExecuteBrowserCommand(IDM_TOOLS_SEARCH); }));

	m_rootMenuView->AppendItem(
		MenuItemParams(m_resourceLoader->LoadString(IDS_TOOLS_CUSTOMIZECOLORS))
			.SetIconModel(std::make_unique<ResourceIconModel>(Icon::CustomizeColors,
				IconSize::Small, m_resourceLoader))
			.SetHelpText(m_resourceLoader->LoadString(IDS_TOOLS_CUSTOMIZECOLORS_HELP_TEXT))
			.SetAcceleratorText(GetAcceleratorTextForId(IDM_TOOLS_CUSTOMIZECOLORS))
			.SetSelectedCallback([this] { ExecuteBrowserCommand(IDM_TOOLS_CUSTOMIZECOLORS); }));

	m_rootMenuView->AppendSeparator();

	if (m_featureList->IsEnabled(Feature::Plugins))
	{
		m_rootMenuView->AppendItem(MenuItemParams(m_resourceLoader->LoadString(IDS_TOOLS_RUNSCRIPT))
				.SetHelpText(m_resourceLoader->LoadString(IDS_TOOLS_RUNSCRIPT_HELP_TEXT))
				.SetAcceleratorText(GetAcceleratorTextForId(IDM_TOOLS_RUNSCRIPT))
				.SetSelectedCallback([this] { ExecuteBrowserCommand(IDM_TOOLS_RUNSCRIPT); }));

		m_pluginsMenu = std::make_unique<Plugins::PluginItemsMenu>(m_rootMenuView,
			m_acceleratorManager, m_pluginMenuItemsRegistry);
	}

	m_rootMenuView->AppendItem(MenuItemParams(m_resourceLoader->LoadString(IDS_TOOLS_OPTIONS))
			.SetIconModel(std::make_unique<ResourceIconModel>(Icon::Options, IconSize::Small,
				m_resourceLoader))
			.SetHelpText(m_resourceLoader->LoadString(IDS_TOOLS_OPTIONS_HELP_TEXT))
			.SetAcceleratorText(GetAcceleratorTextForId(IDM_TOOLS_OPTIONS))
			.SetSelectedCallback([this] { ExecuteBrowserCommand(IDM_TOOLS_OPTIONS); }));

	// Custom: color themes (OneCommander themes).
	m_rootMenuView->AppendItem(MenuItemParams(L"Themes...")
			.SetHelpText(L"Choose a color theme (taken from OneCommander)")
			.SetSelectedCallback(
				[this]
				{
					HWND window = m_browser->GetView()->GetHWND();
					auto themes = OcTheme::ListThemes();

					HMENU popup = CreatePopupMenu();
					AppendMenuW(popup, MF_STRING | (OcTheme::ActiveName().empty() ? MF_CHECKED : 0),
						1, L"Default (Explorer++)");

					for (size_t i = 0; i < themes.size(); i++)
					{
						AppendMenuW(popup,
							MF_STRING | (themes[i] == OcTheme::ActiveName() ? MF_CHECKED : 0),
							static_cast<UINT_PTR>(i + 2), themes[i].c_str());
					}

					POINT cursor;
					GetCursorPos(&cursor);
					int chosen = TrackPopupMenu(popup, TPM_RETURNCMD | TPM_RIGHTBUTTON, cursor.x,
						cursor.y, 0, window, nullptr);
					DestroyMenu(popup);

					if (chosen == 1)
					{
						OcTheme::SetActive(L"");
						MessageBoxW(window, L"Restart Explorer++ to go back to the default colors.",
							L"Themes", MB_OK);
					}
					else if (chosen >= 2 && chosen - 2 < static_cast<int>(themes.size()))
					{
						OcTheme::SetActive(themes[chosen - 2]);
						OcTheme::ApplyToAll(window);
						InvalidateRect(window, nullptr, TRUE);
					}
				}));

	// Custom: keyboard shortcut editor.
	m_rootMenuView->AppendItem(MenuItemParams(L"Shortcuts...")
			.SetHelpText(L"View and change keyboard shortcuts")
			.SetSelectedCallback(
				[this]
				{
					ShortcutEditor::Show(m_browser->GetView()->GetHWND(),
						const_cast<AcceleratorManager *>(m_acceleratorManager));
				}));
}

void ToolsMenu::ExecuteBrowserCommand(int command)
{
	m_browser->GetCommandController()->ExecuteCommand(command);
}
