#pragma once

#include <vice/presentation/assets.hpp>
#include <vice/runtime/scene.hpp>

#include <array>
#include <optional>
#include <span>

namespace vice::runtime {

// Ephemeral renderer-owned projection, not a World component or module ABI.
// A scope is a reviewed authored scene activation. No entity creation,
// physics/attachment mutation, resource fabrication, or save-state changes.
inline constexpr std::size_t max_presentation_proxies=32;
inline constexpr std::size_t max_proxy_mesh_variants=5; // primary + four reviewed replacements
inline constexpr std::size_t max_proxy_node_bindings=4;

enum class ProxyStatus : std::uint8_t { ok, invalid_scope, invalid_catalog, stale_reference, unavailable, invalid_request };
enum class ProxyPlacement : std::uint8_t { authored, free_pose, rigid_node };
enum class ProxyRenderStatus : std::uint8_t { hidden, listed, unavailable };
struct ProxyRef {
    std::uint64_t activation=0;
    std::uint32_t slot=0; // one-based; zero invalid
    std::uint64_t revision=0;
    friend bool operator==(const ProxyRef&,const ProxyRef&)=default;
};
struct ProxyNodeBinding {
    world::PersistentId root{};
    world::ResourceId rig{};
    std::uint32_t node=0;
    // Reviewed rigid local offset, not a skin weight or physical joint.
    presentation::Pose local_offset{};
};
struct ProxySpec {
    world::PersistentId entity{};
    std::array<world::ResourceId,max_proxy_mesh_variants-1> alternate_meshes{};
    std::size_t alternate_count=0;
    std::array<ProxyNodeBinding,max_proxy_node_bindings> node_bindings{};
    std::size_t node_count=0;
};
struct ProxyCommand {
    ProxyRef ref{};
    bool visible=false;
    std::uint32_t mesh_index=0;
    ProxyPlacement placement=ProxyPlacement::authored;
    world::SpatialState free_spatial{};
    world::AuthoredRotation free_rotation{};
    std::uint32_t binding_index=0;
};
struct ProxyRequestView {
    ProxyRef ref{};
    world::PersistentId entity{};
    bool requested_visible=false;
    std::uint32_t mesh_index=0;
    ProxyPlacement placement=ProxyPlacement::authored;
    bool authored_rig_part=false;
};

// Only the engine/cooked catalogue supplies this capability. The game must
// not substitute arbitrary data or treat a registered resource as cooked.
struct ProxyMeshCatalogueView {
    const void* context=nullptr;
    bool (*contains_authored_mesh)(const void*,world::ResourceId) noexcept=nullptr;
    [[nodiscard]] bool contains(world::ResourceId id) const noexcept {
        return id.valid()&&contains_authored_mesh&&contains_authored_mesh(context,id);
    }
};
[[nodiscard]] ProxyMeshCatalogueView presentation_proxy_catalogue(const CookedMeshCatalog&) noexcept;

// Engine-owned CURRENT final visual node observation, same frame as skinning
// and rigid parts. No game-supplied node matrix, no stale/physical-only fallback.
// This seam deliberately awaits the shared final visual sampler before native use.
struct FinalVisualNodeSample {
    std::uint64_t render_frame=0,presentation_revision=0;
    world::PersistentId root{};
    world::EntityId root_handle{};
    world::ResourceId rig{};
    std::uint32_t node=0;
    world::AnimationPlayer playback{};
    presentation::Pose root_space_visual_pose{};
    std::uint64_t visual_rotation_revision=0,articulated_pose_revision=0,articulated_ownership_revision=0;
};
struct FinalVisualNodeReader {
    const void* context=nullptr;
    std::optional<FinalVisualNodeSample> (*read)(const void*,const world::World&,
        world::PersistentId,std::uint32_t,std::uint64_t) noexcept=nullptr;
};

// Mesh-list readback only. Listed is not a GPU draw, occlusion, pixel,
// attachment physics, or visual asset qualification.
struct ProxyRenderReadback {
    ProxyRef ref{};
    world::PersistentId entity{};
    ProxyRenderStatus status=ProxyRenderStatus::unavailable;
    world::ResourceId mesh{};
    world::PersistentId visual_attachment_root{};
    std::uint32_t node=0;
    world::SpatialState spatial{};
    world::AuthoredTransform authored{};
    bool transform_override=false;
};
struct ProxyProjectionEntry {
    ProxyRenderReadback readback{};
    world::EntityId owner{};
    world::ResourceId original_mesh{};
    world::ResourceHandle original_handle{},selected_handle{};
    std::optional<world::SpatialState> source_spatial;
    std::optional<world::AuthoredTransform> source_transform;
    world::EntityId sampled_root{};
    std::optional<world::SpatialState> root_spatial;
    std::optional<world::AuthoredTransform> root_transform;
    std::optional<world::AnimationPlayer> root_playback;
    std::uint64_t root_visual_rotation_revision=0,root_articulated_pose_revision=0;
};
class PresentationProxyRegistry;
class ProxyProjection {
    friend class PresentationProxyRegistry;
    const world::World* world_=nullptr;
    const PresentationProxyRegistry* registry_=nullptr;
    std::uint64_t activation_=0,revision_=0,frame_=0,bank_revision_=0,ownership_revision_=0;
    std::array<ProxyProjectionEntry,max_presentation_proxies> entries_{};
    std::size_t count_=0;
public:
    [[nodiscard]] std::uint64_t activation() const noexcept {return activation_;}
    [[nodiscard]] std::uint64_t frame() const noexcept {return frame_;}
    [[nodiscard]] bool current(const world::World& world) const noexcept {
        return world_==&world&&activation_&&frame_&&revision_==world.presentation_revision()&&
            ownership_revision_==world.articulated_ownership_revision();
    }
    [[nodiscard]] std::span<const ProxyProjectionEntry> entries() const noexcept {
        return {entries_.data(),count_};
    }
};
struct ProxyProjectionResult {
    ProxyStatus status=ProxyStatus::invalid_scope;
    ProxyProjection projection{};
    [[nodiscard]] explicit operator bool() const noexcept {return status==ProxyStatus::ok;}
};

class PresentationProxyRegistry {
    struct MeshBinding {world::ResourceId id{};world::ResourceHandle handle{};};
    struct NodeBinding {
        ProxyNodeBinding spec{};
        world::EntityId root{};
        world::ResourceHandle rig{};
    };
    struct Entry {
        world::PersistentId id{};
        world::EntityId handle{};
        world::RegionId region{};
        std::optional<world::RigPart> rig_part;
        world::EntityId rig_root{};
        world::ResourceId rig_resource{};
        world::ResourceHandle rig_handle{};
        std::array<MeshBinding,max_proxy_mesh_variants> meshes{};
        std::size_t mesh_count=0;
        std::array<NodeBinding,max_proxy_node_bindings> nodes{};
        std::size_t node_count=0;
        std::uint64_t revision=1;
        ProxyCommand state{};
    };
    const world::World* world_=nullptr;
    std::uint64_t activation_=0,last_activation_=0,world_revision_=0,last_frame_=0,bank_revision_=0,applied_frame_=0;
    std::array<Entry,max_presentation_proxies> entries_{};
    std::size_t count_=0;

    [[nodiscard]] bool current(const world::World&,std::uint64_t) const noexcept;
    [[nodiscard]] const Entry* entry(ProxyRef) const noexcept;
public:
    // Atomic reviewed catalogue admission. Every proxy starts hidden; existing
    // registered entity/source handles captured; no implicit discovery.
    [[nodiscard]] ProxyStatus admit(const world::World&,std::uint64_t activation,
        std::span<const ProxySpec>,ProxyMeshCatalogueView) noexcept;
    void clear() noexcept;
    [[nodiscard]] std::optional<ProxyRequestView> request(world::PersistentId) const noexcept;
    // Atomic batch, e.g. two ears or swapping one authored garment for another.
    // Reject stale revisions and duplicate targets before any mutation.
    [[nodiscard]] ProxyStatus apply(const world::World&,std::uint64_t activation,
        std::span<const ProxyCommand>,ProxyMeshCatalogueView) noexcept;
    // Exactly one projection per monotonic renderer frame. Missing node pose
    // or temporarily inactive region hides that proxy, without a fallback pose.
    [[nodiscard]] ProxyProjectionResult project(const world::World&,std::uint64_t activation,
        std::uint64_t render_frame,ProxyMeshCatalogueView,FinalVisualNodeReader={}) noexcept;
    // A projection is consumed only through its same live registry. A later
    // command, projection, clear or activation invalidates it.
    [[nodiscard]] bool accepts_projection(const world::World&,const ProxyProjection&) const noexcept;
    [[nodiscard]] bool consume_projection(const world::World&,const ProxyProjection&) noexcept;
};

struct ProxyMeshListReceipt {
    std::uint64_t activation=0,render_frame=0;
    std::array<ProxyRenderReadback,max_presentation_proxies> entries{};
    std::size_t count=0;
};

// Apply the validated projection to the actual resident mesh list. Two-pass
// validation, no partial mutation, hidden/unavailable excluded from every
// downstream pass. Call once before resource residency, skinning and draw
// planning. Receipt is only actual mesh-list inclusion.
[[nodiscard]] bool apply_presentation_proxy_projection(const world::World&,
    PresentationProxyRegistry&,const ProxyProjection&,std::vector<RenderMeshInstance>&,ProxyMeshListReceipt&) noexcept;

} // namespace vice::runtime
