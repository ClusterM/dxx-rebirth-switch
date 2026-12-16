/*
 * This file is part of the DXX-Rebirth project <https://github.com/dxx-rebirth/dxx-rebirth/>.
 * See COPYING.txt for license details.
 */
#pragma once

#include "dxxsconf.h"

#if defined(__SWITCH__) && DXX_MAX_BUTTONS_PER_JOYSTICK
#include <optional>
#include <string>
#include "fwd-window.h"

namespace dcx {

std::optional<std::string> switch_keyboard_edit(const char *initial, unsigned max_length, bool digits_only);
void switch_draw_keyboard_hint(const window *owner);

}
#endif
