// Custom (Surya fork): the address bar shows a breadcrumb (clickable path) while the text box isn't
// used. These callbacks tell the AddressBar class when the text box gets / loses the focus, so it can
// hide / show the breadcrumb. (Ctrl+L / Alt+D, a click on the empty part of the breadcrumb and the
// drop-down all just focus the text box.)
// Header-only on purpose.

#pragma once

#include <functional>

namespace AddressBarAutoHide
{

inline std::function<void()> &LostFocusCallback()
{
	static std::function<void()> callback;
	return callback;
}

inline std::function<void()> &GotFocusCallback()
{
	static std::function<void()> callback;
	return callback;
}

}
