#pragma once
#include <vice/presentation/system.hpp>
#include <vice/runtime/module_api.hpp>
#include <vice/runtime/render_streaming.hpp>
namespace vice::runtime {
// A native renderer provides the actual cooked mesh catalogue and final
// visual System. No module may construct this host-side capability.
class PresentationProxySession final {
    ProxyMeshCatalogueView catalogue_{};
    presentation::System* system_=nullptr;
    PresentationProxyRegistry registry_{};
    ProxyMeshListReceipt receipt_{};
    const world::World* world_=nullptr;
    std::uint64_t activation_=0,world_revision_=0,frame_=0,render_ticks_=0;
    struct AuthoredPoolEntry {
        world::PersistentId id{};
        world::EntityId owner{};
        world::ResourceId mesh{};
        world::ResourceHandle mesh_handle{};
        std::optional<world::RigPart> rig_part;
    };
    const world::World* authored_world_=nullptr;
    std::array<AuthoredPoolEntry,max_presentation_proxies> authored_pool_{};
    std::array<world::PersistentId,max_presentation_proxies> active_pool_{};
    std::size_t authored_count_=0,active_count_=0;
    [[nodiscard]] bool authored_current(const world::World&,world::PersistentId)const;
    [[nodiscard]] bool active_current(const world::World&)const noexcept;
public:
    PresentationProxySession(ProxyMeshCatalogueView catalogue,presentation::System* system) noexcept:catalogue_(catalogue),system_(system){}
    // Existing authored opt-in tag only. No tag/schema created by admission.
    static const world::ComponentTypeDesc& authored_pool_schema();
    [[nodiscard]] bool active()const noexcept{return activation_!=0;}
    // Native owns this call before the first module callback. A module has no
    // capture callback and cannot nominate a tag it added during start.
    [[nodiscard]] bool capture_authored_pool(const world::World&) noexcept;
    void clear() noexcept;
    [[nodiscard]] module::Result admit(const world::World&,std::uint64_t,const module::PresentationProxySpec*,std::uint32_t) noexcept;
    [[nodiscard]] module::Result apply(const world::World&,std::uint64_t,const module::PresentationProxyCommand*,std::uint32_t) noexcept;
    [[nodiscard]] module::Result read(const world::World&,module::EntityId,module::PresentationProxySnapshot&) const noexcept;
    // Actual resident mesh list, exactly before skinning/geometry/shadows.
    [[nodiscard]] bool project(const world::World&,RuntimeRenderResidentScene&) noexcept;
};
class ScopedPresentationProxySession final {
    struct Binding{const world::World* world=nullptr;PresentationProxySession* session=nullptr;};
    inline static thread_local Binding* active_=nullptr;
    Binding binding_{};
    Binding* prior_=nullptr;
public:
    ScopedPresentationProxySession(const world::World& world,PresentationProxySession* session) noexcept
        :binding_{&world,session},prior_(active_){active_=&binding_;}
    ~ScopedPresentationProxySession(){active_=prior_;}
    ScopedPresentationProxySession(const ScopedPresentationProxySession&)=delete;
    ScopedPresentationProxySession& operator=(const ScopedPresentationProxySession&)=delete;
    [[nodiscard]] static PresentationProxySession* current(const world::World& world)noexcept{
        return active_&&active_->world==&world&&active_->session&&active_->session->active()?active_->session:nullptr;
    }
};
} // namespace vice::runtime
