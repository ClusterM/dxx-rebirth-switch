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
#include "switch-controller.h"
#include "switch-head-tracking.h"
#include "switch-display.h"
#include "vecmat.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <numbers>
#include <optional>
#include <random>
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
	// Optional: the interface panel needs separate alpha blending, and
	// mipmaps keep its text steady when the panel is drawn smaller.
	PFNGLGENERATEMIPMAPOESPROC GenerateMipmap{};
	PFNGLBLENDFUNCSEPARATEOESPROC BlendFuncSeparate{};
	bool ready{};
};

/* All 2D is drawn once into this panel instead of twice into the eyes. The
 * panel keeps premultiplied colour and real coverage in alpha, and is then
 * drawn into each eye as a quad in front of the ship or the head.
 */
struct ui_panel_target
{
	GLuint texture{}, depth{}, framebuffer{};
	// One screen, or the next power of two when the GPU needs one for
	// mipmaps. Then mipmaps blend the unused area into the right and top edges.
	unsigned width{}, height{};
	bool ready{}, dirty{}, mipmaps{};
};

enum class bound_framebuffer : uint8_t
{
	window,
	left_eye,
	right_eye,
	ui_panel,
};

struct interface_placement
{
	float size{1}, inverse_distance{};
	vms_matrix rotation{vmd_identity_matrix};
	// The panel point on the view axis, as fractions with Y down.
	float center_x{.5f}, center_y{.5f};
};

struct vr_framebuffer
{
	screen_mode mode{};
	bool requested{}, active{}, copy_verified{}, calibrating{}, rings{}, offscreen{};
	GLuint texture{};
	std::array<eye_target, 2> eyes;
	ui_panel_target ui;
	bound_framebuffer bound{bound_framebuffer::window};
	// Set by the game for each frame that should keep the panel in front of the ship.
	std::optional<vms_matrix> interface_rotation;
	float interface_center_x{.5f}, interface_center_y{.5f};
	/* The world camera's focal length over world scale, so that the panel
	 * turns with the world. It is kept between frames for the automap and
	 * menus, which draw no world. Before the first flight frame, assume the
	 * player's default zoom of 0x9000 on a canvas with the screen's aspect.
	 */
	float focal_per_scale_x{F1_0 / 36864.f}, focal_per_scale_y{F1_0 / 36864.f};
	bool neutral_interface{};
	// Set when the frame draws the world, which then hides the stars.
	bool world_drawn{};
	std::array<std::vector<mesh_vertex>, 2> mesh;
	// The lens mesh's points by ring and sector, which point each mesh
	// vertex uses, and texture coordinates turned for the newest head pose.
	std::vector<std::array<GLfloat, 2>> mesh_grid;
	std::vector<uint16_t> mesh_grid_index;
	std::vector<std::array<GLfloat, 2>> warped_grid;
	std::array<std::vector<std::array<GLfloat, 2>>, 2> warped_uvs;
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
	api.GenerateMipmap = load_gl<PFNGLGENERATEMIPMAPOESPROC>("glGenerateMipmapOES");
	if (std::strstr(extensions, "GL_OES_blend_func_separate"))
		api.BlendFuncSeparate = load_gl<PFNGLBLENDFUNCSEPARATEOESPROC>("glBlendFuncSeparateOES");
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
	vr.bound = bound_framebuffer::window;
}

void bind_eye(const unsigned eye)
{
	if (vr.offscreen)
		vr.fbo.BindFramebuffer(GL_FRAMEBUFFER_OES, vr.eyes[eye].framebuffer);
	vr.bound = eye ? bound_framebuffer::right_eye : bound_framebuffer::left_eye;
}

void bind_ui_panel()
{
	vr.fbo.BindFramebuffer(GL_FRAMEBUFFER_OES, vr.ui.framebuffer);
	vr.bound = bound_framebuffer::ui_panel;
}

bool ui_panel_view()
{
	return vr.ui.ready && vr.view == switch_vr_view::interface;
}

// Until the world is drawn in a frame, use the focal length it would have.
std::pair<float, float> world_focal()
{
	const float scale = f2fl(switch_vr_world_scale());
	return {vr.focal_per_scale_x * scale, vr.focal_per_scale_y * scale};
}

interface_placement current_interface_placement()
{
	// Lens calibration must not depend on where the interface hangs.
	if (!vr.ui.ready || vr.rings || vr.neutral_interface)
		return {};
	const auto &cfg = ::PlayerCfg.VRKitCalibration;
	interface_placement placement{cfg.interface_size_percent / 100.f};
	if (cfg.interface_distance_step < switch_vr_interface_distances.size())
		placement.inverse_distance = 1.f / switch_vr_interface_distances[cfg.interface_distance_step];
	if (vr.interface_rotation)
		placement.rotation = *vr.interface_rotation;
	placement.center_x = vr.interface_center_x;
	placement.center_y = vr.interface_center_y;
	return placement;
}

/* Projection for 2D vertices in the logical viewport, where (0, 0) and
 * (1, 1) are its corners, onto the interface panel as one eye sees it.
 *
 * The panel is a rectangle facing the ship at the chosen distance. A panel
 * point is a direction (tx, ty, 1) from the ship, scaled to that distance.
 * Its view space position is the head rotation applied to it, less the eye
 * offset. Dividing everything by the distance leaves the eye offset as a
 * disparity that vanishes at infinity. The clip W is the view space depth,
 * so GLES clips the panel when it is beside or behind the player.
 */
std::array<GLfloat, 16> interface_clip_matrix(const unsigned eye, const rectangle &logical,
	const interface_placement &placement)
{
	const float screen_w = SM_W(vr.mode), screen_h = SM_H(vr.mode);
	const float half_w = vr.lenses.ui_half_width * placement.size;
	const auto [fx, fy] = world_focal();
	const float tw = half_w / fx;
	const float th = half_w * screen_h / screen_w / fy;
	// Panel fractions from vertex coordinates, with Y up.
	const float u_scale = logical.width / screen_w, u_offset = logical.x / screen_w;
	const float v_scale = logical.height / screen_h, v_offset = (screen_h - logical.y - logical.height) / screen_h;
	const float tx_u = 2 * u_scale * tw, tx_1 = 2 * (u_offset - placement.center_x) * tw;
	const float ty_v = 2 * v_scale * th, ty_1 = 2 * (v_offset - (1 - placement.center_y)) * th;
	// The left eye sits at -offset, so the panel moves right in its view.
	const float disparity = (eye ? -1.f : 1.f) * f2fl(switch_vr_eye_offset()) * placement.inverse_distance;
	const auto &[right, up, forward] = placement.rotation;
	const auto constant = [&](const vms_vector &axis) {
		return f2fl(axis.x) * tx_1 + f2fl(axis.y) * ty_1 + f2fl(axis.z);
	};
	return {{
		fx * f2fl(right.x) * tx_u, fy * f2fl(up.x) * tx_u, 0, f2fl(forward.x) * tx_u,
		fx * f2fl(right.y) * ty_v, fy * f2fl(up.y) * ty_v, 0, f2fl(forward.y) * ty_v,
		0, 0, 0, 0,
		fx * (constant(right) + disparity), fy * constant(up), 0, constant(forward),
	}};
}

void clear_ui_panel()
{
	bind_ui_panel();
	glDisable(GL_SCISSOR_TEST);
	glViewport(0, 0, vr.ui.width, vr.ui.height);
	glClearColor(0, 0, 0, 0);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	vr.ui.dirty = false;
	vr.physical = {};
}

/* Keep coverage in alpha: an ordinary blend adds the source alpha, while an
 * additive or darkening blend leaves coverage alone. Upstream code sets the
 * colour blend with glBlendFunc, which also resets the alpha factors.
 */
void apply_ui_panel_alpha_blend()
{
	if (!glIsEnabled(GL_BLEND))
		return;
	GLint src{}, dst{}, src_alpha{}, dst_alpha{};
	glGetIntegerv(GL_BLEND_SRC_RGB_OES, &src);
	glGetIntegerv(GL_BLEND_DST_RGB_OES, &dst);
	glGetIntegerv(GL_BLEND_SRC_ALPHA_OES, &src_alpha);
	glGetIntegerv(GL_BLEND_DST_ALPHA_OES, &dst_alpha);
	const bool keep_coverage = dst == GL_ONE || src == GL_ZERO;
	const GLint want_src = keep_coverage ? GL_ZERO : GL_ONE;
	const GLint want_dst = keep_coverage ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA;
	if (src_alpha != want_src || dst_alpha != want_dst)
		vr.fbo.BlendFuncSeparate(src, dst, want_src, want_dst);
}

/* Draw what the panel holds into both eyes, then empty it. Anything drawn
 * into the eyes afterwards lies over it, and later 2D lies over both, so
 * the order of drawing is kept.
 */
void compose_ui_panel()
{
	if (!vr.ui.dirty)
		return;
	const auto placement = current_interface_placement();
	GLint blend_src{}, blend_dst{};
	glGetIntegerv(GL_BLEND_SRC_RGB_OES, &blend_src);
	glGetIntegerv(GL_BLEND_DST_RGB_OES, &blend_dst);
	const bool blend = glIsEnabled(GL_BLEND), alpha_test = glIsEnabled(GL_ALPHA_TEST);
	const bool depth_test = glIsEnabled(GL_DEPTH_TEST), cull_face = glIsEnabled(GL_CULL_FACE);
	const auto texture_2d = GL_TEXTURE_2D_enabled;
	std::array<GLfloat, 16> projection, modelview;
	std::array<GLfloat, 4> color;
	glGetFloatv(GL_PROJECTION_MATRIX, projection.data());
	glGetFloatv(GL_MODELVIEW_MATRIX, modelview.data());
	glGetFloatv(GL_CURRENT_COLOR, color.data());

	OGL_ENABLE(TEXTURE_2D);
	glBindTexture(GL_TEXTURE_2D, vr.ui.texture);
	if (vr.ui.mipmaps)
		vr.fbo.GenerateMipmap(GL_TEXTURE_2D);
	glDisable(GL_ALPHA_TEST);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	glColor4f(1, 1, 1, 1);
	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
	glMatrixMode(GL_PROJECTION);
	const float u = static_cast<float>(SM_W(vr.mode)) / vr.ui.width;
	const float v = static_cast<float>(SM_H(vr.mode)) / vr.ui.height;
	static constexpr std::array<GLfloat, 8> positions{{0, 0, 1, 0, 0, 1, 1, 1}};
	const std::array<GLfloat, 8> uvs{{0, 0, u, 0, 0, v, u, v}};
	glDisableClientState(GL_COLOR_ARRAY);
	glEnableClientState(GL_VERTEX_ARRAY);
	glEnableClientState(GL_TEXTURE_COORD_ARRAY);
	glVertexPointer(2, GL_FLOAT, 0, positions.data());
	glTexCoordPointer(2, GL_FLOAT, 0, uvs.data());
	const rectangle whole{0, 0, SM_W(vr.mode), SM_H(vr.mode)};
	glEnable(GL_SCISSOR_TEST);
	for (unsigned eye = 0; eye < vr.eyes.size(); ++eye)
	{
		bind_eye(eye);
		const auto &tile = vr.eyes[eye].region;
		glScissor(tile.x, tile.y, tile.width, tile.height);
		glViewport(tile.x, tile.y, tile.width, tile.height);
		glLoadMatrixf(interface_clip_matrix(eye, whole, placement).data());
		glDrawArrays(GL_TRIANGLE_STRIP, 0, positions.size() / 2);
	}
	glDisableClientState(GL_TEXTURE_COORD_ARRAY);
	glDisableClientState(GL_VERTEX_ARRAY);

	glLoadMatrixf(projection.data());
	glMatrixMode(GL_MODELVIEW);
	glLoadMatrixf(modelview.data());
	glColor4f(color[0], color[1], color[2], color[3]);
	glBlendFunc(blend_src, blend_dst);
	if (!blend)
		glDisable(GL_BLEND);
	if (alpha_test)
		glEnable(GL_ALPHA_TEST);
	if (depth_test)
		glEnable(GL_DEPTH_TEST);
	if (cull_face)
		glEnable(GL_CULL_FACE);
	if (texture_2d == 0)
		OGL_DISABLE(TEXTURE_2D);
	clear_ui_panel();
}

/* Draw 2D meant for one eye straight into that eye, placed on the panel.
 * The caller composes the panel first: doing it here, between setting up the
 * vertex arrays and drawing them, would replace those arrays.
 */
void draw_on_interface_eye(const GLenum mode, const GLint first, const GLsizei count)
{
	const unsigned eye = vr.interface_eye != 0;
	std::array<GLfloat, 16> projection;
	glGetFloatv(GL_PROJECTION_MATRIX, projection.data());
	bind_eye(eye);
	const auto &tile = vr.eyes[eye].region;
	glEnable(GL_SCISSOR_TEST);
	glScissor(tile.x, tile.y, tile.width, tile.height);
	glViewport(tile.x, tile.y, tile.width, tile.height);
	glMatrixMode(GL_PROJECTION);
	glLoadMatrixf(interface_clip_matrix(eye, vr.logical, current_interface_placement()).data());
	glDrawArrays(mode, first, count);
	glLoadMatrixf(projection.data());
	glMatrixMode(GL_MODELVIEW);
	vr.physical = {};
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
	else if (ui_panel_view())
	{
		bind_ui_panel();
		glDisable(GL_SCISSOR_TEST);
		apply_viewport({0, 0, SM_W(vr.mode), SM_H(vr.mode)});
	}
	else
	{
		// The eyes are drawn over: put the panel drawn so far under it.
		compose_ui_panel();
		vr.physical = {};
		if (vr.view == switch_vr_view::interface || vr.view == switch_vr_view::both_eyes)
			apply_eye_view(0, vr.view == switch_vr_view::interface);
		else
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
	const auto grid_index = [](const unsigned ring, const unsigned sector) {
		return static_cast<uint16_t>(ring * (sectors + 1) + sector);
	};
	vr.mesh_grid.resize((rings + 1) * (sectors + 1));
	for (unsigned ring = 0; ring <= rings; ++ring)
		for (unsigned sector = 0; sector <= sectors; ++sector)
			vr.mesh_grid[grid_index(ring, sector)] = make_vertex(ring, sector).position;
	vr.mesh_grid_index.clear();
	for (unsigned ring = 0; ring < rings; ++ring)
		for (unsigned sector = 0; sector < sectors; ++sector)
		{
			const auto a = make_vertex(ring, sector);
			const auto b = make_vertex(ring + 1, sector);
			const auto c = make_vertex(ring + 1, sector + 1);
			const auto d = make_vertex(ring, sector + 1);
			const std::array<mesh_vertex, 6> quad{{a, b, c, a, c, d}};
			mesh.insert(mesh.end(), quad.begin(), quad.end());
			const std::array<uint16_t, 6> indices{{
				grid_index(ring, sector), grid_index(ring + 1, sector), grid_index(ring + 1, sector + 1),
				grid_index(ring, sector), grid_index(ring + 1, sector + 1), grid_index(ring, sector + 1),
			}};
			vr.mesh_grid_index.insert(vr.mesh_grid_index.end(), indices.begin(), indices.end());
		}
}

// Where a point of an eye view, in normalized device coordinates, lies in the eye texture.
std::array<GLfloat, 2> eye_texture_uv(const unsigned eye, const float x, const float y)
{
	const auto texture_width = vr.offscreen ? vr.eye_size : std::bit_ceil(static_cast<unsigned>(SM_W(vr.mode)));
	const auto texture_height = vr.offscreen ? vr.eye_size : std::bit_ceil(static_cast<unsigned>(SM_H(vr.mode)));
	const auto &tile = vr.eyes[eye].region;
	const float u = std::clamp((1 + x) * .5f * tile.width, .5f, tile.width - .5f);
	const float v = std::clamp((1 + y) * .5f * tile.height, .5f, tile.height - .5f);
	return {{(tile.x + u) / texture_width, (tile.y + v) / texture_height}};
}

void update_mesh_uvs()
{
	for (unsigned eye = 0; eye < vr.mesh.size(); ++eye)
		for (auto &vertex : vr.mesh[eye])
		{
			const auto [x, y] = vertex.position;
			const float scale = vr.lenses.distortion.sample_scale(x * x + y * y) / vr.lenses.eye_fov_radius;
			vertex.uv = eye_texture_uv(eye, x * scale, y * scale);
		}
}

/* Turn each eye image by how far the head has turned since the frame was
 * drawn, using a sensor sample taken just before the lens pass. A turn about
 * the eye is exact at every depth, so this hides the time the frame took to
 * draw, and the movie or menu frame rate. Returns false to use the mesh's
 * own texture coordinates.
 */
bool warp_mesh_uvs()
{
	if (!vr.interface_rotation || vr.rings || vr.neutral_interface)
		return false;
	const auto latest = switch_head_tracking_latest_pose();
	if (!latest)
		return false;
	// Directions of the new view in the view the frame was drawn with:
	// old = H H'^T new, where the rows of H take ship space to view space.
	const auto &drawn = *vr.interface_rotation;
	const std::array<const vms_vector *, 3> h{{&drawn.rvec, &drawn.uvec, &drawn.fvec}};
	const std::array<const vms_vector *, 3> h_new{{&latest->rvec, &latest->uvec, &latest->fvec}};
	std::array<std::array<float, 3>, 3> m;
	float change{};
	for (unsigned i = 0; i < 3; ++i)
		for (unsigned j = 0; j < 3; ++j)
		{
			const auto &a = *h[i], &b = *h_new[j];
			m[i][j] = f2fl(a.x) * f2fl(b.x) + f2fl(a.y) * f2fl(b.y) + f2fl(a.z) * f2fl(b.z);
			change = std::max(change, std::abs(m[i][j] - (i == j)));
		}
	if (change < 1e-4f)
		return false;
	const auto [fx, fy] = world_focal();
	for (unsigned eye = 0; eye < vr.mesh.size(); ++eye)
	{
		vr.warped_grid.resize(vr.mesh_grid.size());
		for (std::size_t i = 0; i < vr.mesh_grid.size(); ++i)
		{
			const auto [x, y] = vr.mesh_grid[i];
			const float scale = vr.lenses.distortion.sample_scale(x * x + y * y) / vr.lenses.eye_fov_radius;
			const float dx = x * scale / fx, dy = y * scale / fy;
			const float ox = m[0][0] * dx + m[0][1] * dy + m[0][2];
			const float oy = m[1][0] * dx + m[1][1] * dy + m[1][2];
			const float oz = std::max(m[2][0] * dx + m[2][1] * dy + m[2][2], .01f);
			vr.warped_grid[i] = eye_texture_uv(eye, fx * ox / oz, fy * oy / oz);
		}
		auto &uvs = vr.warped_uvs[eye];
		uvs.resize(vr.mesh_grid_index.size());
		for (std::size_t i = 0; i < uvs.size(); ++i)
			uvs[i] = vr.warped_grid[vr.mesh_grid_index[i]];
	}
	return true;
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
		auto &ui = vr.ui;
		if (ui.framebuffer)
			vr.fbo.DeleteFramebuffers(1, &ui.framebuffer);
		if (ui.depth)
			vr.fbo.DeleteRenderbuffers(1, &ui.depth);
		if (ui.texture)
			glDeleteTextures(1, &ui.texture);
		ui = {};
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

void create_ui_panel()
{
	auto &ui = vr.ui;
	if (!vr.fbo.BlendFuncSeparate)
	{
		con_puts(CON_NORMAL, "Switch VR: no separate alpha blending, interface stays in front of the eyes");
		return;
	}
	ui.mipmaps = vr.fbo.GenerateMipmap != nullptr;
	const auto extensions = reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS));
	const bool npot = extensions && (std::strstr(extensions, "GL_OES_texture_npot") ||
		std::strstr(extensions, "GL_ARB_texture_non_power_of_two"));
	ui.width = SM_W(vr.mode);
	ui.height = SM_H(vr.mode);
	if (!npot)
	{
		ui.width = std::bit_ceil(ui.width);
		ui.height = std::bit_ceil(ui.height);
	}
	glGenTextures(1, &ui.texture);
	glBindTexture(GL_TEXTURE_2D, ui.texture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, ui.mipmaps ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, ui.width, ui.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
	vr.fbo.GenRenderbuffers(1, &ui.depth);
	vr.fbo.BindRenderbuffer(GL_RENDERBUFFER_OES, ui.depth);
	vr.fbo.RenderbufferStorage(GL_RENDERBUFFER_OES, GL_DEPTH_COMPONENT16_OES, ui.width, ui.height);
	vr.fbo.GenFramebuffers(1, &ui.framebuffer);
	vr.fbo.BindFramebuffer(GL_FRAMEBUFFER_OES, ui.framebuffer);
	vr.fbo.FramebufferTexture2D(GL_FRAMEBUFFER_OES, GL_COLOR_ATTACHMENT0_OES, GL_TEXTURE_2D, ui.texture, 0);
	vr.fbo.FramebufferRenderbuffer(GL_FRAMEBUFFER_OES, GL_DEPTH_ATTACHMENT_OES, GL_RENDERBUFFER_OES, ui.depth);
	const bool complete = ui.texture && ui.depth && ui.framebuffer &&
		vr.fbo.CheckFramebufferStatus(GL_FRAMEBUFFER_OES) == GL_FRAMEBUFFER_COMPLETE_OES;
	const auto error = glGetError();
	bind_window();
	if (!complete || error != GL_NO_ERROR)
	{
		if (ui.framebuffer)
			vr.fbo.DeleteFramebuffers(1, &ui.framebuffer);
		if (ui.depth)
			vr.fbo.DeleteRenderbuffers(1, &ui.depth);
		if (ui.texture)
			glDeleteTextures(1, &ui.texture);
		ui = {};
		con_printf(CON_NORMAL, "Switch VR: interface panel unavailable (GL 0x%x), interface stays in front of the eyes", error);
		return;
	}
	ui.ready = true;
	con_printf(CON_NORMAL, "Switch VR: interface panel %ux%u%s", ui.width, ui.height,
		ui.mipmaps ? " with mipmaps" : "");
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
		// Alpha records what the frame drew, so the stars go only behind it.
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, vr.eye_size, vr.eye_size, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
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
	create_ui_panel();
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
	if (vr.ui.ready)
		clear_ui_panel();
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

struct star_vertex
{
	std::array<GLfloat, 3> direction;
	std::array<GLubyte, 4> color;
};

struct star_group
{
	GLfloat size;
	std::vector<star_vertex> stars;
};

/* A fixed random sky: unit directions, so the stars lie at infinity. Most
 * are faint, a few are bright, and about a third crowd into a band across
 * the sky.
 */
auto build_starfield()
{
	std::mt19937 random{0x5eed5747};
	std::uniform_real_distribution<float> uniform{0, 1};
	std::normal_distribution<float> band_spread{0, .12f};
	constexpr float two_pi = 2 * std::numbers::pi_v<float>;
	// The band's pole, tilted so the band crosses the default view.
	const float pole_length = std::sqrt(.3f * .3f + .8f * .8f + .5f * .5f);
	const std::array<float, 3> pole{{.3f / pole_length, .8f / pole_length, .5f / pole_length}};
	// Two directions in the band's plane.
	const float u_length = std::hypot(pole[1], pole[0]);
	const std::array<float, 3> band_u{{-pole[1] / u_length, pole[0] / u_length, 0}};
	const std::array<float, 3> band_v{{
		pole[1] * band_u[2] - pole[2] * band_u[1],
		pole[2] * band_u[0] - pole[0] * band_u[2],
		pole[0] * band_u[1] - pole[1] * band_u[0],
	}};
	const auto random_direction = [&](const bool in_band) {
		std::array<float, 3> d;
		if (in_band)
		{
			const float angle = two_pi * uniform(random), height = band_spread(random);
			for (unsigned i = 0; i < 3; ++i)
				d[i] = std::cos(angle) * band_u[i] + std::sin(angle) * band_v[i] + height * pole[i];
			const float length = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
			for (auto &c : d)
				c /= length;
		}
		else
		{
			const float z = 2 * uniform(random) - 1, angle = two_pi * uniform(random);
			const float r = std::sqrt(1 - z * z);
			d = {{r * std::cos(angle), r * std::sin(angle), z}};
		}
		return d;
	};
	// Colour tints from hot blue-white to cool orange.
	static constexpr std::array<std::array<float, 3>, 5> tints{{
		{{.75f, .85f, 1.f}}, {{.9f, .95f, 1.f}}, {{1.f, 1.f, 1.f}}, {{1.f, .93f, .8f}}, {{1.f, .8f, .65f}},
	}};
	struct group_spec
	{
		GLfloat size;
		unsigned count;
		float min_brightness, max_brightness, band_share;
	};
	// The lens pass shrinks the eye image, so a star needs two pixels to
	// stay visible. Points without smoothing round their size.
	static constexpr std::array<group_spec, 2> specs{{
		{2, 2800, 50, 230, .35f},
		{3, 60, 200, 255, 0},
	}};
	std::array<star_group, specs.size()> groups;
	for (unsigned g = 0; g < specs.size(); ++g)
	{
		const auto &spec = specs[g];
		auto &group = groups[g];
		group.size = spec.size;
		group.stars.reserve(spec.count);
		for (unsigned i = 0; i < spec.count; ++i)
		{
			const auto d = random_direction(uniform(random) < spec.band_share);
			// Square the random value so faint stars outnumber bright ones.
			const float t = uniform(random);
			const float brightness = spec.min_brightness + (spec.max_brightness - spec.min_brightness) * t * t;
			const auto &tint = tints[std::min<unsigned>(tints.size() - 1, uniform(random) * tints.size())];
			star_vertex star{{{d[0], d[1], d[2]}}, {}};
			for (unsigned c = 0; c < 3; ++c)
				star.color[c] = static_cast<GLubyte>(std::lround(brightness * tint[c]));
			star.color[3] = 255;
			group.stars.push_back(star);
		}
	}
	return groups;
}

/* Fill what the frame left empty with stars, when no world was drawn: the
 * menus, briefings, movies and the automap. The stars turn with the
 * interface panel's rotation, and both eyes see them at the same place, so
 * they lie at infinity.
 */
void draw_starfield()
{
	if (!vr.offscreen || vr.world_drawn || vr.rings || vr.neutral_interface)
		return;
	static const auto starfield = build_starfield();
	GLint blend_src{}, blend_dst{};
	glGetIntegerv(GL_BLEND_SRC, &blend_src);
	glGetIntegerv(GL_BLEND_DST, &blend_dst);
	const bool blend = glIsEnabled(GL_BLEND), alpha_test = glIsEnabled(GL_ALPHA_TEST);
	const bool depth_test = glIsEnabled(GL_DEPTH_TEST), cull_face = glIsEnabled(GL_CULL_FACE);
	const auto texture_2d = GL_TEXTURE_2D_enabled;
	std::array<GLfloat, 16> projection, modelview;
	glGetFloatv(GL_PROJECTION_MATRIX, projection.data());
	glGetFloatv(GL_MODELVIEW_MATRIX, modelview.data());

	OGL_DISABLE(TEXTURE_2D);
	glDisable(GL_ALPHA_TEST);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glEnable(GL_BLEND);
	// Behind everything: only where the frame left the alpha empty.
	glBlendFunc(GL_ONE_MINUS_DST_ALPHA, GL_ONE);
	const auto [fx, fy] = world_focal();
	const auto &[right, up, forward] = vr.interface_rotation ? *vr.interface_rotation : vmd_identity_matrix;
	const std::array<GLfloat, 16> clip{{
		fx * f2fl(right.x), fy * f2fl(up.x), 0, f2fl(forward.x),
		fx * f2fl(right.y), fy * f2fl(up.y), 0, f2fl(forward.y),
		fx * f2fl(right.z), fy * f2fl(up.z), 0, f2fl(forward.z),
		0, 0, 0, 0,
	}};
	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
	glMatrixMode(GL_PROJECTION);
	glLoadMatrixf(clip.data());
	glDisableClientState(GL_TEXTURE_COORD_ARRAY);
	glEnableClientState(GL_VERTEX_ARRAY);
	glEnableClientState(GL_COLOR_ARRAY);
	const float pixel_scale = vr.eye_size / static_cast<float>(preferred_eye_size);
	glEnable(GL_SCISSOR_TEST);
	for (unsigned eye = 0; eye < vr.eyes.size(); ++eye)
	{
		bind_eye(eye);
		const auto &tile = vr.eyes[eye].region;
		glScissor(tile.x, tile.y, tile.width, tile.height);
		glViewport(tile.x, tile.y, tile.width, tile.height);
		for (const auto &group : starfield)
		{
			glPointSize(group.size * pixel_scale);
			glVertexPointer(3, GL_FLOAT, sizeof(star_vertex), group.stars.front().direction.data());
			glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(star_vertex), group.stars.front().color.data());
			glDrawArrays(GL_POINTS, 0, group.stars.size());
		}
	}
	glPointSize(1);
	glDisableClientState(GL_COLOR_ARRAY);
	glDisableClientState(GL_VERTEX_ARRAY);

	glLoadMatrixf(projection.data());
	glMatrixMode(GL_MODELVIEW);
	glLoadMatrixf(modelview.data());
	glBlendFunc(blend_src, blend_dst);
	if (!blend)
		glDisable(GL_BLEND);
	if (alpha_test)
		glEnable(GL_ALPHA_TEST);
	if (depth_test)
		glEnable(GL_DEPTH_TEST);
	if (cull_face)
		glEnable(GL_CULL_FACE);
	if (texture_2d)
		OGL_ENABLE(TEXTURE_2D);
	vr.physical = {};
}

/* The lens pass multiplies by the eye image's alpha, which only marks what
 * the frame drew. Make the eye images opaque before it.
 */
void make_eyes_opaque()
{
	glEnable(GL_SCISSOR_TEST);
	glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
	glClearColor(0, 0, 0, 1);
	for (unsigned eye = 0; eye < vr.eyes.size(); ++eye)
	{
		bind_eye(eye);
		const auto &tile = vr.eyes[eye].region;
		glScissor(tile.x, tile.y, tile.width, tile.height);
		glClear(GL_COLOR_BUFFER_BIT);
	}
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glClearColor(0, 0, 0, 0);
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
	// The menus below this one are on the interface panel.
	if (vr.ui.ready)
		clear_ui_panel();
	apply_view();
}

void switch_vr_log_calibration()
{
	const auto &calibration = ::PlayerCfg.VRKitCalibration;
	const auto lenses = build_lens_geometry();
	const bool oled = use_oled_profile();
	const float diagonal_mm = (oled ? oled_diagonal_inches : lcd_diagonal_inches) * 25.4f;
	const float spacing_mm = lenses.spacing_px * diagonal_mm / std::hypot(1280.f, 720.f);
	const unsigned interface_distance = calibration.interface_distance_step < switch_vr_interface_distances.size()
		? switch_vr_interface_distances[calibration.interface_distance_step]
		: 0;
	con_printf(CON_NORMAL, "Switch VR calibration: %s (%s), spacing %u px (%.1f mm), vertical %+d px, radius %.0f px at 720p, depth %u%%, world scale %u%%, radial k1 %+.2f k2 %+.2f, interface %u%% at %u (0 is far), eye buffer %s",
		oled ? "OLED" : "LCD", calibration.panel == switch_vr_panel_profile::automatic ? "auto" : "override",
		lenses.spacing_px, spacing_mm, lenses.vertical_offset_px, 360 * lenses.radius_scale,
		static_cast<unsigned>(calibration.depth_percent), static_cast<unsigned>(calibration.world_scale_percent),
		lenses.distortion.k1, lenses.distortion.k2, static_cast<unsigned>(calibration.interface_size_percent),
		interface_distance, vr.offscreen ? "framebuffer" : "window copy");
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

	vr.neutral_interface = true;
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
		// The game and the menus below this one are on the interface panel.
		if (vr.ui.ready)
			clear_ui_panel();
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
	const auto placement = current_interface_placement();
	const auto draw_targets = [&](const int eye) {
		// Parallel cameras: zero disparity is infinity. A point at a
		// distance shifts toward the nose by eye offset over distance. The
		// panel is already shifted for its own distance, so each target
		// takes only the difference.
		const float shift = f2fl(switch_vr_eye_offset()) * eye * SWIDTH * world_focal().first /
			(2 * vr.lenses.ui_half_width * placement.size);
		const auto offset = [&](const float inverse_distance) {
			return static_cast<int>(std::lround(shift * (placement.inverse_distance - inverse_distance)));
		};
		const int cross_x = x + offset(0);
		gr_rect(canvas, cross_x - size, y - stroke, cross_x + size, y + stroke, white);
		gr_rect(canvas, cross_x - stroke, y - size, cross_x + stroke, y + size, white);
		const int near_x = x - size * 4 + offset(1.f / 8);
		const int far_x = x + size * 4 + offset(1.f / 80);
		gr_ubox(canvas, near_x - size, y - size, near_x + size, y + size, green);
		gr_ubox(canvas, far_x - size, y - size, far_x + size, y + size, amber);
	};
	if (switch_vr_active())
	{
		// The menu lies under the targets.
		compose_ui_panel();
		vr.interface_eye = 0;
		draw_targets(-1);
		vr.interface_eye = 1;
		draw_targets(1);
		vr.interface_eye = -1;
	}
	else
		draw_targets(0);
}

scoped_switch_vr_view::scoped_switch_vr_view(const switch_vr_view view, const bool fills_eye) :
	previous(std::exchange(vr.view, view)), fills_eye(fills_eye)
{
	if (vr.active)
		apply_view();
}

scoped_switch_vr_view::~scoped_switch_vr_view()
{
	if (fills_eye && (vr.view == switch_vr_view::left || vr.view == switch_vr_view::right))
		vr.world_drawn = true;
	// The world was drawn for this eye: keep its focal length for the panel.
	if ((vr.view == switch_vr_view::left || vr.view == switch_vr_view::right) && Matrix_scale.z > 0)
	{
		const float scale = f2fl(Matrix_scale.z) * f2fl(switch_vr_world_scale());
		vr.focal_per_scale_x = f2fl(Matrix_scale.x) / scale;
		vr.focal_per_scale_y = f2fl(Matrix_scale.y) / scale;
	}
	vr.view = previous;
	if (vr.active)
	{
		vr.physical = {};
		apply_view();
	}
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
	if (vr.active && ui_panel_view())
	{
		if (vr.interface_eye >= 0)
		{
			draw_on_interface_eye(mode, first, count);
			apply_view();
			return;
		}
		if (vr.bound != bound_framebuffer::ui_panel)
			apply_view();
		apply_ui_panel_alpha_blend();
		vr.ui.dirty = true;
		if (mode == GL_LINES || mode == GL_LINE_LOOP || mode == GL_LINE_STRIP)
		{
			// The panel is shown smaller than it is drawn. Widen lines by
			// as much, so that thin lines keep their brightness.
			GLfloat width{};
			glGetFloatv(GL_LINE_WIDTH, &width);
			const auto &tile = vr.eyes[0].region;
			const float shown = tile.width * vr.lenses.ui_half_width * current_interface_placement().size;
			glLineWidth(width * std::max(1.f, SM_W(vr.mode) / shown));
			glDrawArrays(mode, first, count);
			glLineWidth(width);
			return;
		}
		glDrawArrays(mode, first, count);
		return;
	}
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
	else if (vr.active && (vr.view == switch_vr_view::left || vr.view == switch_vr_view::right) &&
		(mode == GL_LINES || mode == GL_LINE_LOOP || mode == GL_LINE_STRIP))
	{
		// The lens pass shows the eye image smaller than it is drawn, so
		// widen lines, such as the automap's, to keep them visible.
		GLfloat width{};
		glGetFloatv(GL_LINE_WIDTH, &width);
		const float shown = SM_H(vr.mode) * vr.lenses.radius_scale;
		glLineWidth(std::ceil(width * std::max(1.f, vr.eye_size / shown)));
		glDrawArrays(mode, first, count);
		glLineWidth(width);
		return;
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
	const float scale = vr.lenses.distortion.sample_scale(r2) / vr.lenses.eye_fov_radius;
	if (vr.ui.ready)
	{
		// Follow the ray through this point of the eye view to the panel:
		// solve clip = M * (u, v, 1) = w * (nx, ny, 1) for u, v and w.
		const float nx = px * scale, ny = -py * scale;
		const rectangle whole{0, 0, SM_W(vr.mode), SM_H(vr.mode)};
		const auto m = interface_clip_matrix(eye, whole, current_interface_placement());
		const std::array<std::array<float, 3>, 3> a{{
			{{m[0], m[4], -nx}},
			{{m[1], m[5], -ny}},
			{{m[3], m[7], -1}},
		}};
		const std::array<float, 3> rhs{{-m[12], -m[13], -m[15]}};
		const auto det3 = [](const std::array<std::array<float, 3>, 3> &k) {
			return k[0][0] * (k[1][1] * k[2][2] - k[1][2] * k[2][1]) -
				k[0][1] * (k[1][0] * k[2][2] - k[1][2] * k[2][0]) +
				k[0][2] * (k[1][0] * k[2][1] - k[1][1] * k[2][0]);
		};
		const float det = det3(a);
		if (std::abs(det) < 1e-9f)
			return {-1, -1};
		std::array<float, 3> solution;
		for (unsigned column = 0; column < 3; ++column)
		{
			auto k = a;
			for (unsigned row = 0; row < 3; ++row)
				k[row][column] = rhs[row];
			solution[column] = det3(k) / det;
		}
		const auto [u, v, w] = solution;
		// The ray must meet the panel in front of the eye.
		if (w <= 0)
			return {-1, -1};
		return {u, 1 - v};
	}
	const auto &tile = vr.eyes[eye].region;
	const auto ui = interface_region(tile);
	const float tile_x = tile.x + .5f * (1 + px * scale) * tile.width;
	const float tile_y = tile.y + .5f * (1 + py * scale) * tile.height;
	return {(tile_x - ui.x) / ui.width, (tile_y - (tile.y + tile.height - ui.y - ui.height)) / ui.height};
}

void switch_vr_close()
{
	destroy_eye_targets();
	vr.active = false;
}

void switch_vr_set_interface_rotation(const vms_matrix *const head_rotation)
{
	if (head_rotation)
		vr.interface_rotation = *head_rotation;
	else
		vr.interface_rotation.reset();
}

const vms_matrix *switch_vr_interface_rotation()
{
	return vr.interface_rotation ? &*vr.interface_rotation : nullptr;
}

bool switch_vr_clear_interface_canvas(const grs_canvas &canvas)
{
	if (!vr.active || !vr.offscreen || !ui_panel_view())
		return false;
	const auto &bm = canvas.cv_bitmap;
	glEnable(GL_SCISSOR_TEST);
	glScissor(bm.bm_x, SM_H(vr.mode) - bm.bm_y - bm.bm_h, bm.bm_w, bm.bm_h);
	glClearColor(0, 0, 0, 0);
	glClear(GL_COLOR_BUFFER_BIT);
	glDisable(GL_SCISSOR_TEST);
	return true;
}

void switch_vr_set_interface_center(const grs_canvas &view)
{
	const auto &bm = view.cv_bitmap;
	vr.interface_center_x = (bm.bm_x + bm.bm_w / 2.f) / SM_W(vr.mode);
	vr.interface_center_y = (bm.bm_y + bm.bm_h / 2.f) / SM_H(vr.mode);
}

void switch_vr_begin_frame()
{
	switch_head_tracking_trace_frame();
	// The game sets these again when it draws the next frame.
	vr.interface_rotation.reset();
	vr.interface_center_x = vr.interface_center_y = .5f;
	vr.neutral_interface = false;
	vr.world_drawn = false;
	if (!grd_curscreen || vr.view != switch_vr_view::interface)
		return;
	const auto mode = grd_curscreen->get_screen_mode();
	// The calibration screens keep stereo, so the option cannot hide them.
	const bool joycon_attached = ::PlayerCfg.VRKitStereoscopic3D &&
		::PlayerCfg.VRKitCalibration.off_with_attached_joycon && switch_controller_rail_attached();
	static bool reported_joycon_attached;
	if (std::exchange(reported_joycon_attached, joycon_attached) != joycon_attached)
		con_printf(CON_NORMAL, "Switch VR: Joy-Con %s, stereoscopic 3D %s", joycon_attached ? "attached" : "detached",
			joycon_attached ? "paused" : "allowed");
	const bool requested = ((::PlayerCfg.VRKitStereoscopic3D && !joycon_attached) || vr.calibrating) &&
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
	compose_ui_panel();
	if (vr.offscreen)
	{
		draw_starfield();
		make_eyes_opaque();
	}
	else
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
	const bool warped = warp_mesh_uvs();
	for (unsigned eye = 0; eye < vr.mesh.size(); ++eye)
	{
		clip_eye_half(eye);
		glBindTexture(GL_TEXTURE_2D, vr.offscreen ? vr.eyes[eye].texture : vr.texture);
		const auto &mesh = vr.mesh[eye];
		glPushMatrix();
		glTranslatef(lens_x(eye), lens_y(), 0.f);
		glScalef(.5f * vr.lenses.radius_scale * height / width, .5f * vr.lenses.radius_scale, 1.f);
		glVertexPointer(2, GL_FLOAT, sizeof(mesh_vertex), mesh.front().position.data());
		if (warped)
			glTexCoordPointer(2, GL_FLOAT, 0, vr.warped_uvs[eye].front().data());
		else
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
