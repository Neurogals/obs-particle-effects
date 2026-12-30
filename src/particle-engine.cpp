#include "particle-engine.hpp"

#include <algorithm>
#include <cmath>

namespace particle_effects {
namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegreesToRadians = kPi / 180.0f;

void wrap_angle(float &angle)
{
	if (angle > kTwoPi || angle < -kTwoPi)
		angle = std::fmod(angle, kTwoPi);
}

template<typename T> void ordered_range(T &minimum, T &maximum, T low, T high)
{
	minimum = std::clamp(minimum, low, high);
	maximum = std::clamp(maximum, low, high);
	if (minimum > maximum)
		std::swap(minimum, maximum);
}
} // namespace

ParticleEngine::ParticleEngine(const ParticleConfig &config, std::uint32_t seed)
	: config_(sanitized(config)), random_(seed)
{
	particles_.reserve(config_.density);
	reset();
}

ParticleConfig ParticleEngine::sanitized(ParticleConfig config)
{
	config.width = std::clamp(config.width, 64u, 7680u);
	config.height = std::clamp(config.height, 64u, 4320u);
	config.density = std::min(config.density, kMaxParticles);
	config.sprite_count = std::clamp<std::size_t>(config.sprite_count, 1, kMaxSpriteCount);
	config.spawn_rate = std::clamp(config.spawn_rate, 0.0f, 3000.0f);
	ordered_range(config.fall_speed_min, config.fall_speed_max, 1.0f, 500.0f);
	ordered_range(config.size_min, config.size_max, 2.0f, 128.0f);
	config.wind_strength = std::clamp(config.wind_strength, 0.0f, 500.0f);
	config.rotation_speed_degrees = std::clamp(config.rotation_speed_degrees, -360.0f, 360.0f);
	config.sway_strength = std::clamp(config.sway_strength, 0.0f, 150.0f);
	config.sway_speed = std::clamp(config.sway_speed, 0.0f, 5.0f);
	config.pitch_speed_degrees = std::clamp(config.pitch_speed_degrees, -360.0f, 360.0f);
	config.yaw_speed_degrees = std::clamp(config.yaw_speed_degrees, -360.0f, 360.0f);
	config.perspective_strength = std::clamp(config.perspective_strength, 0.0f, 0.85f);
	config.edge_fade = std::clamp(config.edge_fade, 0.0f, 1.0f);
	config.minimum_thickness = std::clamp(config.minimum_thickness, 0.0f, 0.5f);

	ordered_range(config.fire_rise_speed_min, config.fire_rise_speed_max, 5.0f, 600.0f);
	ordered_range(config.fire_lifetime_min, config.fire_lifetime_max, 0.1f, 15.0f);
	ordered_range(config.fire_width_min, config.fire_width_max, 0.5f, 64.0f);
	ordered_range(config.fire_length_min, config.fire_length_max, 1.0f, 256.0f);
	config.fire_emitter_width = std::clamp(config.fire_emitter_width, 0.05f, 1.0f);
	config.fire_spawn_angle_degrees = std::clamp(config.fire_spawn_angle_degrees, -180.0f, 180.0f);
	config.fire_wind_response = std::clamp(config.fire_wind_response, 0.05f, 10.0f);
	config.fire_rise_acceleration = std::clamp(config.fire_rise_acceleration, -100.0f, 100.0f);
	config.fire_turbulence_strength = std::clamp(config.fire_turbulence_strength, 0.0f, 300.0f);
	config.fire_turbulence_speed = std::clamp(config.fire_turbulence_speed, 0.0f, 10.0f);
	config.fire_stretch = std::clamp(config.fire_stretch, 0.0f, 4.0f);
	config.fire_flicker = std::clamp(config.fire_flicker, 0.0f, 1.0f);
	config.fire_flicker_speed = std::clamp(config.fire_flicker_speed, 0.0f, 20.0f);
	config.fire_depth_size = std::clamp(config.fire_depth_size, 0.0f, 0.9f);
	config.fire_dof_strength = std::clamp(config.fire_dof_strength, 0.0f, 1.0f);
	config.fire_curvature = std::clamp(config.fire_curvature, 0.0f, 2.0f);
	return config;
}

void ParticleEngine::set_config(const ParticleConfig &config)
{
	const ParticleConfig next = sanitized(config);
	const bool mode_changed = next.fire_mode != config_.fire_mode;
	const bool fire_spawn_changed = next.fire_mode && next.fire_spawn_angle_degrees != config_.fire_spawn_angle_degrees;
	const float old_width = static_cast<float>(config_.width);
	const float old_height = static_cast<float>(config_.height);

	if (old_width > 0.0f && old_height > 0.0f &&
	    (next.width != config_.width || next.height != config_.height)) {
		const float scale_x = static_cast<float>(next.width) / old_width;
		const float scale_y = static_cast<float>(next.height) / old_height;
		for (Particle &particle : particles_) {
			particle.x *= scale_x;
			particle.y *= scale_y;
		}
	}

	if (next.sprite_count != config_.sprite_count) {
		for (Particle &particle : particles_)
			particle.shape = static_cast<std::uint8_t>(particle.shape % next.sprite_count);
	}

	config_ = next;
	particles_.reserve(config_.density);
	if (particles_.size() > config_.density)
		particles_.resize(config_.density);
	spawn_accumulator_ = 0.0f;
	if (mode_changed || fire_spawn_changed)
		reset();
}

float ParticleEngine::random(float min, float max)
{
	return std::uniform_real_distribution<float>(min, max)(random_);
}

void ParticleEngine::spawn(bool anywhere)
{
	Particle particle;
	particle.rotation_factor = random(0.25f, 1.0f) * (random(0.0f, 1.0f) < 0.5f ? -1.0f : 1.0f);
	particle.pitch = random(0.0f, kTwoPi);
	particle.pitch_factor = random(0.25f, 1.0f) * (random(0.0f, 1.0f) < 0.5f ? -1.0f : 1.0f);
	particle.yaw = random(0.0f, kTwoPi);
	particle.yaw_factor = random(0.25f, 1.0f) * (random(0.0f, 1.0f) < 0.5f ? -1.0f : 1.0f);
	particle.sway_phase = random(0.0f, kTwoPi);
	particle.sway_speed_factor = random(0.45f, 1.40f);
	particle.sway_factor = random(0.30f, 1.0f);
	particle.base_opacity = random(0.64f, 1.0f);
	particle.opacity = particle.base_opacity;
	particle.shape = static_cast<std::uint8_t>(
		std::uniform_int_distribution<int>(0, static_cast<int>(config_.sprite_count) - 1)(random_));

	if (config_.fire_mode) {
		particle.lifetime = random(config_.fire_lifetime_min, config_.fire_lifetime_max);
		particle.depth = random(0.0f, 1.0f);
		particle.size = random(config_.fire_width_min, config_.fire_width_max);
		particle.length = random(config_.fire_length_min, config_.fire_length_max);
		const float width = static_cast<float>(config_.width);
		const float height = static_cast<float>(config_.height);
		const float spawn_angle = config_.fire_spawn_angle_degrees * kDegreesToRadians;
		const float outward_x = std::sin(spawn_angle);
		const float outward_y = std::cos(spawn_angle);
		const float inward_x = -outward_x;
		const float inward_y = -outward_y;
		const float tangent_x = outward_y;
		const float tangent_y = -outward_x;

		if (anywhere) {
			particle.x = random(-particle.length, width + particle.length);
			particle.y = random(-particle.length, height + particle.length);
		} else if (std::abs(outward_x) > std::abs(outward_y)) {
			const float emitter_height = height * config_.fire_emitter_width;
			const float emitter_top = (height - emitter_height) * 0.5f;
			particle.x = outward_x > 0.0f ? width + particle.length + 1.0f : -particle.length - 1.0f;
			particle.y = random(emitter_top, emitter_top + emitter_height);
		} else {
			const float emitter_width = width * config_.fire_emitter_width;
			const float emitter_left = (width - emitter_width) * 0.5f;
			particle.x = random(emitter_left, emitter_left + emitter_width);
			particle.y = outward_y > 0.0f ? height + particle.length + 1.0f : -particle.length - 1.0f;
		}

		particle.fall_speed = random(config_.fire_rise_speed_min, config_.fire_rise_speed_max) *
				      (1.0f - particle.depth * 0.45f);
		const float lateral_velocity = random(-18.0f, 18.0f);
		particle.velocity_x = inward_x * particle.fall_speed + tangent_x * lateral_velocity;
		particle.velocity_y = inward_y * particle.fall_speed + tangent_y * lateral_velocity;
		// Local -Y points inward from the emitter; speed stretching uses this same axis.
		particle.rotation = std::atan2(inward_x, -inward_y);
		particle.age = anywhere ? random(0.0f, particle.lifetime * 0.92f) : 0.0f;
		const float life = std::clamp(particle.age / particle.lifetime, 0.0f, 1.0f);
		const float fade_in = std::min(1.0f, particle.age / 0.08f);
		particle.opacity = particle.base_opacity * fade_in * std::pow(1.0f - life, 0.65f) *
				   (1.0f - particle.depth * 0.30f);
	} else {
		particle.x = random(0.0f, static_cast<float>(config_.width));
		particle.size = random(config_.size_min, config_.size_max);
		particle.y = anywhere ? random(-particle.size, static_cast<float>(config_.height) + particle.size)
				      : -particle.size - 1.0f;
		particle.fall_speed = random(config_.fall_speed_min, config_.fall_speed_max);
		particle.rotation = random(0.0f, kTwoPi);
	}
	particles_.push_back(particle);
}

void ParticleEngine::reset()
{
	particles_.clear();
	spawn_accumulator_ = 0.0f;
	for (std::size_t i = 0; i < config_.density; ++i)
		spawn(true);
}

void ParticleEngine::tick_snow(float dt, float wind_x, float wind_y)
{
	const float rotation_step = config_.rotation_speed_degrees * kDegreesToRadians * dt;
	const float pitch_step = config_.tumble_enabled ? config_.pitch_speed_degrees * kDegreesToRadians * dt : 0.0f;
	const float yaw_step = config_.tumble_enabled ? config_.yaw_speed_degrees * kDegreesToRadians * dt : 0.0f;
	const float width = static_cast<float>(config_.width);
	const float height = static_cast<float>(config_.height);

	std::size_t index = 0;
	while (index < particles_.size()) {
		Particle &particle = particles_[index];
		particle.age += dt;
		particle.sway_phase += config_.sway_speed * particle.sway_speed_factor * dt;
		particle.rotation += rotation_step * particle.rotation_factor;
		particle.pitch += pitch_step * particle.pitch_factor;
		particle.yaw += yaw_step * particle.yaw_factor;
		wrap_angle(particle.sway_phase);
		wrap_angle(particle.rotation);
		wrap_angle(particle.pitch);
		wrap_angle(particle.yaw);

		const float sway = std::sin(particle.sway_phase) * config_.sway_strength * particle.sway_factor;
		particle.x += (wind_x + sway) * dt;
		particle.y += (particle.fall_speed + wind_y) * dt;

		const float margin = std::max(64.0f, particle.size * 2.0f);
		if (particle.x < -margin)
			particle.x = width + margin;
		else if (particle.x > width + margin)
			particle.x = -margin;

		const bool below = particle.y > height + margin;
		const bool lost_above = particle.age > 0.5f && particle.y < -margin * 4.0f;
		if (below || lost_above) {
			particles_[index] = particles_.back();
			particles_.pop_back();
			continue;
		}
		++index;
	}
}

void ParticleEngine::tick_fire(float dt, float wind_x, float wind_y)
{
	const float width = static_cast<float>(config_.width);
	const float height = static_cast<float>(config_.height);
	const float response = 1.0f - std::exp(-config_.fire_wind_response * dt);
	const float spawn_angle = config_.fire_spawn_angle_degrees * kDegreesToRadians;
	const float inward_x = -std::sin(spawn_angle);
	const float inward_y = -std::cos(spawn_angle);
	const float tangent_x = -inward_y;
	const float tangent_y = inward_x;

	std::size_t index = 0;
	while (index < particles_.size()) {
		Particle &particle = particles_[index];
		particle.age += dt;
		particle.sway_phase += config_.fire_turbulence_speed * particle.sway_speed_factor * dt;
		particle.pitch += config_.fire_flicker_speed * particle.pitch_factor * dt;
		wrap_angle(particle.sway_phase);
		wrap_angle(particle.pitch);

		particle.fall_speed = std::max(5.0f, particle.fall_speed + config_.fire_rise_acceleration * dt);
		const float turbulence = std::sin(particle.sway_phase) * config_.fire_turbulence_strength * particle.sway_factor;
		const float target_x = inward_x * particle.fall_speed + wind_x + tangent_x * turbulence;
		const float target_y = inward_y * particle.fall_speed + wind_y + tangent_y * turbulence;
		particle.velocity_x += (target_x - particle.velocity_x) * response;
		particle.velocity_y += (target_y - particle.velocity_y) * response;
		particle.x += particle.velocity_x * dt;
		particle.y += particle.velocity_y * dt;
		particle.rotation = std::atan2(particle.velocity_x, -particle.velocity_y);

		const float life = std::clamp(particle.age / particle.lifetime, 0.0f, 1.0f);
		const float fade_in = std::min(1.0f, particle.age / 0.08f);
		const float fade_out = std::pow(1.0f - life, 0.65f);
		const float flicker_wave = 0.5f + 0.5f * std::sin(particle.pitch);
		const float flicker = 1.0f - config_.fire_flicker * flicker_wave;
		particle.opacity = particle.base_opacity * fade_in * fade_out * flicker * (1.0f - particle.depth * 0.30f);

		const float margin = std::max(64.0f, particle.length * 1.5f);
		const bool outside = particle.x < -margin * 2.0f || particle.x > width + margin * 2.0f ||
				     particle.y < -margin * 2.0f || particle.y > height + margin * 2.0f;
		const bool expired = life >= 1.0f || (particle.age > 0.3f && outside);
		if (expired) {
			particles_[index] = particles_.back();
			particles_.pop_back();
			continue;
		}
		++index;
	}
}

void ParticleEngine::tick(float seconds)
{
	if (!(seconds > 0.0f))
		return;

	// Avoid simulation jumps and spawn storms after a debugger break or system stall.
	const float dt = std::min(seconds, 0.10f);
	const float direction = config_.wind_direction_degrees * kDegreesToRadians;
	// Screen-space compass: 0 degrees is down, +90 right, +/-180 up, -90 left.
	const float wind_x = std::sin(direction) * config_.wind_strength;
	const float wind_y = std::cos(direction) * config_.wind_strength;
	if (config_.fire_mode)
		tick_fire(dt, wind_x, wind_y);
	else
		tick_snow(dt, wind_x, wind_y);

	if (particles_.size() >= config_.density || config_.spawn_rate <= 0.0f) {
		spawn_accumulator_ = 0.0f;
		return;
	}

	spawn_accumulator_ += config_.spawn_rate * dt;
	const auto whole = static_cast<std::size_t>(std::floor(spawn_accumulator_));
	if (whole == 0)
		return;

	spawn_accumulator_ -= static_cast<float>(whole);
	const std::size_t available = config_.density - particles_.size();
	const std::size_t count = std::min(whole, available);
	for (std::size_t i = 0; i < count; ++i)
		spawn(false);
}

} // namespace particle_effects
