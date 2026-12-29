#pragma once
// VICE fictional articulated-character domain primitive. This source slice
// is opt-in; it does not register a world component, mutate a game project,
// infer a physical skeleton from skin weights, or add a public game-module ABI.
#include <vice/rigid_body/active_balance.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <span>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace vice::rigid_body::ragdoll {
inline constexpr std::size_t max_parts = 16;
using Shape = std::variant<std::monostate, BoxShapeDesc, SphereShapeDesc, CapsuleShapeDesc>;
struct Pose { math::Vec3 position{}; math::Quat orientation{}; };
struct Part {
    std::uint32_t node=0;                        // explicit reviewed skin node
    simulation::ParticipantId body{};          // exclusive owner-reserved ID
    ShapeId shape{};
    Shape authored_shape{};
    simulation::MaterialId material{};
    Pose body_to_node{};                       // reviewed local COM -> joint
    float friction=0.5F,restitution=0.F;
};
struct Link {
    std::uint8_t parent=0,child=0;               // parent < child, topological
    ConstraintId id{};
    std::array<HingeLocalFrame,2> local_frames{}; // explicit local COM frames
    float swing_half_angle=0,twist_min=0,twist_max=0;
};
struct Profile {
    bool authored=false; // explicit opt-in; asset/ownership proof is host-owned
    std::uint32_t rig_node_count=0;
    std::array<Part,max_parts> parts{};
    std::array<Link,max_parts-1> links{};
    std::uint8_t count=0;
    ShapeId standing_probe{};                    // exclusive temporary capsule
    // Policy of the virtual character simulation, not an impact/force model.
    unsigned quiet_ticks=0;
    float settle_linear=0,settle_angular=0;
    float max_recover_planar_distance=0,max_recover_vertical_distance=0;
    float recover_ground_probe=0,placement_slop=0;
    std::optional<BalanceProfile> active_balance; // optional; default remains passive
};
enum class Mode {idle,physical,quarantined};
enum class Result {
    applied, invalid, busy, collision, backend_rejected, not_settled,
    no_support, peer_blocked, unavailable, quarantined
};
struct JointPose {std::uint32_t node=0;Pose domain_pose{};};
struct Snapshot {
    Mode state=Mode::idle;
    CharacterId character{};
    std::uint64_t activation=0,solver_tick=0;
    unsigned quiet_ticks=0;
    std::array<JointPose,max_parts> joints{};
    std::uint8_t count=0;
    BalancePhase balance_phase=BalancePhase::inactive;
};
namespace detail {
inline bool finite(math::Vec3 v) noexcept{return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
inline float norm(math::Vec3 v) noexcept{return std::hypot(v.x,v.y,v.z);}
inline bool unit(math::Quat q) noexcept {
    const double n=double(q.x)*q.x+double(q.y)*q.y+double(q.z)*q.z+double(q.w)*q.w;
    return std::isfinite(n)&&std::abs(n-1.0)<=.001;
}
inline bool valid(Pose p) noexcept{return finite(p.position)&&unit(p.orientation);}
inline math::Vec3 add(math::Vec3 a,math::Vec3 b) noexcept{return {a.x+b.x,a.y+b.y,a.z+b.z};}
inline math::Quat multiply(math::Quat a,math::Quat b) noexcept{
    return {a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,
            a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,
            a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w,
            a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z};
}
inline math::Vec3 rotate(math::Quat q,math::Vec3 p) noexcept {
    const auto m=math::rotation(q);
    return {m(0,0)*p.x+m(0,1)*p.y+m(0,2)*p.z,
            m(1,0)*p.x+m(1,1)*p.y+m(1,2)*p.z,
            m(2,0)*p.x+m(2,1)*p.y+m(2,2)*p.z};
}
inline Pose compose(Pose a,Pose b) noexcept{return {add(a.position,rotate(a.orientation,b.position)),multiply(a.orientation,b.orientation)};}
inline bool bounded(float x,float lo,float hi) noexcept{return std::isfinite(x)&&x>=lo&&x<=hi;}
inline bool valid(const Shape& s) noexcept {
    // Limits are domain resource/geometry bounds, not inferred character
    // anatomical dimensions. All authored colliders remain caller supplied.
    return std::visit([](const auto& x) noexcept {
        using T=std::decay_t<decltype(x)>;
        if constexpr(std::is_same_v<T,std::monostate>)return false;
        else if constexpr(std::is_same_v<T,BoxShapeDesc>)return bounded(x.half_extents.x,.01F,5)&&bounded(x.half_extents.y,.01F,5)&&bounded(x.half_extents.z,.01F,5);
        else if constexpr(std::is_same_v<T,SphereShapeDesc>)return bounded(x.radius,.01F,5);
        else return bounded(x.half_height,.01F,5)&&bounded(x.radius,.01F,5);
    },s);
}
inline ShapeDesc shape(const Shape& s){return std::visit([](const auto& x)->ShapeDesc{
    using T=std::decay_t<decltype(x)>;
    if constexpr(std::is_same_v<T,std::monostate>)return BoxShapeDesc{{0,0,0}}; // rejected by valid()
    else return x;
},s);}
inline bool valid(HingeLocalFrame f) noexcept {
    return finite(f.anchor)&&norm(f.anchor)<=10&&finite(f.axis)&&finite(f.normal)&&
        std::abs(norm(f.axis)-1)<.001F&&std::abs(norm(f.normal)-1)<.001F&&
        std::abs(math::dot(f.axis,f.normal))<.001F;
}
inline bool valid(const Profile& p) noexcept {
    if(!p.authored||p.count<2||p.count>max_parts||(p.active_balance&&!balance_detail::valid(*p.active_balance,p))||!p.standing_probe||!p.rig_node_count||p.rig_node_count>128||
       p.quiet_ticks<1||p.quiet_ticks>600||!bounded(p.settle_linear,.01F,2)||!bounded(p.settle_angular,.01F,4)||
       !bounded(p.max_recover_planar_distance,.05F,3)||!bounded(p.max_recover_vertical_distance,.05F,3)||
       !bounded(p.recover_ground_probe,.05F,3)||!bounded(p.placement_slop,0,.025F))return false;
    for(unsigned i=0;i<p.count;++i){
        const auto& b=p.parts[i];
        if(b.node>=p.rig_node_count||!b.body||!b.shape||b.shape==p.standing_probe||
           !valid(b.authored_shape)||!valid(b.body_to_node)||norm(b.body_to_node.position)>5||
           !bounded(b.friction,0,2)||!bounded(b.restitution,0,1))return false;
        for(unsigned j=0;j<i;++j)if(p.parts[j].node==b.node||p.parts[j].body==b.body||p.parts[j].shape==b.shape)return false;
        if(i==0)continue;
        // One parent per child, no cycles and no independent loose bodies.
        const auto& l=p.links[i-1];
        if(l.child!=i||l.parent>=l.child||!l.id||!valid(l.local_frames[0])||!valid(l.local_frames[1])||
           !bounded(l.swing_half_angle,0,3.13F)||!bounded(l.twist_min,-pi,0)||!bounded(l.twist_max,0,pi))return false;
        for(unsigned j=0;j+1<i;++j)if(p.links[j].id==l.id)return false;
    }
    return true;
}
inline bool valid(const CharacterDesc& c) noexcept {
    return c.id&&finite(c.position)&&bounded(c.height,.1F,10)&&bounded(c.radius,.02F,3)&&c.height>2*c.radius&&
        bounded(c.mass,.01F,10000)&&bounded(c.max_strength,0,100000)&&
        bounded(c.max_slope_angle,0,pi*.499F)&&bounded(c.step_height,0,2)&&bounded(c.stick_to_floor_distance,0,2);
}
inline bool still(const BodyState& b,const Profile& p) noexcept {
    return finite(b.position)&&unit(b.orientation)&&finite(b.linear_velocity)&&finite(b.angular_velocity)&&
        norm(b.linear_velocity)<=p.settle_linear&&norm(b.angular_velocity)<=p.settle_angular;
}
} // namespace detail

// Domain-like interface admits the actual VICE::RigidBody Domain and lets
// deterministic lifecycle/failure tests run without replacing production
// physics. The domain and its exclusive fixed-update owner must outlive this
// object. All registered participant, constraint and shape IDs are leased to
// this session until recovery or terminal teardown. The owner must not mutate
// them or reuse them during a live session. A raw Domain session is NOT yet a
// World/AuthoredSimulation bridge; see architecture document.
#include <vice/rigid_body/detail/recovery_alignment.inc>

template<class DomainType>
class Session {
public:
    explicit Session(DomainType& domain) noexcept:domain_(&domain){}
    Session(const Session&)=delete;Session& operator=(const Session&)=delete;
    Session(Session&&)=delete;Session& operator=(Session&&)=delete;
    ~Session(){(void)cleanup();}
    [[nodiscard]] Mode mode()const noexcept{return mode_;}
    // A contact controller may reach its supported threshold before the independent
    // full-rig quiet window. Never tell a consumer the actor is ready during that gap.
    [[nodiscard]] BalancePhase balance_phase()const noexcept{
        if(align_!=AlignState::idle)return align_==AlignState::matched&&quiet_>=profile_.quiet_ticks?BalancePhase::return_ready:BalancePhase::fallen;
        const auto phase=balance_.phase();
        return phase==BalancePhase::return_ready&&quiet_<profile_.quiet_ticks
            ?(balance_.powered()?BalancePhase::balancing:BalancePhase::fallen):phase;
    }
    [[nodiscard]] std::uint64_t activation()const noexcept{return active_id_;}
    [[nodiscard]] bool capsule_suspended()const noexcept{return suspended_;}

    // Call between solver steps with an acknowledged external ownership
    // handoff. Sampled COM poses are from the current animation, not rest/guessed
    // poses. The current capsule's measured velocity is inherited exactly.
    template<class PeerInitialClearance>
    [[nodiscard]] Result begin(const Profile& profile,const CharacterDesc& authored,
        std::span<const Pose> body_poses,std::uint64_t activation,PeerInitialClearance&& peer_clearance,bool exclusive_owner){
        using namespace detail;
        if(mode_!=Mode::idle||suspended_)return Result::busy;
        if(!exclusive_owner||!activation||activation<=last_activation_||domain_->fidelity()!=simulation::Fidelity::full||
            !valid(profile)||!valid(authored)||body_poses.size()!=profile.count)return Result::invalid;
        if constexpr(!motor_capable) {if(profile.active_balance)return Result::unavailable;}
        if constexpr (!requires { domain_->body_contact_patch(profile.parts[0].body, .005F, QueryFilter{}); })
            if (profile.active_balance && profile.active_balance->clipped_support) return Result::unavailable;
        const auto origin=domain_->character_state(authored.id);
        if(!origin||!finite(origin->position)||!finite(origin->velocity)||origin->pending_jump_speed)return Result::invalid;
        for(unsigned i=0;i<profile.count;++i){
            if(!valid(body_poses[i])||norm(body_poses[i].position-origin->position)>10||
               domain_->body_state(profile.parts[i].body))return Result::invalid;
            if(i==0)continue;
            const auto& l=profile.links[i-1];if(domain_->constraint_state(l.id))return Result::invalid;
            // Animated anchors must agree before committing an articulated
            // pose. Prevent a large initial snap between two authored bodies.
            const auto a=add(body_poses[l.parent].position,rotate(body_poses[l.parent].orientation,l.local_frames[0].anchor));
            const auto b=add(body_poses[l.child].position,rotate(body_poses[l.child].orientation,l.local_frames[1].anchor));
            if(norm(a-b)>.05F)return Result::invalid;
        }
        // Domain overlap queries do not see every CharacterVirtual peer.
        // Host independently certifies occupancy for the sampled body shape
        // batch before allocating or taking the capsule.
        if(!peer_clearance(body_poses,std::span<const Part>{profile.parts.data(),profile.count}))return Result::peer_blocked;
        profile_=profile;authored_=authored;last_activation_=activation;active_id_=activation;
        mode_=Mode::quarantined; // any rollback failure keeps the lease owned
        auto reject=[&](Result reason){if(cleanup())reset_idle();return mode_==Mode::idle?reason:Result::quarantined;};
        // Every shape must be newly owned. An unknown/invalid shape cannot
        // produce an empty overlap query falsely interpreted as clearance.
        for(unsigned i=0;i<profile_.count;++i){
            if(!domain_->register_shape(profile_.parts[i].shape,shape(profile_.parts[i].authored_shape)))
                return reject(Result::backend_rejected);
            shape_live_[i]=true;
        }
        const CapsuleShapeDesc cap{(authored.height-2*authored.radius)*.5F,authored.radius};
        if(!domain_->register_shape(profile_.standing_probe,ShapeDesc{cap}))return reject(Result::backend_rejected);
        probe_live_=true;
        QueryFilter filter{};filter.include_triggers=false;
        for(unsigned i=0;i<profile_.count;++i){
            const auto& b=profile_.parts[i];const auto p=body_poses[i];
            if(blocked({b.shape,p.position,p.orientation},filter))return reject(Result::collision);
        }
        for(unsigned i=0;i<profile_.count;++i){
            const auto& x=profile_.parts[i];const auto p=body_poses[i];
            BodyDesc d{};d.participant=x.body;d.shape=x.shape;d.material=x.material;
            d.position=p.position;d.orientation=p.orientation;d.motion=MotionType::dynamic_body;
            d.motion_quality=MotionQuality::continuous;d.linear_velocity=origin->velocity;
            d.friction=x.friction;d.restitution=x.restitution;
            if(!domain_->create_body(d))return reject(Result::backend_rejected);
            body_live_[i]=true;
        }
        // Adjacent authored links may touch: their exact connected pair
        // exclusion is installed before the first solver tick. Non-adjacent
        // initial penetrations are still rejected.
        for(unsigned i=0;i<profile_.count;++i){
            auto own=filter;own.excluded_participants.push_back(profile_.parts[i].body);
            for(unsigned j=1;j<profile_.count;++j){
                const auto& l=profile_.links[j-1];
                if(l.parent==i)own.excluded_participants.push_back(profile_.parts[l.child].body);
                else if(l.child==i)own.excluded_participants.push_back(profile_.parts[l.parent].body);
            }
            const auto b=profile_.parts[i];const auto p=body_poses[i];
            if(blocked({b.shape,p.position,p.orientation},own))return reject(Result::collision);
        }
        for(unsigned i=1;i<profile_.count;++i){
            const auto& l=profile_.links[i-1];
            SwingTwistConstraintDesc d{};d.id=l.id;d.first=profile_.parts[l.parent].body;d.second=profile_.parts[l.child].body;
            d.local_frames=l.local_frames;d.swing_half_angle=l.swing_half_angle;d.twist_min=l.twist_min;d.twist_max=l.twist_max;
            d.motor.swing_mode=d.motor.twist_mode=ConstraintMotorMode::off;d.collide_connected=false;
            if(!domain_->create_constraint(d))return reject(Result::backend_rejected);
            link_live_[i-1]=true;
        }
        // No domain step between preflight, provisional creation and capsule
        // release. If the release fails, all provisional objects roll back.
        if(!domain_->destroy_character(authored.id))return reject(Result::backend_rejected);
        suspended_=true;mode_=Mode::physical;quiet_=0;last_tick_=0;return Result::applied;
    }
    [[nodiscard]] std::optional<alignment_detail::PlanarRegistration> matched_registration()const noexcept{return align_==AlignState::matched?locked_registration_:std::nullopt;}
    [[nodiscard]] AlignState alignment_state()const noexcept{return align_;}
    [[nodiscard]] AlignError alignment_error()const noexcept{return align_error_;}
    // Exclusive native host only. These are sampled rig pose GOALS, not body writes.
    // A batch is fixed on request and cannot be repeatedly re-aimed or replayed under the same activation.
    [[nodiscard]] Result start_alignment(std::span<const JointPose> target,AlignPolicy policy,
                                         std::uint64_t expected_activation,bool exclusive){
      if constexpr(!motor_capable){return Result::unavailable;}else{
        if(!exclusive||mode_!=Mode::physical||!suspended_||!expected_activation||active_id_!=expected_activation||
           !last_tick_||!profile_.active_balance||target.size()!=profile_.count||align_!=AlignState::idle||
           policy.max_ticks<2||policy.max_ticks>1200||!policy.confirmation_ticks||policy.confirmation_ticks>=policy.max_ticks||
           !detail::bounded(policy.max_target_radians_per_tick,.001F,.05F)||!detail::bounded(policy.torque_fraction,.01F,1.F))return Result::invalid;
        if(auto m=policy.heading_parts; m && ((*m)[0]>=profile_.count||(*m)[1]>=profile_.count||(*m)[2]>=profile_.count||(*m)[0]==(*m)[1]||(*m)[0]==(*m)[2]||(*m)[1]==(*m)[2]))return Result::invalid;
        // Only start from settled, actually supported, already unpowered physical ownership.
        if(balance_.powered()||balance_phase()!=BalancePhase::return_ready||quiet_<profile_.quiet_ticks)return Result::not_settled;
        if(domain_->fidelity()!=simulation::Fidelity::full)return Result::unavailable;
        if(!align_supported())return Result::no_support;
        std::array<Pose,max_parts> bodies{};std::array<math::Quat,max_parts> desired{};
        for(unsigned i=0;i<profile_.count;++i){
            if(target[i].node!=profile_.parts[i].node||!detail::valid(target[i].domain_pose))return Result::invalid;
            bodies[i]=detail::compose(target[i].domain_pose,alignment_detail::inverse(profile_.parts[i].body_to_node));
            auto current=domain_->body_state(profile_.parts[i].body);
            if(!current||!detail::valid(bodies[i])||detail::norm(bodies[i].position-current->position)>1.25F)return Result::invalid;
            if(!detail::still(*current,profile_))return Result::not_settled;
            if(i){const auto& l=profile_.links[i-1];auto qa=alignment_detail::relative(bodies[l.parent],bodies[i],l);
                auto ap=detail::compose(bodies[l.parent],{l.local_frames[0].anchor,{}}).position;
                auto ac=detail::compose(bodies[i],{l.local_frames[1].anchor,{}}).position;
                if(!alignment_detail::within(qa,l)||detail::norm(ap-ac)>.015F)return Result::invalid;
                desired[i-1]=qa;
            }
        }
        std::copy(target.begin(),target.end(),align_nodes_.begin());align_targets_=desired;
        align_policy_=policy;align_=AlignState::approaching;align_age_=align_confirm_=0;align_powered_=false;align_error_={};
        return Result::applied;
      }
    }
    // Once per actual completed physics step, not renderer frames or wall time.
    [[nodiscard]] Result post_step(std::uint64_t solver_tick) noexcept {
        if(mode_!=Mode::physical||!suspended_||!solver_tick)return Result::invalid;
        if(domain_->fidelity()!=simulation::Fidelity::full){quiet_=0;if(profile_.active_balance){mode_=Mode::quarantined;return Result::quarantined;}return Result::unavailable;}
        if(solver_tick<=last_tick_)return Result::invalid;
        if(last_tick_&&solver_tick-last_tick_!=1){last_tick_=solver_tick;quiet_=0;if(profile_.active_balance){mode_=Mode::quarantined;return Result::quarantined;}return Result::unavailable;}
        last_tick_=solver_tick;bool settled=true;
        for(unsigned i=0;i<profile_.count;++i){
            const auto body=domain_->body_state(profile_.parts[i].body);
            if(!body){mode_=Mode::quarantined;quiet_=0;return Result::quarantined;}
            settled=settled&&detail::still(*body,profile_);
            if(i&&!current_link(i)){mode_=Mode::quarantined;quiet_=0;return Result::quarantined;}
        }
        quiet_=settled?std::min(quiet_+1U,profile_.quiet_ticks):0U;
        if constexpr(motor_capable) {
            if(profile_.active_balance){
                // No solver step intervenes during a bounded command batch. A backend
                // rejection retains ownership, no partial pose publication or release.
                try {const bool ok=align_running()?align_step(settled):(align_!=AlignState::idle||balance_.after_solver_step(*domain_,profile_,*profile_.active_balance,settled));
                    if(!ok){
                    mode_=Mode::quarantined;quiet_=0;return Result::quarantined;
                }} catch (...) {mode_=Mode::quarantined;quiet_=0;return Result::quarantined;}
            }
        }
        return Result::applied;
    }
    // Actual physics -> explicit rig local COM mapping; callers convert domain
    // positions to World doubles and apply to the admitted rig only. Failed
    // observations never return a partial palette or reconstructed rest pose.
    [[nodiscard]] std::optional<Snapshot> snapshot() const noexcept {
        if(mode_!=Mode::physical||!suspended_||domain_->fidelity()!=simulation::Fidelity::full)return std::nullopt;
        Snapshot s{};s.state=mode_;s.character=authored_.id;s.activation=active_id_;s.solver_tick=last_tick_;s.quiet_ticks=quiet_;s.count=profile_.count;s.balance_phase=balance_phase();
        for(unsigned i=0;i<profile_.count;++i){
            const auto b=domain_->body_state(profile_.parts[i].body);
            if(!b)return std::nullopt;
            Pose p{b->position,b->orientation};if(!detail::valid(p))return std::nullopt;
            p=detail::compose(p,profile_.parts[i].body_to_node);if(!detail::valid(p))return std::nullopt;
            s.joints[i]={profile_.parts[i].node,p};
        }
        return s;
    }
    // Non-mutating support, motion bounds and clearance query, shared with the final guarded handoff.
    [[nodiscard]] Result inspect_return_base(math::Vec3& candidate,bool static_only) const {
        using namespace detail;
        if(mode_!=Mode::physical||!suspended_||!finite(candidate))return Result::invalid;
        if(domain_->fidelity()!=simulation::Fidelity::full)return Result::unavailable;
        const auto root=domain_->body_state(profile_.parts[0].body);
        if(!root||!finite(root->position))return Result::unavailable;
        const auto diff=candidate-root->position;
        if(std::hypot(diff.x,diff.z)>profile_.max_recover_planar_distance||std::abs(diff.y)>profile_.max_recover_vertical_distance)return Result::invalid;
        QueryFilter filter{};filter.include_triggers=false;
        for(unsigned i=0;i<profile_.count;++i)filter.excluded_participants.push_back(profile_.parts[i].body);
        const float probe=profile_.recover_ground_probe;
        auto ground_filter=filter;if(static_only)ground_filter.include_dynamic=false;
        const auto support=domain_->raycast({add(candidate,{0,probe*.5F,0}),{0,-1,0},probe},ground_filter);
        if(!support||!support->participant||support->trigger||!finite(support->point)||!finite(support->normal)||
           support->normal.y<std::cos(authored_.max_slope_angle))return Result::no_support;
        candidate.y=support->point.y+profile_.placement_slop;
        const auto adjusted=candidate-root->position;
        if(std::hypot(adjusted.x,adjusted.z)>profile_.max_recover_planar_distance||std::abs(adjusted.y)>profile_.max_recover_vertical_distance)return Result::invalid;
        if(blocked({profile_.standing_probe,add(candidate,{0,authored_.height*.5F,0}),{}},filter))return Result::collision;
        return Result::applied;
    }
    // The owner supplies a nearby candidate standing base plus an independent
    // current peer-occupancy callback. QueryFilter sees rigid scene bodies
    // but not all virtual characters. Do not guess an empty sidewalk.
    template<class PeerClearance>
    [[nodiscard]] Result recover(math::Vec3 candidate,PeerClearance&& peer_clearance,bool exclusive_owner){
        using namespace detail;
        if(mode_!=Mode::physical||!suspended_||!exclusive_owner||!finite(candidate))return Result::invalid;
        if(domain_->fidelity()!=simulation::Fidelity::full)return Result::unavailable;
        if(quiet_<profile_.quiet_ticks||(profile_.active_balance&&balance_phase()!=BalancePhase::return_ready))return Result::not_settled;
        // Do not trust an old quiet window if the owner has supplied a
        // changed solver state before this writable recovery attempt.
        for(unsigned i=0;i<profile_.count;++i){
            const auto body=domain_->body_state(profile_.parts[i].body);
            if(!body||!detail::still(*body,profile_)){quiet_=0;return Result::not_settled;}
            if(i&&!current_link(i)){mode_=Mode::quarantined;return Result::quarantined;}
        }
        const auto grounded=inspect_return_base(candidate,false);
        if(grounded!=Result::applied)return grounded;
        if(!peer_clearance(candidate,authored_.radius,authored_.height))return Result::peer_blocked;
        if(domain_->character_state(authored_.id)){mode_=Mode::quarantined;return Result::quarantined;}
        auto stand=authored_;stand.position=candidate;
        // Recreate controller without stepping, then release all owned
        // constraints, bodies and shapes; rollback a partially restored
        // controller if backend teardown fails.
        if(!domain_->create_character(stand))return Result::backend_rejected;
        if(!cleanup()){
            (void)domain_->destroy_character(authored_.id);mode_=Mode::quarantined;return Result::quarantined;
        }
        suspended_=false;
        // Requery support after removing owned dynamic shapes. A failed
        // refresh is explicit, not a claim that standing contacts succeeded.
        const bool refreshed=domain_->set_character_position(stand.id,stand.position);
        reset_idle();
        return refreshed?Result::applied:Result::unavailable;
    }
    // Terminal domain unload only. No teleport or guessed restoration of a
    // suspended character. Caller must discard the corresponding World
    // session/lease. For a live actor, use recover() instead.
    [[nodiscard]] Result discard_for_domain_unload() noexcept {
        if(!cleanup()){mode_=Mode::quarantined;return Result::quarantined;}
        suspended_=false;reset_idle();return Result::applied;
    }
private:
    static constexpr bool motor_capable=requires(DomainType& d, ConstraintId id, SwingTwistMotorDesc motor, simulation::ParticipantId body, QueryFilter filter){
        d.set_swing_twist_motor(id,motor);d.body_contacts(body,.005F,filter);
    };
    bool align_running()const noexcept{return align_==AlignState::approaching||align_==AlignState::matched;}
    bool align_supported() const {
        QueryFilter f{};f.include_dynamic=false;f.include_triggers=false;
        for(unsigned i=0;i<profile_.count;++i)for(const auto& h:domain_->body_contacts(profile_.parts[i].body,.005F,f))
            if(h.participant&&!h.trigger&&detail::finite(h.normal)&&h.normal.y>=.65F)return true;
        return false;
    }
    bool align_release(AlignState end){
        for(unsigned i=1;i<profile_.count;++i){SwingTwistMotorDesc m{};m.swing_mode=m.twist_mode=ConstraintMotorMode::off;
           if(!domain_->set_swing_twist_motor(profile_.links[i-1].id,m))return false;}
        align_powered_=false;align_=end;align_confirm_=0;quiet_=0;return true;
    }
    bool align_step(bool settled){
        if(++align_age_>align_policy_.max_ticks)return align_release(AlignState::expired);
        if(!align_supported())return align_release(AlignState::refused);
        std::array<Pose,max_parts> live_nodes{};
        AlignError err{};
        for(unsigned i=0;i<profile_.count;++i){auto body=domain_->body_state(profile_.parts[i].body);if(!body)return false;
            const auto node=detail::compose({body->position,body->orientation},profile_.parts[i].body_to_node);
            if(!detail::valid(node)||!detail::finite(body->linear_velocity)||!detail::finite(body->angular_velocity))return false;
            live_nodes[i]=node;
            err.position=std::max(err.position,detail::norm(node.position-align_nodes_[i].domain_pose.position));
            err.orientation=std::max(err.orientation,alignment_detail::angle(node.orientation,align_nodes_[i].domain_pose.orientation));
            err.linear_speed=std::max(err.linear_speed,detail::norm(body->linear_velocity));err.angular_speed=std::max(err.angular_speed,detail::norm(body->angular_velocity));
        }
        // Optional one-time planar comparison registration. Relative joint motor goals are
        // untouched. Latch exactly once, only in an actually still, already all-link-matching
        // grounded pose. Confirmation subsequently uses the immutable frame, not a moving target.
        if(align_policy_.heading_parts && !locked_registration_ && settled && err.position<=1.45F &&
           err.linear_speed<=3.F && err.angular_speed<=14.F){
            locked_registration_=alignment_detail::measured_registration(
                std::span(align_nodes_).first(profile_.count),std::span(live_nodes).first(profile_.count),*align_policy_.heading_parts);
        }
        if(locked_registration_ && err.position<=1.45F){
            err.position=err.orientation=0;
            for(unsigned i=0;i<profile_.count;i++){
                const auto expected=locked_registration_->apply(align_nodes_[i].domain_pose);
                err.position=std::max(err.position,detail::norm(expected.position-live_nodes[i].position));
                err.orientation=std::max(err.orientation,alignment_detail::angle(expected.orientation,live_nodes[i].orientation));
            }
        }
        align_error_=err;
        if(err.position>1.45F||err.linear_speed>3.F||err.angular_speed>14.F)return align_release(AlignState::refused);
        for(unsigned i=1;i<profile_.count;++i){const auto& l=profile_.links[i-1];const auto& b=profile_.active_balance->links[i-1];
            auto joint=domain_->constraint_state(l.id);if(!joint||!joint->relative_orientation||!detail::unit(*joint->relative_orientation))return false;
            // Bound command slew AND its lead over actual solver coordinates. The finite lead supplies
            // ordinary holding torque against gravity, without accumulating arbitrary error at obstructions.
            const auto live=*joint->relative_orientation;const float rate=align_policy_.max_target_radians_per_tick;
            const auto seed=alignment_detail::legal_seed(live,l,rate);
            if(!seed)return align_release(AlignState::refused);
            const auto previous=align_powered_?align_command_[i-1]:*seed;
            const auto debt=align_powered_?0.F:alignment_detail::angle(live,*seed);
            const auto next=alignment_detail::toward(previous,align_targets_[i-1],std::max(0.F,rate-debt));
            auto q=alignment_detail::toward(*seed,next,std::max(0.F,.12F-alignment_detail::angle(*seed,live)));
            // If a collision knocks the previous command too far from the live joint, refuse rather
            // than issuing an unbounded target jump. Only measured start states may be projected.
            if(!alignment_detail::within(q,l)||alignment_detail::angle(live,q)>.1201F||
               alignment_detail::angle(align_powered_?align_command_[i-1]:live,q)>rate+.0001F)return align_release(AlignState::refused);
            SwingTwistMotorDesc m;m.target_orientation=q;m.drive_spring={b.frequency_hz,b.damping_ratio};
            const auto gain=align_policy_.torque_fraction;
            m.max_swing_axis_torque=b.swing_torque*gain;m.max_twist_torque=b.twist_torque*gain;
            if(b.physical_spring)m.physical_spring=AngularDriveSpring{b.physical_spring->stiffness_nm_per_rad*gain,b.physical_spring->damping_nm_s_per_rad*gain};
            if(!align_powered_||alignment_detail::angle(align_command_[i-1],q)>.0005F){
                if(!domain_->set_swing_twist_motor(l.id,m))return false;
                align_command_[i-1]=q;
            }
        }
        align_powered_=true;
        const bool match=settled&&err.position<=.075F&&err.orientation<=.2617993878F;
        align_confirm_=match?std::min(align_confirm_+1U,align_policy_.confirmation_ticks):0U;
        align_=align_confirm_>=align_policy_.confirmation_ticks?AlignState::matched:AlignState::approaching;return true;
    }
    std::optional<alignment_detail::PlanarRegistration> locked_registration_;
    ActiveBalance balance_;AlignState align_=AlignState::idle;AlignError align_error_{};
    std::array<JointPose,max_parts> align_nodes_{};std::array<math::Quat,max_parts> align_targets_{},align_command_{};
    AlignPolicy align_policy_{};unsigned align_age_=0,align_confirm_=0;bool align_powered_=false;
    bool current_link(unsigned child) const noexcept {
        const auto& link=profile_.links[child-1];
        const auto joint=domain_->constraint_state(link.id);
        return joint&&joint->enabled&&joint->type==ConstraintType::swing_twist&&
            joint->first==profile_.parts[link.parent].body&&joint->second==profile_.parts[link.child].body&&
            joint->motor_mode==((align_running()?align_powered_:balance_.powered())?ConstraintMotorMode::position:ConstraintMotorMode::off)&&
            joint->twist_motor_mode==((align_running()?align_powered_:balance_.powered())?ConstraintMotorMode::position:ConstraintMotorMode::off);
    }
    bool blocked(const ShapePose& pose,const QueryFilter& filter) const {
        const auto hits=domain_->overlap_shape(pose,filter);
        return std::any_of(hits.begin(),hits.end(),[&](const auto& h){
            return !std::isfinite(h.penetration_depth)||h.penetration_depth>profile_.placement_slop;
        });
    }
    bool cleanup() noexcept {
        bool ok=true;
        for(std::size_t n=profile_.count;n>1;--n){const auto i=n-2;
            if(link_live_[i]){
                if(domain_->destroy_constraint(profile_.links[i].id))link_live_[i]=false;
                else ok=false;
            }
        }
        // A body that a remaining joint references may not be destroyed.
        // Keep the whole still-owned assembly quarantined until explicit teardown.
        if(!ok)return false;
        for(std::size_t n=profile_.count;n>0;--n){const auto i=n-1;
            if(body_live_[i]){
                if(domain_->destroy_body(profile_.parts[i].body))body_live_[i]=false;
                else ok=false;
            }
        }
        if(!ok)return false;
        if(probe_live_){if(domain_->unregister_shape(profile_.standing_probe))probe_live_=false;else ok=false;}
        for(std::size_t n=profile_.count;n>0;--n){const auto i=n-1;
            if(shape_live_[i]){
                if(domain_->unregister_shape(profile_.parts[i].shape))shape_live_[i]=false;
                else ok=false;
            }
        }
        return ok;
    }
    void reset_idle() noexcept{locked_registration_.reset();align_=AlignState::idle;align_powered_=false;align_error_={};balance_={};mode_=Mode::idle;active_id_=last_tick_=0;quiet_=0;profile_={};authored_={};}
    DomainType* domain_;
    Profile profile_{};
    CharacterDesc authored_{};
    std::array<bool,max_parts> shape_live_{},body_live_{};
    std::array<bool,max_parts-1> link_live_{};
    bool probe_live_=false,suspended_=false;
    Mode mode_=Mode::idle;
    std::uint64_t active_id_=0,last_activation_=0,last_tick_=0;
    unsigned quiet_=0;
};
using DomainSession=Session<Domain>;
} // namespace vice::rigid_body::ragdoll
