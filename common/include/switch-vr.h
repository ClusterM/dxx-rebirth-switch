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
/* Nintendo's own Labo VR output centres the eye images about 586 px apart
 * on the 6.2" LCD, which is 62.8 mm. The same physical distance on the 7"
 * OLED panel is 519 px. The goggles fix the lens positions, so these are
 * the starting points for the lens centre calibration.
 */
inline constexpr unsigned switch_vr_lcd_lens_spacing = 586;
inline constexpr unsigned switch_vr_oled_lens_spacing = 519;
inline constexpr int switch_vr_max_lens_vertical_offset = 80;
inline constexpr int switch_vr_min_distortion = -25;
inline constexpr int switch_vr_max_distortion = 80;
inline constexpr int switch_vr_default_distortion = 7;
inline constexpr int switch_vr_default_edge_distortion = 30;
inline constexpr int switch_vr_min_edge_distortion = -40;
inline constexpr int switch_vr_max_edge_distortion = 60;
inline constexpr unsigned switch_vr_min_world_scale = 1;
inline constexpr unsigned switch_vr_max_world_scale = 150;
inline constexpr int switch_vr_max_gyro_bias_mdeg_per_second = 500;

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
	int8_t lens_vertical_offset_px{}; // Lens centre below (+) or above (-) the screen centre, px at 720p.
	uint8_t depth_percent{25};
	switch_vr_panel_profile panel{switch_vr_panel_profile::automatic};
	int8_t distortion{switch_vr_default_distortion}; // Radial k1 times 100.
	int8_t edge_distortion{switch_vr_default_edge_distortion}; // Radial k2 times 100.
	uint8_t world_scale_percent{30};
	bool head_tracking{};
	int16_t gyro_bias_mdeg_per_second{};
	bool operator==(const switch_vr_calibration &) const = default;
};

}
#endif

#if defined(__SWITCH__) && DXX_USE_OGL
#include "fwd-gr.h"
#include "fwd-vecmat.h"
#include "maths.h"
#include <optional>
#include <utility>

namespace dcx {

enum class switch_vr_view
{
	interface,
	left,
	right,
	both_eyes,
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

/* While alive, the window framebuffer holds the composed stereo frame so
 * that glReadPixels captures what the player sees through the lenses.
 */
class scoped_switch_vr_screenshot
{
	const bool composed;

public:
	scoped_switch_vr_screenshot();
	~scoped_switch_vr_screenshot();
	scoped_switch_vr_screenshot(const scoped_switch_vr_screenshot &) = delete;
	scoped_switch_vr_screenshot &operator=(const scoped_switch_vr_screenshot &) = delete;
};

class scoped_switch_vr_ship_hud
{
	std::optional<scoped_switch_vr_view> view;

public:
	explicit scoped_switch_vr_ship_hud(const vms_matrix *head_rotation);
	~scoped_switch_vr_ship_hud();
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
std::pair<float, float> switch_vr_ui_position(float x, float y);
unsigned switch_vr_lens_spacing_px();
unsigned switch_vr_panel_lens_spacing_px();
const char *switch_vr_detected_panel_label();
void switch_vr_set_calibrating(bool);
void switch_vr_set_lens_rings(bool enabled);
void switch_vr_clear_eyes();
void switch_vr_log_calibration();
void switch_vr_draw_distortion_grid();
void switch_vr_draw_stereo_targets(grs_canvas &, int x, int y, int size);

}
#endif
