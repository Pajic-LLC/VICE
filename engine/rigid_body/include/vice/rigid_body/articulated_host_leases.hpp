#pragma once
// Isolated host ownership policy for the VICE opt-in articulation bridge.
// It does not call World, Domain, animation services, or an SDK. The eventual
// AuthoredSimulation host must produce current authoritative observations
// from those services, not let consumer modules assert these witnesses.
#include <vice/rigid_body/ragdoll_session.hpp>
#include <vice/world/entity.hpp>
#include <vice/world/resource.hpp>
#include <vice/world/spatial.hpp>
#include <algorithm>
#include <array>
#include <limits>
#include <optional>

namespace vice::rigid_body::articulated_host {
struct Identity {
    world::PersistentId actor{};
    world::EntityId generation{};
    world::ResourceId rig{};
    world::RegionId region{};
    simulation::DomainId domain{};
    CharacterId capsule{};
    friend bool operator==(const Identity&,const Identity&)=default;
    [[nodiscard]] bool valid()const noexcept {
        return !actor.is_nil()&&generation.valid()&&rig.valid()&&region.valid()&&domain&&capsule&&
            capsule.value!=std::numeric_limits<std::uint32_t>::max();
    }
};
struct Lease {
    Identity id{};
    std::uint64_t world_epoch=0,activation=0;
    friend bool operator==(const Lease&,const Lease&)=default;
};
enum class Phase {unowned,provisional,physical,return_verification,quarantined};
enum class Capsule {unknown,absent,present};
enum class Graph {unknown,absent,intact,partial};
struct Admission {
    Identity id{};
    std::uint64_t world_epoch=0,solver_tick=0;
    simulation::Fidelity fidelity=simulation::Fidelity::off;
    bool exact_live_world_and_rig=false,unattached=false,exclusive_motion_handoff=false;
    bool no_pending_jump=false,full_pose_and_authored_profile=false;
    Capsule capsule=Capsule::unknown;
    Graph temporary_graph=Graph::unknown;
};
struct NativeOutcome {
    ragdoll::Result result=ragdoll::Result::unavailable;
    ragdoll::Mode mode=ragdoll::Mode::quarantined;
    Capsule capsule=Capsule::unknown;
    Graph temporary_graph=Graph::unknown;
    // At least the host's last actual Coordinator::step_index(). No new
    // solver tick may be fabricated by a failed call or render-time sample.
    std::uint64_t observed_tick=0;
};
struct ReturnWitness {
    Identity id{};
    std::uint64_t world_epoch=0,observed_tick=0;
    simulation::Fidelity fidelity=simulation::Fidelity::off;
    Capsule capsule=Capsule::unknown;
    Graph temporary_graph=Graph::unknown;
    bool exact_live_world_and_rig=false,unattached=false;
    // Actual fresh support/contact readback after removal of owned bodies.
    // A successful set_character_position alone is NOT a grounded witness.
    bool fresh_contact_refresh=false,grounded_supported=false;
    bool controller_stationary_no_pending_jump=false,root_pose_published=false;
    bool recovery_animation_complete=false,physical_overlay_cleared=false;
    bool normal_motion_owner_prepared=false;
};
struct Budget {std::size_t sessions=4,per_region=2,parts_per_region=32;};
inline constexpr std::size_t capacity=8;

class LeaseTable {
public:
    explicit LeaseTable(std::uint64_t world_epoch,Budget budget={},std::uint64_t initial_activation=0) noexcept
        :epoch_(world_epoch),next_activation_(initial_activation),budget_(budget) {}
    LeaseTable(const LeaseTable&)=delete;
    LeaseTable& operator=(const LeaseTable&)=delete;
    LeaseTable(LeaseTable&&)=delete;
    LeaseTable& operator=(LeaseTable&&)=delete;
    // Host checks the authored/domain allocator, including *reserved absent*
    // capsule IDs, before offering a graph. New temporary IDs must be
    // allocated monotonically by that domain/world-epoch owner. This table
    // additionally prevents conflicting live reservations across all leases.
    template<class IdAvailability>
    [[nodiscard]] std::optional<Lease> reserve(const Admission& w,const ragdoll::Profile& p,IdAvailability&& available) {
        if(!epoch_||w.world_epoch!=epoch_||!w.id.valid()||w.fidelity!=simulation::Fidelity::full||
           !w.exact_live_world_and_rig||!w.unattached||!w.exclusive_motion_handoff||!w.no_pending_jump||
           !w.full_pose_and_authored_profile||w.capsule!=Capsule::present||w.temporary_graph!=Graph::absent||
           !valid_budget()||!valid_ids(p)||active_count()>=budget_.sessions||
           next_activation_==std::numeric_limits<std::uint64_t>::max())return std::nullopt;
        std::size_t regional=0,parts=0;
        for(const auto& slot:slots_){
            if(slot.phase==Phase::unowned)continue;
            if(slot.token.id.actor==w.id.actor||slot.token.id.generation==w.id.generation||
               (slot.token.id.domain==w.id.domain&&slot.token.id.capsule==w.id.capsule)||
               // Domain and region mapping must not drift while reserved.
               ((slot.token.id.domain==w.id.domain)!=(slot.token.id.region==w.id.region))||
               conflicts(p,slot.profile))return std::nullopt;
            if(slot.token.id.region==w.id.region){++regional;parts+=slot.profile.count;}
        }
        if(regional>=budget_.per_region||parts+p.count>budget_.parts_per_region||!available(w.id,p))return std::nullopt;
        auto& slot=*std::find_if(slots_.begin(),slots_.end(),[](const Slot& x){return x.phase==Phase::unowned;});
        slot.token={w.id,epoch_,++next_activation_};slot.profile=p;
        slot.phase=Phase::provisional;slot.last_tick=w.solver_tick;return slot.token;
    }
    [[nodiscard]] Phase phase(const Lease& token)const noexcept{
        const auto* s=get(token);return s?s->phase:Phase::unowned;
    }
    [[nodiscard]] std::size_t active_count()const noexcept{
        return static_cast<std::size_t>(std::count_if(slots_.begin(),slots_.end(),[](const Slot& s){return s.phase!=Phase::unowned;}));
    }
    [[nodiscard]] bool may_move_or_attach(world::PersistentId actor)const noexcept{
        if(!epoch_||actor.is_nil())return false;
        return std::none_of(slots_.begin(),slots_.end(),[&](const Slot& s){return s.phase!=Phase::unowned&&s.token.id.actor==actor;});
    }
    [[nodiscard]] bool may_allocate_capsule(world::RegionId region,simulation::DomainId domain,CharacterId capsule)const noexcept{
        if(!epoch_||!region.valid()||!domain||!capsule||capsule.value==std::numeric_limits<std::uint32_t>::max())return false;
        return std::none_of(slots_.begin(),slots_.end(),[&](const Slot& s){
            return s.phase!=Phase::unowned&&
                ((s.token.id.domain==domain&&s.token.id.capsule==capsule)||
                ((s.token.id.domain==domain)!=(s.token.id.region==region)));
        });
    }
    [[nodiscard]] bool may_change_region(world::RegionId region)const noexcept{
        if(!epoch_||!region.valid())return false;
        return std::none_of(slots_.begin(),slots_.end(),[&](const Slot& s){return s.phase!=Phase::unowned&&s.token.id.region==region;});
    }
    [[nodiscard]] bool may_checkpoint_or_live_reset()const noexcept{return epoch_&&active_count()==0;}
    // The owner reports raw result AND independently rereads capsule and
    // owned graph. A boolean "suspended" cannot substitute for that readback.
    [[nodiscard]] bool release_untransferred(const Lease& token,const NativeOutcome& w,
        bool world_unreserved,bool bridge_unreserved) noexcept {
        auto* s=get(token);
        if(!s||s->phase!=Phase::provisional||w.observed_tick!=s->last_tick||
           w.result==ragdoll::Result::applied||w.result==ragdoll::Result::quarantined||
           w.mode!=ragdoll::Mode::idle||w.capsule!=Capsule::present||w.temporary_graph!=Graph::absent||
           !world_unreserved||!bridge_unreserved)return false;
        *s={};return true;
    }
    [[nodiscard]] Phase observe_begin(const Lease& token,const NativeOutcome& w) noexcept{
        auto* s=get(token);if(!s)return Phase::unowned;if(s->phase!=Phase::provisional)return s->phase;
        if(w.observed_tick!=s->last_tick)return quarantine(*s);
        if(w.result==ragdoll::Result::applied&&w.mode==ragdoll::Mode::physical&&
           w.capsule==Capsule::absent&&w.temporary_graph==Graph::intact){
            s->phase=Phase::physical;return s->phase;
        }
        if(w.result!=ragdoll::Result::applied&&w.result!=ragdoll::Result::quarantined&&w.mode==ragdoll::Mode::idle&&
           w.capsule==Capsule::present&&w.temporary_graph==Graph::absent){
            // Even rollback is a motion-owner transition with fresh support
            // and animation readback before normal ownership is restored.
            s->snapshot.reset();s->phase=Phase::return_verification;return s->phase;
        }
        return quarantine(*s);
    }
    // Call exactly once per actual successful fixed step. The host supplies
    // the snapshot read DIRECTLY from DomainSession after its post_step()
    // passes. No render-driven increment or fabricated snapshot is permitted.
    [[nodiscard]] bool record_physical_tick(const Lease& token,std::uint64_t coordinator_step,
        const ragdoll::Snapshot& snapshot)noexcept{
        auto* s=get(token);if(!s||s->phase!=Phase::physical)return false;
        if(coordinator_step<=s->last_tick)return false; // stale or duplicate, no overwrite
        if(coordinator_step-s->last_tick!=1||snapshot.state!=ragdoll::Mode::physical||
           snapshot.solver_tick!=coordinator_step||snapshot.character!=token.id.capsule||
           snapshot.activation!=token.activation||snapshot.count!=s->profile.count){
            (void)quarantine(*s);return false;
        }
        for(std::size_t i=0;i<snapshot.count;++i){
            if(snapshot.joints[i].node!=s->profile.parts[i].node||
               !ragdoll::detail::valid(snapshot.joints[i].domain_pose)){
                (void)quarantine(*s);return false;
            }
        }
        s->last_tick=coordinator_step;s->snapshot=snapshot;return true;
    }
    // A renderer adapter may read this exact retained, complete batch; it
    // cannot substitute a different caller-provided snapshot of the same tick.
    [[nodiscard]] std::optional<ragdoll::Snapshot> current_snapshot(const Lease& token)const noexcept{
        const auto* s=get(token);
        return s&&s->phase==Phase::physical?s->snapshot:std::nullopt;
    }
    // Low-level recovery can return unavailable *after* deleting the graph
    // and entering idle when support refresh failed. Hold verification
    // ownership even then. If provisional capsule rollback itself failed,
    // a partial graph+present capsule is quarantine, not resumed movement.
    [[nodiscard]] Phase observe_recovery(const Lease& token,const NativeOutcome& w)noexcept{
        auto* s=get(token);if(!s)return Phase::unowned;if(s->phase!=Phase::physical)return s->phase;
        if(w.observed_tick!=s->last_tick)return quarantine(*s);
        if(w.mode==ragdoll::Mode::physical&&w.capsule==Capsule::absent&&w.temporary_graph==Graph::intact&&
           w.result!=ragdoll::Result::applied&&w.result!=ragdoll::Result::quarantined)return s->phase;
        if(w.mode==ragdoll::Mode::idle&&w.capsule==Capsule::present&&w.temporary_graph==Graph::absent&&
           (w.result==ragdoll::Result::applied||w.result==ragdoll::Result::unavailable)){
            s->snapshot.reset();s->phase=Phase::return_verification;return s->phase;
        }
        return quarantine(*s);
    }
    // No ambient motion on idle alone, on stale support, or on a different
    // actor/rig/generation. A later genuine refresh may repair unavailable.
    [[nodiscard]] bool finish_return(const Lease& token,const ReturnWitness& w)noexcept{
        auto* s=get(token);
        if(!s||s->phase!=Phase::return_verification||w.world_epoch!=epoch_||w.id!=token.id||
           w.observed_tick<s->last_tick||w.fidelity!=simulation::Fidelity::full||
           w.capsule!=Capsule::present||w.temporary_graph!=Graph::absent||
           !w.exact_live_world_and_rig||!w.unattached||!w.fresh_contact_refresh||!w.grounded_supported||
           !w.controller_stationary_no_pending_jump||!w.root_pose_published||!w.recovery_animation_complete||
           !w.physical_overlay_cleared||!w.normal_motion_owner_prepared)return false;
        *s={};return true;
    }
    [[nodiscard]] bool hold_quarantine(const Lease& token) noexcept{
        auto* s=get(token);if(!s)return false;(void)quarantine(*s);return true;
    }
    // Terminal unload is a separate lifetime operation, not a recovery or
    // authorization to play this same actor. Call only after the whole
    // owning World/domain lifetime has actually ended.
    [[nodiscard]] bool terminal_world_discarded(std::uint64_t destroyed_epoch,bool domain_objects_gone)noexcept{
        if(!domain_objects_gone||!epoch_||epoch_!=destroyed_epoch)return false;
        slots_={};epoch_=0;return true;
    }
private:
    struct Slot {Lease token{};ragdoll::Profile profile{};Phase phase=Phase::unowned;std::uint64_t last_tick=0;std::optional<ragdoll::Snapshot> snapshot;};
    std::array<Slot,capacity> slots_{};
    std::uint64_t epoch_=0,next_activation_=0;
    Budget budget_{};
    [[nodiscard]] bool valid_budget()const noexcept{
        return budget_.sessions>0&&budget_.sessions<=capacity&&budget_.per_region>0&&
            budget_.per_region<=budget_.sessions&&budget_.parts_per_region>=2&&
            budget_.parts_per_region<=budget_.per_region*ragdoll::max_parts;
    }
    [[nodiscard]] static bool valid_ids(const ragdoll::Profile& p)noexcept{
        // The domain primitive also validates geometry and anchor frames;
        // this gate protects IDs before any call into it.
        return ragdoll::detail::valid(p);
    }
    [[nodiscard]] static bool conflicts(const ragdoll::Profile& a,const ragdoll::Profile& b)noexcept{
        if(a.standing_probe==b.standing_probe)return true;
        for(std::size_t i=0;i<a.count;++i){
            if(a.parts[i].shape==b.standing_probe)return true;
            for(std::size_t j=0;j<b.count;++j){
                if(b.parts[j].shape==a.standing_probe||a.parts[i].shape==b.parts[j].shape||a.parts[i].body==b.parts[j].body||
                    (i&&j&&a.links[i-1].id==b.links[j-1].id))return true;
            }
        }
        return false;
    }
    [[nodiscard]] Slot* get(const Lease& token)noexcept{
        if(!epoch_||token.world_epoch!=epoch_||!token.activation)return nullptr;
        auto it=std::find_if(slots_.begin(),slots_.end(),[&](const Slot& x){return x.phase!=Phase::unowned&&x.token==token;});
        return it==slots_.end()?nullptr:&*it;
    }
    [[nodiscard]] const Slot* get(const Lease& token)const noexcept{
        if(!epoch_||token.world_epoch!=epoch_||!token.activation)return nullptr;
        auto it=std::find_if(slots_.begin(),slots_.end(),[&](const Slot& x){return x.phase!=Phase::unowned&&x.token==token;});
        return it==slots_.end()?nullptr:&*it;
    }
    static Phase quarantine(Slot& s)noexcept{s.snapshot.reset();s.phase=Phase::quarantined;return s.phase;}
};
} // namespace vice::rigid_body::articulated_host
