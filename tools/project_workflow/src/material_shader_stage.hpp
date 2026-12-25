#pragma once

#include <filesystem>
#include <system_error>

namespace vice::tools::detail {

// The compiler/converter captures are development diagnostics, not runtime
// shader resources. Keep them in the cooked cache (including useful nonempty
// captures) without shipping absolute build paths or empty log placeholders.
[[nodiscard]] inline bool is_shader_tool_capture(const std::filesystem::path& path) {
    return path.filename() == "dxc.log" || path.filename() == "metal-shaderconverter.log";
}

// The destination is in the fresh project build staging tree. Preserve the
// existing full shader package layout and every file except the exact two
// diagnostic captures written by shader_cooker. Do not mutate the cook cache.
[[nodiscard]] inline bool stage_material_shader_tree(
    const std::filesystem::path& cooked_root,
    const std::filesystem::path& staged_root,
    std::error_code& error
) {
    namespace fs = std::filesystem;
    fs::recursive_directory_iterator iterator{cooked_root, error};
    const fs::recursive_directory_iterator end;
    if (error) return false;

    fs::create_directories(staged_root, error);
    if (error) return false;

    while (iterator != end) {
        const auto& source = iterator->path();
        const auto destination = staged_root / source.lexically_relative(cooked_root);
        const auto status = iterator->symlink_status(error);
        if (error) return false;
        if (fs::is_directory(status)) {
            fs::create_directories(destination, error);
        } else if (fs::is_regular_file(status)) {
            if (!is_shader_tool_capture(source)) {
                const bool copied = fs::copy_file(
                    source, destination, fs::copy_options::overwrite_existing, error
                );
                if (!copied && !error) error = std::make_error_code(std::errc::io_error);
            }
        } else {
            // Cooker outputs are ordinary files/directories; never follow an
            // unexpected link or special file into a distributable package.
            error = std::make_error_code(std::errc::operation_not_supported);
        }
        if (error) return false;
        iterator.increment(error);
        if (error) return false;
    }
    return true;
}

} // namespace vice::tools::detail
