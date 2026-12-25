#include "../../tools/project_workflow/src/material_shader_stage.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <string>
#include <string_view>

namespace {
namespace fs = std::filesystem;

void require(const bool condition, const std::string_view message) {
    if (condition) return;
    std::cerr << "project material shader stage test failed: " << message << '\n';
    std::exit(1);
}

void write_file(const fs::path& path, const std::string_view content) {
    fs::create_directories(path.parent_path());
    std::ofstream output{path, std::ios::binary | std::ios::trunc};
    require(static_cast<bool>(output), "open fixture");
    output.write(content.data(), static_cast<std::streamsize>(content.size()));
    require(static_cast<bool>(output), "write fixture");
}

[[nodiscard]] std::string read_file(const fs::path& path) {
    std::ifstream input{path, std::ios::binary};
    require(static_cast<bool>(input), "read fixture");
    return {std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{}};
}

using Inventory = std::map<fs::path, std::string>;

[[nodiscard]] Inventory inventory(const fs::path& root) {
    Inventory result;
    for (const auto& entry : fs::recursive_directory_iterator{root}) {
        if (!entry.is_regular_file()) continue;
        result.emplace(entry.path().lexically_relative(root), read_file(entry.path()));
    }
    return result;
}

} // namespace

int main() {
    using vice::tools::detail::stage_material_shader_tree;
    std::error_code error;
    const auto root = fs::temp_directory_path(error) / (
        "vice_material_shader_stage_" + std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count()));
    require(!error, "temporary parent");
    require(fs::create_directory(root, error) && !error, "fresh temporary fixture root");

    const auto cooked = root / "cooked" / "materials" / "demo.shaders";
    const auto staged = root / "staged" / "content" / "materials" / "demo.shaders";
    Inventory expected;
    const std::string binary{"A\0B\xff", 4};
    for (const auto* stage : {"vertex", "fragment", "depth/vertex", "depth/fragment"}) {
        const fs::path prefix{stage};
        // All platform/runtime and authoring reflection artifacts survive
        // with unchanged relative paths and bytes, including binary NUL.
        expected.emplace(prefix / "shader.dxil", binary);
        expected.emplace(prefix / "shader.metallib", binary + "metal");
        expected.emplace(prefix / "shader.vice.json", "{\"schema\":1}");
        expected.emplace(prefix / "shader.dxc.txt", "reflection assembly");
        expected.emplace(prefix / "shader.metal.json", "{\"reflection\":true}");
        expected.emplace(prefix / "shader.metal.rootsig.json", "{\"root\":true}");
        write_file(cooked / prefix / "dxc.log", "");
        write_file(cooked / prefix / "metal-shaderconverter.log",
            prefix == "fragment" ? "meaningful converter diagnostic" : "");
    }

    // Do not blanket-filter other empty files, .log extensions, names with
    // additional suffixes, or subdirectories containing shader resources.
    expected.emplace("other.log", "unrelated file");
    expected.emplace("dxc.log.keep", "not the exact capture filename");
    expected.emplace("empty-other.bin", "");
    expected.emplace(fs::path{"metal-shaderconverter.log"} / "shader.vice.json", "directory");
    for (const auto& [relative, contents] : expected) write_file(cooked / relative, contents);

    const auto before = inventory(cooked);
    require(before.size() == expected.size() + 8U, "eight actual capture fixtures");
    require(stage_material_shader_tree(cooked, staged, error) && !error, "copy material shader package");
    require(inventory(staged) == expected, "only exact compiler/converter capture leaves excluded");
    require(inventory(cooked) == before, "all original cache artifacts and diagnostics unchanged");

    const auto missing = root / "missing";
    require(!stage_material_shader_tree(missing, root / "missing-output", error) && error,
        "missing cooked shader directory fails");
    error.clear();

    // If this host permits symlinks, confirm an unexpected linked leaf never
    // exposes an unrelated source file through package staging.
    const auto unlinked = root / "unlinked";
    write_file(unlinked, "outside source tree");
    fs::create_symlink(unlinked, cooked / "unexpected.link", error);
    if (!error) {
        require(!stage_material_shader_tree(cooked, root / "link-output", error) && error,
            "unsupported linked content fails closed");
        require(!fs::exists(root / "link-output" / "unexpected.link"), "linked content not staged");
    }
    error.clear();
    fs::remove_all(root, error);
    require(!error, "fixture-only cleanup");
    return 0;
}
