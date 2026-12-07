// Custom (Surya fork): the address bar is hidden. Ctrl+L / Alt+D show it (all text selected) and it
// hides again when it loses focus (after Enter, Esc or a click elsewhere).
// Header-only on purpose; the callback is set when the address bar is shown.

#pragma once

#include <functional>

namespace AddressBarAutoHide
{

inline std::function<void()> &LostFocusCallback()
{
	static std::function<void()> callback;
	return callback;
}

}
