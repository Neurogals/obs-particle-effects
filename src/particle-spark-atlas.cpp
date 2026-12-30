#include "particle-spark-atlas.hpp"

#include <algorithm>
#include <cmath>

namespace particle_effects {
namespace {
constexpr float kPi = 3.14159265358979323846f;

float spark_alpha(std::uint32_t shape, float x, float y)
{
	const float variant = static_cast<float>(shape);
	const float t = std::clamp((y + 1.0f) * 0.5f, 0.0f, 1.0f);
	const float envelope = std::pow(std::max(0.0f, std::sin(t * kPi)), 0.48f + 0.04f * (shape % 3));
	const float phase = variant * 1.731f;
	const float center = std::sin(y * (3.0f + 0.35f * (shape % 4)) + phase) * (0.025f + 0.008f * (shape % 3));
	const float base_width = 0.40f + 0.06f * static_cast<float>(shape % 4);
	const float taper = 1.0f - 0.40f * t + 0.08f * std::sin(t * 9.0f + phase);
	const float ragged = 0.88f + 0.12f * std::sin(y * (12.0f + variant) + phase) +
			     0.06f * std::sin(y * 25.0f - phase);
	const float width = base_width * envelope * taper * ragged;
	const float distance = std::abs(x - center) - width;
	float alpha = std::clamp(0.5f - distance / 0.055f, 0.0f, 1.0f);

	// Some variants have a detached hot fragment near the tip.
	if (shape == 2 || shape == 5 || shape == 7) {
		const float fragment_x = center + 0.025f * std::sin(phase);
		const float fragment_y = -0.79f + 0.035f * (shape % 2);
		const float dx = (x - fragment_x) * 4.5f;
		const float dy = (y - fragment_y) * 2.4f;
		const float fragment = std::clamp((1.0f - std::sqrt(dx * dx + dy * dy)) * 2.0f, 0.0f, 1.0f);
		alpha = std::max(alpha, fragment);
	}
	return alpha;
}
} // namespace

std::vector<std::uint8_t> create_spark_atlas()
{
	std::vector<std::uint8_t> pixels(kSparkAtlasWidth * kSparkAtlasHeight * 4, 0);
	for (std::uint32_t tile = 0; tile < kSparkAtlasTileCount; ++tile) {
		for (std::uint32_t y = 0; y < kSparkAtlasTileSize; ++y) {
			for (std::uint32_t x = 0; x < kSparkAtlasTileSize; ++x) {
				const float px = 2.0f * (static_cast<float>(x) + 0.5f) / kSparkAtlasTileSize - 1.0f;
				const float py = 2.0f * (static_cast<float>(y) + 0.5f) / kSparkAtlasTileSize - 1.0f;
				const std::size_t offset =
					(static_cast<std::size_t>(y) * kSparkAtlasWidth + tile * kSparkAtlasTileSize + x) * 4;
				pixels[offset] = 255;
				pixels[offset + 1] = 255;
				pixels[offset + 2] = 255;
				pixels[offset + 3] = static_cast<std::uint8_t>(std::lround(spark_alpha(tile, px, py) * 255.0f));
			}
		}
	}
	return pixels;
}

} // namespace particle_effects
