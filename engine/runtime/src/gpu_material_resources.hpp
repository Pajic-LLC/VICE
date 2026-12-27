#pragma once

#include "texture_pipeline.hpp"

#include <vice/runtime/gpu_material_table.hpp>
#include <vice/runtime/material_cache_telemetry.hpp>
#include <vice/runtime/virtual_texture_sampling.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace vice::runtime::detail {

class RuntimeMaterialLibrary;
struct RuntimeMaterialContentGeneration;

// Complete authored mip tails for a bounded initial working set. A candidate
// excluded here remains on the conventional material texture path.
struct RuntimeVirtualTextureBootstrapPlan {
    std::vector<world::ResourceId> textures;
    std::vector<world::ResourceId> conventional_fallbacks;
    std::vector<RuntimeVirtualTextureTileKey> requests;
    std::uint64_t requested_bytes = 0U;
    std::uint32_t maximum_extent = 0U;
};

[[nodiscard]] RuntimeVirtualTextureBootstrapPlan plan_runtime_virtual_texture_bootstrap(
    const CookedTextureCatalog& catalog,
    std::span<const world::ResourceId> candidates,
    std::uint64_t budget_bytes,
    std::uint32_t preferred_extent
);

struct RuntimeGpuMaterialResourceTableView {
    std::span<render::Texture* const> textures;
    std::span<render::Sampler* const> samplers;
};

class RuntimeGpuMaterialResourceTable final {
public:
    RuntimeGpuMaterialResourceTable() = default;
    ~RuntimeGpuMaterialResourceTable() = default;

    RuntimeGpuMaterialResourceTable(const RuntimeGpuMaterialResourceTable&) = delete;
    RuntimeGpuMaterialResourceTable& operator=(const RuntimeGpuMaterialResourceTable&) = delete;
    RuntimeGpuMaterialResourceTable(RuntimeGpuMaterialResourceTable&&) noexcept = default;
    RuntimeGpuMaterialResourceTable& operator=(RuntimeGpuMaterialResourceTable&&) noexcept = default;

    [[nodiscard]] bool initialize(
        render::Device& device,
        const RuntimeGpuMaterialTablePlan& plan,
        const RuntimeTextureLibrary& texture_library,
        std::string* diagnostics = nullptr
    );

    [[nodiscard]] bool initialize(
        render::Device& device,
        const RuntimeGpuMaterialTablePlan& plan,
        const RuntimeMaterialLibrary& material_library,
        std::string* diagnostics = nullptr
    );

    // Rebind only the conventional prefix after its residency generation changes.
    // Call between completed submissions, just like initialize. A changed
    // plan, content generation or device takes the full initialize path.
    [[nodiscard]] bool refresh(
        render::Device& device,
        const RuntimeGpuMaterialTablePlan& plan,
        const RuntimeMaterialLibrary& material_library,
        std::string* diagnostics = nullptr
    );

    [[nodiscard]] bool apply_virtual_texture_feedback(
        render::Device& device,
        const RuntimeGpuMaterialTablePlan& plan,
        const RuntimeMaterialLibrary& material_library,
        std::span<const RuntimeVirtualTextureTileKey> requests,
        std::string* diagnostics = nullptr
    );

    [[nodiscard]] RuntimeGpuMaterialResourceTableView view() const noexcept;
    [[nodiscard]] std::span<const RuntimeGpuMaterialRecord> material_records() const noexcept;
    [[nodiscard]] const RuntimeVirtualTextureSamplingPlan& virtual_sampling_plan() const noexcept;
    [[nodiscard]] RuntimeMaterialCacheTelemetry cache_telemetry() const noexcept { return cache_telemetry_; }

private:
    void clear() noexcept;
    void record_pool_update(const RuntimeVirtualTextureResidentPoolUpdateResult& update) noexcept;
    void record_retained_pool(const RuntimeVirtualTextureResidentPoolUpdateResult& update) noexcept;

    std::vector<render::Texture*> textures_;
    std::vector<std::unique_ptr<render::Sampler>> owned_samplers_;
    std::vector<render::Sampler*> samplers_;
    std::vector<RuntimeGpuMaterialRecord> material_records_;
    std::size_t conventional_texture_count_ = 0U;
    RuntimeGpuMaterialTablePlan conventional_plan_;
    std::shared_ptr<const RuntimeMaterialContentGeneration> content_generation_;
    const RuntimeMaterialLibrary* material_library_ = nullptr;
    bool conventional_refresh_available_ = false;
    std::vector<world::ResourceId> virtual_candidate_textures_;
    std::vector<RuntimeVirtualTextureTileKey> virtual_bootstrap_requests_;
    std::unique_ptr<RuntimeVirtualTextureResidentPool> virtual_resident_pool_;
    RuntimeVirtualTextureSamplingPlan virtual_sampling_plan_;
    std::unique_ptr<render::Texture> virtual_texture_descriptors_;
    std::unique_ptr<render::Texture> virtual_texture_pages_;
    RuntimeMaterialCacheTelemetry cache_telemetry_{};
};

} // namespace vice::runtime::detail
