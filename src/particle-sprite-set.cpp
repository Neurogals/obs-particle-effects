#include "particle-sprite-set.hpp"

#include "particle-atlas.hpp"
#include "particle-spark-atlas.hpp"
#include "particle-engine.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <system_error>

#define STBI_ONLY_PNG
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STB_IMAGE_IMPLEMENTATION
#include "third_party/stb_image.h"

namespace particle_effects {
namespace {
namespace fs = std::filesystem;

constexpr std::uint32_t kDefaultTileSize = 64;
constexpr std::uint32_t kMaxTileSize = 256;
constexpr std::uint32_t kMaxAtlasDimension = 4096;
constexpr std::size_t kMaxMetadataBytes = 1024 * 1024;
constexpr std::size_t kMaxPngBytes = 32 * 1024 * 1024;
constexpr std::size_t kMaxAtlasBytes = 64 * 1024 * 1024;
constexpr int kMaxSourceDimension = 4096;

struct Metadata {
	std::uint32_t tile_size = kDefaultTileSize;
	std::vector<std::string> sprites;
	bool has_sprite_list = false;
};

std::string lowercase(std::string value)
{
	std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
		return static_cast<char>(std::tolower(c));
	});
	return value;
}

bool has_png_extension(const fs::path &path)
{
	return lowercase(path.extension().u8string()) == ".png";
}

bool read_file_bytes(const fs::path &path, std::size_t maximum, std::vector<std::uint8_t> &bytes, std::string &error)
{
	std::ifstream stream(path, std::ios::binary | std::ios::ate);
	if (!stream) {
		error = "Cannot open file: " + path.u8string();
		return false;
	}
	const std::streamoff length = stream.tellg();
	if (length < 0 || static_cast<unsigned long long>(length) > maximum) {
		error = "File is too large: " + path.u8string();
		return false;
	}
	bytes.resize(static_cast<std::size_t>(length));
	stream.seekg(0, std::ios::beg);
	if (!bytes.empty())
		stream.read(reinterpret_cast<char *>(bytes.data()), length);
	if (!stream) {
		error = "Cannot read file: " + path.u8string();
		return false;
	}
	return true;
}

void skip_space(const std::string &text, std::size_t &position)
{
	while (position < text.size() && std::isspace(static_cast<unsigned char>(text[position])))
		++position;
}

bool parse_json_string(const std::string &text, std::size_t &position, std::string &output, std::string &error)
{
	skip_space(text, position);
	if (position >= text.size() || text[position] != '"') {
		error = "set.json: expected a string in sprites";
		return false;
	}
	++position;
	output.clear();
	while (position < text.size()) {
		const char c = text[position++];
		if (c == '"')
			return true;
		if (static_cast<unsigned char>(c) < 0x20) {
			error = "set.json: control character in a sprite name";
			return false;
		}
		if (c != '\\') {
			output.push_back(c);
			continue;
		}
		if (position >= text.size()) {
			error = "set.json: unfinished string escape";
			return false;
		}
		const char escaped = text[position++];
		switch (escaped) {
		case '"': output.push_back('"'); break;
		case '\\': output.push_back('\\'); break;
		case '/': output.push_back('/'); break;
		case 'b': output.push_back('\b'); break;
		case 'f': output.push_back('\f'); break;
		case 'n': output.push_back('\n'); break;
		case 'r': output.push_back('\r'); break;
		case 't': output.push_back('\t'); break;
		default:
			error = "set.json: unsupported escape; use plain UTF-8 file names";
			return false;
		}
	}
	error = "set.json: unterminated sprite name";
	return false;
}

bool parse_metadata(const std::string &text, Metadata &metadata, std::string &error)
{
	const std::size_t tile_key = text.find("\"tile_size\"");
	if (tile_key != std::string::npos) {
		std::size_t position = text.find(':', tile_key + 11);
		if (position == std::string::npos) {
			error = "set.json: tile_size must be followed by ':'";
			return false;
		}
		++position;
		skip_space(text, position);
		unsigned long value = 0;
		bool has_digits = false;
		while (position < text.size() && std::isdigit(static_cast<unsigned char>(text[position]))) {
			has_digits = true;
			value = value * 10 + static_cast<unsigned long>(text[position++] - '0');
			if (value > kMaxTileSize) {
				error = "set.json: tile_size must be in the range 16..256";
				return false;
			}
		}
		if (!has_digits || value < 16) {
			error = "set.json: tile_size must be an integer in the range 16..256";
			return false;
		}
		metadata.tile_size = static_cast<std::uint32_t>(value);
	}

	const std::size_t sprites_key = text.find("\"sprites\"");
	if (sprites_key == std::string::npos)
		return true;
	std::size_t position = text.find('[', sprites_key + 9);
	if (position == std::string::npos) {
		error = "set.json: sprites must be an array of PNG file names";
		return false;
	}
	++position;
	metadata.has_sprite_list = true;
	skip_space(text, position);
	if (position < text.size() && text[position] == ']')
		return true;
	while (position < text.size()) {
		std::string name;
		if (!parse_json_string(text, position, name, error))
			return false;
		metadata.sprites.push_back(std::move(name));
		skip_space(text, position);
		if (position >= text.size()) {
			error = "set.json: unterminated sprites array";
			return false;
		}
		if (text[position] == ']')
			return true;
		if (text[position] != ',') {
			error = "set.json: expected ',' or ']' after a sprite name";
			return false;
		}
		++position;
	}
	error = "set.json: unterminated sprites array";
	return false;
}

bool safe_sprite_name(const std::string &name, std::string &error)
{
	const fs::path relative = fs::u8path(name);
	if (name.empty() || relative.is_absolute() || relative.has_parent_path() ||
	    name.find('/') != std::string::npos || name.find('\\') != std::string::npos ||
	    !has_png_extension(relative)) {
		error = "set.json: each sprite must be a plain .png file name inside the selected folder: " + name;
		return false;
	}
	return true;
}

std::uint8_t to_byte(float value)
{
	return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0f, 255.0f)));
}

void resample_sprite(const std::uint8_t *source, int source_width, int source_height, SpriteSet &set,
		     std::uint32_t sprite_index)
{
	const std::uint32_t column = sprite_index % set.layout.columns;
	const std::uint32_t row = sprite_index / set.layout.columns;
	const int content = static_cast<int>(set.tile_size) - 4; // Transparent two-pixel border on every side.
	const float scale = std::min(static_cast<float>(content) / source_width,
				     static_cast<float>(content) / source_height);
	const int target_width = std::max(1, static_cast<int>(std::lround(source_width * scale)));
	const int target_height = std::max(1, static_cast<int>(std::lround(source_height * scale)));
	const int offset_x = static_cast<int>(column * set.tile_size) + (static_cast<int>(set.tile_size) - target_width) / 2;
	const int offset_y = static_cast<int>(row * set.tile_size) + (static_cast<int>(set.tile_size) - target_height) / 2;

	for (int y = 0; y < target_height; ++y) {
		const float source_y = std::clamp((static_cast<float>(y) + 0.5f) * source_height / target_height - 0.5f,
						  0.0f, static_cast<float>(source_height - 1));
		const int y0 = static_cast<int>(source_y);
		const int y1 = std::min(y0 + 1, source_height - 1);
		const float fy = source_y - y0;
		for (int x = 0; x < target_width; ++x) {
			const float source_x = std::clamp((static_cast<float>(x) + 0.5f) * source_width / target_width - 0.5f,
							  0.0f, static_cast<float>(source_width - 1));
			const int x0 = static_cast<int>(source_x);
			const int x1 = std::min(x0 + 1, source_width - 1);
			const float fx = source_x - x0;
			const float weights[4] = {(1.0f - fx) * (1.0f - fy), fx * (1.0f - fy),
						  (1.0f - fx) * fy, fx * fy};
			const int xs[4] = {x0, x1, x0, x1};
			const int ys[4] = {y0, y0, y1, y1};
			float alpha = 0.0f;
			float weighted_alpha = 0.0f;
			float color[3] = {0.0f, 0.0f, 0.0f};
			for (int sample = 0; sample < 4; ++sample) {
				const std::uint8_t *pixel = source + (ys[sample] * source_width + xs[sample]) * 4;
				const float weight = weights[sample];
				const float a = pixel[3] * weight;
				alpha += a;
				weighted_alpha += a;
				for (int channel = 0; channel < 3; ++channel)
					color[channel] += pixel[channel] * a;
			}
			const std::size_t destination =
				(static_cast<std::size_t>(offset_y + y) * set.layout.width + offset_x + x) * 4;
			for (int channel = 0; channel < 3; ++channel)
				set.pixels[destination + channel] = to_byte(weighted_alpha > 0.0f ? color[channel] / weighted_alpha : 0.0f);
			set.pixels[destination + 3] = to_byte(alpha);
		}
	}
}

} // namespace

AtlasLayout calculate_atlas_layout(std::uint32_t sprite_count, std::uint32_t tile_size)
{
	if (sprite_count == 0 || tile_size == 0)
		return {0, 0, 0, 0};
	std::uint32_t columns = static_cast<std::uint32_t>(std::ceil(std::sqrt(static_cast<double>(sprite_count))));
	columns = std::max(columns, 1u);
	const std::uint32_t rows = (sprite_count + columns - 1) / columns;
	return {columns, rows, columns * tile_size, rows * tile_size};
}

SpriteSet create_snowflake_sprite_set()
{
	SpriteSet set;
	set.tile_size = kAtlasTileSize;
	set.sprite_count = kAtlasTileCount;
	set.layout = {kAtlasTileCount, 1, kAtlasWidth, kAtlasHeight};
	set.pixels = create_snowflake_atlas();
	return set;
}

SpriteSet create_spark_sprite_set()
{
	SpriteSet set;
	set.tile_size = kSparkAtlasTileSize;
	set.sprite_count = kSparkAtlasTileCount;
	set.layout = {kSparkAtlasTileCount, 1, kSparkAtlasWidth, kSparkAtlasHeight};
	set.pixels = create_spark_atlas();
	return set;
}

bool create_depth_blur_set(const SpriteSet &base, SpriteSet &output, std::uint32_t levels, std::string &error)
{
	error.clear();
	if (!base.valid() || levels < 1 || levels > 3) {
		error = "Invalid sprite set or blur level count";
		return false;
	}
	if (levels == 1) {
		output = base;
		return true;
	}
	const std::uint32_t total = base.sprite_count * levels;
	SpriteSet next;
	next.tile_size = base.tile_size;
	next.sprite_count = base.sprite_count;
	next.blur_levels = levels;
	next.layout = calculate_atlas_layout(total, next.tile_size);
	const std::size_t bytes = static_cast<std::size_t>(next.layout.width) * next.layout.height * 4;
	if (next.layout.width > kMaxAtlasDimension || next.layout.height > kMaxAtlasDimension || bytes > kMaxAtlasBytes) {
		error = "Depth-of-field variants exceed the atlas limit; use fewer sprites or a smaller tile_size";
		return false;
	}
	next.pixels.assign(bytes, 0);
	const std::uint32_t tile_size = base.tile_size;
	const std::size_t tile_bytes = static_cast<std::size_t>(tile_size) * tile_size * 4;
	std::vector<std::uint8_t> tile(tile_bytes);
	std::vector<float> horizontal(static_cast<std::size_t>(tile_size) * tile_size * 4);

	auto copy_tile = [](const SpriteSet &set, std::uint32_t source_index, std::uint32_t destination_index,
			    const std::vector<std::uint8_t> &source, SpriteSet &destination) {
		const std::uint32_t source_column = source_index % set.layout.columns;
		const std::uint32_t source_row = source_index / set.layout.columns;
		const std::uint32_t destination_column = destination_index % destination.layout.columns;
		const std::uint32_t destination_row = destination_index / destination.layout.columns;
		for (std::uint32_t y = 0; y < set.tile_size; ++y) {
			const std::size_t source_offset =
				(static_cast<std::size_t>(source_row * set.tile_size + y) * set.layout.width + source_column * set.tile_size) * 4;
			const std::size_t destination_offset =
				(static_cast<std::size_t>(destination_row * set.tile_size + y) * destination.layout.width +
				 destination_column * set.tile_size) * 4;
			std::copy_n(source.data() + source_offset, set.tile_size * 4, destination.pixels.data() + destination_offset);
		}
	};

	for (std::uint32_t sprite = 0; sprite < base.sprite_count; ++sprite) {
		const std::uint32_t destination_base = sprite * levels;
		copy_tile(base, sprite, destination_base, base.pixels, next);
		const std::uint32_t source_column = sprite % base.layout.columns;
		const std::uint32_t source_row = sprite / base.layout.columns;
		for (std::uint32_t y = 0; y < tile_size; ++y) {
			const std::size_t source_offset =
				(static_cast<std::size_t>(source_row * tile_size + y) * base.layout.width + source_column * tile_size) * 4;
			std::copy_n(base.pixels.data() + source_offset, tile_size * 4, tile.data() + static_cast<std::size_t>(y) * tile_size * 4);
		}

		for (std::uint32_t level = 1; level < levels; ++level) {
			const int radius = std::max(1, static_cast<int>(tile_size / 32) * static_cast<int>(level));
			const float sigma = std::max(0.75f, radius * 0.55f);
			std::vector<float> weights(radius * 2 + 1);
			float weight_sum = 0.0f;
			for (int offset = -radius; offset <= radius; ++offset) {
				const float weight = std::exp(-0.5f * offset * offset / (sigma * sigma));
				weights[offset + radius] = weight;
				weight_sum += weight;
			}
			for (float &weight : weights)
				weight /= weight_sum;

			for (std::uint32_t y = 0; y < tile_size; ++y) {
				for (std::uint32_t x = 0; x < tile_size; ++x) {
					for (int channel = 0; channel < 4; ++channel) {
						float value = 0.0f;
						for (int offset = -radius; offset <= radius; ++offset) {
							const int sample_x = std::clamp(static_cast<int>(x) + offset, 0, static_cast<int>(tile_size) - 1);
							value += tile[(static_cast<std::size_t>(y) * tile_size + sample_x) * 4 + channel] *
								 weights[offset + radius];
						}
						horizontal[(static_cast<std::size_t>(y) * tile_size + x) * 4 + channel] = value;
					}
				}
			}
			for (std::uint32_t y = 0; y < tile_size; ++y) {
				for (std::uint32_t x = 0; x < tile_size; ++x) {
					for (int channel = 0; channel < 4; ++channel) {
						float value = 0.0f;
						for (int offset = -radius; offset <= radius; ++offset) {
							const int sample_y = std::clamp(static_cast<int>(y) + offset, 0, static_cast<int>(tile_size) - 1);
							value += horizontal[(static_cast<std::size_t>(sample_y) * tile_size + x) * 4 + channel] *
								 weights[offset + radius];
						}
						tile[(static_cast<std::size_t>(y) * tile_size + x) * 4 + channel] = to_byte(value);
					}
				}
			}
			const std::uint32_t destination_index = destination_base + level;
			const std::uint32_t destination_column = destination_index % next.layout.columns;
			const std::uint32_t destination_row = destination_index / next.layout.columns;
			for (std::uint32_t y = 0; y < tile_size; ++y) {
				const std::size_t destination_offset =
					(static_cast<std::size_t>(destination_row * tile_size + y) * next.layout.width + destination_column * tile_size) * 4;
				std::copy_n(tile.data() + static_cast<std::size_t>(y) * tile_size * 4, tile_size * 4,
					    next.pixels.data() + destination_offset);
			}
		}
	}
	output = std::move(next);
	return true;
}

bool load_custom_sprite_set(const std::string &utf8_directory, SpriteSet &output, std::string &error)
{
	error.clear();
	if (utf8_directory.empty()) {
		error = "Select a folder containing PNG sprites";
		return false;
	}
	const fs::path directory = fs::u8path(utf8_directory);
	std::error_code filesystem_error;
	if (!fs::is_directory(directory, filesystem_error) || filesystem_error) {
		error = "Sprite folder does not exist or is not accessible: " + utf8_directory;
		return false;
	}

	Metadata metadata;
	const fs::path metadata_path = directory / "set.json";
	if (fs::exists(metadata_path, filesystem_error) && !filesystem_error) {
		std::vector<std::uint8_t> bytes;
		if (!read_file_bytes(metadata_path, kMaxMetadataBytes, bytes, error))
			return false;
		const std::string text(bytes.begin(), bytes.end());
		if (!parse_metadata(text, metadata, error))
			return false;
	}

	std::vector<std::string> names;
	if (metadata.has_sprite_list) {
		names = metadata.sprites;
		for (const std::string &name : names) {
			if (!safe_sprite_name(name, error))
				return false;
		}
	} else {
		for (fs::directory_iterator iterator(directory, fs::directory_options::skip_permission_denied, filesystem_error), end;
		     !filesystem_error && iterator != end; iterator.increment(filesystem_error)) {
			if (iterator->is_regular_file(filesystem_error) && !filesystem_error && has_png_extension(iterator->path()))
				names.push_back(iterator->path().filename().u8string());
		}
		if (filesystem_error) {
			error = "Cannot enumerate sprite folder: " + filesystem_error.message();
			return false;
		}
		std::sort(names.begin(), names.end(), [](const std::string &left, const std::string &right) {
			return lowercase(left) < lowercase(right);
		});
	}

	if (names.empty()) {
		error = "No PNG sprites were found in the selected folder";
		return false;
	}
	if (names.size() > kMaxSpriteCount) {
		std::ostringstream message;
		message << "Too many sprites: " << names.size() << ". The maximum is " << kMaxSpriteCount;
		error = message.str();
		return false;
	}

	SpriteSet next;
	next.tile_size = metadata.tile_size;
	next.sprite_count = static_cast<std::uint32_t>(names.size());
	next.layout = calculate_atlas_layout(next.sprite_count, next.tile_size);
	if (next.layout.width > kMaxAtlasDimension || next.layout.height > kMaxAtlasDimension) {
		error = "The generated atlas exceeds 4096 x 4096; reduce tile_size or sprite count";
		return false;
	}
	const std::size_t atlas_bytes = static_cast<std::size_t>(next.layout.width) * next.layout.height * 4;
	if (atlas_bytes > kMaxAtlasBytes) {
		error = "The generated atlas exceeds 64 MiB; reduce tile_size or sprite count";
		return false;
	}
	next.pixels.assign(atlas_bytes, 0);

	for (std::size_t index = 0; index < names.size(); ++index) {
		const fs::path path = directory / fs::u8path(names[index]);
		std::vector<std::uint8_t> encoded;
		if (!read_file_bytes(path, kMaxPngBytes, encoded, error))
			return false;
		int width = 0;
		int height = 0;
		int channels = 0;
		stbi_uc *decoded = stbi_load_from_memory(encoded.data(), static_cast<int>(encoded.size()), &width, &height, &channels, 4);
		if (!decoded) {
			error = "Cannot decode " + names[index] + ": " + stbi_failure_reason();
			return false;
		}
		if (width <= 0 || height <= 0 || width > kMaxSourceDimension || height > kMaxSourceDimension) {
			stbi_image_free(decoded);
			error = "Sprite dimensions must be in the range 1..4096 pixels: " + names[index];
			return false;
		}
		resample_sprite(decoded, width, height, next, static_cast<std::uint32_t>(index));
		stbi_image_free(decoded);
	}

	output = std::move(next);
	return true;
}

} // namespace particle_effects
