// Custom (Surya fork): one place that turns a folder path into a size.
//
// Everything indexes files by their real path. A folder that is opened through a junction
// (`mklink /j`) or a OneDrive folder has no size of its own there, so asking for the path directly
// answers "not found". The ways to get a number, cheapest first:
//
// 1. Everything, with the path as it is.
// 2. The path mapped by folderlinks.txt (a manual "link path = real path" line).
// 3. The junction / symbolic-link target, detected by Windows.
//
// The preview pane and the size column both use this, so they can never disagree.
// Header-only on purpose (no vcxproj change -> fewer upstream merge conflicts).

#pragma once

#include "EverythingClient.h"
#include "FolderLinkMap.h"
#include "StorageLinkHelper.h"
#include <string>

class FolderSizeResolver
{
public:
	struct Result
	{
		EverythingClient::Status status = EverythingClient::Status::NotFound;
		std::uint64_t size = 0;
	};

	// Everything queries block, so this must only be called from a background thread.
	static Result Resolve(const std::wstring &folderPath)
	{
		Result result;

		if (folderPath.empty())
		{
			return result;
		}

		auto direct = EverythingClient::GetFolderSize(folderPath);

		if (direct.status == EverythingClient::Status::Ok)
		{
			return { EverythingClient::Status::Ok, direct.size };
		}

		// Everything itself is unusable (no dll / app not running): nothing else can answer either, and
		// the user should be told the real reason.
		if (direct.status == EverythingClient::Status::DllMissing
			|| direct.status == EverythingClient::Status::NotRunning)
		{
			return { direct.status, 0 };
		}

		// Manual mapping first: it is what the user wrote, so it wins over the auto-detected target.
		auto mappedPath = FolderLinkMap::Get().MapPath(folderPath);

		if (!mappedPath.empty())
		{
			auto mapped = EverythingClient::GetFolderSize(mappedPath);

			if (mapped.status == EverythingClient::Status::Ok)
			{
				return { EverythingClient::Status::Ok, mapped.size };
			}
		}

		auto linkTarget = StorageLinkHelper::GetLinkTarget(folderPath);

		if (!linkTarget.empty())
		{
			auto linked = EverythingClient::GetFolderSize(linkTarget);

			if (linked.status == EverythingClient::Status::Ok)
			{
				return { EverythingClient::Status::Ok, linked.size };
			}
		}

		// A mapping whose target is also a junction (OneDrive on top of a junction, for example) needs
		// one more hop.
		if (!mappedPath.empty())
		{
			auto mappedLinkTarget = StorageLinkHelper::GetLinkTarget(mappedPath);

			if (!mappedLinkTarget.empty())
			{
				auto mappedLinked = EverythingClient::GetFolderSize(mappedLinkTarget);

				if (mappedLinked.status == EverythingClient::Status::Ok)
				{
					return { EverythingClient::Status::Ok, mappedLinked.size };
				}
			}
		}

		result.status = direct.status;
		return result;
	}
};
