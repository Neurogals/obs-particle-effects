#pragma once

#include <cstdint>
#include <vector>

namespace particle_effects {

inline constexpr std::uint32_t kSparkAtlasTileSize = 64;
inline constexpr std::uint32_t kSparkAtlasTileCount = 8;
inline constexpr std::uint32_t kSparkAtlasWidth = kSparkAtlasTileSize * kSparkAtlasTileCount;
inline constexpr std::uint32_t kSparkAtlasHeight = kSparkAtlasTileSize;

// Eight irregular white/alpha spark silhouettes, elongated along local Y.
std::vector<std::uint8_t> create_spark_atlas();

} // namespace particle_effects
