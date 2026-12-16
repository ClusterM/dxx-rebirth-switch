/*
 * This file is part of the DXX-Rebirth project. See COPYING.txt for license terms.
 */
#include "switch-vr.h"

#if defined(__SWITCH__) && DXX_USE_OGL
#include "console.h"
#include "fwd-game.h"
#include "internal.h"
#include "palette.h"
#include "playsave.h"
#include "switch-display.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <numbers>
#include <vector>
extern "C" {
#include <switch/services/spl.h>
}

namespace dcx {
namespace {

constexpr float max_ui_half_width = .65f;
constexpr float half_gap = 7.f / 1280;
constexpr float feather_radius = 1 - 6.f / 360;
constexpr float lcd_diagonal_inches = 6.2f, oled_diagonal_inches = 7.f;
constexpr float convergence_distance = 20.f;

struct radial_distortion
{
	float k1{switch_vr_default_distortion / 100.f};
	float k2{};

	bool operator==(const radial_distortion &) const = default;

	constexpr float normalization() const
	{
		return 1 + k1 + k2;
	}

	// Map a display position to its sample in the rendered eye.
	constexpr float sample_scale(const float r2) const
	{
		return (1 + r2 * (k1 + k2 * r2)) / normalization();
	}

	// Keep central magnification fixed while fitting the curve to the lens.
	constexpr float focal_compensation() const
	{
		constexpr float reference_normalization = 1 + switch_vr_default_distortion / 100.f;
		return reference_normalization / normalization();
	}
};

struct lens_geometry
{
	unsigned spacing_px;
	float radius_scale, ui_half_width;
	radial_distortion distortion;
};

struct rectangle
{
	int x{}, y{}, width{}, height{};
	bool operator==(const rectangle &) const = default;
};

struct mesh_vertex
{
	std::array<GLfloat, 2> position, uv;
	std::array<GLubyte, 4> color;
};

struct vr_framebuffer
{
	screen_mode mode{};
	bool requested{}, active{}, copy_verified{}, calibrating{};
	GLuint texture{};
	std::array<std::vector<mesh_vertex>, 2> mesh;
	std::array<rectangle, 2> tiles;
	rectangle logical{}, physical{};
	switch_vr_view view{switch_vr_view::interface};
	lens_geometry lenses{580, 1.f, max_ui_half_width, {}};
	int interface_eye{-1};
	float projection_shift{};
};

vr_framebuffer vr;

switch_vr_panel_profile detected_panel()
{
	static const auto panel = [] {
		if (R_FAILED(splInitialize()))
			return switch_vr_panel_profile::automatic;
		u64 hardware_type{};
		const auto result = splGetConfig(SplConfigItem_HardwareType, &hardware_type);
		splExit();
		if (R_FAILED(result) || hardware_type > 5)
			return switch_vr_panel_profile::automatic;
		// SPL hardware type 5 is Aula, the Nintendo Switch OLED model.
		return hardware_type == 5 ? switch_vr_panel_profile::oled : switch_vr_panel_profile::lcd;
	}();
	return panel;
}

bool use_oled_profile()
{
	const auto panel = ::PlayerCfg.VRKitCalibration.panel;
	return (panel == switch_vr_panel_profile::automatic ? detected_panel() : panel) == switch_vr_panel_profile::oled;
}

lens_geometry build_lens_geometry()
{
	const unsigned spacing = switch_vr_lens_spacing_px();
	const float radius_scale = use_oled_profile() ? lcd_diagonal_inches / oled_diagonal_inches : 1.f;
	const auto &cfg = ::PlayerCfg.VRKitCalibration;
	const radial_distortion distortion{cfg.distortion / 100.f, cfg.edge_distortion / 100.f};
	const float available = std::min(640.f - spacing * .5f, spacing * .5f - half_gap * 1280);
	const float r = std::min(1.f, available / (360 * radius_scale));
	const float ui_half_width = std::min(max_ui_half_width * distortion.focal_compensation(),
		r * distortion.sample_scale(r * r) - .035f);
	return {spacing, radius_scale, ui_half_width, distortion};
}

float lens_x(const unsigned eye)
{
	const float half_spacing = vr.lenses.spacing_px / (2.f * 1280);
	return .5f + (eye ? half_spacing : -half_spacing);
}

rectangle interface_region(const rectangle &tile)
{
	const auto width = static_cast<int>(std::lround(tile.width * vr.lenses.ui_half_width));
	const auto height = static_cast<int>(std::lround(tile.height * vr.lenses.ui_half_width *
		SM_H(vr.mode) / SM_W(vr.mode)));
	return {tile.x + (tile.width - width) / 2, (tile.height - height) / 2, width, height};
}

void apply_viewport(const rectangle &region)
{
	const auto sx = [&](const int x) { return region.x + x * region.width / SM_W(vr.mode); };
	const auto sy = [&](const int y) { return region.y + y * region.height / SM_H(vr.mode); };
	const auto &v = vr.logical;
	const int x = sx(v.x), y = sy(SM_H(vr.mode) - v.y - v.height);
	const rectangle viewport{x, y, sx(v.x + v.width) - x, sy(SM_H(vr.mode) - v.y) - y};
	if (vr.physical != viewport)
	{
		vr.physical = viewport;
		glViewport(viewport.x, viewport.y, viewport.width, viewport.height);
	}
}

void apply_view()
{
	if (vr.view == switch_vr_view::mono)
	{
		glDisable(GL_SCISSOR_TEST);
		apply_viewport({0, 0, SM_W(vr.mode), SM_H(vr.mode)});
	}
	else if (vr.view == switch_vr_view::interface)
	{
		glDisable(GL_SCISSOR_TEST);
		apply_viewport(interface_region(vr.tiles[0]));
	}
	else
	{
		const auto &tile = vr.tiles[vr.view == switch_vr_view::right];
		glEnable(GL_SCISSOR_TEST);
		glScissor(tile.x, tile.y, tile.width, tile.height);
		apply_viewport(tile);
	}
}

void build_mesh(const unsigned eye)
{
	constexpr unsigned rings = 24, sectors = 80;
	auto &mesh = vr.mesh[eye];
	mesh.clear();
	mesh.reserve(6 * rings * sectors);
	const auto make_vertex = [&](const unsigned ring, const unsigned sector) {
		const float r = ring == rings ? 1.f : feather_radius * ring / (rings - 1);
		const float angle = (sector % sectors) * (2 * std::numbers::pi_v<float> / sectors);
		const float x = r * std::cos(angle), y = r * std::sin(angle);
		return mesh_vertex{
			{{x, y}},
			{},
			{{255, 255, 255, static_cast<GLubyte>(ring == rings ? 0 : 255)}},
		};
	};
	for (unsigned ring = 0; ring < rings; ++ring)
		for (unsigned sector = 0; sector < sectors; ++sector)
		{
			const auto a = make_vertex(ring, sector);
			const auto b = make_vertex(ring + 1, sector);
			const auto c = make_vertex(ring + 1, sector + 1);
			const auto d = make_vertex(ring, sector + 1);
			const std::array<mesh_vertex, 6> quad{{a, b, c, a, c, d}};
			mesh.insert(mesh.end(), quad.begin(), quad.end());
		}
}

void update_mesh_uvs()
{
	const auto texture_width = std::bit_ceil(static_cast<unsigned>(SM_W(vr.mode)));
	const auto texture_height = std::bit_ceil(static_cast<unsigned>(SM_H(vr.mode)));
	for (unsigned eye = 0; eye < vr.mesh.size(); ++eye)
	{
		const auto &tile = vr.tiles[eye];
		for (auto &vertex : vr.mesh[eye])
		{
			const auto [x, y] = vertex.position;
			const float scale = vr.lenses.distortion.sample_scale(x * x + y * y);
			const float u = std::clamp((1 + x * scale) * .5f * tile.width, .5f, tile.width - .5f);
			const float v = std::clamp((1 + y * scale) * .5f * tile.height, .5f, tile.height - .5f);
			vertex.uv = {{(tile.x + u) / texture_width, v / texture_height}};
		}
	}
}

void reset_viewport()
{
	glDisable(GL_SCISSOR_TEST);
	vr.physical = {};
	last_width = 0;
	ogl_end_frame();
}

void report_failure(const char *const operation, const GLenum error)
{
	con_printf(CON_URGENT, "Switch VR: %s failed (GL 0x%x), using normal display", operation, error);
	switch_vr_close();
	reset_viewport();
	reset_cockpit();
}

}

bool switch_vr_active()
{
	return vr.active && vr.view != switch_vr_view::mono;
}

int switch_vr_eye()
{
	if (vr.active)
	{
		if (vr.view == switch_vr_view::left)
			return -1;
		if (vr.view == switch_vr_view::right)
			return 1;
	}
	return 0;
}

fix switch_vr_eye_offset()
{
	return F1_0 * ::PlayerCfg.VRKitCalibration.depth_percent / 200;
}

fix switch_vr_world_scale()
{
	return fl2f(vr.lenses.distortion.focal_compensation() * ::PlayerCfg.VRKitCalibration.world_scale_percent / 100.f);
}

unsigned switch_vr_lens_spacing_px()
{
	const auto &calibration = ::PlayerCfg.VRKitCalibration;
	if (calibration.lens_spacing_px)
		return calibration.lens_spacing_px;
	return use_oled_profile() ? switch_vr_oled_65mm : 580u;
}

const char *switch_vr_detected_panel_label()
{
	switch (detected_panel())
	{
		case switch_vr_panel_profile::oled:
			return "Detected console: Switch OLED";
		case switch_vr_panel_profile::lcd:
			return "Detected console: Switch LCD";
		case switch_vr_panel_profile::automatic:
			return "Console detection unavailable";
	}
	std::unreachable();
}

void switch_vr_set_calibrating(const bool enabled)
{
	vr.calibrating = enabled;
}

void switch_vr_log_calibration()
{
	const auto &calibration = ::PlayerCfg.VRKitCalibration;
	const auto lenses = build_lens_geometry();
	const bool oled = use_oled_profile();
	const float diagonal_mm = (oled ? oled_diagonal_inches : lcd_diagonal_inches) * 25.4f;
	const float spacing_mm = lenses.spacing_px * diagonal_mm / std::hypot(1280.f, 720.f);
	con_printf(CON_NORMAL, "Switch VR calibration: %s (%s), spacing %u px (%.1f mm), radius %.0f px at 720p, depth %u%%, world scale %u%%, radial k1 %+.2f k2 %+.2f",
		oled ? "OLED" : "LCD", calibration.panel == switch_vr_panel_profile::automatic ? "auto" : "override",
		lenses.spacing_px, spacing_mm, 360 * lenses.radius_scale, static_cast<unsigned>(calibration.depth_percent),
		static_cast<unsigned>(calibration.world_scale_percent), lenses.distortion.k1, lenses.distortion.k2);
}

void switch_vr_draw_distortion_grid()
{
	// Draw in the same full eye viewports as the world before the lens pass.
	// Use the same optical compensation as the scene. Keep the gameplay
	// zoom out of the grid so the two controls can be adjusted independently.
	constexpr int divisions = 12, max_lines_on_each_side = 14;
	const float scale = switch_vr_active() ? vr.lenses.distortion.focal_compensation() : 1.f;
	const float step = scale / divisions;
	std::array<GLfloat, 8 * max_lines_on_each_side * 2> lines;
	auto out = lines.begin();
	for (int i = 1; i <= max_lines_on_each_side; ++i)
	{
		const float inset = i * step;
		if (inset >= .5f)
			break;
		for (const float t : {.5f - inset, .5f + inset})
		{
			const std::array<GLfloat, 8> strip{{t, 0, t, 1, 0, t, 1, t}};
			out = std::copy(strip.begin(), strip.end(), out);
		}
	}
	static constexpr std::array<GLfloat, 8> axes{{.5f, 0, .5f, 1, 0, .5f, 1, .5f}};

	ogl_end_frame();
	glDisable(GL_SCISSOR_TEST);
	glClearColor(0, 0, 0, 0);
	glClear(GL_COLOR_BUFFER_BIT);
	OGL_DISABLE(TEXTURE_2D);
	glDisableClientState(GL_COLOR_ARRAY);
	glEnableClientState(GL_VERTEX_ARRAY);
	glLineWidth(2);
	const auto draw = [&] {
		glColor4ub(155, 170, 182, 255);
		glVertexPointer(2, GL_FLOAT, 0, lines.data());
		glDrawArrays(GL_LINES, 0, (out - lines.begin()) / 2);
		glColor4ub(75, 220, 175, 255);
		glVertexPointer(2, GL_FLOAT, 0, axes.data());
		glDrawArrays(GL_LINES, 0, axes.size() / 2);
	};
	if (switch_vr_active())
	{
		for (const auto &tile : vr.tiles)
		{
			apply_viewport(tile);
			draw();
		}
		apply_view();
	}
	else
		draw();
	glDisableClientState(GL_VERTEX_ARRAY);
	glLineWidth(linedotscale);
}

void switch_vr_draw_calibration_targets(grs_canvas &canvas, const int x, const int y, const int size)
{
	if (size <= 0)
		return;
	const auto white = gr_find_closest_color(63, 63, 63);
	const auto green = gr_find_closest_color(20, 63, 20);
	const auto amber = gr_find_closest_color(63, 50, 14);
	const auto black = gr_find_closest_color(0, 0, 0);
	const int stroke = std::max(1, size / 8);
	gr_rect(canvas, x - size * 8, y - size * 2, x + size * 8, y + size * 2, black);
	gr_rect(canvas, x - size, y - stroke, x + size, y + stroke, white);
	gr_rect(canvas, x - stroke, y - size, x + stroke, y + size, white);
	const auto draw_depth_targets = [&](const int eye) {
		const float shift = f2fl(switch_vr_eye_offset()) * eye * SWIDTH *
			f2fl(switch_vr_world_scale()) / (2 * vr.lenses.ui_half_width);
		const int near_x = x - size * 4 + std::lround(shift * (1.f / convergence_distance - 1.f / 8));
		const int far_x = x + size * 4 + std::lround(shift * (1.f / convergence_distance - 1.f / 80));
		gr_ubox(canvas, near_x - size, y - size, near_x + size, y + size, green);
		gr_ubox(canvas, far_x - size, y - size, far_x + size, y + size, amber);
	};
	if (switch_vr_active())
	{
		vr.interface_eye = 0;
		draw_depth_targets(-1);
		vr.interface_eye = 1;
		draw_depth_targets(1);
		vr.interface_eye = -1;
	}
	else
		draw_depth_targets(0);
}

scoped_switch_vr_view::scoped_switch_vr_view(const switch_vr_view view) :
	previous(std::exchange(vr.view, view))
{
	if (vr.active)
		apply_view();
}

scoped_switch_vr_view::~scoped_switch_vr_view()
{
	vr.view = previous;
	if (vr.active)
	{
		// A mono pass can set the GL viewport through the regular renderer.
		vr.physical = {};
		apply_view();
	}
}

void switch_vr_set_viewport(const int x, const int y, const int width, const int height)
{
	vr.logical = {x, y, width, height};
	apply_view();
}

void ogl_draw_arrays(const GLenum mode, const GLint first, const GLsizei count)
{
	if (vr.active && vr.view == switch_vr_view::interface)
	{
		if (vr.interface_eye < 0)
		{
			apply_viewport(interface_region(vr.tiles[0]));
			glDrawArrays(mode, first, count);
		}
		apply_viewport(interface_region(vr.tiles[vr.interface_eye != 0]));
	}
	glDrawArrays(mode, first, count);
}

void switch_vr_set_projection(const fix horizontal_scale, const fix depth_scale)
{
	constexpr float near = .1f;
	const float eye = f2fl(switch_vr_eye_offset()) * switch_vr_eye();
	const float shift = eye * static_cast<float>(horizontal_scale) / depth_scale / convergence_distance;
	vr.projection_shift = shift;
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	glFrustumf(near * (-1 - shift), near * (1 - shift), -near, near, near, 5000.f);
	glMatrixMode(GL_MODELVIEW);
}

float switch_vr_projection_shift()
{
	return switch_vr_world_view() ? vr.projection_shift : 0.f;
}

std::pair<float, float> switch_vr_ui_position(const float x, const float y)
{
	if (!switch_vr_active())
		return {x, y};
	const unsigned eye = x > .5f;
	const float aspect = static_cast<float>(SM_W(vr.mode)) / SM_H(vr.mode);
	const float px = (x - lens_x(eye)) * 2 * aspect / vr.lenses.radius_scale;
	const float py = (y - .5f) * 2 / vr.lenses.radius_scale;
	const float r2 = px * px + py * py;
	if (r2 > 1 || std::abs(x - .5f) < half_gap)
		return {-1, -1};
	const auto &tile = vr.tiles[eye];
	const auto ui = interface_region(tile);
	const float scale = vr.lenses.distortion.sample_scale(r2);
	const float tile_x = tile.x + .5f * (1 + px * scale) * tile.width;
	const float tile_y = .5f * (1 + py * scale) * tile.height;
	return {(tile_x - ui.x) / ui.width, (tile_y - (tile.height - ui.y - ui.height)) / ui.height};
}

void switch_vr_close()
{
	if (vr.texture)
		glDeleteTextures(1, &vr.texture);
	vr.texture = 0;
	vr.active = false;
}

void switch_vr_begin_frame()
{
	if (!grd_curscreen || vr.view != switch_vr_view::interface)
		return;
	const auto mode = grd_curscreen->get_screen_mode();
	const bool requested = (::PlayerCfg.VRKitStereoscopic3D || vr.calibrating) &&
		appletGetOperationMode() == AppletOperationMode_Handheld;
	const auto previous_distortion = vr.lenses.distortion;
	if (requested)
		vr.lenses = build_lens_geometry();
	if (requested == vr.requested && (!requested || mode == vr.mode))
	{
		if (vr.active && vr.lenses.distortion != previous_distortion)
			update_mesh_uvs();
		return;
	}
	switch_vr_close();
	vr.requested = requested;
	vr.mode = mode;
	if (requested)
	{
		const auto width = SM_W(mode), height = SM_H(mode);
		const unsigned tw = std::bit_ceil(static_cast<unsigned>(width));
		const unsigned th = std::bit_ceil(static_cast<unsigned>(height));
		vr.tiles = {{{0, 0, width / 2, height}, {width / 2, 0, width - width / 2, height}}};
		while (glGetError() != GL_NO_ERROR)
		{
		}
		glGenTextures(1, &vr.texture);
		glBindTexture(GL_TEXTURE_2D, vr.texture);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, tw, th, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
		if (const auto error = glGetError(); error != GL_NO_ERROR || !vr.texture)
		{
			report_failure("texture allocation", error);
			return;
		}
		for (unsigned eye = 0; eye < vr.mesh.size(); ++eye)
			build_mesh(eye);
		update_mesh_uvs();
		vr.copy_verified = false;
		vr.active = true;
	}
	reset_viewport();
	glClearColor(0, 0, 0, 0);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	reset_cockpit();
	con_printf(CON_NORMAL, "Switch VR: %s (%ux%u)", vr.active ? "stereoscopic" : "normal", SM_W(mode), SM_H(mode));
	if (vr.active && !vr.calibrating)
		switch_vr_log_calibration();
}

void switch_vr_present()
{
	glBindTexture(GL_TEXTURE_2D, vr.texture);
	if (!vr.copy_verified)
		while (glGetError() != GL_NO_ERROR)
		{
		}
	glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, SM_W(vr.mode), SM_H(vr.mode));
	if (!vr.copy_verified)
	{
		if (const auto error = glGetError(); error != GL_NO_ERROR)
		{
			report_failure("framebuffer copy", error);
			return;
		}
		vr.copy_verified = true;
	}
	const int width = SM_W(vr.mode), height = SM_H(vr.mode);
	const int gap = std::lround(width * half_gap);
	glDisable(GL_SCISSOR_TEST);
	glViewport(0, 0, width, height);
	vr.physical = {};
	glClearColor(0, 0, 0, 0);
	glClear(GL_COLOR_BUFFER_BIT);
	glEnable(GL_SCISSOR_TEST);
	const bool alpha_test = glIsEnabled(GL_ALPHA_TEST);
	glDisable(GL_ALPHA_TEST);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	OGL_ENABLE(TEXTURE_2D);
	glEnableClientState(GL_VERTEX_ARRAY);
	glEnableClientState(GL_TEXTURE_COORD_ARRAY);
	glEnableClientState(GL_COLOR_ARRAY);
	for (unsigned eye = 0; eye < vr.mesh.size(); ++eye)
	{
		const auto &tile = vr.tiles[eye];
		glScissor(tile.x + (eye ? gap : 0), 0, tile.width - gap, height);
		const auto &mesh = vr.mesh[eye];
		glPushMatrix();
		glTranslatef(lens_x(eye), .5f, 0.f);
		glScalef(.5f * vr.lenses.radius_scale * height / width, .5f * vr.lenses.radius_scale, 1.f);
		glVertexPointer(2, GL_FLOAT, sizeof(mesh_vertex), mesh.front().position.data());
		glTexCoordPointer(2, GL_FLOAT, sizeof(mesh_vertex), mesh.front().uv.data());
		glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(mesh_vertex), mesh.front().color.data());
		glDrawArrays(GL_TRIANGLES, 0, mesh.size());
		glPopMatrix();
	}
	glDisableClientState(GL_COLOR_ARRAY);
	glDisableClientState(GL_TEXTURE_COORD_ARRAY);
	glDisableClientState(GL_VERTEX_ARRAY);
	OGL_DISABLE(TEXTURE_2D);
	if (alpha_test)
		glEnable(GL_ALPHA_TEST);
	apply_view();
}

}
#endif
