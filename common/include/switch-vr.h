/*
 * This file is part of the DXX-Rebirth project. See COPYING.txt for license terms.
 */
#pragma once

#include "dxxsconf.h"

#ifdef __SWITCH__
#include <algorithm>
#include <cstdint>

namespace dcx {

inline constexpr unsigned switch_vr_min_lens_spacing = 400;
inline constexpr unsigned switch_vr_max_lens_spacing = 800;
inline constexpr unsigned switch_vr_oled_65mm = 537;
inline constexpr int switch_vr_min_distortion = -25;
inline constexpr int switch_vr_max_distortion = 80;
inline constexpr int switch_vr_default_distortion = 30;
inline constexpr int switch_vr_min_edge_distortion = -40;
inline constexpr int switch_vr_max_edge_distortion = 60;
inline constexpr unsigned switch_vr_min_world_scale = 25;
inline constexpr unsigned switch_vr_max_world_scale = 150;

// Keep the radial map increasing throughout the lens. For k2 < 0 its
// derivative is smallest at one endpoint. For k2 >= 0 the k1 limit suffices.
constexpr int switch_vr_min_k1(const int k2)
{
	const int n = 20 - 100 - 5 * k2;
	return std::max(switch_vr_min_distortion, (n + (n > 0 ? 2 : 0)) / 3);
}

constexpr int switch_vr_min_k2(const int k1)
{
	const int n = 20 - 100 - 3 * k1;
	return std::max(switch_vr_min_edge_distortion, (n + (n > 0 ? 4 : 0)) / 5);
}

enum class switch_vr_panel_profile : uint8_t
{
	automatic,
	lcd,
	oled,
};

struct switch_vr_calibration
{
	uint16_t lens_spacing_px{}; // Zero uses the panel's default.
	uint8_t depth_percent{25};
	switch_vr_panel_profile panel{switch_vr_panel_profile::automatic};
	int8_t distortion{switch_vr_default_distortion}; // Radial k1 times 100.
	int8_t edge_distortion{}; // Radial k2 times 100.
	uint8_t world_scale_percent{100};
	bool operator==(const switch_vr_calibration &) const = default;
};

}
#endif

#if defined(__SWITCH__) && DXX_USE_OGL
#include "fwd-gr.h"
#include "maths.h"
#include <utility>

namespace dcx {

enum class switch_vr_view
{
	interface,
	left,
	right,
	mono,
};

class scoped_switch_vr_view
{
	const switch_vr_view previous;

public:
	explicit scoped_switch_vr_view(switch_vr_view);
	~scoped_switch_vr_view();
	scoped_switch_vr_view(const scoped_switch_vr_view &) = delete;
	scoped_switch_vr_view &operator=(const scoped_switch_vr_view &) = delete;
};

bool switch_vr_active();
int switch_vr_eye();
fix switch_vr_eye_offset();
fix switch_vr_world_scale();
inline bool switch_vr_world_view()
{
	return switch_vr_eye() != 0;
}
void switch_vr_begin_frame();
void switch_vr_close();
void switch_vr_present();
void switch_vr_set_viewport(int x, int y, int width, int height);
void switch_vr_set_projection(fix horizontal_scale, fix depth_scale);
float switch_vr_projection_shift();
std::pair<float, float> switch_vr_ui_position(float x, float y);
unsigned switch_vr_lens_spacing_px();
const char *switch_vr_detected_panel_label();
void switch_vr_set_calibrating(bool);
void switch_vr_log_calibration();
void switch_vr_draw_calibration_targets(grs_canvas &, int x, int y, int size);
void switch_vr_draw_distortion_grid();

}
#endif
