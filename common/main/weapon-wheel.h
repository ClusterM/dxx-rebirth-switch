/*
 * This file is part of the DXX-Rebirth project.
 * See COPYING.txt for license terms.
 */

#pragma once

#if defined(__SWITCH__) && defined(DXX_BUILD_DESCENT)
#include <array>
#include <cstdint>
#include <optional>
#include "dsx-ns.h"

namespace dcx {
struct d_touch_event;
struct grs_canvas;
}

namespace dsx {

struct player_info;

class weapon_wheel
{
	struct finger
	{
		int64_t id;
		float x, y;
	};

	unsigned held_buttons{};
	std::array<std::optional<finger>, 2> fingers;
	std::array<bool, 2> confirmed_with_touch{};

	std::optional<unsigned> touch_side(const finger &) const;
	std::array<std::optional<unsigned>, 2> highlights() const;
	static void select(player_info &, unsigned side, unsigned sector);

public:
	bool active() const;
	bool uses_sticks() const { return held_buttons != 0; }
	bool handle_button(player_info &, unsigned button, bool down);
	void handle_touch(player_info &, const ::dcx::d_touch_event &);
	void draw(::dcx::grs_canvas &, const player_info &) const;
};

}
#endif
