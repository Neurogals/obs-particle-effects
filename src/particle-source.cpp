#include "particle-source.hpp"

#include <obs-module.h>
#include <plugin-support.h>

#include "particle-engine.hpp"
#include "particle-sprite-set.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <mutex>
#include <new>
#include <string>
#include <vector>

namespace {
using particle_effects::ParticleConfig;
using particle_effects::ParticleEngine;
using particle_effects::SpriteSet;

constexpr const char *kThemeSnow = "snow";
constexpr const char *kThemeCustom = "custom";
constexpr const char *kModeSnow = "snow";
constexpr const char *kModeFire = "fire";
constexpr float kDegreesToRadians = 3.14159265358979323846f / 180.0f;

const char *text(const char *key)
{
	return obs_module_text(key);
}

ParticleConfig read_config(obs_data_t *settings)
{
	ParticleConfig config;
	config.width = static_cast<std::uint32_t>(std::clamp<std::int64_t>(obs_data_get_int(settings, "width"), 64, 7680));
	config.height = static_cast<std::uint32_t>(std::clamp<std::int64_t>(obs_data_get_int(settings, "height"), 64, 4320));
	config.density = static_cast<std::size_t>(std::clamp<std::int64_t>(
		obs_data_get_int(settings, "density"), 0, static_cast<std::int64_t>(particle_effects::kMaxParticles)));
	config.spawn_rate = static_cast<float>(obs_data_get_double(settings, "spawn_rate"));
	config.fall_speed_min = static_cast<float>(obs_data_get_double(settings, "fall_speed_min"));
	config.fall_speed_max = static_cast<float>(obs_data_get_double(settings, "fall_speed_max"));
	config.size_min = static_cast<float>(obs_data_get_double(settings, "size_min"));
	config.size_max = static_cast<float>(obs_data_get_double(settings, "size_max"));
	config.wind_direction_degrees = static_cast<float>(obs_data_get_double(settings, "wind_direction"));
	config.wind_strength = static_cast<float>(obs_data_get_double(settings, "wind_strength"));
	config.rotation_speed_degrees = static_cast<float>(obs_data_get_double(settings, "rotation_speed"));
	config.sway_strength = static_cast<float>(obs_data_get_double(settings, "sway_strength"));
	config.sway_speed = static_cast<float>(obs_data_get_double(settings, "sway_speed"));
	config.tumble_enabled = obs_data_get_bool(settings, "tumble_enabled");
	config.pitch_speed_degrees = static_cast<float>(obs_data_get_double(settings, "pitch_speed"));
	config.yaw_speed_degrees = static_cast<float>(obs_data_get_double(settings, "yaw_speed"));
	config.perspective_strength = static_cast<float>(obs_data_get_double(settings, "perspective_strength"));
	config.edge_fade = static_cast<float>(obs_data_get_double(settings, "edge_fade"));
	config.minimum_thickness = static_cast<float>(obs_data_get_double(settings, "minimum_thickness"));

	const char *mode = obs_data_get_string(settings, "effect_mode");
	config.fire_mode = mode && std::strcmp(mode, kModeFire) == 0;
	config.fire_rise_speed_min = static_cast<float>(obs_data_get_double(settings, "fire_rise_speed_min"));
	config.fire_rise_speed_max = static_cast<float>(obs_data_get_double(settings, "fire_rise_speed_max"));
	config.fire_lifetime_min = static_cast<float>(obs_data_get_double(settings, "fire_lifetime_min"));
	config.fire_lifetime_max = static_cast<float>(obs_data_get_double(settings, "fire_lifetime_max"));
	config.fire_width_min = static_cast<float>(obs_data_get_double(settings, "fire_width_min"));
	config.fire_width_max = static_cast<float>(obs_data_get_double(settings, "fire_width_max"));
	config.fire_length_min = static_cast<float>(obs_data_get_double(settings, "fire_length_min"));
	config.fire_length_max = static_cast<float>(obs_data_get_double(settings, "fire_length_max"));
	config.fire_emitter_width = static_cast<float>(obs_data_get_double(settings, "fire_emitter_width")) / 100.0f;
	config.fire_spawn_angle_degrees = static_cast<float>(obs_data_get_double(settings, "fire_spawn_angle"));
	config.fire_wind_response = static_cast<float>(obs_data_get_double(settings, "fire_wind_response"));
	config.fire_rise_acceleration = static_cast<float>(obs_data_get_double(settings, "fire_rise_acceleration"));
	config.fire_turbulence_strength = static_cast<float>(obs_data_get_double(settings, "fire_turbulence_strength"));
	config.fire_turbulence_speed = static_cast<float>(obs_data_get_double(settings, "fire_turbulence_speed"));
	config.fire_stretch = static_cast<float>(obs_data_get_double(settings, "fire_stretch"));
	config.fire_flicker = static_cast<float>(obs_data_get_double(settings, "fire_flicker"));
	config.fire_flicker_speed = static_cast<float>(obs_data_get_double(settings, "fire_flicker_speed"));
	config.fire_depth_size = static_cast<float>(obs_data_get_double(settings, "fire_depth_size"));
	config.fire_dof_strength = static_cast<float>(obs_data_get_double(settings, "fire_dof_strength"));
	config.fire_curvature = static_cast<float>(obs_data_get_double(settings, "fire_curvature"));
	return config;
}

int read_color_mode(obs_data_t *settings)
{
	const char *mode = obs_data_get_string(settings, "color_mode");
	if (mode && std::strcmp(mode, "rgba") == 0)
		return 1;
	if (mode && std::strcmp(mode, "tint") == 0)
		return 2;
	return 0;
}

void set_color_parameter(gs_eparam_t *parameter, std::uint32_t color)
{
	vec4 value;
	vec4_set(&value, static_cast<float>(color & 0xFFu) / 255.0f, static_cast<float>((color >> 8) & 0xFFu) / 255.0f,
		 static_cast<float>((color >> 16) & 0xFFu) / 255.0f, static_cast<float>((color >> 24) & 0xFFu) / 255.0f);
	gs_effect_set_vec4(parameter, &value);
}

class ParticleSource {
public:
	ParticleSource(obs_source_t *source, obs_data_t *settings)
		: source_(source), engine_(read_config(settings)), base_sprite_set_(particle_effects::create_snowflake_sprite_set()),
		  sprite_set_(base_sprite_set_)
	{
		std::lock_guard<std::mutex> lock(mutex_);
		apply_settings(settings, true);
	}

	~ParticleSource()
	{
		std::lock_guard<std::mutex> lock(mutex_);
		obs_enter_graphics();
		destroy_graphics();
		obs_leave_graphics();
	}

	void update(obs_data_t *settings)
	{
		std::lock_guard<std::mutex> lock(mutex_);
		apply_settings(settings, false);
	}

	void reload_custom_set()
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (!custom_theme_) {
			obs_log(LOG_INFO, "Particle Effects: select the Custom sprite set before using Reload");
			return;
		}
		load_custom_set(true);
		engine_.set_config(config_with_sprite_count(read_last_config_));
	}

	void tick(float seconds)
	{
		if (!obs_source_showing(source_))
			return;
		std::lock_guard<std::mutex> lock(mutex_);
		engine_.tick(seconds);
	}

	std::uint32_t width() const
	{
		std::lock_guard<std::mutex> lock(mutex_);
		return engine_.config().width;
	}

	std::uint32_t height() const
	{
		std::lock_guard<std::mutex> lock(mutex_);
		return engine_.config().height;
	}

	bool fire_mode() const
	{
		std::lock_guard<std::mutex> lock(mutex_);
		return engine_.config().fire_mode;
	}

	void render()
	{
		std::lock_guard<std::mutex> lock(mutex_);
		const auto &particles = engine_.particles();
		if (particles.empty() || graphics_failed_)
			return;
		const bool fire = engine_.config().fire_mode;
		const std::size_t vertices_per_particle =
			fire ? particle_effects::kFireVerticesPerParticle : particle_effects::kSnowVerticesPerParticle;

		try {
			if (!ensure_graphics() || !ensure_vertex_buffer(engine_.config().density, vertices_per_particle))
				return;
			fill_vertices(particles);
		} catch (const std::exception &exception) {
			graphics_failed_ = true;
			obs_log(LOG_ERROR, "Particle renderer initialization failed: %s", exception.what());
			return;
		} catch (...) {
			graphics_failed_ = true;
			obs_log(LOG_ERROR, "Particle renderer initialization failed with an unknown error");
			return;
		}

		gs_vertexbuffer_flush(vertex_buffer_);
		gs_load_vertexbuffer(vertex_buffer_);
		gs_load_indexbuffer(nullptr);

		gs_technique_t *active_technique = fire ? fire_technique_ : technique_;
		const bool linear_srgb = gs_get_linear_srgb();
		const bool previous_srgb = gs_framebuffer_srgb_enabled();
		const enum gs_cull_mode previous_cull = gs_get_cull_mode();
		gs_enable_framebuffer_srgb(linear_srgb);
		gs_set_cull_mode(GS_NEITHER);
		if (fire) {
			gs_blend_state_push();
			gs_enable_blending(true);
			// Additive color with preserved destination alpha. The previous OBS state is restored below.
			gs_blend_function_separate(GS_BLEND_ONE, GS_BLEND_ONE, GS_BLEND_ZERO, GS_BLEND_ONE);
		}

		const std::size_t passes = gs_technique_begin(active_technique);
		for (std::size_t pass = 0; pass < passes; ++pass) {
			if (!gs_technique_begin_pass(active_technique, pass))
				continue;
			if (linear_srgb)
				gs_effect_set_texture_srgb(image_parameter_, atlas_);
			else
				gs_effect_set_texture(image_parameter_, atlas_);
			set_effect_uniforms();
			gs_draw(GS_TRIS, 0, static_cast<std::uint32_t>(particles.size() * vertices_per_particle));
			gs_technique_end_pass(active_technique);
		}
		gs_technique_end(active_technique);
		if (fire)
			gs_blend_state_pop();
		gs_set_cull_mode(previous_cull);
		gs_enable_framebuffer_srgb(previous_srgb);
	}

private:
	enum class SetKind { BuiltIn, Custom };

	ParticleConfig config_with_sprite_count(ParticleConfig config) const
	{
		config.sprite_count = base_sprite_set_.sprite_count;
		return config;
	}

	void rebuild_active_set()
	{
		if (read_last_config_.fire_mode) {
			SpriteSet blurred;
			std::string error;
			if (particle_effects::create_depth_blur_set(base_sprite_set_, blurred, 3, error)) {
				sprite_set_ = std::move(blurred);
			} else {
				sprite_set_ = base_sprite_set_;
				obs_log(LOG_WARNING, "Particle Effects depth blur disabled: %s", error.c_str());
			}
		} else {
			sprite_set_ = base_sprite_set_;
		}
		atlas_dirty_ = true;
	}

	bool load_custom_set(bool explicit_reload)
	{
		SpriteSet loaded;
		std::string error;
		if (!particle_effects::load_custom_sprite_set(sprite_path_, loaded, error)) {
			obs_log(explicit_reload ? LOG_ERROR : LOG_WARNING, "Particle Effects sprite set: %s", error.c_str());
			return false;
		}
		base_sprite_set_ = std::move(loaded);
		set_kind_ = SetKind::Custom;
		rebuild_active_set();
		obs_log(LOG_INFO, "Particle Effects: loaded %u sprites, atlas %u x %u, %u blur levels",
			base_sprite_set_.sprite_count, sprite_set_.layout.width, sprite_set_.layout.height, sprite_set_.blur_levels);
		return true;
	}

	void apply_settings(obs_data_t *settings, bool initial)
	{
		ParticleConfig next_config = read_config(settings);
		const bool mode_changed = next_config.fire_mode != read_last_config_.fire_mode;
		read_last_config_ = next_config;
		const char *theme = obs_data_get_string(settings, "theme");
		custom_theme_ = theme && std::strcmp(theme, kThemeCustom) == 0;
		const std::string next_path = obs_data_get_string(settings, "sprite_path");
		const bool path_changed = next_path != sprite_path_;
		sprite_path_ = next_path;
		color_ = static_cast<std::uint32_t>(obs_data_get_int(settings, "color"));
		color_mode_ = read_color_mode(settings);
		fire_core_color_ = static_cast<std::uint32_t>(obs_data_get_int(settings, "fire_core_color"));
		fire_edge_color_ = static_cast<std::uint32_t>(obs_data_get_int(settings, "fire_edge_color"));
		fire_cool_color_ = static_cast<std::uint32_t>(obs_data_get_int(settings, "fire_cool_color"));
		fire_halo_color_ = static_cast<std::uint32_t>(obs_data_get_int(settings, "fire_halo_color"));
		fire_core_intensity_ = static_cast<float>(obs_data_get_double(settings, "fire_core_intensity"));
		fire_halo_strength_ = static_cast<float>(obs_data_get_double(settings, "fire_halo_strength"));

		bool rebuild = initial || mode_changed;
		if (custom_theme_) {
			if (initial || path_changed || set_kind_ != SetKind::Custom) {
				load_custom_set(false);
				rebuild = false;
			}
		} else if (initial || mode_changed || set_kind_ != SetKind::BuiltIn) {
			base_sprite_set_ = next_config.fire_mode ? particle_effects::create_spark_sprite_set()
								 : particle_effects::create_snowflake_sprite_set();
			set_kind_ = SetKind::BuiltIn;
			rebuild = true;
		}
		if (rebuild)
			rebuild_active_set();
		engine_.set_config(config_with_sprite_count(read_last_config_));
		if (initial)
			engine_.reset();
	}

	void set_effect_uniforms()
	{
		vec4 atlas_info;
		vec4_set(&atlas_info, static_cast<float>(sprite_set_.layout.columns), static_cast<float>(sprite_set_.layout.rows),
			 static_cast<float>(sprite_set_.tile_size), static_cast<float>(sprite_set_.blur_levels));
		gs_effect_set_vec4(atlas_info_parameter_, &atlas_info);
		vec2 atlas_size;
		vec2_set(&atlas_size, static_cast<float>(sprite_set_.layout.width), static_cast<float>(sprite_set_.layout.height));
		gs_effect_set_vec2(atlas_size_parameter_, &atlas_size);

		const ParticleConfig &config = engine_.config();
		vec4 tumble;
		vec4_set(&tumble, config.perspective_strength, config.edge_fade, config.minimum_thickness,
			 config.tumble_enabled ? 1.0f : 0.0f);
		gs_effect_set_vec4(tumble_parameter_, &tumble);
		gs_effect_set_float(color_mode_parameter_, static_cast<float>(color_mode_));
		vec4 fire_params;
		vec4_set(&fire_params, config.fire_dof_strength, fire_core_intensity_, fire_halo_strength_, config.fire_curvature);
		gs_effect_set_vec4(fire_params_parameter_, &fire_params);
		const float wind_direction = config.wind_direction_degrees * kDegreesToRadians;
		vec4 fire_wind;
		vec4_set(&fire_wind, std::sin(wind_direction), std::cos(wind_direction),
			 std::min(config.wind_strength / 100.0f, 1.5f), 0.0f);
		gs_effect_set_vec4(fire_wind_parameter_, &fire_wind);
		set_color_parameter(fire_core_parameter_, fire_core_color_);
		set_color_parameter(fire_edge_parameter_, fire_edge_color_);
		set_color_parameter(fire_cool_parameter_, fire_cool_color_);
		set_color_parameter(fire_halo_parameter_, fire_halo_color_);
	}

	void destroy_graphics()
	{
		gs_vertexbuffer_destroy(vertex_buffer_);
		gs_texture_destroy(atlas_);
		gs_effect_destroy(effect_);
		vertex_buffer_ = nullptr;
		atlas_ = nullptr;
		effect_ = nullptr;
		technique_ = nullptr;
		fire_technique_ = nullptr;
		image_parameter_ = nullptr;
		atlas_info_parameter_ = nullptr;
		atlas_size_parameter_ = nullptr;
		tumble_parameter_ = nullptr;
		color_mode_parameter_ = nullptr;
		fire_params_parameter_ = nullptr;
		fire_wind_parameter_ = nullptr;
		fire_core_parameter_ = nullptr;
		fire_edge_parameter_ = nullptr;
		fire_cool_parameter_ = nullptr;
		fire_halo_parameter_ = nullptr;
		vertex_capacity_ = 0;
	}

	bool ensure_graphics()
	{
		if (!effect_) {
			char *path = obs_module_file("particles.effect");
			char *errors = nullptr;
			if (path) {
				effect_ = gs_effect_create_from_file(path, &errors);
				bfree(path);
			}
			if (errors) {
				obs_log(LOG_ERROR, "Particle shader compilation: %s", errors);
				bfree(errors);
			}
			if (!effect_) {
				obs_log(LOG_ERROR, "Unable to load particles.effect");
				graphics_failed_ = true;
				return false;
			}

			technique_ = gs_effect_get_technique(effect_, "Draw");
			fire_technique_ = gs_effect_get_technique(effect_, "DrawFire");
			image_parameter_ = gs_effect_get_param_by_name(effect_, "image");
			atlas_info_parameter_ = gs_effect_get_param_by_name(effect_, "atlas_info");
			atlas_size_parameter_ = gs_effect_get_param_by_name(effect_, "atlas_size");
			tumble_parameter_ = gs_effect_get_param_by_name(effect_, "tumble_settings");
			color_mode_parameter_ = gs_effect_get_param_by_name(effect_, "color_mode");
			fire_params_parameter_ = gs_effect_get_param_by_name(effect_, "fire_params");
			fire_wind_parameter_ = gs_effect_get_param_by_name(effect_, "fire_wind");
			fire_core_parameter_ = gs_effect_get_param_by_name(effect_, "fire_core_color");
			fire_edge_parameter_ = gs_effect_get_param_by_name(effect_, "fire_edge_color");
			fire_cool_parameter_ = gs_effect_get_param_by_name(effect_, "fire_cool_color");
			fire_halo_parameter_ = gs_effect_get_param_by_name(effect_, "fire_halo_color");
			if (!technique_ || !fire_technique_ || !image_parameter_ || !atlas_info_parameter_ || !atlas_size_parameter_ ||
			    !tumble_parameter_ || !color_mode_parameter_ || !fire_params_parameter_ || !fire_wind_parameter_ ||
			    !fire_core_parameter_ || !fire_edge_parameter_ || !fire_cool_parameter_ || !fire_halo_parameter_) {
				obs_log(LOG_ERROR, "Particle shader is missing a required technique or parameter");
				graphics_failed_ = true;
				return false;
			}
		}

		if (atlas_ && !atlas_dirty_)
			return true;
		if (!sprite_set_.valid()) {
			obs_log(LOG_ERROR, "Particle sprite atlas is invalid");
			return false;
		}
		gs_texture_destroy(atlas_);
		atlas_ = nullptr;
		const std::uint8_t *pixels = sprite_set_.pixels.data();
		atlas_ = gs_texture_create(sprite_set_.layout.width, sprite_set_.layout.height, GS_RGBA, 1, &pixels, 0);
		if (!atlas_) {
			obs_log(LOG_ERROR, "Unable to upload the particle sprite atlas");
			return false;
		}
		atlas_dirty_ = false;
		return true;
	}

	bool ensure_vertex_buffer(std::size_t particle_capacity, std::size_t vertices_per_particle)
	{
		particle_capacity = std::max<std::size_t>(particle_capacity, 1);
		const std::size_t required_vertices = particle_capacity * vertices_per_particle;
		if (vertex_buffer_ && vertex_capacity_ == required_vertices)
			return true;

		gs_vertexbuffer_destroy(vertex_buffer_);
		vertex_buffer_ = nullptr;
		vertex_capacity_ = 0;

		gs_vb_data *data = gs_vbdata_create();
		data->num = required_vertices;
		data->points = static_cast<vec3 *>(bzalloc(sizeof(vec3) * data->num));
		data->colors = static_cast<std::uint32_t *>(bzalloc(sizeof(std::uint32_t) * data->num));
		data->num_tex = 2;
		data->tvarray = static_cast<gs_tvertarray *>(bzalloc(sizeof(gs_tvertarray) * data->num_tex));
		data->tvarray[0].width = 4;
		data->tvarray[0].array = bzalloc(sizeof(vec4) * data->num);
		data->tvarray[1].width = 4;
		data->tvarray[1].array = bzalloc(sizeof(vec4) * data->num);

		vertex_buffer_ = gs_vertexbuffer_create(data, GS_DYNAMIC);
		if (!vertex_buffer_) {
			obs_log(LOG_ERROR, "Unable to create the particle vertex buffer");
			graphics_failed_ = true;
			return false;
		}
		vertex_capacity_ = required_vertices;
		return true;
	}

	void fill_vertices(const std::vector<particle_effects::Particle> &particles)
	{
		static constexpr int corner_vertices[6][2] = {{-1, 0}, {1, 0}, {-1, 1}, {-1, 1}, {1, 0}, {1, 1}};
		gs_vb_data *data = gs_vertexbuffer_get_data(vertex_buffer_);
		auto *corners_data = static_cast<vec4 *>(data->tvarray[0].array);
		auto *motion_data = static_cast<vec4 *>(data->tvarray[1].array);
		const ParticleConfig &config = engine_.config();

		std::size_t vertex = 0;
		if (!config.fire_mode) {
			// Preserve the original six-vertex snow fast path.
			for (const auto &particle : particles) {
				const float half_size = particle.size * 0.5f;
				for (const auto &corner_vertex : corner_vertices) {
					vec3_set(data->points + vertex, particle.x, particle.y, 0.0f);
					vec4_set(corners_data + vertex, static_cast<float>(corner_vertex[0]),
						 corner_vertex[1] ? 1.0f : -1.0f, static_cast<float>(particle.shape), particle.opacity);
					vec4_set(motion_data + vertex, half_size, particle.rotation, particle.pitch, particle.yaw);
					data->colors[vertex] = color_;
					++vertex;
				}
			}
			return;
		}

		for (const auto &particle : particles) {
			const float depth_scale = 1.0f - particle.depth * config.fire_depth_size;
			const float life = std::clamp(particle.age / particle.lifetime, 0.0f, 1.0f);
			const float speed = std::sqrt(particle.velocity_x * particle.velocity_x + particle.velocity_y * particle.velocity_y);
			const float stretch = 1.0f + config.fire_stretch * std::min(1.5f, speed / 300.0f);
			const float half_width = particle.size * 0.5f * depth_scale * (1.0f - life * 0.25f);
			const float half_length = particle.length * 0.5f * depth_scale * stretch;
			for (std::size_t segment = 0; segment < particle_effects::kFireCurveSegments; ++segment) {
				const float y0 = -1.0f + 2.0f * static_cast<float>(segment) / particle_effects::kFireCurveSegments;
				const float y1 = -1.0f + 2.0f * static_cast<float>(segment + 1) / particle_effects::kFireCurveSegments;
				for (const auto &corner_vertex : corner_vertices) {
					vec3_set(data->points + vertex, particle.x, particle.y, half_length);
					vec4_set(corners_data + vertex, static_cast<float>(corner_vertex[0]), corner_vertex[1] ? y1 : y0,
						 static_cast<float>(particle.shape), particle.opacity);
					vec4_set(motion_data + vertex, half_width, particle.rotation, particle.depth, life);
					data->colors[vertex] = color_;
					++vertex;
				}
			}
		}
	}

	obs_source_t *source_;
	ParticleEngine engine_;
	ParticleConfig read_last_config_;
	SpriteSet base_sprite_set_;
	SpriteSet sprite_set_;
	SetKind set_kind_ = SetKind::BuiltIn;
	std::string sprite_path_;
	bool custom_theme_ = false;
	bool atlas_dirty_ = true;
	std::uint32_t color_ = 0xFFFFFFFFu;
	std::uint32_t fire_core_color_ = 0xFFFFFFFFu;
	std::uint32_t fire_edge_color_ = 0xFF1480FFu;
	std::uint32_t fire_cool_color_ = 0xFF1020FFu;
	std::uint32_t fire_halo_color_ = 0x802050FFu;
	float fire_core_intensity_ = 1.4f;
	float fire_halo_strength_ = 0.7f;
	int color_mode_ = 0;
	mutable std::mutex mutex_;

	gs_effect_t *effect_ = nullptr;
	gs_technique_t *technique_ = nullptr;
	gs_technique_t *fire_technique_ = nullptr;
	gs_eparam_t *image_parameter_ = nullptr;
	gs_eparam_t *atlas_info_parameter_ = nullptr;
	gs_eparam_t *atlas_size_parameter_ = nullptr;
	gs_eparam_t *tumble_parameter_ = nullptr;
	gs_eparam_t *color_mode_parameter_ = nullptr;
	gs_eparam_t *fire_params_parameter_ = nullptr;
	gs_eparam_t *fire_wind_parameter_ = nullptr;
	gs_eparam_t *fire_core_parameter_ = nullptr;
	gs_eparam_t *fire_edge_parameter_ = nullptr;
	gs_eparam_t *fire_cool_parameter_ = nullptr;
	gs_eparam_t *fire_halo_parameter_ = nullptr;
	gs_texture_t *atlas_ = nullptr;
	gs_vertbuffer_t *vertex_buffer_ = nullptr;
	std::size_t vertex_capacity_ = 0;
	bool graphics_failed_ = false;
};

const char *source_name(void *)
{
	return text("Source.Name");
}

void *source_create(obs_data_t *settings, obs_source_t *source)
{
	try {
		return new ParticleSource(source, settings);
	} catch (const std::exception &exception) {
		obs_log(LOG_ERROR, "Unable to create particle source: %s", exception.what());
		return nullptr;
	} catch (...) {
		obs_log(LOG_ERROR, "Unable to create particle source");
		return nullptr;
	}
}

void source_destroy(void *data)
{
	delete static_cast<ParticleSource *>(data);
}

void source_update(void *data, obs_data_t *settings)
{
	try {
		static_cast<ParticleSource *>(data)->update(settings);
	} catch (const std::exception &exception) {
		obs_log(LOG_ERROR, "Unable to update particle settings: %s", exception.what());
	} catch (...) {
		obs_log(LOG_ERROR, "Unable to update particle settings");
	}
}

void source_tick(void *data, float seconds)
{
	static_cast<ParticleSource *>(data)->tick(seconds);
}

void source_render(void *data, gs_effect_t *)
{
	static_cast<ParticleSource *>(data)->render();
}

std::uint32_t source_width(void *data)
{
	return static_cast<ParticleSource *>(data)->width();
}

std::uint32_t source_height(void *data)
{
	return static_cast<ParticleSource *>(data)->height();
}

bool reload_sprites(obs_properties_t *, obs_property_t *, void *data)
{
	if (data) {
		try {
			static_cast<ParticleSource *>(data)->reload_custom_set();
		} catch (const std::exception &exception) {
			obs_log(LOG_ERROR, "Unable to reload particle sprites: %s", exception.what());
		}
	}
	return true;
}

void source_defaults(obs_data_t *settings)
{
	obs_data_set_default_string(settings, "effect_mode", kModeSnow);
	obs_data_set_default_string(settings, "theme", kThemeSnow);
	obs_data_set_default_string(settings, "sprite_path", "");
	obs_data_set_default_string(settings, "color_mode", "mask");
	obs_data_set_default_int(settings, "width", 1920);
	obs_data_set_default_int(settings, "height", 1080);
	obs_data_set_default_int(settings, "density", 700);
	obs_data_set_default_int(settings, "spawn_rate", 180);
	obs_data_set_default_double(settings, "fall_speed_min", 45.0);
	obs_data_set_default_double(settings, "fall_speed_max", 125.0);
	obs_data_set_default_double(settings, "size_min", 5.0);
	obs_data_set_default_double(settings, "size_max", 17.0);
	obs_data_set_default_double(settings, "wind_direction", 0.0);
	obs_data_set_default_double(settings, "wind_strength", 32.0);
	obs_data_set_default_double(settings, "rotation_speed", 55.0);
	obs_data_set_default_double(settings, "sway_strength", 18.0);
	obs_data_set_default_double(settings, "sway_speed", 1.0);
	obs_data_set_default_bool(settings, "tumble_enabled", false);
	obs_data_set_default_double(settings, "pitch_speed", 75.0);
	obs_data_set_default_double(settings, "yaw_speed", 45.0);
	obs_data_set_default_double(settings, "perspective_strength", 0.25);
	obs_data_set_default_double(settings, "edge_fade", 0.35);
	obs_data_set_default_double(settings, "minimum_thickness", 0.04);
	obs_data_set_default_int(settings, "color", 0xFFFFFFFFu);

	obs_data_set_default_double(settings, "fire_rise_speed_min", 90.0);
	obs_data_set_default_double(settings, "fire_rise_speed_max", 220.0);
	obs_data_set_default_double(settings, "fire_lifetime_min", 1.2);
	obs_data_set_default_double(settings, "fire_lifetime_max", 3.5);
	obs_data_set_default_double(settings, "fire_width_min", 1.5);
	obs_data_set_default_double(settings, "fire_width_max", 4.5);
	obs_data_set_default_double(settings, "fire_length_min", 8.0);
	obs_data_set_default_double(settings, "fire_length_max", 32.0);
	obs_data_set_default_double(settings, "fire_emitter_width", 75.0);
	obs_data_set_default_double(settings, "fire_spawn_angle", 0.0);
	obs_data_set_default_double(settings, "fire_wind_response", 1.8);
	obs_data_set_default_double(settings, "fire_rise_acceleration", -8.0);
	obs_data_set_default_double(settings, "fire_turbulence_strength", 35.0);
	obs_data_set_default_double(settings, "fire_turbulence_speed", 1.8);
	obs_data_set_default_double(settings, "fire_stretch", 1.2);
	obs_data_set_default_double(settings, "fire_flicker", 0.25);
	obs_data_set_default_double(settings, "fire_flicker_speed", 7.0);
	obs_data_set_default_double(settings, "fire_depth_size", 0.55);
	obs_data_set_default_double(settings, "fire_dof_strength", 0.60);
	obs_data_set_default_double(settings, "fire_curvature", 0.65);
	obs_data_set_default_double(settings, "fire_core_intensity", 1.4);
	obs_data_set_default_double(settings, "fire_halo_strength", 0.70);
	obs_data_set_default_int(settings, "fire_core_color", 0xFFFFFFFFu);
	obs_data_set_default_int(settings, "fire_edge_color", 0xFF1480FFu);
	obs_data_set_default_int(settings, "fire_cool_color", 0xFF1020FFu);
	obs_data_set_default_int(settings, "fire_halo_color", 0x802050FFu);
}

void set_mode_groups_visible(obs_properties_t *properties, bool fire)
{
	obs_property_set_visible(obs_properties_get(properties, "motion"), !fire);
	obs_property_set_visible(obs_properties_get(properties, "tumble"), !fire);
	obs_property_set_visible(obs_properties_get(properties, "appearance"), !fire);
	obs_property_set_visible(obs_properties_get(properties, "fire_motion"), fire);
	obs_property_set_visible(obs_properties_get(properties, "fire_appearance"), fire);
}

bool effect_mode_changed(obs_properties_t *properties, obs_property_t *, obs_data_t *settings)
{
	const char *mode = obs_data_get_string(settings, "effect_mode");
	set_mode_groups_visible(properties, mode && std::strcmp(mode, kModeFire) == 0);
	return true;
}

obs_properties_t *source_properties(void *data)
{
	const bool initial_fire_mode = data && static_cast<ParticleSource *>(data)->fire_mode();
	obs_properties_t *properties = obs_properties_create();
	obs_properties_t *general = obs_properties_create();
	obs_properties_t *wind = obs_properties_create();
	obs_properties_t *motion = obs_properties_create();
	obs_properties_t *tumble = obs_properties_create();
	obs_properties_t *appearance = obs_properties_create();
	obs_properties_t *fire_motion = obs_properties_create();
	obs_properties_t *fire_appearance = obs_properties_create();

	obs_property_t *effect = obs_properties_add_list(general, "effect_mode", text("EffectMode"), OBS_COMBO_TYPE_LIST,
							  OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(effect, text("EffectMode.Snow"), kModeSnow);
	obs_property_list_add_string(effect, text("EffectMode.Fire"), kModeFire);
	obs_property_t *theme = obs_properties_add_list(general, "theme", text("Theme"), OBS_COMBO_TYPE_LIST,
							 OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(theme, text("Theme.Snow"), kThemeSnow);
	obs_property_list_add_string(theme, text("Theme.Custom"), kThemeCustom);
	obs_properties_add_path(general, "sprite_path", text("SpriteSetPath"), OBS_PATH_DIRECTORY, nullptr, nullptr);
	obs_properties_add_button(general, "reload_sprites", text("ReloadSpriteSet"), reload_sprites);
	obs_properties_add_text(general, "sprite_set_help", text("SpriteSetHelp"), OBS_TEXT_INFO);
	obs_properties_add_int(general, "width", text("Width"), 64, 7680, 16);
	obs_properties_add_int(general, "height", text("Height"), 64, 4320, 16);
	obs_properties_add_int_slider(general, "density", text("Density"), 0,
				      static_cast<int>(particle_effects::kMaxParticles), 50);
	obs_property_t *spawn_rate = obs_properties_add_int_slider(general, "spawn_rate", text("SpawnRate"), 0, 3000, 10);
	obs_property_int_set_suffix(spawn_rate, text("Unit.ParticlesPerSecond"));

	obs_property_t *wind_direction =
		obs_properties_add_float_slider(wind, "wind_direction", text("WindDirection"), -180.0, 180.0, 1.0);
	obs_property_float_set_suffix(wind_direction, " deg");
	obs_property_t *wind_strength =
		obs_properties_add_float_slider(wind, "wind_strength", text("WindStrength"), 0.0, 500.0, 1.0);
	obs_property_float_set_suffix(wind_strength, " px/s");
	obs_properties_add_text(wind, "wind_help", text("WindHelp"), OBS_TEXT_INFO);

	obs_property_t *fall_min = obs_properties_add_float_slider(motion, "fall_speed_min", text("FallSpeedMin"), 1.0, 500.0, 1.0);
	obs_property_t *fall_max = obs_properties_add_float_slider(motion, "fall_speed_max", text("FallSpeedMax"), 1.0, 500.0, 1.0);
	obs_property_float_set_suffix(fall_min, " px/s");
	obs_property_float_set_suffix(fall_max, " px/s");
	obs_property_t *rotation =
		obs_properties_add_float_slider(motion, "rotation_speed", text("RotationSpeed"), -360.0, 360.0, 5.0);
	obs_property_float_set_suffix(rotation, " deg/s");
	obs_property_t *sway_strength =
		obs_properties_add_float_slider(motion, "sway_strength", text("SwayStrength"), 0.0, 150.0, 1.0);
	obs_property_float_set_suffix(sway_strength, " px/s");
	obs_properties_add_float_slider(motion, "sway_speed", text("SwaySpeed"), 0.0, 5.0, 0.1);

	obs_properties_add_bool(tumble, "tumble_enabled", text("TumbleEnabled"));
	obs_property_t *pitch = obs_properties_add_float_slider(tumble, "pitch_speed", text("PitchSpeed"), -360.0, 360.0, 5.0);
	obs_property_t *yaw = obs_properties_add_float_slider(tumble, "yaw_speed", text("YawSpeed"), -360.0, 360.0, 5.0);
	obs_property_float_set_suffix(pitch, " deg/s");
	obs_property_float_set_suffix(yaw, " deg/s");
	obs_properties_add_float_slider(tumble, "perspective_strength", text("PerspectiveStrength"), 0.0, 0.85, 0.05);
	obs_properties_add_float_slider(tumble, "edge_fade", text("EdgeFade"), 0.0, 1.0, 0.05);
	obs_properties_add_float_slider(tumble, "minimum_thickness", text("MinimumThickness"), 0.0, 0.5, 0.01);

	obs_property_t *size_min = obs_properties_add_float_slider(appearance, "size_min", text("SizeMin"), 2.0, 128.0, 1.0);
	obs_property_t *size_max = obs_properties_add_float_slider(appearance, "size_max", text("SizeMax"), 2.0, 128.0, 1.0);
	obs_property_float_set_suffix(size_min, " px");
	obs_property_float_set_suffix(size_max, " px");
	obs_property_t *color_mode = obs_properties_add_list(appearance, "color_mode", text("ColorMode"), OBS_COMBO_TYPE_LIST,
							      OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(color_mode, text("ColorMode.Mask"), "mask");
	obs_property_list_add_string(color_mode, text("ColorMode.RGBA"), "rgba");
	obs_property_list_add_string(color_mode, text("ColorMode.Tint"), "tint");
	obs_properties_add_color_alpha(appearance, "color", text("Color"));

	obs_property_t *rise_min = obs_properties_add_float_slider(fire_motion, "fire_rise_speed_min", text("Fire.RiseMin"), 5.0, 600.0, 5.0);
	obs_property_t *rise_max = obs_properties_add_float_slider(fire_motion, "fire_rise_speed_max", text("Fire.RiseMax"), 5.0, 600.0, 5.0);
	obs_property_float_set_suffix(rise_min, " px/s");
	obs_property_float_set_suffix(rise_max, " px/s");
	obs_property_t *life_min = obs_properties_add_float_slider(fire_motion, "fire_lifetime_min", text("Fire.LifeMin"), 0.1, 15.0, 0.1);
	obs_property_t *life_max = obs_properties_add_float_slider(fire_motion, "fire_lifetime_max", text("Fire.LifeMax"), 0.1, 15.0, 0.1);
	obs_property_float_set_suffix(life_min, " s");
	obs_property_float_set_suffix(life_max, " s");
	obs_property_t *emitter = obs_properties_add_float_slider(fire_motion, "fire_emitter_width", text("Fire.EmitterWidth"), 5.0, 100.0, 5.0);
	obs_property_float_set_suffix(emitter, " %");
	obs_property_t *spawn_angle =
		obs_properties_add_float_slider(fire_motion, "fire_spawn_angle", text("Fire.SpawnAngle"), -180.0, 180.0, 1.0);
	obs_property_float_set_suffix(spawn_angle, " deg");
	obs_properties_add_text(fire_motion, "fire_spawn_help", text("Fire.SpawnHelp"), OBS_TEXT_INFO);
	obs_properties_add_float_slider(fire_motion, "fire_wind_response", text("Fire.WindResponse"), 0.05, 10.0, 0.05);
	obs_properties_add_float_slider(fire_motion, "fire_curvature", text("Fire.Curvature"), 0.0, 2.0, 0.05);
	obs_property_t *acceleration = obs_properties_add_float_slider(fire_motion, "fire_rise_acceleration", text("Fire.RiseAcceleration"), -100.0, 100.0, 1.0);
	obs_property_float_set_suffix(acceleration, " px/s²");
	obs_property_t *turbulence = obs_properties_add_float_slider(fire_motion, "fire_turbulence_strength", text("Fire.Turbulence"), 0.0, 300.0, 5.0);
	obs_property_float_set_suffix(turbulence, " px/s");
	obs_properties_add_float_slider(fire_motion, "fire_turbulence_speed", text("Fire.TurbulenceSpeed"), 0.0, 10.0, 0.1);
	obs_properties_add_float_slider(fire_motion, "fire_stretch", text("Fire.SpeedStretch"), 0.0, 4.0, 0.1);
	obs_properties_add_float_slider(fire_motion, "fire_flicker", text("Fire.Flicker"), 0.0, 1.0, 0.05);
	obs_properties_add_float_slider(fire_motion, "fire_flicker_speed", text("Fire.FlickerSpeed"), 0.0, 20.0, 0.5);

	obs_property_t *width_min = obs_properties_add_float_slider(fire_appearance, "fire_width_min", text("Fire.WidthMin"), 0.5, 64.0, 0.5);
	obs_property_t *width_max = obs_properties_add_float_slider(fire_appearance, "fire_width_max", text("Fire.WidthMax"), 0.5, 64.0, 0.5);
	obs_property_t *length_min = obs_properties_add_float_slider(fire_appearance, "fire_length_min", text("Fire.LengthMin"), 1.0, 256.0, 1.0);
	obs_property_t *length_max = obs_properties_add_float_slider(fire_appearance, "fire_length_max", text("Fire.LengthMax"), 1.0, 256.0, 1.0);
	obs_property_float_set_suffix(width_min, " px");
	obs_property_float_set_suffix(width_max, " px");
	obs_property_float_set_suffix(length_min, " px");
	obs_property_float_set_suffix(length_max, " px");
	obs_properties_add_color_alpha(fire_appearance, "fire_core_color", text("Fire.CoreColor"));
	obs_properties_add_color_alpha(fire_appearance, "fire_edge_color", text("Fire.EdgeColor"));
	obs_properties_add_color_alpha(fire_appearance, "fire_cool_color", text("Fire.CoolColor"));
	obs_properties_add_color_alpha(fire_appearance, "fire_halo_color", text("Fire.HaloColor"));
	obs_properties_add_float_slider(fire_appearance, "fire_core_intensity", text("Fire.CoreIntensity"), 0.0, 4.0, 0.1);
	obs_properties_add_float_slider(fire_appearance, "fire_halo_strength", text("Fire.HaloStrength"), 0.0, 4.0, 0.1);
	obs_properties_add_float_slider(fire_appearance, "fire_depth_size", text("Fire.DepthSize"), 0.0, 0.9, 0.05);
	obs_properties_add_float_slider(fire_appearance, "fire_dof_strength", text("Fire.DofStrength"), 0.0, 1.0, 0.05);
	obs_properties_add_text(fire_appearance, "fire_help", text("Fire.Help"), OBS_TEXT_INFO);

	obs_properties_add_group(properties, "general", text("Group.General"), OBS_GROUP_NORMAL, general);
	obs_properties_add_group(properties, "wind", text("Group.Wind"), OBS_GROUP_NORMAL, wind);
	obs_properties_add_group(properties, "fire_motion", text("Group.FireMotion"), OBS_GROUP_NORMAL, fire_motion);
	obs_properties_add_group(properties, "fire_appearance", text("Group.FireAppearance"), OBS_GROUP_NORMAL, fire_appearance);
	obs_properties_add_group(properties, "motion", text("Group.Motion"), OBS_GROUP_NORMAL, motion);
	obs_properties_add_group(properties, "tumble", text("Group.Tumble"), OBS_GROUP_NORMAL, tumble);
	obs_properties_add_group(properties, "appearance", text("Group.Appearance"), OBS_GROUP_NORMAL, appearance);
	set_mode_groups_visible(properties, initial_fire_mode);
	obs_property_set_modified_callback(effect, effect_mode_changed);
	return properties;
}

obs_source_info make_source_info()
{
	obs_source_info info{};
	info.id = "particle_effects_source";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW;
	info.get_name = source_name;
	info.create = source_create;
	info.destroy = source_destroy;
	info.update = source_update;
	info.get_width = source_width;
	info.get_height = source_height;
	info.video_tick = source_tick;
	info.video_render = source_render;
	info.get_defaults = source_defaults;
	info.get_properties = source_properties;
	info.icon_type = OBS_ICON_TYPE_COLOR;
	return info;
}
} // namespace

void register_particle_effects_source()
{
	static obs_source_info info = make_source_info();
	obs_register_source(&info);
}
