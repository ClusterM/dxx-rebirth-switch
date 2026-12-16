/*
 * This file is part of the DXX-Rebirth project.
 * See COPYING.txt for license terms.
 */

#include "dxxsconf.h"

#ifdef __SWITCH__
#include "weapon-wheel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <span>
#include <utility>
#include "config.h"
#include "event.h"
#include "gamefont.h"
#include "gauges.h"
#include "internal.h"
#include "joy.h"
#include "laser.h"
#include "piggy.h"
#include "player.h"
#include "playsave.h"
#include "weapon.h"

namespace dsx {
namespace {

using point = std::array<float, 2>;
using color = std::array<uint8_t, 3>;
using label_text = std::array<char, 16>;

struct wheel_style
{
	float center_x, center_y, radius;
	float hub_radius, rim_width, divider_width;
	float content_position, icon_scale, ammo_gap;
	color rim, divider, background, highlight;
};

using primary = primary_weapon_index;
using secondary = secondary_weapon_index;

#if DXX_BUILD_DESCENT == 1
constexpr wheel_style style{
	.20f, .655f, .285f,
	.18f, .046f, .027f,
	.61f, .98f, .014f,
	{{24, 125, 16}}, {{97, 97, 97}}, {{0, 0, 0}}, {{45, 45, 45}},
};
constexpr auto primary_sectors = std::to_array({primary::spreadfire, primary::plasma, primary::fusion, primary::laser, primary::vulcan});
constexpr auto secondary_sectors = std::to_array({secondary::proximity, secondary::smart, secondary::mega, secondary::concussion, secondary::homing});
#elif DXX_BUILD_DESCENT == 2
constexpr wheel_style style{
	.20f, .645f, .31f,
	.16f, .038f, .020f,
	.74f, .97f, .012f,
	{{24, 125, 16}}, {{97, 97, 97}}, {{0, 0, 0}}, {{45, 45, 45}},
};
constexpr auto primary_sectors = std::to_array({
	primary::spreadfire, primary::helix, primary::plasma, primary::phoenix, primary::fusion,
	primary::omega, primary::laser, primary::super_laser, primary::vulcan, primary::gauss,
});
constexpr auto secondary_sectors = std::to_array({
	secondary::proximity, secondary::smart_mine, secondary::smart, secondary::mercury, secondary::mega,
	secondary::earthshaker, secondary::concussion, secondary::flash, secondary::homing, secondary::guided,
});
#endif

constexpr unsigned sector_count = primary_sectors.size();
static_assert(secondary_sectors.size() == sector_count);
constexpr float turn = 2 * std::numbers::pi_v<float>;
constexpr float sector_angle = turn / sector_count;
constexpr float stick_deadzone = .30f * 128;
constexpr unsigned arc_steps = 100;
constexpr unsigned steps_per_sector = arc_steps / sector_count;
static_assert(arc_steps % sector_count == 0);

struct circle
{
	point center;
	float radius;

	point offset(const point direction, const float distance) const
	{
		return {{center[0] + direction[0] * distance, center[1] + direction[1] * distance}};
	}
};

static circle wheel_circle(const unsigned side, const float width, const float height)
{
	const auto x = style.center_x * width;
	const auto y = style.center_y * height;
	return {{{side ? width - x : x, y}},
		std::min({style.radius * height, x, y, height - y, width * .5f - x})};
}

static unsigned sector_at(const float x, const float y)
{
	// Twelve o'clock is sector zero, and angles increase clockwise.
	const auto angle = std::atan2(x, -y) + sector_angle * .5f + turn;
	return static_cast<unsigned>(angle / sector_angle) % sector_count;
}

static point direction_at(const float angle)
{
	return {{std::sin(angle), -std::cos(angle)}};
}

const auto arc_directions = [] {
	std::array<point, arc_steps + 1> directions;
	for (unsigned i = 0; i < arc_steps; ++i)
		directions[i] = direction_at(i * (turn / arc_steps) - sector_angle * .5f);
	directions.back() = directions.front();
	return directions;
}();

static void draw_polygon(const grs_canvas &canvas, const std::span<point> vertices, const color rgb)
{
	for (auto &[x, y] : vertices)
	{
		x /= canvas.cv_bitmap.bm_w;
		y = 1.f - y / canvas.cv_bitmap.bm_h;
	}
	OGL_DISABLE(TEXTURE_2D);
	glColor4ub(rgb[0], rgb[1], rgb[2], 255);
	glEnableClientState(GL_VERTEX_ARRAY);
	glVertexPointer(2, GL_FLOAT, 0, vertices.data());
	ogl_draw_arrays(GL_TRIANGLE_FAN, 0, vertices.size());
	glDisableClientState(GL_VERTEX_ARRAY);
}

static void draw_disk(const grs_canvas &canvas, const circle &wheel, const float radius,
	const color rgb, const unsigned first = 0, const unsigned steps = arc_steps)
{
	std::array<point, arc_steps + 2> vertices;
	vertices[0] = wheel.center;
	for (unsigned i = 0; i <= steps; ++i)
		vertices[i + 1] = wheel.offset(arc_directions[first + i], radius);
	draw_polygon(canvas, std::span{vertices}.first(steps + 2), rgb);
}

static void draw_wheel_background(const grs_canvas &canvas, const circle &wheel, const std::optional<unsigned> sector)
{
	const auto radius = wheel.radius * (1 - style.rim_width);
	const auto hub = wheel.radius * style.hub_radius;
	const auto half_line = wheel.radius * style.divider_width * .5f;
	draw_disk(canvas, wheel, wheel.radius, style.rim);
	draw_disk(canvas, wheel, radius, style.background);
	if (sector)
		draw_disk(canvas, wheel, radius, style.highlight, *sector * steps_per_sector, steps_per_sector);
	for (unsigned i = 0; i < sector_count; ++i)
	{
		const auto direction = arc_directions[i * steps_per_sector];
		const auto [x, y] = direction;
		const point normal{{-y * half_line, x * half_line}};
		const auto inside = wheel.offset(direction, hub);
		const auto outside = wheel.offset(direction, radius);
		std::array<point, 4> divider{{
			{{inside[0] + normal[0], inside[1] + normal[1]}},
			{{outside[0] + normal[0], outside[1] + normal[1]}},
			{{outside[0] - normal[0], outside[1] - normal[1]}},
			{{inside[0] - normal[0], inside[1] - normal[1]}},
		}};
		draw_polygon(canvas, divider, style.divider);
	}
	draw_disk(canvas, wheel, hub + half_line, style.divider);
	draw_disk(canvas, wheel, hub - half_line, sector ? style.background : style.highlight);
}

static void draw_icon_bitmap(grs_canvas &canvas, grs_bitmap &bitmap, const weapon_id_type weapon,
	const int x, const int y, const int w, const int h)
{
	// These original low-resolution sprites have stray pixels in the top-right
	// corner. The crop includes a transparent margin for texture filtering.
	constexpr struct
	{
		weapon_id_type weapon;
		uint16_t width, height, top_rows, top_width;
	} crops[]{
		{weapon_id_type::PROXIMITY_ID, 27, 32, 4, 0},
		{weapon_id_type::SMART_ID, 27, 35, 4, 23},
		{weapon_id_type::MEGA_ID, 28, 38, 8, 23},
	};
	const auto crop = std::ranges::find_if(crops, [&](const auto &entry) {
		return entry.weapon == weapon && entry.width == bitmap.bm_w && entry.height == bitmap.bm_h;
	});
	if (crop == std::end(crops) || !bitmap.bm_data)
	{
		ogl_ubitmapm_cs(canvas, x, y, w, h, bitmap, ogl_colors::white);
		return;
	}

	ogl_loadbmtexture_f(bitmap, CGameCfg.TexFilt, CGameCfg.TexAnisotropy, false);
	grs_subbitmap part{};
	const auto top_height = static_cast<int>(std::lround(h * (crop->top_rows / static_cast<float>(bitmap.bm_h))));
	if (crop->top_width && top_height)
	{
		const auto top_width = static_cast<int>(std::lround(w * (crop->top_width / static_cast<float>(bitmap.bm_w))));
		gr_init_sub_bitmap(part, bitmap, 0, 0, crop->top_width, crop->top_rows);
		ogl_ubitmapm_cs(canvas, x, y, top_width, top_height, part, ogl_colors::white);
	}
	gr_init_sub_bitmap(part, bitmap, 0, crop->top_rows, bitmap.bm_w, bitmap.bm_h - crop->top_rows);
	ogl_ubitmapm_cs(canvas, x, y + top_height, w, h - top_height, part, ogl_colors::white);
}

static void draw_icon(grs_canvas &canvas, const circle &wheel, const unsigned sector,
	const weapon_id_type weapon, const char *const label)
{
	auto &bitmap = weapon_hud_bitmap(weapon);
	if (!bitmap.bm_w || !bitmap.bm_h)
		return;

	auto &font = *GAME_FONT;
	const bool has_label = *label;
	const auto [label_width, font_height] = gr_get_string_size(font, label);
	const float gap = wheel.radius * style.ammo_gap;
	const float label_height = has_label ? font_height + gap : 0.f;
	const float distance = wheel.radius * style.content_position;
	const auto center = wheel.offset(direction_at(sector * sector_angle), distance);
	// Distance from the content center to the nearest edge of the sector.
	const float space = std::min((1 - style.rim_width) * wheel.radius - distance,
		distance * std::sin(sector_angle * .5f) - wheel.radius * style.divider_width * .5f);
#if DXX_BUILD_DESCENT == 1
	const float box = space * std::numbers::sqrt2_v<float> * style.icon_scale;
	const auto scale = std::min(box / bitmap.bm_w, (box - label_height) / bitmap.bm_h);
	const float group_y = center[1];
#elif DXX_BUILD_DESCENT == 2
	// Inscribe the sprite in the available circle at its native aspect ratio.
	const float diameter = 2 * space * style.icon_scale;
	const float half_height = .5f * diameter * bitmap.bm_h / std::hypot(float(bitmap.bm_w), float(bitmap.bm_h));
	// Keep both bottom corners of the ammo label inside the same circle.
	const float label_bottom = .5f * std::sqrt(std::max(0.f, diameter * diameter - float(label_width) * label_width));
	const float bottom = has_label ? std::clamp(label_bottom, .5f * font_height, half_height + label_height) : half_height;
	const auto scale = (half_height + bottom - label_height) / bitmap.bm_h;
	const float group_y = center[1] + (bottom - half_height) * .5f;
#endif
	const auto w = static_cast<int>(std::lround(bitmap.bm_w * scale));
	const auto h = static_cast<int>(std::lround(bitmap.bm_h * scale));
	if (w <= 0 || h <= 0)
		return;
	const auto x = static_cast<int>(std::lround(center[0] - w * .5f));
	const auto y = static_cast<int>(std::lround(group_y - (h + label_height) * .5f));
	draw_icon_bitmap(canvas, bitmap, weapon, x, y, w, h);
	if (has_label)
	{
		gr_set_fontcolor(canvas, BM_XRGB(20, 0, 0), TRANSPARENCY_COLOR);
		gr_string(canvas, font, std::lround(center[0] - label_width * .5f), y + h + std::lround(gap), label);
	}
}

static label_text ammo_label(const unsigned ammo)
{
	label_text label{};
	snprintf(label.data(), label.size(), "%03u", ammo);
	return label;
}

static label_text primary_label(const player_info &player, const primary weapon)
{
#if DXX_BUILD_DESCENT == 2
	if (weapon == primary::laser || weapon == primary::super_laser)
#else
	if (weapon == primary::laser)
#endif
	{
		label_text label{};
		snprintf(label.data(), label.size(), "%c%u",
			+(player.powerup_flags & player_flag::quad_lasers) ? 'Q' : 'L',
			static_cast<unsigned>(player.laser_level) + 1);
		return label;
	}
	if (weapon_index_uses_vulcan_ammo(weapon))
		return ammo_label(vulcan_ammo_scale(player.vulcan_ammo));
#if DXX_BUILD_DESCENT == 2
	if (weapon == primary::omega)
		return ammo_label(player.Omega_charge * 100 / MAX_OMEGA_CHARGE);
#endif
	return {};
}

}

bool weapon_wheel::active() const
{
	return uses_sticks() || fingers[0] || fingers[1];
}

std::optional<unsigned> weapon_wheel::touch_side(const finger &touch) const
{
	const float width = grd_curscreen->get_screen_width(), height = grd_curscreen->get_screen_height();
	const unsigned side = touch.x < .5f ? 0 : 1;
	const auto wheel = wheel_circle(side, width, height);
	const auto dx = touch.x * width - wheel.center[0], dy = touch.y * height - wheel.center[1];
	if (std::hypot(dx, dy) <= wheel.radius)
		return side;
	return {};
}

std::array<std::optional<unsigned>, 2> weapon_wheel::highlights() const
{
	std::array<std::optional<unsigned>, 2> sectors{};
	if (uses_sticks())
	{
		const auto axes = switch_controller_stick_axes();
		for (unsigned side = 0; side < sectors.size(); ++side)
		{
			const auto x = axes[side * 2], y = axes[side * 2 + 1];
			if (!confirmed_with_touch[side] && std::hypot(x, y) >= stick_deadzone)
				sectors[side] = sector_at(x, y);
		}
	}
	// The first tracked finger on a wheel owns its highlight, even in the hub.
	std::array<bool, 2> touch_owned{};
	for (const auto &touch : fingers)
	{
		if (!touch)
			continue;
		const auto side = touch_side(*touch);
		if (!side || std::exchange(touch_owned[*side], true))
			continue;
		const float width = grd_curscreen->get_screen_width(), height = grd_curscreen->get_screen_height();
		const auto wheel = wheel_circle(*side, width, height);
		const auto dx = touch->x * width - wheel.center[0], dy = touch->y * height - wheel.center[1];
		sectors[*side].reset();
		if (std::hypot(dx, dy) > wheel.radius * style.hub_radius)
			sectors[*side] = sector_at(dx, dy);
	}
	return sectors;
}

void weapon_wheel::select(player_info &player, const unsigned side, const unsigned sector)
{
	if (side == 0)
		weapon_wheel_select(player, primary_sectors[sector]);
	else
		weapon_wheel_select(player, secondary_sectors[sector]);
}

bool weapon_wheel::handle_button(player_info &player, const unsigned button, const bool down)
{
	if (!(PlayerCfg.ControlType & CONTROL_USING_JOYSTICK) || button == 0xff)
		return false;
	unsigned mask = 0;
	for (unsigned i = 0; i < PlayerCfg.WeaponWheelButtons.size(); ++i)
		if (PlayerCfg.WeaponWheelButtons[i] == button)
			mask |= 1u << i;
	if (!mask)
		return false;
	if (down)
	{
		if (!uses_sticks())
			confirmed_with_touch = {};
		held_buttons |= mask;
	}
	else if ((held_buttons & mask) && !(held_buttons & ~mask))
	{
		auto sectors = highlights();
		for (const auto &touch : fingers)
			if (touch)
				if (const auto side = touch_side(*touch))
					sectors[*side].reset();
		held_buttons = 0;
		for (unsigned side = 0; side < sectors.size(); ++side)
			if (sectors[side])
				select(player, side, *sectors[side]);
	}
	else
		held_buttons &= ~mask;
	return true;
}

void weapon_wheel::handle_touch(player_info &player, const d_touch_event &event)
{
	const finger touch{event.finger, event.x, event.y};
	const auto current = std::ranges::find_if(fingers, [&](const auto &f) { return f && f->id == touch.id; });
	if (event.type == event_type::touch_down)
	{
		if (current == fingers.end())
			if (const auto slot = std::ranges::find_if(fingers, [](const auto &f) { return !f; }); slot != fingers.end())
				*slot = touch;
		return;
	}
	if (current == fingers.end())
		return;
	*current = touch;
	if (event.type != event_type::touch_up)
		return;
	if (const auto side = touch_side(touch))
	{
		const auto owned = std::ranges::any_of(fingers.begin(), current, [&](const auto &f) {
			return f && touch_side(*f) == side;
		});
		if (!owned)
			if (const auto sector = highlights()[*side])
			{
				select(player, *side, *sector);
				confirmed_with_touch[*side] = true;
			}
	}
	// Keep the remaining finger ahead of any new tap.
	if (current == fingers.begin())
		fingers[0] = fingers[1];
	fingers[1].reset();
}

void weapon_wheel::draw(grs_canvas &canvas, const player_info &player) const
{
	const auto highlighted = highlights();
	for (unsigned side = 0; side < highlighted.size(); ++side)
	{
		const auto wheel = wheel_circle(side, canvas.cv_bitmap.bm_w, canvas.cv_bitmap.bm_h);
		draw_wheel_background(canvas, wheel, highlighted[side]);
		for (unsigned sector = 0; sector < sector_count; ++sector)
		{
			if (side == 0)
			{
				const auto weapon = primary_sectors[sector];
				if (weapon_wheel_has_primary(player, weapon))
					draw_icon(canvas, wheel, sector, Primary_weapon_to_weapon_info[weapon], primary_label(player, weapon).data());
			}
			else
			{
				const auto weapon = secondary_sectors[sector];
#if DXX_BUILD_DESCENT == 1
				if (PCSharePig && underlying_value(weapon) >= 3)
					continue;
#endif
				const auto ammo = player.secondary_ammo[weapon];
				if (ammo)
					draw_icon(canvas, wheel, sector, Secondary_weapon_to_weapon_info[weapon], ammo_label(ammo).data());
			}
		}
	}
}

}
#endif
