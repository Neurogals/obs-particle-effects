#pragma once

#include <cstdint>
#include <vector>

namespace particle_effects {

inline constexpr std::uint32_t kAtlasTileSize = 64;
inline constexpr std::uint32_t kAtlasTileCount = 6;
inline constexpr std::uint32_t kAtlasWidth = kAtlasTileSize * kAtlasTileCount;
inline constexpr std::uint32_t kAtlasHeight = kAtlasTileSize;

// Six white RGBA snowflake silhouettes. Only the alpha channel varies.
// Generated once per source; no image decoding or file I/O is required.
std::vector<std::uint8_t> create_snowflake_atlas();

} // namespace particle_effects
