#pragma once
#include <vice/render/authored_tangent_stream.hpp>
#include <fstream>

namespace vice::render::authored_tangent {
// Only a colocated regular, nonsymlink companion is admitted. No resource lookup
// by basename, no guessed stream, no unbounded file read.
[[nodiscard]] inline Result load(const MeshAsset& base, const std::filesystem::path& path) {
    std::error_code error;
    auto status = std::filesystem::symlink_status(path, error);
    if (status.type() == std::filesystem::file_type::not_found) return {};
    if (error || !std::filesystem::is_regular_file(status))
        return {std::nullopt, "Authored tangent companion is not a regular file."};
    if (!detail::dense_base(base)) return {std::nullopt,"Authored tangent companion requires a dense V5 static mesh."};
    const auto expected = header_bytes + base.vertices.size() * sizeof(VertexTangent);
    const auto size = std::filesystem::file_size(path, error);
    if (error || size != expected) return {std::nullopt,"Authored tangent companion has invalid byte extent."};
    std::ifstream input{path, std::ios::binary};
    std::vector<std::byte> bytes(expected);
    if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())) ||
        input.peek() != std::char_traits<char>::eof() || input.bad())
        return {std::nullopt,"Could not read exact authored tangent companion."};
    return decode(base, bytes);
}
}
