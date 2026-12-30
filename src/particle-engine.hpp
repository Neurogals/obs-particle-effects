#pragma once

#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

namespace particle_effects {

inline constexpr std::size_t kMaxParticles = 6000;
inline constexpr std::size_t kMaxSpriteCount = 64;
inline constexpr std::size_t kSnowShapeCount = 6;
inline constexpr std::size_t kSparkShapeCount = 8;
inline constexpr std::size_t kSnowVerticesPerParticle = 6;
inline constexpr std::size_t kFireCurveSegments = 3;
inline constexpr std::size_t kFireVerticesPerParticle = kFireCurveSegments * 6;
inline constexpr float kTwoPi = 6.28318530717958647692f;

struct ParticleConfig {
	std::uint32_t width = 1920;
	std::uint32_t height = 1080;
	std::size_t density = 700;
	std::size_t sprite_count = kSnowShapeCount;
	float spawn_rate = 180.0f;
	float fall_speed_min = 45.0f;
	float fall_speed_max = 125.0f;
	float size_min = 5.0f;
	float size_max = 17.0f;
	float wind_direction_degrees = 0.0f;
	float wind_strength = 32.0f;
	float rotation_speed_degrees = 55.0f;
	float sway_strength = 18.0f;
	float sway_speed = 1.0f;
	bool tumble_enabled = false;
	float pitch_speed_degrees = 75.0f;
	float yaw_speed_degrees = 45.0f;
	float perspective_strength = 0.25f;
	float edge_fade = 0.35f;
	float minimum_thickness = 0.04f;

	bool fire_mode = false;
	float fire_rise_speed_min = 90.0f;
	float fire_rise_speed_max = 220.0f;
	float fire_lifetime_min = 1.2f;
	float fire_lifetime_max = 3.5f;
	float fire_width_min = 1.5f;
	float fire_width_max = 4.5f;
	float fire_length_min = 8.0f;
	float fire_length_max = 32.0f;
	float fire_emitter_width = 0.75f;
	float fire_spawn_angle_degrees = 0.0f;
	float fire_wind_response = 1.8f;
	float fire_rise_acceleration = -8.0f;
	float fire_turbulence_strength = 35.0f;
	float fire_turbulence_speed = 1.8f;
	float fire_stretch = 1.2f;
	float fire_flicker = 0.25f;
	float fire_flicker_speed = 7.0f;
	float fire_depth_size = 0.55f;
	float fire_dof_strength = 0.60f;
	float fire_curvature = 0.65f;
};

struct Particle {
	float x = 0.0f;
	float y = 0.0f;
	float fall_speed = 0.0f; // Snow fall speed or fire inward travel speed.
	float size = 1.0f;       // Snow size or fire width.
	float rotation = 0.0f;   // Roll: rotation in the screen plane.
	float rotation_factor = 1.0f;
	float pitch = 0.0f;      // Snow pitch or fire flicker phase.
	float pitch_factor = 1.0f;
	float yaw = 0.0f;
	float yaw_factor = 1.0f;
	float sway_phase = 0.0f;
	float sway_speed_factor = 1.0f;
	float sway_factor = 1.0f;
	float opacity = 1.0f;
	float age = 0.0f;
	float lifetime = 0.0f;
	float depth = 0.0f;
	float length = 1.0f;
	float velocity_x = 0.0f;
	float velocity_y = 0.0f;
	float base_opacity = 1.0f;
	std::uint8_t shape = 0;
};

class ParticleEngine {
public:
	explicit ParticleEngine(const ParticleConfig &config = {}, std::uint32_t seed = 0x00C0FFEEu);

	void set_config(const ParticleConfig &config);
	void reset();
	void tick(float seconds);

	const ParticleConfig &config() const { return config_; }
	const std::vector<Particle> &particles() const { return particles_; }
	std::size_t capacity() const { return particles_.capacity(); }

private:
	float random(float min, float max);
	void spawn(bool anywhere);
	void tick_snow(float dt, float wind_x, float wind_y);
	void tick_fire(float dt, float wind_x, float wind_y);
	static ParticleConfig sanitized(ParticleConfig config);

	ParticleConfig config_;
	std::vector<Particle> particles_;
	std::mt19937 random_;
	float spawn_accumulator_ = 0.0f;
};

} // namespace particle_effects
