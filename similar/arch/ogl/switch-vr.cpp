/*
 * This file is part of the DXX-Rebirth project. See COPYING.txt for license terms.
 */
#include "switch-vr.h"

#if defined(__SWITCH__) && DXX_USE_OGL
#include "console.h"
#include "common/3d/globvars.h"
#include "fwd-game.h"
#include "internal.h"
#include "palette.h"
#include "playsave.h"
#include "switch-display.h"
#include "vecmat.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <numbers>
#include <vector>
#include <EGL/egl.h>
#include <GLES/glext.h>
extern "C" {
#include <switch/services/spl.h>
}

namespace dcx {
namespace {

constexpr float max_ui_half_width = .65f;
constexpr float half_gap = 7.f / 1280;
constexpr float feather_radius = 1 - 6.f / 360;
constexpr float lcd_diagonal_inches = 6.2f, oled_diagonal_inches = 7.f;
constexpr unsigned preferred_eye_size = 1024;

struct radial_distortion
{
	float k1{switch_vr_default_distortion / 100.f};
	float k2{switch_vr_default_edge_distortion / 100.f};

	bool operator==(const radial_distortion &) const = default;

	// Display radius to source radius. The centre stays at unit scale;
	// the eye texture is rendered wide enough to cover the lens rim.
	constexpr float sample_scale(const float r2) const
	{
		return 1 + r2 * (k1 + k2 * r2);
	}

	constexpr float rim_radius() const
	{
		return sample_scale(1);
	}
};

struct lens_geometry
{
	unsigned spacing_px;
	int vertical_offset_px;
	float radius_scale, ui_half_width, eye_fov_radius;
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

struct eye_target
{
	GLuint texture{}, depth{}, framebuffer{};
	rectangle region{};
};

struct fbo_api
{
	PFNGLGENFRAMEBUFFERSOESPROC GenFramebuffers{};
	PFNGLBINDFRAMEBUFFEROESPROC BindFramebuffer{};
	PFNGLFRAMEBUFFERTEXTURE2DOESPROC FramebufferTexture2D{};
	PFNGLGENRENDERBUFFERSOESPROC GenRenderbuffers{};
	PFNGLBINDRENDERBUFFEROESPROC BindRenderbuffer{};
	PFNGLRENDERBUFFERSTORAGEOESPROC RenderbufferStorage{};
	PFNGLFRAMEBUFFERRENDERBUFFEROESPROC FramebufferRenderbuffer{};
	PFNGLCHECKFRAMEBUFFERSTATUSOESPROC CheckFramebufferStatus{};
	PFNGLDELETEFRAMEBUFFERSOESPROC DeleteFramebuffers{};
	PFNGLDELETERENDERBUFFERSOESPROC DeleteRenderbuffers{};
	bool ready{};
};

struct vr_framebuffer
{
	screen_mode mode{};
	bool requested{}, active{}, copy_verified{}, calibrating{}, rings{}, offscreen{};
	GLuint texture{};
	std::array<eye_target, 2> eyes;
	std::array<std::vector<mesh_vertex>, 2> mesh;
	std::array<rectangle, 2> tiles;
	rectangle logical{}, physical{};
	switch_vr_view view{switch_vr_view::interface};
	lens_geometry lenses{switch_vr_lcd_lens_spacing, 0, 1.f, max_ui_half_width, 1.f, {}};
	int interface_eye{-1};
	unsigned eye_size{};
	fbo_api fbo;
};

vr_framebuffer vr;

template <typename T>
T load_gl(const char *const name)
{
	if (const auto proc = eglGetProcAddress(name))
		return reinterpret_cast<T>(proc);
	return reinterpret_cast<T>(SDL_GL_GetProcAddress(name));
}

bool load_fbo_api()
{
	if (vr.fbo.ready)
		return true;
	const auto extensions = reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS));
	if (!extensions || !std::strstr(extensions, "GL_OES_framebuffer_object"))
		return false;
	auto &api = vr.fbo;
	api.GenFramebuffers = load_gl<PFNGLGENFRAMEBUFFERSOESPROC>("glGenFramebuffersOES");
	api.BindFramebuffer = load_gl<PFNGLBINDFRAMEBUFFEROESPROC>("glBindFramebufferOES");
	api.FramebufferTexture2D = load_gl<PFNGLFRAMEBUFFERTEXTURE2DOESPROC>("glFramebufferTexture2DOES");
	api.GenRenderbuffers = load_gl<PFNGLGENRENDERBUFFERSOESPROC>("glGenRenderbuffersOES");
	api.BindRenderbuffer = load_gl<PFNGLBINDRENDERBUFFEROESPROC>("glBindRenderbufferOES");
	api.RenderbufferStorage = load_gl<PFNGLRENDERBUFFERSTORAGEOESPROC>("glRenderbufferStorageOES");
	api.FramebufferRenderbuffer = load_gl<PFNGLFRAMEBUFFERRENDERBUFFEROESPROC>("glFramebufferRenderbufferOES");
	api.CheckFramebufferStatus = load_gl<PFNGLCHECKFRAMEBUFFERSTATUSOESPROC>("glCheckFramebufferStatusOES");
	api.DeleteFramebuffers = load_gl<PFNGLDELETEFRAMEBUFFERSOESPROC>("glDeleteFramebuffersOES");
	api.DeleteRenderbuffers = load_gl<PFNGLDELETERENDERBUFFERSOESPROC>("glDeleteRenderbuffersOES");
	api.ready = api.GenFramebuffers && api.BindFramebuffer && api.FramebufferTexture2D &&
		api.GenRenderbuffers && api.BindRenderbuffer && api.RenderbufferStorage &&
		api.FramebufferRenderbuffer && api.CheckFramebufferStatus &&
		api.DeleteFramebuffers && api.DeleteRenderbuffers;
	return api.ready;
}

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
	const float eye_fov_radius = std::max(1.f, distortion.rim_radius());
	const float usable = feather_radius;
	const float source_limit = usable * distortion.sample_scale(usable * usable);
	const float ui_half_width = std::min(max_ui_half_width, source_limit / eye_fov_radius - .035f);
	return {spacing, cfg.lens_vertical_offset_px, radius_scale, ui_half_width, eye_fov_radius, distortion};
}

float lens_x(const unsigned eye)
{
	const float half_spacing = vr.lenses.spacing_px / (2.f * 1280);
	return .5f + (eye ? half_spacing : -half_spacing);
}

float lens_y()
{
	return .5f - vr.lenses.vertical_offset_px / 720.f;
}

rectangle interface_region(const rectangle &tile)
{
	const auto width = static_cast<int>(std::lround(tile.width * vr.lenses.ui_half_width));
	// The mesh maps the whole tile onto a square lens, so a non-square
	// fallback tile needs a taller UI region to keep the screen aspect.
	const auto height = static_cast<int>(std::lround(width * tile.height / static_cast<float>(tile.width) *
		SM_H(vr.mode) / static_cast<float>(SM_W(vr.mode))));
	return {tile.x + (tile.width - width) / 2, tile.y + (tile.height - height) / 2, width, height};
}

void bind_window()
{
	if (vr.offscreen)
		vr.fbo.BindFramebuffer(GL_FRAMEBUFFER_OES, 0);
}

void bind_eye(const unsigned eye)
{
	if (vr.offscreen)
		vr.fbo.BindFramebuffer(GL_FRAMEBUFFER_OES, vr.eyes[eye].framebuffer);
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

void apply_eye_view(const unsigned eye, const bool ui)
{
	bind_eye(eye);
	const auto &tile = vr.eyes[eye].region;
	glEnable(GL_SCISSOR_TEST);
	glScissor(tile.x, tile.y, tile.width, tile.height);
	apply_viewport(ui ? interface_region(tile) : tile);
}

void apply_view()
{
	vr.physical = {};
	if (vr.view == switch_vr_view::mono)
	{
		bind_window();
		glDisable(GL_SCISSOR_TEST);
		apply_viewport({0, 0, SM_W(vr.mode), SM_H(vr.mode)});
	}
	else if (vr.view == switch_vr_view::interface || vr.view == switch_vr_view::both_eyes)
	{
		apply_eye_view(0, vr.view == switch_vr_view::interface);
	}
	else
	{
		apply_eye_view(vr.view == switch_vr_view::right, false);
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
	const auto texture_width = vr.offscreen ? vr.eye_size : std::bit_ceil(static_cast<unsigned>(SM_W(vr.mode)));
	const auto texture_height = vr.offscreen ? vr.eye_size : std::bit_ceil(static_cast<unsigned>(SM_H(vr.mode)));
	for (unsigned eye = 0; eye < vr.mesh.size(); ++eye)
	{
		const auto &tile = vr.eyes[eye].region;
		for (auto &vertex : vr.mesh[eye])
		{
			const auto [x, y] = vertex.position;
			const float scale = vr.lenses.distortion.sample_scale(x * x + y * y) / vr.lenses.eye_fov_radius;
			const float u = std::clamp((1 + x * scale) * .5f * tile.width, .5f, tile.width - .5f);
			const float v = std::clamp((1 + y * scale) * .5f * tile.height, .5f, tile.height - .5f);
			vertex.uv = {{(tile.x + u) / texture_width, (tile.y + v) / texture_height}};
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

void destroy_eye_targets()
{
	if (vr.offscreen)
	{
		bind_window();
		for (auto &eye : vr.eyes)
		{
			if (eye.framebuffer)
				vr.fbo.DeleteFramebuffers(1, &eye.framebuffer);
			if (eye.depth)
				vr.fbo.DeleteRenderbuffers(1, &eye.depth);
			if (eye.texture)
				glDeleteTextures(1, &eye.texture);
			eye = {};
		}
	}
	vr.offscreen = false;
	vr.eye_size = 0;
	if (vr.texture)
		glDeleteTextures(1, &vr.texture);
	vr.texture = 0;
}

void report_failure(const char *const operation, const GLenum error)
{
	con_printf(CON_URGENT, "Switch VR: %s failed (GL 0x%x), using normal display", operation, error);
	switch_vr_close();
	reset_viewport();
	reset_cockpit();
}

bool create_eye_targets()
{
	if (!load_fbo_api())
		return false;
	GLint max_texture{}, max_renderbuffer{};
	glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_texture);
	glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE_OES, &max_renderbuffer);
	const unsigned limit = static_cast<unsigned>(std::min(max_texture, max_renderbuffer));
	if (limit < 512)
		return false;
	vr.eye_size = std::min(preferred_eye_size, limit);
	for (auto &eye : vr.eyes)
	{
		glGenTextures(1, &eye.texture);
		glBindTexture(GL_TEXTURE_2D, eye.texture);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, vr.eye_size, vr.eye_size, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
		vr.fbo.GenRenderbuffers(1, &eye.depth);
		vr.fbo.BindRenderbuffer(GL_RENDERBUFFER_OES, eye.depth);
		vr.fbo.RenderbufferStorage(GL_RENDERBUFFER_OES, GL_DEPTH_COMPONENT16_OES, vr.eye_size, vr.eye_size);
		vr.fbo.GenFramebuffers(1, &eye.framebuffer);
		vr.fbo.BindFramebuffer(GL_FRAMEBUFFER_OES, eye.framebuffer);
		vr.fbo.FramebufferTexture2D(GL_FRAMEBUFFER_OES, GL_COLOR_ATTACHMENT0_OES, GL_TEXTURE_2D, eye.texture, 0);
		vr.fbo.FramebufferRenderbuffer(GL_FRAMEBUFFER_OES, GL_DEPTH_ATTACHMENT_OES, GL_RENDERBUFFER_OES, eye.depth);
		if (!eye.texture || !eye.depth || !eye.framebuffer ||
			vr.fbo.CheckFramebufferStatus(GL_FRAMEBUFFER_OES) != GL_FRAMEBUFFER_COMPLETE_OES ||
			glGetError() != GL_NO_ERROR)
		{
			bind_window();
			return false;
		}
		eye.region = {0, 0, static_cast<int>(vr.eye_size), static_cast<int>(vr.eye_size)};
	}
	bind_window();
	vr.offscreen = true;
	return true;
}

void clear_eye_targets()
{
	glDisable(GL_SCISSOR_TEST);
	glClearColor(0, 0, 0, 0);
	for (unsigned eye = 0; eye < vr.eyes.size(); ++eye)
	{
		bind_eye(eye);
		const auto &tile = vr.eyes[eye].region;
		glViewport(tile.x, tile.y, tile.width, tile.height);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	}
	bind_window();
	vr.physical = {};
}

// Each lens circle is wider than half the lens spacing, so an unclipped
// eye would paint into the other eye. Keep a black divider at the centre,
// matching the gap already rejected by touch mapping.
void clip_eye_half(const unsigned eye)
{
	const int width = SM_W(vr.mode);
	const int height = SM_H(vr.mode);
	const int gap = std::max(1, static_cast<int>(std::lround(half_gap * width)));
	glEnable(GL_SCISSOR_TEST);
	if (eye == 0)
		glScissor(0, 0, width / 2 - gap, height);
	else
	{
		const int left = width / 2 + gap;
		glScissor(left, 0, width - left, height);
	}
}

void draw_lens_rings()
{
	OGL_DISABLE(TEXTURE_2D);
	glDisableClientState(GL_COLOR_ARRAY);
	glDisableClientState(GL_TEXTURE_COORD_ARRAY);
	glEnableClientState(GL_VERTEX_ARRAY);
	glDisable(GL_SCISSOR_TEST);
	glLineWidth(2);
	const float radius = .5f * vr.lenses.radius_scale;
	const float aspect = static_cast<float>(SM_H(vr.mode)) / SM_W(vr.mode);
	for (unsigned eye = 0; eye < 2; ++eye)
	{
		const float cx = lens_x(eye), cy = lens_y();
		for (const float fraction : {.25f, .5f, .75f, 1.f})
		{
			std::array<GLfloat, 128> points;
			for (unsigned i = 0; i < 64; ++i)
			{
				const float angle = i * (2 * std::numbers::pi_v<float> / 64);
				points[i * 2] = cx + std::cos(angle) * radius * fraction * aspect;
				points[i * 2 + 1] = cy + std::sin(angle) * radius * fraction;
			}
			glColor4ub(fraction == 1.f ? 75 : 155, fraction == 1.f ? 220 : 170, fraction == 1.f ? 175 : 182, 255);
			glVertexPointer(2, GL_FLOAT, 0, points.data());
			glDrawArrays(GL_LINE_LOOP, 0, 64);
		}
		const std::array<GLfloat, 8> cross{{cx - .04f * aspect, cy, cx + .04f * aspect, cy, cx, cy - .04f, cx, cy + .04f}};
		glColor4ub(255, 255, 255, 255);
		glVertexPointer(2, GL_FLOAT, 0, cross.data());
		glDrawArrays(GL_LINES, 0, 4);
	}
	glDisableClientState(GL_VERTEX_ARRAY);
	glLineWidth(linedotscale);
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
	return fl2f(::PlayerCfg.VRKitCalibration.world_scale_percent / 100.f);
}

unsigned switch_vr_panel_lens_spacing_px()
{
	return use_oled_profile() ? switch_vr_oled_lens_spacing : switch_vr_lcd_lens_spacing;
}

unsigned switch_vr_lens_spacing_px()
{
	const auto &calibration = ::PlayerCfg.VRKitCalibration;
	if (calibration.lens_spacing_px)
		return calibration.lens_spacing_px;
	return switch_vr_panel_lens_spacing_px();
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
	if (!enabled)
		vr.rings = false;
}

void switch_vr_set_lens_rings(const bool enabled)
{
	vr.rings = enabled;
}

void switch_vr_clear_eyes()
{
	// A menu only covers the interface region in the middle of each eye.
	// Clear the whole eye images so that windows drawn earlier in the frame
	// do not show around it.
	glClearColor(0, 0, 0, 0);
	if (!switch_vr_active())
	{
		glDisable(GL_SCISSOR_TEST);
		glClear(GL_COLOR_BUFFER_BIT);
		return;
	}
	glEnable(GL_SCISSOR_TEST);
	for (unsigned eye = 0; eye < vr.eyes.size(); ++eye)
	{
		bind_eye(eye);
		const auto &tile = vr.eyes[eye].region;
		glScissor(tile.x, tile.y, tile.width, tile.height);
		glClear(GL_COLOR_BUFFER_BIT);
	}
	apply_view();
}

void switch_vr_log_calibration()
{
	const auto &calibration = ::PlayerCfg.VRKitCalibration;
	const auto lenses = build_lens_geometry();
	const bool oled = use_oled_profile();
	const float diagonal_mm = (oled ? oled_diagonal_inches : lcd_diagonal_inches) * 25.4f;
	const float spacing_mm = lenses.spacing_px * diagonal_mm / std::hypot(1280.f, 720.f);
	con_printf(CON_NORMAL, "Switch VR calibration: %s (%s), spacing %u px (%.1f mm), vertical %+d px, radius %.0f px at 720p, depth %u%%, world scale %u%%, radial k1 %+.2f k2 %+.2f, eye buffer %s",
		oled ? "OLED" : "LCD", calibration.panel == switch_vr_panel_profile::automatic ? "auto" : "override",
		lenses.spacing_px, spacing_mm, lenses.vertical_offset_px, 360 * lenses.radius_scale,
		static_cast<unsigned>(calibration.depth_percent), static_cast<unsigned>(calibration.world_scale_percent),
		lenses.distortion.k1, lenses.distortion.k2, vr.offscreen ? "framebuffer" : "window copy");
}

void switch_vr_draw_distortion_grid()
{
	// Draw the grid in the undistorted eye buffers. The lens pass then
	// applies the same radial map as gameplay, so a straight grid means
	// the correction matches the lens. World scale stays out of the grid.
	constexpr int divisions = 12, max_lines_on_each_side = 14;
	const float step = 1.f / divisions;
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
		glClearColor(0, 0, 0, 0);
		for (unsigned eye = 0; eye < vr.eyes.size(); ++eye)
		{
			bind_eye(eye);
			const auto &tile = vr.eyes[eye].region;
			glDisable(GL_SCISSOR_TEST);
			glViewport(tile.x, tile.y, tile.width, tile.height);
			glClear(GL_COLOR_BUFFER_BIT);
			draw();
		}
		apply_view();
	}
	else
		draw();
	glDisableClientState(GL_VERTEX_ARRAY);
	glLineWidth(linedotscale);
}

void switch_vr_draw_stereo_targets(grs_canvas &canvas, const int x, const int y, const int size)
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
		// Parallel cameras: zero disparity is infinity. A nearer point
		// shifts toward the nose by eye offset over distance.
		const float shift = f2fl(switch_vr_eye_offset()) * eye * SWIDTH *
			f2fl(switch_vr_world_scale()) / (2 * vr.lenses.ui_half_width);
		const int near_x = x - size * 4 - std::lround(shift / 8);
		const int far_x = x + size * 4 - std::lround(shift / 80);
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
		vr.physical = {};
		apply_view();
	}
}

scoped_switch_vr_ship_hud::scoped_switch_vr_ship_hud(const vms_matrix *const head_rotation)
{
	if (!head_rotation)
		return;
	const auto &tile = vr.eyes[0].region;
	const auto area = interface_region(tile);
	const float focal_x = f2fl(Matrix_scale.x) / f2fl(Matrix_scale.z);
	const float focal_y = f2fl(Matrix_scale.y) / f2fl(Matrix_scale.z);
	const float width = 2.f * area.width / tile.width / focal_x;
	const float height = 2.f * area.height / tile.height / focal_y;
	const float left = (2.f * (area.x - tile.x) / tile.width - 1) / focal_x;
	const float bottom = (2.f * (area.y - tile.y) / tile.height - 1) / focal_y;
	const auto &[right, up, forward] = *head_rotation;
	const auto direction = [&](const vms_vector &axis) {
		return f2fl(axis.x) * left + f2fl(axis.y) * bottom + f2fl(axis.z);
	};
	// Turn each existing 2D vertex into a ray from the neutral ship view.
	// Project that ray in head space. Its projected Z becomes clip W, so
	// GLES clips HUD that moves behind the viewer or outside the eye view.
	const std::array<GLfloat, 16> transform{{
		focal_x * f2fl(right.x) * width, focal_y * f2fl(up.x) * width, 0, f2fl(forward.x) * width,
		focal_x * f2fl(right.y) * height, focal_y * f2fl(up.y) * height, 0, f2fl(forward.y) * height,
		0, 0, 0, 0,
		focal_x * direction(right), focal_y * direction(up), 0, direction(forward),
	}};
	view.emplace(switch_vr_view::both_eyes);
	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glLoadMatrixf(transform.data());
	glMatrixMode(GL_MODELVIEW);
}

scoped_switch_vr_ship_hud::~scoped_switch_vr_ship_hud()
{
	if (!view)
		return;
	glMatrixMode(GL_PROJECTION);
	glPopMatrix();
	glMatrixMode(GL_MODELVIEW);
}

scoped_switch_vr_screenshot::scoped_switch_vr_screenshot() :
	composed(vr.active)
{
	if (composed)
	{
		switch_vr_present();
		// Present leaves an eye buffer bound. Screenshots read the window.
		bind_window();
		glViewport(0, 0, SM_W(vr.mode), SM_H(vr.mode));
		vr.physical = {};
	}
}

scoped_switch_vr_screenshot::~scoped_switch_vr_screenshot()
{
	if (composed && vr.active)
		apply_view();
}

void switch_vr_set_viewport(const int x, const int y, const int width, const int height)
{
	vr.logical = {x, y, width, height};
	apply_view();
}

void ogl_draw_arrays(const GLenum mode, const GLint first, const GLsizei count)
{
	if (vr.active && (vr.view == switch_vr_view::interface || vr.view == switch_vr_view::both_eyes))
	{
		const bool ui = vr.view == switch_vr_view::interface;
		if (vr.interface_eye < 0)
		{
			apply_eye_view(0, ui);
			glDrawArrays(mode, first, count);
		}
		apply_eye_view(vr.interface_eye != 0, ui);
	}
	glDrawArrays(mode, first, count);
}

std::pair<float, float> switch_vr_ui_position(const float x, const float y)
{
	if (!switch_vr_active())
		return {x, y};
	const unsigned eye = x > .5f;
	const float aspect = static_cast<float>(SM_W(vr.mode)) / SM_H(vr.mode);
	const float px = (x - lens_x(eye)) * 2 * aspect / vr.lenses.radius_scale;
	const float py = (y - (1.f - lens_y())) * 2 / vr.lenses.radius_scale;
	const float r2 = px * px + py * py;
	if (r2 > 1 || std::abs(x - .5f) < half_gap)
		return {-1, -1};
	const auto &tile = vr.eyes[eye].region;
	const auto ui = interface_region(tile);
	const float scale = vr.lenses.distortion.sample_scale(r2) / vr.lenses.eye_fov_radius;
	const float tile_x = tile.x + .5f * (1 + px * scale) * tile.width;
	const float tile_y = tile.y + .5f * (1 + py * scale) * tile.height;
	return {(tile_x - ui.x) / ui.width, (tile_y - (tile.y + tile.height - ui.y - ui.height)) / ui.height};
}

void switch_vr_close()
{
	destroy_eye_targets();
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
		if (vr.active)
			clear_eye_targets();
		return;
	}
	switch_vr_close();
	vr.requested = requested;
	vr.mode = mode;
	if (requested)
	{
		const auto width = SM_W(mode), height = SM_H(mode);
		vr.tiles = {{{0, 0, width / 2, height}, {width / 2, 0, width - width / 2, height}}};
		while (glGetError() != GL_NO_ERROR)
		{
		}
		if (!create_eye_targets())
		{
			destroy_eye_targets();
			const unsigned tw = std::bit_ceil(static_cast<unsigned>(width));
			const unsigned th = std::bit_ceil(static_cast<unsigned>(height));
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
			vr.eyes[0].region = vr.tiles[0];
			vr.eyes[1].region = vr.tiles[1];
			con_printf(CON_NORMAL, "Switch VR: offscreen eye buffers unavailable, copying the window");
		}
		for (unsigned eye = 0; eye < vr.mesh.size(); ++eye)
			build_mesh(eye);
		update_mesh_uvs();
		vr.copy_verified = false;
		vr.active = true;
		clear_eye_targets();
	}
	reset_viewport();
	bind_window();
	glClearColor(0, 0, 0, 0);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	reset_cockpit();
	con_printf(CON_NORMAL, "Switch VR: %s (%ux%u)", vr.active ? "stereoscopic" : "normal", SM_W(mode), SM_H(mode));
	if (vr.active && !vr.calibrating)
		switch_vr_log_calibration();
}

void switch_vr_present()
{
	if (!vr.offscreen)
	{
		bind_window();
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
	}
	const int width = SM_W(vr.mode), height = SM_H(vr.mode);
	bind_window();
	glDisable(GL_SCISSOR_TEST);
	glViewport(0, 0, width, height);
	vr.physical = {};
	glClearColor(0, 0, 0, 0);
	glClear(GL_COLOR_BUFFER_BIT);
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
		clip_eye_half(eye);
		glBindTexture(GL_TEXTURE_2D, vr.offscreen ? vr.eyes[eye].texture : vr.texture);
		const auto &mesh = vr.mesh[eye];
		glPushMatrix();
		glTranslatef(lens_x(eye), lens_y(), 0.f);
		glScalef(.5f * vr.lenses.radius_scale * height / width, .5f * vr.lenses.radius_scale, 1.f);
		glVertexPointer(2, GL_FLOAT, sizeof(mesh_vertex), mesh.front().position.data());
		glTexCoordPointer(2, GL_FLOAT, sizeof(mesh_vertex), mesh.front().uv.data());
		glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(mesh_vertex), mesh.front().color.data());
		glDrawArrays(GL_TRIANGLES, 0, mesh.size());
		glPopMatrix();
	}
	glDisable(GL_SCISSOR_TEST);
	glDisableClientState(GL_COLOR_ARRAY);
	glDisableClientState(GL_TEXTURE_COORD_ARRAY);
	glDisableClientState(GL_VERTEX_ARRAY);
	OGL_DISABLE(TEXTURE_2D);
	if (vr.rings)
		draw_lens_rings();
	if (alpha_test)
		glEnable(GL_ALPHA_TEST);
	apply_view();
}

}
#endif
