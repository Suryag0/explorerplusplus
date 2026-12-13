// Copyright (C) Explorer++ Project
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE in the top level directory

#include "stdafx.h"
#include "FoldersPaneToolbar.h"
#include "Config.h"
#include "FoldersPaneToolbarView.h"
#include "MainResource.h"
#include "ResourceLoader.h"
#include "../Helper/DpiCompatibility.h"
#include "../Helper/ImageHelper.h"

namespace
{

class ManageBookmarksButton : public ToolbarButton
{
public:
	ManageBookmarksButton(HWND viewHwnd, const ResourceLoader *resourceLoader, int imageIndex) :
		ToolbarButton(std::bind(&ManageBookmarksButton::OnClicked, this)),
		m_viewHwnd(viewHwnd),
		m_resourceLoader(resourceLoader),
		m_imageIndex(imageIndex)
	{
	}

	std::wstring GetText() const override
	{
		return {};
	}

	bool ShouldShowText() const override
	{
		return false;
	}

	std::wstring GetTooltipText() const override
	{
		return m_resourceLoader->LoadString(IDS_TOOLBAR_MANAGEBOOKMARKS);
	}

	std::optional<int> GetImageIndex() const override
	{
		return m_imageIndex;
	}

private:
	void OnClicked()
	{
		::PostMessageW(GetParent(GetParent(m_viewHwnd)), WM_COMMAND,
			IDM_BOOKMARKS_MANAGE_BOOKMARKS, 0);
	}

	HWND m_viewHwnd;
	const ResourceLoader *const m_resourceLoader;
	const int m_imageIndex;
};

}

FoldersPaneToolbar::FoldersPaneToolbar(FoldersPaneToolbarView *view, Config *config,
	MenuHelpTextHost *menuHelpTextHost, const AcceleratorManager *acceleratorManager,
	const ResourceLoader *resourceLoader) :
	ToolbarBase(view, menuHelpTextHost, acceleratorManager)
{
	(void)config;
	auto &dpiCompat = DpiCompatibility::GetInstance();
	UINT dpi = dpiCompat.GetDpiForWindow(view->GetHWND());
	int iconWidth = dpiCompat.GetSystemMetricsForDpi(SM_CXSMICON, dpi);
	int iconHeight = dpiCompat.GetSystemMetricsForDpi(SM_CYSMICON, dpi);
	m_imageList.reset(ImageList_Create(iconWidth, iconHeight, ILC_COLOR32 | ILC_MASK, 1, 0));
	CHECK(m_imageList);

	auto manageIcon =
		resourceLoader->LoadBitmap(Icon::Bookmarks, iconWidth, iconHeight);
	int manageIconImageIndex = ImageHelper::AddBitmapToImageList(m_imageList.get(), manageIcon.get());

	view->SetImageList(m_imageList.get());

	auto manageButton = std::make_unique<ManageBookmarksButton>(view->GetHWND(), resourceLoader,
		manageIconImageIndex);
	view->AddButton(std::move(manageButton), 0);
}
