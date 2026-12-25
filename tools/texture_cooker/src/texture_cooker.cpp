#include <vice/tools/texture_cooker.hpp>

#include <vice/world/persistent_id.hpp>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 16384
#include <stb_image.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace vice::tools::texture_cooker {
namespace {

constexpr std::uint64_t fnv_offset_basis = 14'695'981'039'346'656'037ULL;
constexpr std::uint64_t fnv_prime = 1'099'511'628'211ULL;
constexpr std::uint32_t max_dimension = 16'384U;

[[nodiscard]] std::uint64_t hash_text(const std::string_view text) noexcept {
    std::uint64_t hash = fnv_offset_basis;
    for (const unsigned char value : text) {
        hash ^= value;
        hash *= fnv_prime;
    }
    return hash;
}

[[nodiscard]] std::uint64_t hash_image(
    std::uint64_t hash,
    const std::span<const std::byte> bytes
) noexcept {
    for (const std::byte value : bytes) {
        hash ^= std::to_integer<std::uint8_t>(value);
        hash *= fnv_prime;
    }
    return hash == 0U ? 1U : hash;
}

[[nodiscard]] std::string trim(std::string value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1U);
}

[[nodiscard]] bool safe_image_path(const std::filesystem::path& path) {
    const auto extension = path.extension();
    if (path.empty() || path.is_absolute() || path.has_root_name() || path.has_root_directory() ||
        (extension != ".ppm" && extension != ".png")) {
        return false;
    }
    for (const auto& part : path) {
        if (part == "." || part == "..") return false;
    }
    return true;
}

[[nodiscard]] ImageDecodeResult decode_png(const std::span<const std::byte> bytes) {
    if (bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        return {std::nullopt, "PNG source exceeds the decoder input limit."};
    }

    int width = 0;
    int height = 0;
    const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> rgba{
        stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()),
                              static_cast<int>(bytes.size()), &width, &height, nullptr, STBI_rgb_alpha),
        stbi_image_free,
    };
    if (!rgba) return {std::nullopt, "PNG source could not be decoded."};

    const auto pixels = std::as_bytes(std::span{
        rgba.get(), static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4U,
    });
    return {ImageData{static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height),
                      {pixels.begin(), pixels.end()}}, {}};
}

class PpmTokenizer final {
public:
    explicit PpmTokenizer(const std::span<const std::byte> bytes) : bytes_{bytes} {}

    [[nodiscard]] std::optional<std::string_view> token() {
        skip_space_and_comments();
        if (position_ >= bytes_.size()) return std::nullopt;
        const std::size_t start = position_;
        while (position_ < bytes_.size()) {
            const unsigned char value = std::to_integer<unsigned char>(bytes_[position_]);
            if (std::isspace(value) != 0 || value == '#') break;
            ++position_;
        }
        if (start == position_) return std::nullopt;
        return std::string_view{
            reinterpret_cast<const char*>(bytes_.data() + start),
            position_ - start,
        };
    }

    [[nodiscard]] bool consume_binary_separator() {
        if (position_ >= bytes_.size()) return false;
        const unsigned char first = std::to_integer<unsigned char>(bytes_[position_]);
        if (std::isspace(first) == 0) return false;
        ++position_;
        if (first == '\r' && position_ < bytes_.size() &&
            std::to_integer<unsigned char>(bytes_[position_]) == '\n') {
            ++position_;
        }
        return true;
    }

    [[nodiscard]] std::span<const std::byte> remainder() const noexcept {
        return bytes_.subspan(position_);
    }

private:
    void skip_space_and_comments() {
        for (;;) {
            while (position_ < bytes_.size() &&
                std::isspace(std::to_integer<unsigned char>(bytes_[position_])) != 0) {
                ++position_;
            }
            if (position_ >= bytes_.size() ||
                std::to_integer<unsigned char>(bytes_[position_]) != '#') {
                return;
            }
            while (position_ < bytes_.size()) {
                const unsigned char value = std::to_integer<unsigned char>(bytes_[position_++]);
                if (value == '\n') break;
            }
        }
    }

    std::span<const std::byte> bytes_;
    std::size_t position_ = 0U;
};

[[nodiscard]] bool parse_u32(const std::string_view token, std::uint32_t& value) noexcept {
    if (token.empty()) return false;
    const auto [end, error] = std::from_chars(token.data(), token.data() + token.size(), value);
    return error == std::errc{} && end == token.data() + token.size();
}

[[nodiscard]] bool valid_dimensions(
    const std::uint32_t width,
    const std::uint32_t height,
    std::size_t& rgb_bytes
) noexcept {
    if (width == 0U || height == 0U || width > max_dimension || height > max_dimension) {
        return false;
    }
    const std::uint64_t pixels = static_cast<std::uint64_t>(width) * height;
    if (pixels > std::numeric_limits<std::size_t>::max() / 3U) return false;
    rgb_bytes = static_cast<std::size_t>(pixels * 3U);
    return true;
}

[[nodiscard]] constexpr std::uint32_t next_mip_extent(const std::uint32_t extent) noexcept {
    return extent > 1U ? (extent + 1U) / 2U : 1U;
}

[[nodiscard]] double srgb_to_linear(const double value) noexcept {
    return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
}

[[nodiscard]] const std::array<double, 256U>& srgb_values() {
    static const auto values = [] {
        std::array<double, 256U> result{};
        for (std::size_t index = 0U; index < result.size(); ++index) {
            result[index] = srgb_to_linear(static_cast<double>(index) / 255.0);
        }
        return result;
    }();
    return values;
}

[[nodiscard]] std::byte encode_srgb(const double radiance) {
    static const auto boundaries = [] {
        std::array<double, 255U> result{};
        for (std::size_t index = 0U; index < result.size(); ++index) {
            result[index] = srgb_to_linear((static_cast<double>(index) + 0.5) / 255.0);
        }
        return result;
    }();
    return static_cast<std::byte>(
        std::upper_bound(boundaries.begin(), boundaries.end(), radiance) - boundaries.begin());
}

[[nodiscard]] bool valid_coverage_cutoff(float value) noexcept {
    return std::isfinite(value) && value > 0.0F && value < 1.0F;
}

[[nodiscard]] std::array<std::uint64_t, 256U> alpha_histogram(
    const std::span<const std::byte> rgba
) {
    std::array<std::uint64_t, 256U> counts{};
    for (std::size_t index = 3U; index < rgba.size(); index += 4U) {
        ++counts[std::to_integer<std::uint8_t>(rgba[index])];
    }
    return counts;
}

[[nodiscard]] double alpha_coverage(const std::span<const std::byte> rgba, unsigned cutoff) {
    const auto bins = alpha_histogram(rgba);
    std::uint64_t covered = 0U;
    for (unsigned alpha = cutoff; alpha < bins.size(); ++alpha) covered += bins[alpha];
    return static_cast<double>(covered) / static_cast<double>(rgba.size() / 4U);
}

void preserve_alpha_coverage(std::span<std::byte> rgba, unsigned cutoff, double coverage) {
    const auto bins = alpha_histogram(rgba);
    const double target = coverage * static_cast<double>(rgba.size() / 4U);
    // Quantized mips may jump across the requested coverage. Pick the nearest
    // representable count, using the scale closest to one on a tie.
    const double boundary = static_cast<double>(cutoff) - 0.5;
    double best_error = std::abs(target);
    double scale = std::min(1.0, boundary / 255.0);
    unsigned passing_alpha = 256U;
    std::uint64_t covered = 0U;
    for (unsigned alpha = 255U; alpha > 0U; --alpha) {
        covered += bins[alpha];
        const double minimum = boundary / alpha;
        const double maximum = alpha > 1U ? boundary / (alpha - 1U) : 255.0;
        const double candidate = std::clamp(1.0, minimum, maximum);
        const double error = std::abs(target - static_cast<double>(covered));
        if (error < best_error || (error == best_error &&
            std::abs(candidate - 1.0) < std::abs(scale - 1.0))) {
            best_error = error;
            scale = candidate;
            passing_alpha = alpha;
        }
    }
    std::array<std::byte, 256U> values{};
    for (unsigned alpha = 0U; alpha < values.size(); ++alpha) {
        const auto scaled = static_cast<unsigned>(std::min(255.0, std::round(alpha * scale)));
        values[alpha] = static_cast<std::byte>(alpha >= passing_alpha ?
            std::max(scaled, cutoff) : std::min(scaled, cutoff - 1U));
    }
    for (std::size_t index = 3U; index < rgba.size(); index += 4U) {
        rgba[index] = values[std::to_integer<std::uint8_t>(rgba[index])];
    }
}

[[nodiscard]] std::vector<std::byte> downsample_rgba8(
    const std::span<const std::byte> source,
    const std::uint32_t source_width,
    const std::uint32_t source_height,
    const bool srgb,
    const bool masked
) {
    const std::uint32_t width = next_mip_extent(source_width);
    const std::uint32_t height = next_mip_extent(source_height);
    std::vector<std::byte> output(static_cast<std::size_t>(width) * height * 4U);
    for (std::uint32_t y = 0U; y < height; ++y) {
        for (std::uint32_t x = 0U; x < width; ++x) {
            const auto& encoded = srgb_values();
            double sums[3]{};
            double unweighted[3]{};
            std::uint32_t alpha_sum = 0U;
            std::uint32_t sample_count = 0U;
            for (std::uint32_t dy = 0U; dy < 2U; ++dy) {
                const std::uint32_t source_y = y * 2U + dy;
                if (source_y >= source_height) continue;
                for (std::uint32_t dx = 0U; dx < 2U; ++dx) {
                    const std::uint32_t source_x = x * 2U + dx;
                    if (source_x >= source_width) continue;
                    const std::size_t source_pixel =
                        (static_cast<std::size_t>(source_y) * source_width + source_x) * 4U;
                    const auto alpha = std::to_integer<std::uint8_t>(source[source_pixel + 3U]);
                    alpha_sum += alpha;
                    for (std::size_t channel = 0U; channel < 3U; ++channel) {
                        const auto value = std::to_integer<std::uint8_t>(source[source_pixel + channel]);
                        const double decoded = srgb ? encoded[value] : value;
                        sums[channel] += decoded * (masked ? alpha : 1U);
                        unweighted[channel] += decoded;
                    }
                    ++sample_count;
                }
            }
            const std::size_t destination_pixel =
                (static_cast<std::size_t>(y) * width + x) * 4U;
            for (std::size_t channel = 0U; channel < 3U; ++channel) {
                const double filtered = masked && alpha_sum == 0U ? unweighted[channel] / sample_count :
                    sums[channel] / (masked ? alpha_sum : sample_count);
                output[destination_pixel + channel] =
                    srgb ? encode_srgb(filtered) : static_cast<std::byte>(std::round(filtered));
            }
            output[destination_pixel + 3U] =
                static_cast<std::byte>((alpha_sum + sample_count / 2U) / sample_count);
        }
    }
    return output;
}

[[nodiscard]] bool build_virtual_texture_payload(
    const ImageData& image,
    render::TextureAsset& asset,
    const std::optional<float> coverage_cutoff
) {
    asset.version = render::texture_asset_format_version_v2;
    asset.rgba8.clear();
    asset.mip_levels.clear();
    asset.virtual_tiles.clear();

    std::uint32_t width = image.width;
    std::uint32_t height = image.height;
    std::vector<std::byte> mip = image.rgba8;
    std::uint32_t mip_level = 0U;
    const bool srgb = asset.color_space == render::TextureColorSpace::srgb;
    const unsigned cutoff = coverage_cutoff ? static_cast<unsigned>(std::ceil(*coverage_cutoff * 255.0F)) : 0U;
    const double coverage = coverage_cutoff ? alpha_coverage(mip, cutoff) : 0.0;

    for (;;) {
        if (asset.rgba8.size() > std::numeric_limits<std::uint64_t>::max() - mip.size() ||
            asset.virtual_tiles.size() > std::numeric_limits<std::uint32_t>::max()) {
            return false;
        }
        const std::uint64_t payload_offset = static_cast<std::uint64_t>(asset.rgba8.size());
        const std::uint32_t first_tile = static_cast<std::uint32_t>(asset.virtual_tiles.size());
        const std::uint32_t columns = (width + render::virtual_texture_tile_extent - 1U) /
            render::virtual_texture_tile_extent;
        const std::uint32_t rows = (height + render::virtual_texture_tile_extent - 1U) /
            render::virtual_texture_tile_extent;
        const std::uint64_t tile_count_64 = static_cast<std::uint64_t>(columns) * rows;
        if (tile_count_64 > std::numeric_limits<std::uint32_t>::max() ||
            static_cast<std::uint64_t>(first_tile) + tile_count_64 >
                std::numeric_limits<std::uint32_t>::max()) {
            return false;
        }
        for (std::uint32_t tile_y = 0U; tile_y < rows; ++tile_y) {
            for (std::uint32_t tile_x = 0U; tile_x < columns; ++tile_x) {
                const std::uint32_t pixel_x = tile_x * render::virtual_texture_tile_extent;
                const std::uint32_t pixel_y = tile_y * render::virtual_texture_tile_extent;
                asset.virtual_tiles.push_back(render::VirtualTextureTile{
                    .mip_level = mip_level,
                    .tile_x = tile_x,
                    .tile_y = tile_y,
                    .width = std::min(render::virtual_texture_tile_extent, width - pixel_x),
                    .height = std::min(render::virtual_texture_tile_extent, height - pixel_y),
                });
            }
        }
        asset.mip_levels.push_back(render::TextureMipLevel{
            .width = width,
            .height = height,
            .payload_offset = payload_offset,
            .payload_size = static_cast<std::uint64_t>(mip.size()),
            .first_tile = first_tile,
            .tile_count = static_cast<std::uint32_t>(tile_count_64),
        });
        asset.rgba8.insert(asset.rgba8.end(), mip.begin(), mip.end());
        if (coverage_cutoff && mip_level != 0U) {
            preserve_alpha_coverage(std::span{asset.rgba8}.last(mip.size()), cutoff, coverage);
        }

        if (width == 1U && height == 1U) break;
        mip = downsample_rgba8(mip, width, height, srgb, coverage_cutoff.has_value());
        width = next_mip_extent(width);
        height = next_mip_extent(height);
        ++mip_level;
    }
    return true;
}

} // namespace

ParseResult parse_source_manifest(const std::string_view source_text) {
    ParseResult result;
    if (source_text.empty()) {
        result.diagnostics = "Texture source is empty.";
        return result;
    }

    TextureSource parsed;
    bool header_seen = false;
    bool id_seen = false;
    bool image_seen = false;
    bool color_space_seen = false;
    std::istringstream source{std::string{source_text}};
    std::string line;
    std::size_t line_number = 0U;

    const auto fail = [&](const std::string& message) {
        result.diagnostics = "Texture source line " + std::to_string(line_number) + ": " + message;
    };

    while (std::getline(source, line)) {
        ++line_number;
        if (const auto comment = line.find('#'); comment != std::string::npos) line.erase(comment);
        line = trim(std::move(line));
        if (line.empty()) continue;

        std::istringstream values{line};
        std::string keyword;
        values >> keyword;
        if (!header_seen) {
            std::uint32_t version = 0U;
            if (keyword != "vice-texture-source" || !(values >> version) ||
                version != texture_source_format_version) {
                fail("expected `vice-texture-source 1`.");
                return result;
            }
            std::string trailing;
            if (values >> trailing) {
                fail("source header has trailing data.");
                return result;
            }
            header_seen = true;
            continue;
        }

        if (keyword == "id") {
            std::string id_text;
            if (id_seen || !(values >> id_text)) {
                fail(id_seen ? "texture ID is duplicated." : "texture ID is missing.");
                return result;
            }
            const auto id = world::PersistentId::parse(id_text);
            if (!id.has_value() || id->is_nil()) {
                fail("texture ID is invalid.");
                return result;
            }
            std::copy(id->bytes().begin(), id->bytes().end(), parsed.stable_id.begin());
            id_seen = true;
        } else if (keyword == "image") {
            std::string image;
            if (image_seen || !(values >> std::quoted(image))) {
                fail(image_seen ? "image path is duplicated." : "image path is invalid.");
                return result;
            }
            parsed.image_source = std::filesystem::path{image}.lexically_normal();
            if (!safe_image_path(parsed.image_source)) {
                fail("image must be a project-relative .ppm or .png path without traversal.");
                return result;
            }
            image_seen = true;
        } else if (keyword == "color_space") {
            std::string value;
            if (color_space_seen || !(values >> value)) {
                fail(color_space_seen ? "color space is duplicated." : "color space is missing.");
                return result;
            }
            if (value == "srgb") parsed.color_space = render::TextureColorSpace::srgb;
            else if (value == "linear") parsed.color_space = render::TextureColorSpace::linear;
            else {
                fail("color space must be `srgb` or `linear`.");
                return result;
            }
            color_space_seen = true;
        } else if (keyword == "alpha_coverage") {
            float cutoff = 0.0F;
            if (parsed.alpha_coverage_cutoff || !(values >> cutoff) || !valid_coverage_cutoff(cutoff)) {
                fail("alpha_coverage expects a single cutoff strictly between 0 and 1.");
                return result;
            }
            parsed.alpha_coverage_cutoff = cutoff;
        } else {
            fail("unknown keyword `" + keyword + "`.");
            return result;
        }

        std::string trailing;
        if (values >> trailing) {
            fail("statement has trailing data.");
            return result;
        }
    }

    if (!header_seen || !id_seen || !image_seen || !color_space_seen) {
        result.diagnostics = "Texture source is missing one or more required fields.";
        return result;
    }
    parsed.manifest_fingerprint = hash_text(source_text);
    if (parsed.manifest_fingerprint == 0U) parsed.manifest_fingerprint = 1U;
    result.source = std::move(parsed);
    return result;
}

ImageDecodeResult decode_ppm(const std::span<const std::byte> bytes) {
    ImageDecodeResult result;
    PpmTokenizer tokenizer{bytes};
    const auto magic = tokenizer.token();
    const auto width_token = tokenizer.token();
    const auto height_token = tokenizer.token();
    const auto maximum_token = tokenizer.token();
    if (!magic.has_value() || !width_token.has_value() || !height_token.has_value() ||
        !maximum_token.has_value()) {
        result.diagnostics = "PPM header is incomplete.";
        return result;
    }

    std::uint32_t width = 0U;
    std::uint32_t height = 0U;
    std::uint32_t maximum = 0U;
    std::size_t rgb_bytes = 0U;
    if ((*magic != "P3" && *magic != "P6") || !parse_u32(*width_token, width) ||
        !parse_u32(*height_token, height) || !parse_u32(*maximum_token, maximum) ||
        maximum != 255U || !valid_dimensions(width, height, rgb_bytes)) {
        result.diagnostics = "PPM must be P3 or P6, use max value 255, and have valid dimensions.";
        return result;
    }

    ImageData image;
    image.width = width;
    image.height = height;
    image.rgba8.resize(static_cast<std::size_t>(width) * height * 4U);

    if (*magic == "P6") {
        if (!tokenizer.consume_binary_separator()) {
            result.diagnostics = "P6 PPM is missing the binary payload separator.";
            return result;
        }
        const auto payload = tokenizer.remainder();
        if (payload.size() != rgb_bytes) {
            result.diagnostics = "P6 PPM pixel payload size does not match its dimensions.";
            return result;
        }
        for (std::size_t pixel = 0U; pixel < static_cast<std::size_t>(width) * height; ++pixel) {
            image.rgba8[pixel * 4U + 0U] = payload[pixel * 3U + 0U];
            image.rgba8[pixel * 4U + 1U] = payload[pixel * 3U + 1U];
            image.rgba8[pixel * 4U + 2U] = payload[pixel * 3U + 2U];
            image.rgba8[pixel * 4U + 3U] = std::byte{255U};
        }
    } else {
        const std::size_t component_count = static_cast<std::size_t>(width) * height * 3U;
        for (std::size_t component = 0U; component < component_count; ++component) {
            const auto token = tokenizer.token();
            std::uint32_t value = 0U;
            if (!token.has_value() || !parse_u32(*token, value) || value > 255U) {
                result.diagnostics = "P3 PPM contains invalid or incomplete pixel data.";
                return result;
            }
            const std::size_t pixel = component / 3U;
            const std::size_t channel = component % 3U;
            image.rgba8[pixel * 4U + channel] = static_cast<std::byte>(value);
            if (channel == 2U) image.rgba8[pixel * 4U + 3U] = std::byte{255U};
        }
        if (tokenizer.token().has_value()) {
            result.diagnostics = "P3 PPM contains trailing pixel data.";
            return result;
        }
    }

    result.image = std::move(image);
    return result;
}

ImageDecodeResult decode_embedded_png(const std::span<const std::byte> bytes,
                                     const std::size_t pixel_budget) {
    constexpr std::array<unsigned char, 16> signature{137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82};
    if (bytes.size() < 33U || bytes.size() > 16U * 1024U * 1024U ||
        !std::equal(signature.begin(), signature.end(), bytes.begin(),
                    [](unsigned char a, std::byte b) { return a == std::to_integer<unsigned char>(b); }) ||
        std::to_integer<unsigned>(bytes[24]) != 8U) {
        return {std::nullopt, "Embedded rig maps require an 8-bit PNG (up to 16 MiB)."};
    }
    int width = 0, height = 0, channels = 0;
    if (!stbi_info_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()),
                               static_cast<int>(bytes.size()), &width, &height, &channels) ||
        width <= 0 || height <= 0 || width > 4096 || height > 4096 ||
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) > pixel_budget) {
        return {std::nullopt, "Embedded rig map dimensions or aggregate pixel budget exceeded."};
    }
    auto image = decode_png(bytes);
    if (image.image && (image.image->width != static_cast<std::uint32_t>(width) ||
                        image.image->height != static_cast<std::uint32_t>(height))) {
        return {std::nullopt, "Embedded PNG dimensions changed during decode."};
    }
    return image;
}

CookResult cook(
    const TextureSource& source,
    const std::span<const std::byte> image_bytes
) {
    CookResult result;
    if (!render::valid_texture_id(source.stable_id) || source.manifest_fingerprint == 0U ||
        !safe_image_path(source.image_source) || image_bytes.empty() ||
        (source.alpha_coverage_cutoff && !valid_coverage_cutoff(*source.alpha_coverage_cutoff))) {
        result.diagnostics = "Texture source is invalid.";
        return result;
    }
    const auto decoded = source.image_source.extension() == ".png" ? decode_png(image_bytes) : decode_ppm(image_bytes);
    if (!decoded.image.has_value()) {
        result.diagnostics = decoded.diagnostics;
        return result;
    }

    render::TextureAsset asset;
    asset.stable_id = source.stable_id;
    // Change the cook identity so older mips are invalidated when sources are rebuilt.
    constexpr std::string_view filter_revision = "linear-light-mips-v1";
    asset.source_fingerprint = hash_image(
        hash_image(source.manifest_fingerprint, std::as_bytes(std::span{filter_revision})), image_bytes);
    asset.width = decoded.image->width;
    asset.height = decoded.image->height;
    asset.color_space = source.color_space;
    if (!build_virtual_texture_payload(*decoded.image, asset, source.alpha_coverage_cutoff)) {
        result.diagnostics = "Texture mip/tile cooking exceeded the virtual texture layout contract.";
        return result;
    }
    const auto encoded = render::encode_texture_asset(asset);
    if (!encoded) {
        result.diagnostics = encoded.diagnostics;
        return result;
    }
    result.success = true;
    result.source_fingerprint = asset.source_fingerprint;
    result.bytes = encoded.bytes;
    return result;
}

bool write_asset(
    const std::filesystem::path& path,
    const std::span<const std::byte> bytes,
    std::string* const diagnostics
) {
    const auto fail = [&](std::string message) {
        if (diagnostics != nullptr) *diagnostics = std::move(message);
        return false;
    };
    if (path.empty() || bytes.empty()) return fail("Texture output path or payload is empty.");

    std::error_code error;
    if (!path.parent_path().empty()) {
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) return fail("Could not create texture output directory: " + error.message());
    }
    auto temporary = path;
    temporary += ".tmp";
    {
        std::ofstream output{temporary, std::ios::binary | std::ios::trunc};
        if (!output) return fail("Could not open temporary texture asset.");
        output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!output) {
            std::filesystem::remove(temporary, error);
            return fail("Could not write temporary texture asset.");
        }
    }
    error.clear();
    if (std::filesystem::exists(path, error)) {
        if (error) {
            std::filesystem::remove(temporary, error);
            return fail("Could not inspect existing texture asset: " + error.message());
        }
        std::filesystem::remove(path, error);
        if (error) {
            std::filesystem::remove(temporary, error);
            return fail("Could not replace texture asset: " + error.message());
        }
    }
    std::filesystem::rename(temporary, path, error);
    if (error) {
        std::filesystem::remove(temporary, error);
        return fail("Could not finalize texture asset: " + error.message());
    }
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

} // namespace vice::tools::texture_cooker
