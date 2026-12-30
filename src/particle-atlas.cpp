#include "particle-atlas.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace particle_effects {
namespace {
struct Point {
	float x;
	float y;
};

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

float length(Point point)
{
	return std::sqrt(point.x * point.x + point.y * point.y);
}

float segment_distance(Point point, Point start, Point end)
{
	const float dx = end.x - start.x;
	const float dy = end.y - start.y;
	const float denominator = dx * dx + dy * dy;
	const float projection = denominator > 0.0f
					 ? std::clamp(((point.x - start.x) * dx + (point.y - start.y) * dy) / denominator,
						      0.0f, 1.0f)
					 : 0.0f;
	const float x = point.x - (start.x + dx * projection);
	const float y = point.y - (start.y + dy * projection);
	return std::sqrt(x * x + y * y);
}

float coverage(float distance, float edge = 0.045f)
{
	return std::clamp(0.5f - distance / edge, 0.0f, 1.0f);
}

float spoke_shape(Point point, bool branches)
{
	static const std::array<Point, 6> directions = {{{0.0f, -1.0f},
							 {0.8660254f, -0.5f},
							 {0.8660254f, 0.5f},
							 {0.0f, 1.0f},
							 {-0.8660254f, 0.5f},
							 {-0.8660254f, -0.5f}}};
	float distance = length(point) - 0.10f;
	for (const Point direction : directions) {
		const Point tip{direction.x * 0.88f, direction.y * 0.88f};
		distance = std::min(distance, segment_distance(point, {0.0f, 0.0f}, tip) -
						    (branches ? 0.030f : 0.050f));
		if (!branches)
			continue;

		const Point perpendicular{direction.y, -direction.x};
		for (float base_distance : {0.46f, 0.66f}) {
			const Point base{direction.x * base_distance, direction.y * base_distance};
			const float forward = base_distance < 0.5f ? 0.23f : 0.17f;
			const float side = base_distance < 0.5f ? 0.18f : 0.13f;
			const Point middle{base.x + direction.x * forward, base.y + direction.y * forward};
			const Point left{middle.x + perpendicular.x * side, middle.y + perpendicular.y * side};
			const Point right{middle.x - perpendicular.x * side, middle.y - perpendicular.y * side};
			distance = std::min(distance, segment_distance(point, base, left) - 0.025f);
			distance = std::min(distance, segment_distance(point, base, right) - 0.025f);
		}
	}
	return coverage(distance, branches ? 0.035f : 0.045f);
}

float radial_shape(Point point, int arms, float base, float amplitude, float sharpness)
{
	const float radius = length(point);
	const float angle = std::atan2(point.y, point.x);
	const float wave = std::abs(std::cos(static_cast<float>(arms) * 0.5f * angle));
	const float boundary = base + amplitude * std::pow(wave, sharpness);
	return coverage(radius - boundary, 0.040f);
}

float hex_ring_shape(Point point)
{
	const float radius = length(point);
	const float angle = std::atan2(point.y, point.x);
	const float sector = std::fmod(angle + kTwoPi + kPi / 6.0f, kPi / 3.0f) - kPi / 6.0f;
	const float boundary = 0.675f / std::max(0.01f, std::cos(sector));
	const float ring = std::abs(radius - boundary) - 0.045f;
	const float center = radius - 0.12f;
	return std::max(coverage(ring, 0.035f), coverage(center, 0.040f));
}

float soft_disc_shape(Point point)
{
	const float radius = length(point);
	const float core = coverage(radius - 0.66f, 0.08f);
	const float halo = std::clamp((0.96f - radius) * 0.38f, 0.0f, 0.22f);
	return std::max(core, halo);
}

float shape_alpha(std::uint32_t shape, Point point)
{
	switch (shape) {
	case 0:
		return soft_disc_shape(point);
	case 1:
		return spoke_shape(point, false);
	case 2:
		return spoke_shape(point, true);
	case 3:
		return radial_shape(point, 6, 0.54f, 0.34f, 1.0f);
	case 4:
		return hex_ring_shape(point);
	case 5:
		return radial_shape(point, 4, 0.24f, 0.68f, 7.0f);
	default:
		return 0.0f;
	}
}
} // namespace

std::vector<std::uint8_t> create_snowflake_atlas()
{
	std::vector<std::uint8_t> pixels(kAtlasWidth * kAtlasHeight * 4, 0);
	for (std::uint32_t tile = 0; tile < kAtlasTileCount; ++tile) {
		for (std::uint32_t y = 0; y < kAtlasTileSize; ++y) {
			for (std::uint32_t x = 0; x < kAtlasTileSize; ++x) {
				const Point point{(2.0f * (static_cast<float>(x) + 0.5f) / kAtlasTileSize) - 1.0f,
						  (2.0f * (static_cast<float>(y) + 0.5f) / kAtlasTileSize) - 1.0f};
				const float alpha = shape_alpha(tile, point);
				const std::size_t offset =
					(static_cast<std::size_t>(y) * kAtlasWidth + tile * kAtlasTileSize + x) * 4;
				pixels[offset] = 255;
				pixels[offset + 1] = 255;
				pixels[offset + 2] = 255;
				pixels[offset + 3] = static_cast<std::uint8_t>(std::lround(alpha * 255.0f));
			}
		}
	}
	return pixels;
}

} // namespace particle_effects
