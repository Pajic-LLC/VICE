#include <vice/render/rhi.hpp>
#include <vice/render/shader_asset.hpp>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <span>
#include <vector>

namespace {
bool check(const char* path, bool emits_feedback) {
    using namespace vice::render;
    constexpr std::uint32_t cases = 32768, row = 64;
    constexpr std::uint64_t bytes = std::uint64_t{cases} * row * sizeof(std::uint32_t);
    auto device = Device::create();
    if (!device) return false;
    auto shader = load_cooked_shader(*device, path);
    if (!shader || !shader.compute_thread_group_size) return false;
    auto pipeline = device->create_compute_pipeline({.compute_shader=shader.module.get(),
        .thread_group_size=*shader.compute_thread_group_size, .debug_name="virtual footprint oracle"});
    auto out = device->create_buffer({.size=bytes, .usage=BufferUsage::storage | BufferUsage::copy_source,
        .memory=MemoryLocation::gpu_only, .debug_name="VT parity results"});
    auto read = device->create_buffer({.size=bytes, .usage=BufferUsage::copy_destination,
        .memory=MemoryLocation::gpu_to_cpu, .debug_name="VT parity readback"});
    auto commands = device->create_command_list();
    if (!pipeline || !out || !read || !commands || !commands->set_compute_pipeline(*pipeline) ||
        !commands->set_compute_storage_buffer({.register_class=ShaderRegisterClass::unordered_access,
            .binding=0, .space=0, .array_element=0}, *out,
            {.offset=0, .size=bytes, .structure_stride=sizeof(std::uint32_t)}) ||
        !commands->dispatch({.group_count_x=cases/32u,.group_count_y=1,.group_count_z=1}) ||
        !commands->copy_buffer(*out, 0, *read, 0, bytes)) return false;
    const auto id = device->submit(std::move(commands));
    if (id == invalid_submission || !device->wait_for_submission(id)) return false;
    std::vector<std::uint32_t> values(cases * row);
    if (!read->read(0, std::as_writable_bytes(std::span{values}))) return false;
    unsigned coarse_cases = 0;
    for (unsigned i = 0; i < cases; ++i) {
        const auto* ref = values.data() + i * row;
        const auto* got = ref + row / 2;
        if (ref[6] != i || ref[7] == 0 || ref[7] > 8 || !std::equal(ref+4,ref+32,got+4)) {
            std::cerr << "mismatched physical texel addresses or residency demand: case " << i << '\n';
            return false;
        }
        coarse_cases += (got[4] | got[5]) != 0u;
        for (unsigned j = 0; j < 4; ++j) {
            const float a = std::bit_cast<float>(ref[j]), b = std::bit_cast<float>(got[j]);
            if (!std::isfinite(a) || !std::isfinite(b) || std::abs(a-b) > 3e-7F) {
                std::cerr << "mismatched filtered color: case " << i << '\n';
                return false;
            }
        }
    }
    return emits_feedback ? coarse_cases > cases / 4 : coarse_cases == 0;
}
}
int main(int argc,char** argv) {
    return argc == 3 && check(argv[1],true) && check(argv[2],false) ? 0 : 1;
}
