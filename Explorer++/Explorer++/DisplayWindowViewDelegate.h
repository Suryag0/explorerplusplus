// Copyright (C) Explorer++ Project
// SPDX-License-Identifier: GPL-3.0-only
// See LICENSE in the top level directory

#pragma once

#include <string>

class DisplayWindowViewDelegate
{
public:
	virtual ~DisplayWindowViewDelegate() = default;

	virtual void OnThumbnailImageClicked(const std::wstring &filePath) = 0;
	virtual void OnShowIconContextMenu(const POINT &ptScreen) = 0;
	virtual void OnShowBackgroundContextMenu(const POINT &ptScreen) = 0;

	// Custom: the size of a folder has to be looked up in the background (the Everything query
	// blocks), so the result arrives later and is handed back here. The default does nothing, so a
	// preview that isn't a real window (like the colours dialog) doesn't need to care.
	virtual void OnFolderSizesReady()
	{
	}
};
};
