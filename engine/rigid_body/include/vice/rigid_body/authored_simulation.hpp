#pragma once

#include <functional>

#include <vice/rigid_body/debug.hpp>
#include <vice/rigid_body/clip_contact.hpp>
#include <vice/rigid_body/world_bridge.hpp>
#include <vice/rigid_body/articulated_host_leases.hpp>

#include <memory>
#include <array>
#include <string>

namespace vice::presentation { class System; }
namespace vice::rigid_body {
// Symmetric World relation between a character and an excluded rigid body. Persisted by World relations.
inline constexpr world::PersistentId character_collision_exclusion_kind{
    world::PersistentId::Bytes{0xe8,0,0,0,0,0,0x40,0,0x80,0,0,0,0,0,0,1}};


struct PoweredHingeObservation {
    world::PoweredHinge intent;
    float angle = 0, error = 0, motor_impulse = 0, limit_impulse = 0, linear_impulse = 0;
    bool active = false;
};
struct SwingTwistObservation {
    world::PoweredSwingTwist intent;
    math::Quat orientation{};
    float angular_error = 0;
    math::Vec3 motor_impulses{}, limit_impulses{};
    float linear_impulse = 0;
    bool active = false;
};
struct BodySupport {
    bool supported = false;
    world::PersistentId supporting_entity{};
    world::GlobalPosition point{};
    math::Vec3 normal{};
    math::Vec3 velocity{};
};

struct SolidRayHit {
    world::PersistentId entity{};
    world::GlobalPosition point{};
    math::Vec3 normal{};
    float distance = 0;
};

// Optional runtime tire model. Supply with each control command.
// Spin is transient contact state, cleared on reset or legacy control.
struct TireControl {
    float front_drive, front_brake, sliding_grip, roll_relief, effective_mass, handbrake;
};
struct WheelObservation {
    bool grounded = false;
    world::PersistentId supporting_entity{};
    world::PersistentId material{};
    world::GlobalPosition point{};
    math::Vec3 normal{};
    float suspension_length = 0;
    float normal_force = 0;
    float longitudinal_force = 0;
    float lateral_force = 0;
    float spin_mps = 0, side_mps = 0;
};
struct VehicleObservation {
    world::Vehicle state;
    float forward_speed = 0;
    std::array<WheelObservation,4> wheels{}; // front left/right, rear left/right
};
enum class AttachmentControlResult { applied, not_found, invalid_argument, inactive_region, reset_required, out_of_range, already_attached, not_attached, blocked };

enum class VehicleControlResult { applied, not_found, invalid_argument, inactive_region, reset_required };

struct CharacterObservation {
    CharacterState state;
    world::PersistentId supporting_entity{};
    CharacterId id{};
};
enum class CharacterControlResult { applied, not_found, invalid_argument, inactive_region, reset_required, not_grounded, attached, temporarily_owned };

enum class BodyControlResult { applied, not_found, invalid_argument, static_body, inactive_region, reset_required };

// Shared by standalone Runtime and isolated Editor preview. World owns state;
// domains/handles are derived and rebuilt from persistent authoring records.
class AuthoredSimulation {
public:
    AuthoredSimulation();
    ~AuthoredSimulation();
    AuthoredSimulation(const AuthoredSimulation&) = delete;
    AuthoredSimulation& operator=(const AuthoredSimulation&) = delete;

    using CollisionMeshLoader = std::function<std::optional<TriangleMeshShapeDesc>(world::ResourceId)>;

    bool reset(world::World& world, jobs::Scheduler& jobs, std::string* diagnostics = nullptr,
               const CollisionMeshLoader& load_collision_mesh = {});
    bool step(std::string* diagnostics = nullptr);
    bool advance(double delta_seconds, std::string* diagnostics = nullptr);
    [[nodiscard]] BodyControlResult set_body_velocity(world::PersistentId owner, math::Vec3 linear, math::Vec3 angular);
    [[nodiscard]] AttachmentControlResult attach_character(world::PersistentId character,world::PersistentId carrier,math::Vec3 offset,float max_distance);
    [[nodiscard]] AttachmentControlResult detach_character(world::PersistentId character,math::Vec3 exit_offset,float max_speed,float max_drop);
    [[nodiscard]] VehicleControlResult control_vehicle(world::PersistentId owner, float throttle, float steering, float brake,
                                                       const TireControl* tires = nullptr);
    // Changes only the brake profile and fixed brake force. The authored mass is never touched.
    [[nodiscard]] VehicleControlResult set_vehicle_brakes(world::PersistentId owner,const world::VehicleBrakes& brakes,
                                                          float fixed_brake_force);
    // Sets the authored chassis mass in kg; 0 returns to volume times material density.
    // The live physics body takes the new mass and scaled inertia immediately.
    [[nodiscard]] VehicleControlResult set_vehicle_mass(world::PersistentId owner,float mass_kg);
    [[nodiscard]] std::optional<VehicleObservation> vehicle(world::PersistentId owner) const noexcept;
    [[nodiscard]] std::size_t vehicle_count() const noexcept;
    [[nodiscard]] std::optional<SwingTwistObservation>
        swing_twist_joint(world::PersistentId) const noexcept;
    [[nodiscard]] BodyControlResult control_swing_twist_joint(world::PersistentId,
                                                              const world::SwingTwistDrive &,
                                                              bool enabled = true);
    [[nodiscard]] std::optional<PoweredHingeObservation>
    powered_hinge(world::PersistentId owner) const noexcept;
    [[nodiscard]] BodyControlResult control_powered_hinge(world::PersistentId owner,
                                                          const world::JointDrive &drive,
                                                          bool enabled = true);
    [[nodiscard]] std::optional<CharacterObservation> character(world::PersistentId owner) const noexcept;
    [[nodiscard]] CharacterControlResult control_character(world::PersistentId owner, math::Vec3 horizontal, float jump_speed = 0);
    // Engine-internal opt-in, no game-module ABI. Caller supplies an
    // independently reviewed explicit physical profile, exact rig identity,
    // and current sampled COM poses in admitted domain coordinates. No
    // inferred skeleton shapes, default automatic activation or game claims.
    [[nodiscard]] ragdoll::Result begin_articulation(world::PersistentId owner,world::ResourceId reviewed_rig,
        ragdoll::Profile,const presentation::System& current_presentation,bool exclusive_normal_motion_handoff);
    [[nodiscard]] ragdoll::Result recover_articulation(world::PersistentId owner,world::GlobalPosition candidate,
        const world::AnimationPlayer& reviewed_return,const presentation::System& current_presentation,
        bool recovery_transition_complete);
    // Project the reviewed return clip against every live node at the actual
    // solver-grounded root before releasing the graph. No caller "ready" flag.
    [[nodiscard]] ragdoll::Result recover_matching_articulation(world::PersistentId,world::GlobalPosition,
        const world::AnimationPlayer&,const presentation::System&);
    // Queue a one-shot bounded motor attempt using only an actually sampleable registered actor rig.
    // No capsule restoration, root relocation, animation selection or handoff declaration here.
    [[nodiscard]] ragdoll::Result start_matching_articulation_alignment(world::PersistentId, std::uint64_t activation,
        world::GlobalPosition candidate,const world::AnimationPlayer& clip,const presentation::System&,
        ragdoll::AlignPolicy policy);
    struct AlignmentObservation { ragdoll::AlignState state=ragdoll::AlignState::idle;ragdoll::AlignError error{}; };
    [[nodiscard]] std::optional<AlignmentObservation> articulation_alignment(world::PersistentId,std::uint64_t activation)const noexcept;
    [[nodiscard]] articulated_host::Phase articulation_phase(world::PersistentId owner)const noexcept;
    // Active balance is only available to an explicitly admitted physical session.
    [[nodiscard]] std::optional<ragdoll::BalancePhase> articulation_balance_phase(world::PersistentId owner)const noexcept;
    // Non-serializable generation of this actual World/physics reset, never a persistent actor handle.
    [[nodiscard]] std::uint64_t articulation_epoch()const noexcept;
    [[nodiscard]] bool articulation_checkpoint_allowed()const noexcept;
    // Engine-side opt-in. Bind trusted prequalified geometry outside gameplay.
    // The live client can request only a registered slot and a live actor
    // target, never a solver ID, a world position or an impulse.
    bool bind_clip_contact(world::PersistentId actor, unsigned slot, const ClipContactProfile&,const presentation::System&);
    bool request_clip_contact(world::PersistentId actor,unsigned slot,world::PersistentId target,const presentation::System&);
    [[nodiscard]] bool unbind_clip_contact(world::PersistentId actor,unsigned index,world::EntityId bound_generation)noexcept;
    void cancel_clip_contact(world::PersistentId actor)noexcept;
    std::optional<ClipContactReceipt> clip_contact(world::PersistentId actor)const noexcept;
    [[nodiscard]] std::size_t character_count() const noexcept;
    [[nodiscard]] const simulation::Coordinator& coordinator() const noexcept;
    [[nodiscard]] std::size_t body_count() const noexcept;
    [[nodiscard]] std::optional<BodyDebugSnapshot> body(world::PersistentId owner) const noexcept;
    [[nodiscard]] const WorldBridge& bridge() const noexcept;
    [[nodiscard]] std::optional<BodySupport> body_support(world::PersistentId owner,
        math::Vec3 up = {0, 1, 0}, float min_up_dot = 0.7F) const noexcept;
    // An empty entity is a miss. An empty optional means the query could not run.
    [[nodiscard]] std::optional<SolidRayHit> raycast_solid(
        world::RegionId region, world::GlobalPosition origin, math::Vec3 direction,
        float max_distance, world::PersistentId excluded = {}
    ) const;

private:
    [[nodiscard]] ragdoll::Result recover_articulation_impl(world::PersistentId,world::GlobalPosition,
        const world::AnimationPlayer&,const presentation::System&,bool,bool);
    struct State;
    std::unique_ptr<State> state_;
};
} // namespace vice::rigid_body
