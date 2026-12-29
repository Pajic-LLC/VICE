#pragma once
#include <vice/runtime/runtime.hpp>
#include <vice/presentation/system.hpp>
#include <vice/rigid_body/authored_simulation.hpp>
#include <array>
#include <algorithm>
#include <cmath>

namespace vice::runtime::articulation_module {
namespace rd=rigid_body::ragdoll;
using R=module::Result;
using P=module::PuppetState;
inline world::PersistentId actor_id(module::EntityId id) noexcept {
    world::PersistentId::Bytes bytes{};std::copy_n(id.bytes,bytes.size(),bytes.begin());return world::PersistentId{bytes};
}
inline math::Vec3 v(module::Vector3 a) noexcept {return {a.x,a.y,a.z};}
inline math::Quat q(module::Quaternion a) noexcept {return {a.x,a.y,a.z,a.w};}
// No module-controlled solver ids or materials; registered primitive shapes use the
// domain's normal default material/density. Numbers below are placeholders only for
// existing shape/topology validation. AuthoredSimulation allocates ALL real IDs.
inline std::optional<rd::Profile> decode(const module::PuppetProfile& a,const module::PuppetPhysicalSprings* drive=nullptr) noexcept {
    if(a.size!=sizeof(a)||a.count<2||a.count>rd::max_parts||a.support_mask>65535||actor_id(a.rig).is_nil())return {};
    if(drive){
        if(drive->size!=sizeof(*drive)||!drive->link_mask||drive->link_mask>>(a.count-1U))return {};
        for(unsigned i=0;i<15;++i) if(!(drive->link_mask&(1U<<i))&&
            (drive->links[i].stiffness_nm_per_rad!=0||drive->links[i].damping_nm_s_per_rad!=0))return {};
    }
    rd::Profile p; p.authored=true; p.count=static_cast<std::uint8_t>(a.count); p.rig_node_count=a.rig_nodes;p.standing_probe={99};
    p.quiet_ticks=a.quiet_ticks;p.settle_linear=a.settle_linear;p.settle_angular=a.settle_angular;
    p.max_recover_planar_distance=a.max_return_planar;p.max_recover_vertical_distance=a.max_return_vertical;
    p.recover_ground_probe=a.ground_probe;p.placement_slop=a.slop;
    auto& b=p.active_balance.emplace(); b.support_parts=static_cast<std::uint16_t>(a.support_mask);
    b.local_up=v(a.local_up);b.local_forward=v(a.local_forward);b.support_radius=a.support_radius;b.fall_radius=a.fall_radius;
    b.upright_min_dot=a.upright_min_dot;b.fall_min_dot=a.fall_min_dot;b.prediction_seconds=a.prediction_seconds;
    b.brace_strength=a.brace_strength;b.no_support_grace_ticks=a.no_support_grace_ticks;b.continuous_recovery_ticks=a.recovery_ticks;
    for(unsigned i=0;i<a.count;++i) {
        const auto& s=a.parts[i];auto& d=p.parts[i];d.body={i+1U};d.shape={i+1U};d.node=s.node;
        d.body_to_node={v(s.com_to_node),q(s.com_to_node_rotation)};d.friction=s.friction;d.restitution=s.restitution;
        switch(s.shape){
        case module::PuppetShape::box:d.authored_shape=rigid_body::BoxShapeDesc{v(s.dimensions)};break;
        case module::PuppetShape::sphere:if(s.dimensions.y!=0||s.dimensions.z!=0)return {};d.authored_shape=rigid_body::SphereShapeDesc{s.dimensions.x};break;
        case module::PuppetShape::capsule:if(s.dimensions.z!=0)return {};d.authored_shape=rigid_body::CapsuleShapeDesc{s.dimensions.x,s.dimensions.y};break;
        default:return {};
        }
        if(!i)continue;
        const auto& x=a.links[i-1];auto& l=p.links[i-1];auto& m=b.links[i-1];
        if(x.child!=i||x.parent>=i)return {};
        l.parent=static_cast<std::uint8_t>(x.parent);l.child=static_cast<std::uint8_t>(i);l.id={i};
        for(unsigned j=0;j<2;++j) l.local_frames[j]={v(x.frames[j].anchor),v(x.frames[j].axis),v(x.frames[j].normal)};
        l.swing_half_angle=x.swing;l.twist_min=x.twist_min;l.twist_max=x.twist_max;
        m={v(x.neutral),v(x.forward_response),v(x.side_response),v(x.brace),x.frequency_hz,x.damping_ratio,x.swing_torque,x.twist_torque,{}};
        if(drive && (drive->link_mask&(1U<<(i-1)))) {
            const auto& s=drive->links[i-1];
            m.physical_spring=rigid_body::AngularDriveSpring{s.stiffness_nm_per_rad,s.damping_nm_s_per_rad};
        }
    }
    return rd::detail::valid(p)?std::optional{p}:std::nullopt;
}
inline R result(rd::Result x) noexcept {
    switch(x){
    case rd::Result::applied:return R::success;
    case rd::Result::invalid:return R::invalid_argument;
    case rd::Result::not_settled:case rd::Result::no_support:return R::not_grounded;
    case rd::Result::busy:case rd::Result::collision:case rd::Result::peer_blocked:return R::blocked;
    case rd::Result::quarantined:return R::reset_required;
    default:return R::unavailable;
    }
}
struct Registered {
    const world::World* world=nullptr; const rigid_body::AuthoredSimulation* physics=nullptr;
    std::uint64_t epoch=0,activation=0;world::PersistentId actor{};world::EntityId entity{};
    world::AnimationPlayer target{};rd::Profile profile{};
    std::optional<world::GlobalPosition> verifying_candidate;
    std::optional<module::PuppetReturnCatalog> alignment_catalog;
    std::optional<std::uint32_t> alignment_slot;
    std::optional<world::GlobalPosition> alignment_candidate;
};
class Registry final {
public:
    R bind(GameContext& c,world::PersistentId actor,const module::PuppetProfile& wire,const module::PuppetPhysicalSprings* spring=nullptr){
        if(!c.physics||!c.presentation||!c.presentation->bound_to(c.world))return R::unavailable;
        if(!c.physics->articulation_epoch()||actor.is_nil())return R::invalid_argument;
        const auto root=c.world.find(actor); const auto catalog=decode(wire,spring); if(!root||!catalog)return R::invalid_argument;
        world::AnimationPlayer target;target.rig={actor_id(wire.rig)};target.clip=wire.return_clip;target.time=0;target.playing=true;target.looping=false;
        const auto observed=c.presentation->animation(actor);
        if(!c.world.character(*root)||!observed||observed->node_count!=catalog->rig_node_count||
           !c.presentation->can_sample_animation(actor,target))return R::invalid_argument;
        for(auto& slot:entries_)if(slot&&slot->actor==actor)return R::duplicate_id;
        for(auto& slot:entries_)if(!slot){
            slot=Registered{&c.world,c.physics,c.physics->articulation_epoch(),0,actor,*root,target,*catalog,{},{},{},{}};
            return R::success;
        }
        return R::capacity_exceeded;
    }
    R bind_contact(GameContext& c,world::PersistentId actor,std::uint32_t slot,const module::ClipContactProfile& in){
        if(!c.physics||!c.presentation||!c.presentation->bound_to(c.world))return R::unavailable;
        const auto gen=c.world.find(actor);if(!gen||!c.physics->articulation_epoch())return R::not_found;
        if(in.size!=sizeof(in)||slot>=8)return R::invalid_argument;
        const auto end=std::find(std::begin(in.clip_name),std::end(in.clip_name),char{});
        if(end==std::begin(in.clip_name)||end==std::end(in.clip_name))return R::invalid_argument;
        rigid_body::ClipContactProfile p{};p.rig={actor_id(in.rig)};p.clip=in.clip;p.from_node=in.from_node;p.to_node=in.to_node;
        p.first_tick=in.first_tick;p.end_tick=in.end_tick;p.clip_name.assign(std::begin(in.clip_name),end);
        p.duration=in.duration;p.fraction=in.fraction;p.half_extent=in.half_extent;
        p.surface_clearance=in.surface_clearance;p.max_step=in.max_step;
        for(const auto& b:contacts_)if(b&&b->actor==actor&&b->slot==slot)return R::duplicate_id;
        for(auto& b:contacts_)if(!b){
            if(!c.physics->bind_clip_contact(actor,slot,p,*c.presentation))return R::invalid_argument;
            b=BoundContact{&c.world,c.physics,c.physics->articulation_epoch(),actor,*gen,slot};return R::success;
        }
        return R::capacity_exceeded;
    }
    R request_contact(GameContext& c,world::PersistentId actor,std::uint32_t slot,world::PersistentId target){
        if(!contact_owner(c,actor,slot)){if(contact_owner(c,actor,{}))c.physics->cancel_clip_contact(actor);return R::not_found;}
        // An invalid or superseded target cannot leave an earlier request armed.
        auto* t=entry(c,target);
        if(!focused_||!t||!t->activation){c.physics->cancel_clip_contact(actor);return R::blocked;}
        return c.physics->request_clip_contact(actor,slot,target,*c.presentation)?R::success:R::blocked;
    }
    R cancel_contact(GameContext& c,world::PersistentId actor){
        if(!contact_owner(c,actor,{}))return R::not_found;
        c.physics->cancel_clip_contact(actor);return R::success;
    }
    void focus(GameContext& c,bool focused) {
        focused_=focused;if(focused)return;
        for(const auto& b:contacts_)if(b&&contact_owner(c,b->actor,b->slot))c.physics->cancel_clip_contact(b->actor);
    }
    void stop_contacts(GameContext& c){
        for(auto& b:contacts_)if(b){
            // An actor may have been removed/replaced without a simulation
            // reset. Free the old slot in that exact host/epoch only. Native
            // generation matching prevents release of a replacement's slot.
            if(c.physics&&b->world==&c.world&&b->physics==c.physics&&b->epoch==c.physics->articulation_epoch())
                (void)c.physics->unbind_clip_contact(b->actor,b->slot,b->generation);
            b.reset();
        }
        focused_=true;
    }
    R use_clipped_support(GameContext& c,world::PersistentId actor){
        auto* s=entry(c,actor);if(!s)return R::not_found;
        if(s->activation || !s->profile.active_balance || s->profile.active_balance->clipped_support)return R::blocked;
        s->profile.active_balance->clipped_support=true;
        return R::success;
    }
    R bind_returns(GameContext& c,world::PersistentId actor,const module::PuppetReturnCatalog& a){
        if(a.size!=sizeof(a)||!a.count||a.count>4||a.max_steps<2||a.max_steps>1200||!a.confirmation_steps||a.confirmation_steps>=a.max_steps||
           !rd::detail::bounded(a.max_target_radians_per_step,.001F,.05F)||!rd::detail::bounded(a.torque_fraction,.01F,1.F))return R::invalid_argument;
        auto* s=entry(c,actor);if(!s)return R::not_found;
        if(s->activation||s->alignment_catalog)return R::blocked;
        for(unsigned i=0;i<4;++i){
            if(i>=a.count){if(a.clips[i])return R::invalid_argument;continue;}
            for(unsigned j=0;j<i;++j)if(a.clips[i]==a.clips[j])return R::duplicate_id;
            auto probe=s->target;probe.clip=a.clips[i];if(!c.presentation->can_sample_animation(actor,probe))return R::invalid_argument;
        }
        s->alignment_catalog=a;return R::success;
    }
    R align(GameContext& c,world::PersistentId actor,const module::PuppetReturn& req,std::uint32_t slot){
        if(req.size!=sizeof(req)||req.reserved||!req.activation||!std::isfinite(req.x)||!std::isfinite(req.y)||!std::isfinite(req.z))return R::invalid_argument;
        auto* s=entry(c,actor);if(!s||s->activation!=req.activation)return R::history_mismatch;
        if(!s->alignment_catalog||slot>=s->alignment_catalog->count)return R::invalid_argument;
        if(s->alignment_slot)return R::blocked;
        const auto& a=*s->alignment_catalog;const world::GlobalPosition candidate{req.x,req.y,req.z};
        auto clip=s->target;clip.clip=a.clips[slot];
        const auto outcome=c.physics->start_matching_articulation_alignment(actor,req.activation,candidate,clip,*c.presentation,
            rd::AlignPolicy{a.max_steps,a.confirmation_steps,a.max_target_radians_per_step,a.torque_fraction});
        if(outcome==rd::Result::applied){s->alignment_slot=slot;s->alignment_candidate=candidate;}
        return result(outcome);
    }
    R observe_alignment(GameContext& c,world::PersistentId actor,std::uint64_t activation,module::PuppetAlignmentObservation& out){
        if(out.size!=sizeof(out)||!activation)return R::invalid_argument;
        auto* s=entry(c,actor);if(!s||s->activation!=activation)return R::history_mismatch;
        if(!s->alignment_catalog)return R::unavailable;
        const auto read=c.physics->articulation_alignment(actor,activation);if(!read)return R::unavailable;
        using E=module::PuppetAlignmentState;E state=E::idle;
        switch(read->state){case rd::AlignState::idle:break;case rd::AlignState::approaching:state=E::approaching;break;
            case rd::AlignState::matched:state=E::matched;break;case rd::AlignState::refused:state=E::refused;break;case rd::AlignState::expired:state=E::expired;break;}
        out={sizeof(out),state,activation,read->error.position,read->error.orientation,read->error.linear_speed,read->error.angular_speed};return R::success;
    }
    R begin(GameContext& c,world::PersistentId actor){
        auto* s=entry(c,actor);if(!s)return R::not_found;
        if(s->activation||c.world.articulated_owned(s->entity))return R::blocked;
        const auto outcome=c.physics->begin_articulation(actor,s->target.rig,s->profile,*c.presentation,true);
        const auto live=c.world.articulated_pose(s->entity);
        if(live){
            // Even an indeterminate activation remains counted and cannot be started again.
            s->activation=live->activation;s->verifying_candidate.reset();s->alignment_slot.reset();s->alignment_candidate.reset();
        }
        if(outcome==rd::Result::applied&&(!live||!s->activation))return R::reset_required;
        return result(outcome);
    }
    R observe(GameContext& c,world::PersistentId actor,module::PuppetObservation& out){
        if(out.size!=sizeof(out))return R::invalid_argument;
        auto* s=entry(c,actor);if(!s)return R::not_found;
        const auto live=c.world.articulated_pose(s->entity);
        out={};
        if(!live)return s->activation?R::reset_required:R::success;
        if(!s->activation||live->activation!=s->activation||live->rig!=s->target.rig)return R::blocked;
        out.activation=live->activation;out.solver_tick=live->solver_tick;
        using Phase=rigid_body::articulated_host::Phase;
        const auto phase=c.physics->articulation_phase(actor);
        if(phase==Phase::quarantined)out.phase=P::quarantined;
        else if(phase==Phase::return_verification)out.phase=P::verifying;
        else{
            const auto bal=c.physics->articulation_balance_phase(actor);out.phase=P::waiting;
            if(bal)switch(*bal){
                case rd::BalancePhase::balancing:out.phase=P::balancing;break;
                case rd::BalancePhase::stumbling:out.phase=P::stumbling;break;
                case rd::BalancePhase::fallen:out.phase=P::fallen;break;
                case rd::BalancePhase::return_ready:out.phase=P::return_ready;break;
                default:break;
            }
        }
        return R::success;
    }
    R recover(GameContext& c,world::PersistentId actor,const module::PuppetReturn& req){
        if(req.size!=sizeof(req)||req.reserved||!req.activation||!std::isfinite(req.x)||!std::isfinite(req.y)||!std::isfinite(req.z))return R::invalid_argument;
        auto* s=entry(c,actor);if(!s||s->activation!=req.activation)return R::history_mismatch;
        module::PuppetObservation o;const auto seen=observe(c,actor,o);if(seen!=R::success)return seen;
        const world::GlobalPosition candidate{req.x,req.y,req.z};
        if(o.phase==P::verifying){
            if(!s->verifying_candidate||*s->verifying_candidate!=candidate)return R::history_mismatch;
        }else{
            if(o.phase!=P::return_ready||!o.solver_tick)return R::not_grounded;
            // Ground-resolved projection is verified inside AuthoredSimulation BEFORE graph teardown.
        }
        auto clip=s->target;
        if(s->alignment_slot){
            if(!s->alignment_catalog||!s->alignment_candidate||*s->alignment_candidate!=candidate)return R::history_mismatch;
            clip.clip=s->alignment_catalog->clips[*s->alignment_slot];
        }
        const auto outcome=c.physics->recover_matching_articulation(actor,candidate,clip,*c.presentation);
        if(c.physics->articulation_phase(actor)==rigid_body::articulated_host::Phase::return_verification)s->verifying_candidate=candidate;
        else if(outcome==rd::Result::applied){s->activation=0;s->verifying_candidate.reset();}
        return result(outcome);
    }
private:
    struct BoundContact {
        const world::World* world;const rigid_body::AuthoredSimulation* physics;
        std::uint64_t epoch;world::PersistentId actor;world::EntityId generation;std::uint32_t slot;
    };
    std::array<std::optional<BoundContact>,32> contacts_{};bool focused_=true;
    bool contact_owner(GameContext& c,world::PersistentId actor,std::optional<std::uint32_t> slot)const{
        if(!c.physics||!c.presentation||!c.presentation->bound_to(c.world))return false;
        for(const auto& b:contacts_)if(b&&b->actor==actor&&(!slot||b->slot==*slot)&&b->world==&c.world&&
            b->physics==c.physics&&b->epoch==c.physics->articulation_epoch()&&c.world.find(actor)==b->generation)return true;
        return false;
    }
    Registered* entry(GameContext& c,world::PersistentId id){
        if(!c.physics||!c.presentation||!c.presentation->bound_to(c.world))return nullptr;
        for(auto& s:entries_)if(s&&s->actor==id&&s->world==&c.world&&s->physics==c.physics&&s->epoch==c.physics->articulation_epoch()&&
            c.world.find(id)==s->entity){
            const auto a=c.world.animation(s->entity);
            if(a&&a->rig==s->target.rig)return &*s;
        }
        return nullptr;
    }
    std::array<std::optional<Registered>,16> entries_{};
};
}
