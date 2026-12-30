#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace particle_effects {

struct AtlasLayout {
	std::uint32_t columns = 1;
	std::uint32_t rows = 1;
	std::uint32_t width = 1;
	std::uint32_t height = 1;
};

struct SpriteSet {
	std::vector<std::uint8_t> pixels;
	std::uint32_t tile_size = 64;
	std::uint32_t sprite_count = 0; // Logical sprites; blur variants do not increase particle shape indices.
	std::uint32_t blur_levels = 1;
	AtlasLayout layout;

	bool valid() const
	{
		return sprite_count > 0 && blur_levels > 0 && tile_size > 0 && layout.width > 0 && layout.height > 0 &&
		       pixels.size() == static_cast<std::size_t>(layout.width) * layout.height * 4;
	}
};

AtlasLayout calculate_atlas_layout(std::uint32_t sprite_count, std::uint32_t tile_size);
SpriteSet create_snowflake_sprite_set();
SpriteSet create_spark_sprite_set();

// Creates per-sprite blur variants without ever sampling across tile boundaries.
bool create_depth_blur_set(const SpriteSet &base, SpriteSet &output, std::uint32_t levels, std::string &error);

// Loads PNG files and optional set.json. The output is replaced only on success.
// This function is intended for initialization/settings changes, never frame rendering.
bool load_custom_sprite_set(const std::string &utf8_directory, SpriteSet &output, std::string &error);

} // namespace particle_effects
