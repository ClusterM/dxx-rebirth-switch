/*
 * This file is part of the DXX-Rebirth project. See COPYING.txt for license terms.
 */
#pragma once

#include "dxxsconf.h"

#ifdef __SWITCH__
#include <algorithm>
#include <array>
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
// Tuned by eye for the Devaso VR Headset.
inline constexpr int switch_vr_devaso_distortion = 15;
inline constexpr int switch_vr_devaso_edge_distortion = 0;
inline constexpr int switch_vr_min_edge_distortion = -40;
inline constexpr int switch_vr_max_edge_distortion = 60;
inline constexpr unsigned switch_vr_min_world_scale = 40;
inline constexpr unsigned switch_vr_max_world_scale = 60;
/* All 2D is drawn on one 16:9 interface panel. At 100% the panel covers
 * the same part of each eye as the interface did before the panel existed.
 */
inline constexpr unsigned switch_vr_min_interface_size = 30;
inline constexpr unsigned switch_vr_max_interface_size = 150;
// Panel distances in game units, like world objects. Beyond about 200 units
// the eye shift is below a pixel, so the step after the last one is infinity.
inline constexpr std::array<uint16_t, 20> switch_vr_interface_distances{{
	2, 3, 4, 5, 6, 7, 8, 10, 12, 15, 20, 25, 30, 40, 50, 60, 80, 100, 150, 200,
}};
/* The Stereo depth sliders share one length: each offers these values,
 * and the distance slider offers the distances and infinity. A saved value
 * between them is kept until the player moves its slider.
 */
inline constexpr std::size_t switch_vr_slider_positions = switch_vr_interface_distances.size() + 1;
inline constexpr std::array<uint8_t, switch_vr_slider_positions> switch_vr_depth_values{{
	0, 5, 10, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80, 85, 90, 95, 100,
}};
inline constexpr std::array<uint8_t, switch_vr_slider_positions> switch_vr_world_scale_values{{
	40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60,
}};
inline constexpr std::array<uint8_t, switch_vr_slider_positions> switch_vr_interface_size_values{{
	30, 40, 50, 60, 70, 75, 80, 85, 90, 95, 100, 105, 110, 115, 120, 125, 130, 135, 140, 145, 150,
}};
inline constexpr uint8_t switch_vr_interface_distance_infinite = switch_vr_interface_distances.size();
inline constexpr uint8_t switch_vr_default_interface_distance_step = 7;
static_assert(switch_vr_interface_distances[switch_vr_default_interface_distance_step] == 10);
// Head tracking auto-centering speed slider, degrees per minute; 0 is off.
inline constexpr unsigned switch_vr_auto_center_step = 20;
inline constexpr unsigned switch_vr_max_auto_center = switch_vr_auto_center_step * (switch_vr_slider_positions - 1);
// Head tracking seat recline slider, degrees of leaning back.
inline constexpr std::array<uint8_t, switch_vr_slider_positions> switch_vr_recline_values{{
	0, 2, 4, 6, 8, 10, 12, 14, 16, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75,
}};
inline constexpr int switch_vr_max_recline = switch_vr_recline_values.back();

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

struct switch_vr_calibration
{
	uint16_t lens_spacing_px{}; // Zero uses the Labo VR Kit default for the console model.
	int8_t lens_vertical_offset_px{}; // Lens centre below (+) or above (-) the screen centre, px at 720p.
	uint8_t depth_percent{50};
	int8_t distortion{switch_vr_default_distortion}; // Radial k1 times 100.
	int8_t edge_distortion{switch_vr_default_edge_distortion}; // Radial k2 times 100.
	uint8_t world_scale_percent{50};
	bool head_tracking{};
	// How fast the forward heading turns toward the view, degrees per minute.
	uint16_t head_tracking_auto_center{};
	// Seat recline in degrees of leaning back: subtracted from the head pitch.
	int8_t head_tracking_recline{};
	// Treat an attached Joy-Con as playing without the goggles.
	bool off_with_attached_joycon{};
	uint8_t interface_size_percent{100};
	uint8_t interface_distance_step{switch_vr_default_interface_distance_step};
	bool operator==(const switch_vr_calibration &) const = default;
};

}
#endif

#if defined(__SWITCH__) && DXX_USE_OGL
#include "fwd-gr.h"
#include "fwd-vecmat.h"
#include "maths.h"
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
	// Whether an eye view covers the whole eye, as the world does. The
	// automap leaves gaps, where the starfield shows.
	const bool fills_eye;

public:
	explicit scoped_switch_vr_view(switch_vr_view, bool fills_eye = true);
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

bool switch_vr_active();
int switch_vr_eye();
fix switch_vr_eye_offset();
fix switch_vr_world_scale();
inline bool switch_vr_world_view()
{
	return switch_vr_eye() != 0;
}
void switch_vr_begin_frame();
/* The head rotation for this frame, or nullptr to keep the interface panel
 * in front of the eyes. The game window sets it each frame before drawing,
 * and menus, briefings and movies outside it after the frame begins; with
 * a rotation the panel stays put while the head turns.
 */
void switch_vr_set_interface_rotation(const vms_matrix *head_rotation);
/* The game's 3D window, whose centre the panel puts on the view axis so the
 * reticle points where the ship flies. Reset each frame to the screen centre.
 */
void switch_vr_set_interface_center(const grs_canvas &view);
// The rotation set for this frame, or nullptr when the interface is head-locked.
const vms_matrix *switch_vr_interface_rotation();
/* Clear a canvas on the interface panel to transparent, so the starfield
 * shows through it. Returns false when 2D does not go onto the panel.
 */
bool switch_vr_clear_interface_canvas(const grs_canvas &canvas);
void switch_vr_close();
void switch_vr_present();
void switch_vr_set_viewport(int x, int y, int width, int height);
std::pair<float, float> switch_vr_ui_position(float x, float y);
unsigned switch_vr_lens_spacing_px();
unsigned switch_vr_panel_lens_spacing_px();
// The lenses only see the console screen outside the dock.
bool switch_vr_handheld();
void switch_vr_set_calibrating(bool);
void switch_vr_set_lens_rings(bool enabled);
void switch_vr_clear_eyes();
void switch_vr_log_calibration();
void switch_vr_draw_distortion_grid();
void switch_vr_draw_stereo_targets(grs_canvas &, int x, int y, int size);

}
#endif
