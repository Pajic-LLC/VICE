#pragma once
#define VICE_GAME_MODULE_HAS_CLIP_CONTACT_V1 1
#define VICE_GAME_MODULE_HAS_VEHICLE_BRAKES_V1 1

#include <cstddef>
#include <cstdint>
#include <new>
#include <optional>

#if defined(_WIN32)
#define VICE_GAME_MODULE_EXPORT __declspec(dllexport)
#else
#define VICE_GAME_MODULE_EXPORT __attribute__((visibility("default")))
#endif

namespace vice::runtime::module {

inline constexpr std::uint32_t abi_version = 1U;
inline constexpr const char* entrypoint_name = "vice_game_module_load";

enum class LogLevel : std::uint32_t {
    debug,
    info,
    warning,
    error,
};

enum class EventKind : std::uint32_t {
    unknown,
    quit_requested,
    window_close_requested,
    window_metrics_changed,
    window_focus_changed,
    key,
    text_input,
    mouse_move,
    mouse_button,
    mouse_wheel,
};

enum class Key : std::uint32_t {
    unknown,
    escape,
    enter,
    tab,
    backspace,
    space,
    left,
    right,
    up,
    down,
    home,
    end,
    page_up,
    page_down,
    insert,
    delete_key,
    a,
    b,
    c,
    d,
    e,
    f,
    g,
    h,
    i,
    j,
    k,
    l,
    m,
    n,
    o,
    p,
    q,
    r,
    s,
    t,
    u,
    v,
    w,
    x,
    y,
    z,
    digit_0,
    digit_1,
    digit_2,
    digit_3,
    digit_4,
    digit_5,
    digit_6,
    digit_7,
    digit_8,
    digit_9,
    f1,
    f2,
    f3,
    f4,
    f5,
    f6,
    f7,
    f8,
    f9,
    f10,
    f11,
    f12,
};

struct Event {
    std::uint32_t size = sizeof(Event);
    EventKind kind = EventKind::unknown;
    std::uint32_t window = 0;
    std::uint32_t code = 0;
    std::uint32_t modifiers = 0;
    std::uint32_t flags = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t drawable_width = 0;
    std::uint32_t drawable_height = 0;
    float scale_factor = 1.0F;
    double x = 0.0;
    double y = 0.0;
    double delta_x = 0.0;
    double delta_y = 0.0;
};

// Gamepad positions are semantic and platform-independent. The game owns
// their actions; no keyboard event, controller label or vendor ID is invented.
enum class GamepadButton : std::uint32_t {
    face_south=1U<<0U, face_east=1U<<1U, face_west=1U<<2U, face_north=1U<<3U,
    left_shoulder=1U<<4U, right_shoulder=1U<<5U, dpad_up=1U<<6U, dpad_down=1U<<7U,
    dpad_left=1U<<8U, dpad_right=1U<<9U, view=1U<<10U, menu=1U<<11U,
    left_thumb=1U<<12U, right_thumb=1U<<13U,
};
[[nodiscard]] constexpr std::uint32_t gamepad_mask(GamepadButton b) noexcept {
    return static_cast<std::uint32_t>(b);
}
struct GamepadSnapshot {
    std::uint32_t size=sizeof(GamepadSnapshot);
    std::uint32_t connected=0, focused=0, armed=0;
    std::uint32_t buttons=0, pressed=0, released=0, reserved=0;
    // Increases once per accepted simulation update, never per read/frame.
    std::uint64_t sequence=0;
    // Signed sticks: right/up positive; triggers [0,1]. No action deadzone.
    float left_x=0,left_y=0,right_x=0,right_y=0,left_trigger=0,right_trigger=0;
};
static_assert(sizeof(GamepadSnapshot)==64U);

struct Color {
    float red = 0.0F;
    float green = 0.0F;
    float blue = 0.0F;
    float alpha = 1.0F;
};

struct Frame {
    std::uint32_t size = sizeof(Frame);
    Color clear_color{};
    // Optional v1 tail. Read/write only after checking Frame::size. Refreshed
    // on each callback; absence, focus loss and non-local hosts imply no effect.
    std::uint32_t offline_focus_available = 0;
    std::uint32_t offline_focus_held = 0;
    float background_blur_pixels = 0;
};

// ABI records contain values only, never engine handles or solver types.
struct EntityId { std::uint8_t bytes[16]{}; };
struct Vector3 { float x = 0, y = 0, z = 0; };
enum class Result : std::uint32_t {
    success,
    unavailable,
    invalid_argument,
    not_found,
    no_body,
    static_body,
    inactive_region,
    reset_required,
    wrong_phase,
    no_link,
    no_dependency,
    no_character,
    not_grounded,
    history_mismatch,
    event_pruned,
    sequence_exhausted,
    no_vehicle,
    attached,
    blocked,
    out_of_range,
    no_attachment,
    no_camera,
    no_animation,
    no_audio,
    no_component,
    schema_conflict,
    no_relation,
    invalid_parent,
    no_schedule,
    capacity_exceeded,
    duplicate_id,
    invalid_quantity_type,
    invalid_quantity_owner,
    no_quantity_account,
    insufficient_quantity,
    quantity_capacity_exceeded,
    quantity_not_empty,
    quantity_account_exists,
    quantity_type_in_use,
    quantity_event_rejected,
    rule_exists,
    no_light,
};
enum class Motion : std::uint32_t { static_body, kinematic_body, dynamic_body };
struct EntitySnapshot {
    std::uint32_t size = sizeof(EntitySnapshot);
    std::uint32_t flags = 0; // bit 0: spatial, bit 1: rigid box, bit 2: capsule character
    EntityId id{};
    std::uint64_t region = 0;
    std::uint32_t fidelity = 0; // 0 inactive, 1 reduced, 2 full
    Motion motion = Motion::static_body;
    double position[3]{};
    float rotation[4]{0, 0, 0, 1};
    float scale[3]{1, 1, 1};
    Vector3 half_extents{};
    Vector3 linear_velocity{};
    Vector3 angular_velocity{};
};

struct SupportSnapshot {
    std::uint32_t size = sizeof(SupportSnapshot);
    std::uint32_t supported = 0;
    EntityId supporting_entity{};
    double point[3]{};
    Vector3 normal{};
    Vector3 velocity{};
};

struct SolidRayQuery {
    std::uint32_t size = sizeof(SolidRayQuery);
    std::uint64_t region = 0;
    double origin[3]{};
    Vector3 direction{};
    float max_distance = 0;
    EntityId excluded{};
};

struct SolidRaySnapshot {
    std::uint32_t size = sizeof(SolidRaySnapshot);
    std::uint32_t hit = 0;
    EntityId entity{};
    double point[3]{};
    Vector3 normal{};
    float distance = 0;
};

struct DistanceLinkSnapshot {
    std::uint32_t size = sizeof(DistanceLinkSnapshot);
    std::uint32_t broken = 0;
    EntityId first{}, second{};
    float min_distance = 0, max_distance = 0, frequency_hz = 0, damping_ratio = 0;
    float break_threshold = 0, last_break_impulse = 0;
    std::uint64_t break_step = 0;
};

enum class DependencyReason : std::uint32_t { available, disabled, link_broken, upstream_unavailable };
struct DependencySnapshot {
    std::uint32_t size = sizeof(DependencySnapshot);
    std::uint32_t available = 0;
    DependencyReason reason = DependencyReason::available;
    DependencyReason root_reason = DependencyReason::available;
    EntityId provider{}, gate{}, root_cause{};
    float break_impulse = 0;
    std::uint32_t path_length = 0;
    std::uint64_t break_step = 0;
};

enum class CharacterGroundState : std::uint32_t { grounded, steep_ground, unsupported, airborne };
struct CharacterSnapshot {
    std::uint32_t size = sizeof(CharacterSnapshot);
    CharacterGroundState ground_state = CharacterGroundState::airborne;
    double position[3]{};
    float height=0, radius=0, mass=0, max_strength=0, max_slope_angle=0, step_height=0, stick_to_floor_distance=0;
    Vector3 velocity{}, horizontal_velocity{}, ground_normal{}, ground_velocity{};
    float pending_jump_speed = 0;
    EntityId supporting_entity{};
};

enum class CausalKind : std::uint32_t {
    capture_started,
    distance_link_changed,
    distance_link_removed,
    constraint_broken,
    dependency_configured,
    dependency_removed,
    dependency_enabled,
    dependency_state_changed,
    world_event
};
enum class CausalOrigin : std::uint32_t { runtime, authoring, physics, gameplay, derived };
enum class CausalQuantity : std::uint32_t { none, linear_impulse };
struct CausalHistorySnapshot {
    std::uint32_t size=sizeof(CausalHistorySnapshot), capturing=0;
    EntityId history_id{}, capture_id{};
    std::uint64_t first_sequence=1,next_sequence=1;
    std::uint32_t retained_count=0,capacity=0;
};
struct CausalEventSnapshot {
    std::uint32_t size=sizeof(CausalEventSnapshot);
    CausalKind kind=CausalKind::capture_started;
    CausalOrigin origin=CausalOrigin::runtime;
    std::uint32_t value=0;
    CausalQuantity quantity_kind=CausalQuantity::none;
    DependencyReason reason=DependencyReason::available,root_reason=DependencyReason::available;
    std::uint32_t parent_retained=0;
    std::uint64_t sequence=0,parent_sequence=0,solver_step=0,region=0;
    EntityId id{},parent_id{},capture_id{},subject{},first{},second{},root_entity{};
    float quantity=0;
};

struct MaterialSnapshot {
    std::uint32_t size=sizeof(MaterialSnapshot), has_native_mass=0;
    EntityId id{}, render_material{};
    float density=1000, friction=0.5F, restitution=0, native_mass=0;
    double volume=0, mass=0;
};
struct CausalMaterialSnapshot {
    std::uint32_t size=sizeof(CausalMaterialSnapshot);
    EntityId event_id{}, first_material{}, second_material{};
};
struct VehicleWheelSnapshot {
    std::uint32_t grounded=0;
    EntityId supporting_entity{},material{};
    double point[3]{};
    Vector3 normal{};
    float suspension_length=0,normal_force=0,longitudinal_force=0,lateral_force=0;
};
struct TireProfile {
    float front_drive=.5F, front_brake=.6F, sliding_grip=.8F, roll_relief=0;
    float effective_mass=100, handbrake=0;
};
struct TireMotion { float spin_mps[4]{}, side_mps[4]{}; };
// Persisted brake configuration. Mode: 0 automatic, 1 mass-derived,
// 2 fixed force, 3 physical torque, 4 legacy.
struct VehicleBrakeProfile {
    std::uint32_t size=sizeof(VehicleBrakeProfile);
    std::uint32_t mode=0;
    float front_bias=.65F;
    float deceleration_g=1.10F;
    float front_torque_nm=4000.F;
    float rear_torque_nm=2150.F;
    std::uint32_t abs=1;
    std::uint32_t distribute_by_load=1;
    std::uint32_t authored_bias_only=0;
    float locked_grip=.75F;
    float brake_force=12000.F;
    // Read-only authored chassis mass in kg. Zero means volume times material density.
    // Writing a brake profile never changes the mass; use VehicleMassApi.
    float mass_kg=0;
};
struct VehicleBrakeApi {
    std::uint32_t size=sizeof(VehicleBrakeApi);
    Result (*read)(void*,EntityId,VehicleBrakeProfile*) noexcept=nullptr;
    Result (*write)(void*,EntityId,const VehicleBrakeProfile*) noexcept=nullptr;
    // Appended mass access. Check size before calling. Mass in kg; 0 returns to density-derived mass.
    // A written mass applies to the live physics body immediately.
    Result (*read_mass)(void*,EntityId,float*) noexcept=nullptr;
    Result (*write_mass)(void*,EntityId,float) noexcept=nullptr;
};
struct VehicleSnapshot {
    std::uint32_t size=sizeof(VehicleSnapshot);
    float throttle=0,steering=0,brake=0,forward_speed=0;
    double distance=0;
    VehicleWheelSnapshot wheels[4]{};
};
// Opt-in developer-only diagnostics. Actual speed/controls/force are read
// by the host from the current authorized actor/carrier solver observation,
// never supplied by this module. Flags independently admit modeled fields.
inline constexpr std::uint32_t developer_vehicle_rpm=1U;
inline constexpr std::uint32_t developer_vehicle_gear=2U;
inline constexpr std::uint32_t developer_vehicle_force=4U;
inline constexpr std::uint32_t developer_vehicle_flags=7U;
struct DeveloperVehicleTelemetry {
    std::uint32_t size=sizeof(DeveloperVehicleTelemetry),flags=0;
    EntityId actor{},carrier{};
    std::uint64_t world_ticks=0;
    float modeled_rpm=0,requested_force_n=0;
    std::int32_t modeled_gear=0;
};
struct CharacterAttachmentSnapshot {
    std::uint32_t size=sizeof(CharacterAttachmentSnapshot),attached=0;
    EntityId carrier{};
    Vector3 offset{};
};
struct CameraPose {
    std::uint32_t size=sizeof(CameraPose);
    double position[3]{};
    float rotation[4]{0,0,0,1};
};
struct RenderMeshPose {
    std::uint32_t size = sizeof(RenderMeshPose);
    double position[3]{};
    float rotation[4]{0, 0, 0, 1};
};
// Queue a view for the current World tick. A nil carrier requests only
// self-visibility for the existing walking camera. Otherwise the eye is in
// metric carrier coordinates and the actor must occupy that actual carrier.
// This cannot modify the World, lens, or vehicle render resources.
struct LocalFirstPersonRequest {
    std::uint32_t size = sizeof(LocalFirstPersonRequest);
    std::uint64_t world_ticks = 0;
    EntityId camera{}, actor{}, carrier{};
    Vector3 carrier_local_eye{};
    float carrier_local_rotation[4]{0, 0, 0, 1};
};
struct CameraLens {
    std::uint32_t size = sizeof(CameraLens);
    float vertical_fov_radians = 1.0471975512F;
    float near_plane = 0.05F;
    float far_plane = 1000.0F;
};
enum class JointDriveMode : std::uint32_t { off, velocity, position, position_and_velocity };
struct JointDrive {
    std::uint32_t size = sizeof(JointDrive);
    JointDriveMode mode = JointDriveMode::position;
    float target_angle = 0, target_velocity = 0, frequency_hz = 4, damping_ratio = 1,
          max_torque = 100;
};
struct PoweredHingeSnapshot {
    std::uint32_t size = sizeof(PoweredHingeSnapshot);
    EntityId first{}, second{};
    JointDrive drive{};
    std::uint32_t enabled = 0, simulated = 0, active = 0;
    float min_angle = 0, max_angle = 0, angle = 0, error = 0, motor_impulse = 0, limit_impulse = 0,
          linear_impulse = 0;
};

struct SwingTwistDrive {
    std::uint32_t size = sizeof(SwingTwistDrive);
    JointDriveMode swing_mode = JointDriveMode::position, twist_mode = JointDriveMode::position;
    float target_orientation[4]{0, 0, 0, 1}, target_velocity[3]{};
    float frequency_hz = 4, damping_ratio = 1, max_swing_axis_torque = 100, max_twist_torque = 100;
};
struct PhysicalRigSnapshot {
    std::uint32_t size = sizeof(PhysicalRigSnapshot);
    EntityId root{};
    std::uint32_t node = 0;
    float translation[3]{}, rotation[4]{0, 0, 0, 1};
};
struct SwingTwistSnapshot {
    std::uint32_t size = sizeof(SwingTwistSnapshot);
    EntityId first{}, second{};
    SwingTwistDrive drive{};
    std::uint32_t enabled = 0, simulated = 0, active = 0;
    float swing_half_angle = 0, twist_min = 0, twist_max = 0;
    float orientation[4]{0, 0, 0, 1}, angular_error = 0, motor_impulses[3]{}, limit_impulses[3]{},
                                      linear_impulse = 0;
};
struct AnimationSnapshot {
    std::uint32_t size=sizeof(AnimationSnapshot),clip=0,playing=0,looping=0,node_count=0,part_count=0;
    float rate=1;double time=0,duration=0;char clip_name[129]{};
};
struct RigNodeSnapshot {
    std::uint32_t size = sizeof(RigNodeSnapshot), node = 0, physical = 0;
    double position[3]{};
    float rotation[4]{0,0,0,1}, scale = 1;
};
// Modifies the lighting and rotation of an authored light while retaining its
// type, range and spatial position.
struct LightControl {
    std::uint32_t size = sizeof(LightControl);
    float rotation[4]{0, 0, 0, 1};
    Vector3 color{1, 1, 1};
    float intensity = 1;
    std::uint32_t enabled = 1;
};
struct AudioSnapshot {
    std::uint32_t size=sizeof(AudioSnapshot),playing=0,looping=0,output_active=0;
    float gain=0,pitch=1,reference_distance=1,max_distance=50,left_gain=0,right_gain=0,distance=0;
    double time=0,duration=0;std::uint64_t delivered_frames=0,underrun_frames=0;
};
struct MotorLayer {
    // OR into bank on the higher RPM layer of a decorrelated pair.
    static constexpr std::uint32_t equal_power = 1U << 8;
    EntityId sound{}; // Sound resource ID, not an emitter entity.
    std::uint32_t turns = 0, bank = 0; // revolutions per loop, 0 coast / 1 drive / 2 induction / 3 independent induction
    float gain = 1;
};
struct AudioProgramSnapshot {
    std::uint32_t size = sizeof(AudioProgramSnapshot), cue_index = 0, cue_count = 0, reserved = 0;
    std::uint64_t program_frame = 0, cue_frame = 0, cycle_frames = 0;
};
struct Quaternion {float x=0,y=0,z=0,w=1;};
// Optional visual-only local quaternion delta, current writable update only.
struct VisualJointOffset {std::uint32_t size=sizeof(VisualJointOffset),node=0;Quaternion delta{};};
static_assert(sizeof(VisualJointOffset)==24U);
// Versioned, opt-in local presentation proxy wire. All inputs are copied in
// the callback. No World entity creation/physics/save mutation or arbitrary
// render mesh replacements, and listed means mesh-list inclusion, not pixels.
inline constexpr std::uint32_t max_presentation_proxy_specs=32;
enum class PresentationProxyPlacement:std::uint32_t {authored=0,free_pose=1,rigid_node=2};
enum class PresentationProxyListing:std::uint32_t {pending=0,hidden=1,listed=2,unavailable=3};
struct PresentationProxyNode {
    EntityId root{},rig{};
    std::uint32_t node=0,reserved=0;
    Vector3 local_translation{};
    Quaternion local_rotation{};
    float local_scale=1;
};
struct PresentationProxySpec {
    std::uint32_t size=sizeof(PresentationProxySpec),alternate_count=0,node_count=0,reserved=0;
    EntityId entity{},expected_mesh{};
    EntityId alternate_meshes[4]{};
    PresentationProxyNode node_bindings[4]{};
};
struct PresentationProxyCommand {
    std::uint32_t size=sizeof(PresentationProxyCommand),slot=0,visible=0,mesh_index=0;
    std::uint64_t activation=0,revision=0,region=0;
    PresentationProxyPlacement placement=PresentationProxyPlacement::authored;
    std::uint32_t node_binding=0;
    double position[3]{};
    Quaternion rotation{};
};
struct PresentationProxySnapshot {
    std::uint32_t size=sizeof(PresentationProxySnapshot),slot=0,requested_visible=0,mesh_index=0;
    std::uint64_t activation=0,revision=0,render_frame=0,render_world_ticks=0;
    std::uint64_t region=0;
    PresentationProxyPlacement placement=PresentationProxyPlacement::authored;
    PresentationProxyListing listing=PresentationProxyListing::pending;
    std::uint32_t authored_rig_part=0,node=0;
    EntityId entity{},mesh{},attachment_root{};
    double position[3]{};
    Quaternion rotation{};
    Vector3 scale{1,1,1};
};

inline constexpr std::uint32_t max_visual_joint_offsets=32;
// Fixed-layout wire values. No STL or game-native object memory crosses the module boundary.
enum class ComponentKind : std::uint32_t {
    boolean = 1,
    integer = 2,
    real = 3,
    text = 4,
    identifier = 5
};
inline constexpr std::uint32_t component_field_capacity = 16;
struct ComponentFieldSchema {
    std::uint32_t id = 0;
    ComponentKind kind = ComponentKind::boolean;
    char name[65]{};
};
struct ComponentSchema {
    std::uint32_t size = sizeof(ComponentSchema), version = 1, field_count = 0;
    EntityId type{};
    char name[129]{};
    ComponentFieldSchema fields[component_field_capacity]{};
};
struct ComponentValue {
    std::uint32_t id = 0;
    ComponentKind kind = ComponentKind::boolean;
    std::uint32_t boolean = 0;
    std::int64_t integer = 0;
    double real = 0;
    EntityId identifier{};
    char text[129]{};
};
struct ComponentData {
    std::uint32_t size = sizeof(ComponentData), version = 1, field_count = 0;
    EntityId type{};
    ComponentValue fields[component_field_capacity]{};
};
struct RelationKey {
    EntityId subject{}, kind{}, object{};
};
struct RelationInfo {
    std::uint32_t size = sizeof(RelationInfo), component_count = 0;
    std::uint64_t revision = 0;
    RelationKey key;
};
inline constexpr std::uint32_t relation_page_capacity = 64;
struct RelationPage {
    std::uint32_t size = sizeof(RelationPage), count = 0, has_more = 0, cursor_valid = 0;
    // Zero requests a new view; retained tokens are invalidated by relation edits/restore.
    std::uint64_t revision = 0;
    RelationKey after{};
    RelationKey entries[relation_page_capacity]{};
};
enum class RelationDirection : std::uint32_t { outgoing = 1, incoming = 2, both = 3 };
struct WorldClockSnapshot {std::uint32_t size=sizeof(WorldClockSnapshot),rate_milli=1000,rate_remainder=0,paused=0,automatic=1;std::uint64_t ticks=0,ticks_per_second=1'000'000;double input_fraction=0;};
struct EventRef {
    EntityId history{}, id{};
    std::uint64_t sequence = 0;
};
struct WorldEventRequest {
    std::uint32_t size = sizeof(WorldEventRequest), retained = 1, parent_count = 0;
    EntityId subject{}, target{}, object{};
    std::uint64_t region = 0;
    ComponentData payload;
    EventRef parents[4]{};
};
struct WorldEventSnapshot {
    std::uint32_t size = sizeof(WorldEventSnapshot), kind = 0, origin = 0, has_payload = 0,
                  parent_count = 0, retained = 1;
    EventRef ref;
    std::uint64_t world_ticks = 0, region = 0;
    EntityId subject{}, target{}, object{};
    ComponentData payload;
    EventRef parents[4]{};
    std::uint32_t parent_retained[4]{};
};
struct SignalWindowSnapshot {
    std::uint32_t size = sizeof(SignalWindowSnapshot), retained_count = 0, capacity = 256;
    EntityId stream{};
    std::uint64_t first_sequence = 1, next_sequence = 1, lifetime_ticks = 1'000'000;
};
enum class ScheduleCatchUp : std::uint32_t { replay, coalesce };
enum class ScheduleFailure : std::uint32_t {
    none,
    event_rejected,
    time_overflow,
    occurrence_overflow
};
struct ScheduleRequest {
    std::uint32_t size = sizeof(ScheduleRequest);
    ScheduleCatchUp catch_up = ScheduleCatchUp::coalesce;
    EntityId id{};
    std::uint64_t due_ticks = 0, interval_ticks = 0;
    WorldEventRequest event;
};
struct ScheduleSummary {
    EntityId id{}, subject{}, target{}, object{}, type{};
    std::uint64_t due_ticks = 0, interval_ticks = 0, occurrence = 0, region = 0;
    ScheduleCatchUp catch_up = ScheduleCatchUp::coalesce;
    ScheduleFailure failure = ScheduleFailure::none;
    Result event_result = Result::success;
    std::uint32_t retained = 1;
};
struct ScheduleSnapshot {
    std::uint32_t size = sizeof(ScheduleSnapshot);
    ScheduleSummary summary;
    WorldEventRequest event;
};
struct SchedulePageSnapshot {
    std::uint32_t size = sizeof(SchedulePageSnapshot), count = 0, has_more = 0;
    EntityId after{};
    ScheduleSummary entries[64]{};
};
struct SchedulerSnapshot {
    std::uint32_t size = sizeof(SchedulerSnapshot), count = 0, pending = 0, failed = 0,
                  capacity = 16384, dispatch_budget = 256, has_next = 0, due_remaining = 0;
    std::uint64_t next_due_ticks = 0;
};
struct ScheduleDispatchSnapshot {
    std::uint32_t size = sizeof(ScheduleDispatchSnapshot), processed = 0, fired = 0, failed = 0,
                  due_remaining = 0;
};
struct EventScheduleSnapshot {
    std::uint32_t size = sizeof(EventScheduleSnapshot), has_schedule = 0;
    EntityId id{};
    std::uint64_t due_ticks = 0, occurrence = 0, count = 0;
};
inline constexpr std::uint32_t quantity_type_capacity = 4096, quantity_account_capacity = 65536,
                               quantity_accounts_per_holder = 64;
struct QuantityKey {
    EntityId holder{}, type{};
};
struct QuantityTypeSnapshot {
    std::uint32_t size = sizeof(QuantityTypeSnapshot), version = 1, quanta_per_unit = 1;
    EntityId id{};
    char name[129]{};
};
struct QuantityTypePageSnapshot {
    std::uint32_t size = sizeof(QuantityTypePageSnapshot), count = 0, has_more = 0;
    EntityId after{};
    QuantityTypeSnapshot entries[64]{};
};
struct QuantityAccount {
    QuantityKey key;
    std::int64_t amount = 0, capacity = 0;
};
struct QuantityAccountSnapshot {
    std::uint32_t size = sizeof(QuantityAccountSnapshot);
    QuantityAccount account;
};
struct QuantityAccountsSnapshot {
    std::uint32_t size = sizeof(QuantityAccountsSnapshot), count = 0;
    QuantityAccount entries[64]{};
};
enum class QuantityOperation : std::uint32_t { produce, consume, transfer };
struct QuantityTransactionRequest {
    std::uint32_t size = sizeof(QuantityTransactionRequest);
    QuantityOperation operation = QuantityOperation::transfer;
    EntityId type{}, source{}, target{};
    std::int64_t amount = 0;
    std::uint32_t parent_count = 0;
    EventRef parents[4]{};
};
struct QuantityReceiptSnapshot {
    std::uint32_t size = sizeof(QuantityReceiptSnapshot);
    Result result = Result::invalid_argument, event_result = Result::success;
    EventRef event;
    std::int64_t source_before = 0, source_after = 0, target_before = 0, target_after = 0;
};
enum class RuleCompare : std::uint32_t { equal, not_equal, less, less_equal, greater, greater_equal };
enum class RuleConditionOperation : std::uint32_t { entity_exists, component_field, relation_exists, quantity, time_at_least };
enum class RuleEffectOperation : std::uint32_t { set_component, emit_event, quantity, relation, schedule_event };
enum class RuleOutcome : std::uint32_t { never_evaluated, applied, condition_false, missing_state, trigger_pruned, effect_rejected };
struct RuleCondition {
    RuleConditionOperation operation = RuleConditionOperation::entity_exists;
    RuleCompare comparison = RuleCompare::equal;
    EntityId entity{}, type{};
    std::uint32_t version = 1;
    ComponentValue field;
    RelationKey relation;
    QuantityKey quantity;
    std::int64_t amount = 0;
    std::uint64_t not_before_ticks = 0;
};
struct RuleEffect {
    RuleEffectOperation operation = RuleEffectOperation::set_component;
    EntityId entity{};
    ComponentData component;
    WorldEventRequest event;
    QuantityTransactionRequest quantity;
    RelationKey relation;
    std::uint32_t relation_present = 1;
    std::uint64_t delay_ticks = 0;
};
struct RuleDefinition {
    std::uint32_t size = sizeof(RuleDefinition), version = 1, enabled = 1, condition_count = 0;
    EntityId id{}, trigger_type{}, trigger_subject{};
    RuleCondition conditions[8]{};
    RuleEffect effect;
};
struct RuleSummary {
    EntityId id{}, trigger_type{}, trigger_subject{};
    std::uint32_t enabled = 0, condition_count = 0, effect_operation = 0, condition_index = 0, detail = 0;
    RuleOutcome outcome = RuleOutcome::never_evaluated;
    std::uint64_t evaluations = 0, coalesced = 0;
    EventRef pending, trigger, output;
    EntityId schedule{};
};
struct RuleSnapshot {
    std::uint32_t size = sizeof(RuleSnapshot);
    RuleDefinition definition;
    RuleSummary summary;
};
struct RulePageSnapshot {
    std::uint32_t size = sizeof(RulePageSnapshot), count = 0, has_more = 0;
    EntityId after{};
    RuleSummary entries[64]{};
};
struct RuleInfoSnapshot {
    std::uint32_t size = sizeof(RuleInfoSnapshot), count = 0, enabled = 0, pending = 0, capacity = 512, dispatch_budget = 64;
};
struct RuleDispatchSnapshot {
    std::uint32_t size = sizeof(RuleDispatchSnapshot), evaluated = 0, applied = 0, rejected = 0, pending = 0;
};
// Optional, fixed-layout native module extension. Deliberately contains no solver IDs,
// native pointers to rigs, impulses, animation override or "make this physical" shortcut.
enum class PuppetShape : std::uint32_t { box=1, sphere=2, capsule=3 };
struct PuppetPart {
    std::uint32_t node=0; PuppetShape shape{};
    Vector3 dimensions{}, com_to_node{}; Quaternion com_to_node_rotation{};
    float friction=.5F, restitution=0;
};
struct PuppetFrame { Vector3 anchor{}, axis{}, normal{}; };
struct PuppetLink {
    std::uint32_t parent=0,child=0; PuppetFrame frames[2]{};
    float swing=0,twist_min=0,twist_max=0;
    Vector3 neutral{}, forward_response{}, side_response{}, brace{};
    float frequency_hz=0,damping_ratio=0,swing_torque=0,twist_torque=0;
};
struct PuppetProfile {
    std::uint32_t size=sizeof(PuppetProfile), rig_nodes=0, count=0, support_mask=0;
    EntityId rig{}; PuppetPart parts[16]{}; PuppetLink links[15]{};
    Vector3 local_up{0,1,0},local_forward{0,0,1};
    float support_radius=0,fall_radius=0,upright_min_dot=0,fall_min_dot=0,prediction_seconds=0,brace_strength=0;
    std::uint32_t no_support_grace_ticks=0,recovery_ticks=0,quiet_ticks=0,return_clip=0;
    float settle_linear=0,settle_angular=0,max_return_planar=0,max_return_vertical=0,ground_probe=0,slop=0;
};
enum class PuppetState : std::uint32_t { unowned, waiting, balancing, stumbling, fallen, return_ready, verifying, quarantined };
struct PuppetObservation {
    std::uint32_t size=sizeof(PuppetObservation); PuppetState phase=PuppetState::unowned;
    std::uint64_t activation=0, solver_tick=0;
};
struct PuppetReturn { std::uint32_t size=sizeof(PuppetReturn),reserved=0; std::uint64_t activation=0; double x=0,y=0,z=0; };
// Optional separate startup-only record. The established profile/table layout is unchanged.
struct PuppetPhysicalSprings {
    std::uint32_t size=sizeof(PuppetPhysicalSprings), link_mask=0;
    struct Entry {float stiffness_nm_per_rad=0,damping_nm_s_per_rad=0;} links[15]{};
};
struct PuppetApi {
    std::uint32_t size=sizeof(PuppetApi);
    Result (*bind)(void*,EntityId,const PuppetProfile*) noexcept=nullptr; // start only; no simulation mutation
    Result (*begin)(void*,EntityId) noexcept=nullptr;                    // explicit positive-dt update
    Result (*observe)(void*,EntityId,PuppetObservation*) noexcept=nullptr;
    Result (*recover)(void*,EntityId,const PuppetReturn*) noexcept=nullptr;
};
// Optional startup-only, bounded list of authored return clip indices on the actor's bound rig.
// No joint poses, raw world or solver resources are supplied through these records.
struct PuppetReturnCatalog {
    std::uint32_t size=sizeof(PuppetReturnCatalog),count=0,clips[4]{},max_steps=240,confirmation_steps=10;
    float max_target_radians_per_step=.015F,torque_fraction=.5F;
};
enum class PuppetAlignmentState:std::uint32_t {idle,approaching,matched,refused,expired};
struct PuppetAlignmentObservation {
    std::uint32_t size=sizeof(PuppetAlignmentObservation);PuppetAlignmentState state=PuppetAlignmentState::idle;
    std::uint64_t activation=0;float max_position_error=0,max_rotation_error=0,max_linear_speed=0,max_angular_speed=0;
};
struct PuppetAlignmentApi {
    std::uint32_t size=sizeof(PuppetAlignmentApi);
    Result (*bind_catalog)(void*,EntityId,const PuppetReturnCatalog*) noexcept=nullptr;
    Result (*align)(void*,EntityId,const PuppetReturn*,std::uint32_t slot) noexcept=nullptr;
    Result (*observe)(void*,EntityId,std::uint64_t,PuppetAlignmentObservation*) noexcept=nullptr;
};
// Trusted authored content declared at module startup. Gameplay selects only
// a registered slot and an admitted actor, never a solver body/force/pose.
struct ClipContactProfile {
    std::uint32_t size=sizeof(ClipContactProfile),clip=0,from_node=0,to_node=0,
        first_tick=0,end_tick=0;EntityId rig{};
    char clip_name[128]{};double duration=0;
    float fraction=0,half_extent=0,surface_clearance=0,max_step=0;
};
struct ClipContactApi {
    std::uint32_t size=sizeof(ClipContactApi);
    Result (*bind)(void*,EntityId,std::uint32_t,const ClipContactProfile*) noexcept=nullptr;
    Result (*request)(void*,EntityId,std::uint32_t,EntityId) noexcept=nullptr;
    Result (*cancel)(void*,EntityId) noexcept=nullptr;
};
struct HostApi {
    std::uint32_t abi_version = module::abi_version;
    std::uint32_t size = sizeof(HostApi);
    void* context = nullptr;
    std::size_t (*world_entity_count)(void* context) noexcept = nullptr;
    std::size_t (*world_resource_count)(void* context) noexcept = nullptr;
    void (*log)(void* context, LogLevel level, const char* message) noexcept = nullptr;
    // Append-only ABI 1 extension. Check size before accessing these slots.
    Result (*read_entity)(void* context, EntityId id, EntitySnapshot* output) noexcept = nullptr;
    Result (*set_body_velocity)(void* context, EntityId id, Vector3 linear, Vector3 angular) noexcept = nullptr;
    Result (*read_body_support)(void* context, EntityId id, Vector3 up, float min_up_dot, SupportSnapshot* output) noexcept = nullptr;
    Result (*read_distance_link)(void* context, EntityId id, DistanceLinkSnapshot* output) noexcept = nullptr;
    Result (*read_dependency)(void* context, EntityId id, DependencySnapshot* output) noexcept = nullptr;
    Result (*read_character)(void* context, EntityId id, CharacterSnapshot* output) noexcept = nullptr;
    Result (*control_character)(void* context, EntityId id, Vector3 horizontal, float jump_speed) noexcept = nullptr;
    Result (*read_causal_history)(void* context,CausalHistorySnapshot* output) noexcept = nullptr;
    Result (*read_causal_event)(void* context,EntityId history_id,std::uint64_t sequence,CausalEventSnapshot* output) noexcept = nullptr;
    Result (*set_dependency_enabled)(void* context,EntityId id,std::uint32_t enabled) noexcept = nullptr;
    Result (*read_material)(void* context,EntityId entity,MaterialSnapshot* output) noexcept = nullptr;
    Result (*read_causal_materials)(void* context,EntityId history,std::uint64_t sequence,CausalMaterialSnapshot* output) noexcept = nullptr;
    Result (*read_vehicle)(void* context,EntityId id,VehicleSnapshot* output) noexcept = nullptr;
    Result (*control_vehicle)(void* context,EntityId id,float throttle,float steering,float brake) noexcept = nullptr;
    Result (*read_character_attachment)(void* context,EntityId id,CharacterAttachmentSnapshot* output) noexcept = nullptr;
    Result (*attach_character)(void* context,EntityId character,EntityId carrier,Vector3 offset,float max_distance) noexcept = nullptr;
    Result (*detach_character)(void* context,EntityId character,Vector3 offset,float max_speed,float max_drop) noexcept = nullptr;
    Result (*read_camera_pose)(void* context,EntityId camera,CameraPose* output) noexcept = nullptr;
    Result (*set_camera_pose)(void* context,EntityId camera,const CameraPose* pose) noexcept = nullptr;
    Result (*read_animation)(void* context,EntityId id,AnimationSnapshot* output) noexcept = nullptr;
    Result (*control_animation)(void* context,EntityId id,std::uint32_t clip,float rate,std::uint32_t playing,std::uint32_t looping,std::uint32_t restart) noexcept = nullptr;
    Result (*read_audio)(void* context,EntityId id,AudioSnapshot* output) noexcept = nullptr;
    Result (*control_audio)(void* context,EntityId id,float gain,float pitch,std::uint32_t playing,std::uint32_t restart) noexcept = nullptr;
    Result (*set_character_facing)(void* context,EntityId id,Quaternion facing) noexcept = nullptr;
    Result (*register_component_schema)(void*,const ComponentSchema*) noexcept=nullptr;
    Result (*read_component_schema)(void*,EntityId type,ComponentSchema*) noexcept=nullptr;
    Result (*read_component)(void*,EntityId owner,EntityId type,ComponentData*) noexcept=nullptr;
    Result (*set_component)(void*,EntityId owner,const ComponentData*) noexcept=nullptr;
    Result (*remove_component)(void*,EntityId owner,EntityId type) noexcept=nullptr;

    Result (*read_relation)(void*,RelationKey,RelationInfo*) noexcept=nullptr;
    Result (*read_relations)(void*,EntityId endpoint,RelationDirection,EntityId kind,RelationPage*) noexcept=nullptr;
    Result (*add_relation)(void*,RelationKey) noexcept=nullptr;
    Result (*remove_relation)(void*,RelationKey) noexcept=nullptr;
    Result (*read_relation_component)(void*,RelationKey,EntityId type,ComponentData*) noexcept=nullptr;
    Result (*set_relation_component)(void*,RelationKey,const ComponentData*) noexcept=nullptr;
    Result (*remove_relation_component)(void*,RelationKey,EntityId type) noexcept=nullptr;

    Result (*read_world_clock)(void*,WorldClockSnapshot*) noexcept=nullptr;
    Result (*configure_world_clock)(void*,std::uint32_t paused,std::uint32_t rate,std::uint32_t automatic) noexcept=nullptr;
    Result (*step_world_clock)(void*,std::uint64_t ticks) noexcept=nullptr;

    Result (*emit_world_event)(void *, const WorldEventRequest *, EventRef *) noexcept = nullptr;
    Result (*read_world_event)(void *, EntityId history, std::uint64_t sequence,
                               WorldEventSnapshot *) noexcept = nullptr;
    Result (*read_signal_window)(void *, SignalWindowSnapshot *) noexcept = nullptr;
    Result (*read_world_signal)(void *, EntityId stream, std::uint64_t sequence,
                                WorldEventSnapshot *) noexcept = nullptr;
    Result (*schedule_event)(void *, const ScheduleRequest *, EntityId *) noexcept = nullptr;
    Result (*cancel_schedule)(void *, EntityId) noexcept = nullptr;
    Result (*read_schedule)(void *, EntityId, ScheduleSnapshot *) noexcept = nullptr;
    Result (*read_schedules)(void *, SchedulePageSnapshot *) noexcept = nullptr;
    Result (*read_scheduler)(void *, SchedulerSnapshot *) noexcept = nullptr;
    Result (*dispatch_schedules)(void *, std::uint32_t,
                                 ScheduleDispatchSnapshot *) noexcept = nullptr;
    Result (*read_event_schedule)(void *, EventRef, std::uint32_t,
                                  EventScheduleSnapshot *) noexcept = nullptr;
    Result (*register_quantity_type)(void *, const QuantityTypeSnapshot *) noexcept = nullptr;
    Result (*remove_quantity_type)(void *, EntityId) noexcept = nullptr;
    Result (*read_quantity_type)(void *, EntityId, QuantityTypeSnapshot *) noexcept = nullptr;
    Result (*read_quantity_types)(void *, QuantityTypePageSnapshot *) noexcept = nullptr;
    Result (*create_quantity_account)(void *, QuantityKey, std::int64_t) noexcept = nullptr;
    Result (*set_quantity_capacity)(void *, QuantityKey, std::int64_t) noexcept = nullptr;
    Result (*remove_quantity_account)(void *, QuantityKey) noexcept = nullptr;
    Result (*read_quantity_account)(void *, QuantityKey,
                                    QuantityAccountSnapshot *) noexcept = nullptr;
    Result (*read_quantity_accounts)(void *, EntityId,
                                     QuantityAccountsSnapshot *) noexcept = nullptr;
    Result (*transact_quantity)(void *, const QuantityTransactionRequest *,
                                QuantityReceiptSnapshot *) noexcept = nullptr;
    Result (*add_rule)(void *, const RuleDefinition *) noexcept = nullptr;
    Result (*remove_rule)(void *, EntityId) noexcept = nullptr;
    Result (*set_rule_enabled)(void *, EntityId, std::uint32_t) noexcept = nullptr;
    Result (*read_rule)(void *, EntityId, RuleSnapshot *) noexcept = nullptr;
    Result (*read_rules)(void *, RulePageSnapshot *) noexcept = nullptr;
    Result (*read_rule_info)(void *, RuleInfoSnapshot *) noexcept = nullptr;
    Result (*dispatch_rules)(void *, std::uint32_t, RuleDispatchSnapshot *) noexcept = nullptr;
    Result (*read_powered_hinge)(void *, EntityId, PoweredHingeSnapshot *) noexcept = nullptr;
    Result (*control_powered_hinge)(void *, EntityId, const JointDrive *,
                                    std::uint32_t) noexcept = nullptr;
    Result (*read_swing_twist_joint)(void *, EntityId, SwingTwistSnapshot *) noexcept = nullptr;
    Result (*control_swing_twist_joint)(void *, EntityId, const SwingTwistDrive *,
                                        std::uint32_t) noexcept = nullptr;
    Result (*read_physical_rig)(void *, EntityId, PhysicalRigSnapshot *) noexcept = nullptr;
    Result (*control_animation_mix)(void *, EntityId, std::uint32_t, std::uint32_t, float, float) noexcept = nullptr;
    Result (*read_rig_node)(void *, EntityId, std::uint32_t, std::uint32_t, RigNodeSnapshot *) noexcept = nullptr;
    Result (*read_camera_lens)(void *, EntityId, CameraLens *) noexcept = nullptr;
    Result (*set_camera_lens)(void *, EntityId, const CameraLens *) noexcept = nullptr;
    // Updates a non-physical render mesh while preserving its authored scale and region.
    Result (*set_render_mesh_pose)(void *, EntityId, const RenderMeshPose *) noexcept = nullptr;
    Result (*raycast_solid)(void *, const SolidRayQuery *, SolidRaySnapshot *) noexcept = nullptr;
    Result (*control_light)(void *, EntityId, const LightControl *) noexcept = nullptr;
    Result (*set_render_material)(void *, EntityId, EntityId) noexcept = nullptr;
    Result (*set_camera_environment)(void *, EntityId, EntityId) noexcept = nullptr;
    // Optional append-only ABI. Cues are copied during the callback; input memory is never retained.
    Result (*bind_audio_program)(void *, EntityId output, const EntityId *cues,
                                 std::uint32_t count, std::uint64_t initial_phase_frames) noexcept = nullptr;
    Result (*read_audio_program)(void *, EntityId output, AudioProgramSnapshot *) noexcept = nullptr;
    // Optional and append-only; applies only to an explicitly bound program.
    Result (*set_audio_program_listener_relative)(void *, EntityId output, std::uint32_t enabled) noexcept = nullptr;
    // Optional append-only V1 extension; offered only to an opted-in module.
    Result (*request_local_first_person)(void *, const LocalFirstPersonRequest *) noexcept = nullptr;
    // Opt-in local-input-only tail; caller owns the output, no retained pointers.
    Result (*read_gamepad)(void *, GamepadSnapshot *) noexcept = nullptr;
    // Independent visual-only opt-in. Complete current-update batch copied,
    // never retained input memory; empty batch clears this rig root.
    Result (*set_visual_joint_offsets)(void*,EntityId,const VisualJointOffset*,std::uint32_t) noexcept=nullptr;
    Result (*read_visual_rig_node)(void*,EntityId,std::uint32_t,RigNodeSnapshot*) noexcept=nullptr;
    Result (*admit_presentation_proxies)(void*,std::uint64_t,const PresentationProxySpec*,std::uint32_t) noexcept=nullptr;
    Result (*apply_presentation_proxies)(void*,std::uint64_t,const PresentationProxyCommand*,std::uint32_t) noexcept=nullptr;
    Result (*read_presentation_proxy)(void*,EntityId,PresentationProxySnapshot*) noexcept=nullptr;
    Result (*bind_motor)(void*, EntityId, const MotorLayer*, std::uint32_t, float) noexcept = nullptr;
    Result (*control_motor)(void*, EntityId, float, float, float, float) noexcept = nullptr;
    Result (*publish_developer_vehicle_hud)(void*,const DeveloperVehicleTelemetry*) noexcept = nullptr;
    Result (*motor_path)(void*, EntityId, float, float, float) noexcept = nullptr;
    Result (*motor_cue)(void*, EntityId, EntityId, float) noexcept = nullptr;
    Result (*motor_take)(void*, EntityId, EntityId, float, float) noexcept = nullptr;
    Result (*drive_tires)(void*,EntityId,float,float,float,const TireProfile*,TireMotion*) noexcept=nullptr;
    Result (*motor_room)(void*,EntityId,float,float) noexcept=nullptr;
    Result (*submit_stereo)(void*,const float*,std::uint32_t) noexcept=nullptr;
    Result (*scaled_pose)(void*,EntityId,const RenderMeshPose*,Vector3) noexcept=nullptr;
    const PuppetApi* puppet=nullptr;
    Result (*bind_physical_puppet)(void*,EntityId,const PuppetProfile*,const PuppetPhysicalSprings*) noexcept=nullptr;
    const PuppetAlignmentApi* puppet_alignment=nullptr;
    Result (*use_clipped_puppet_support)(void*, EntityId) noexcept=nullptr;
    const ClipContactApi* clip_contact=nullptr;
    const VehicleBrakeApi* vehicle_brakes=nullptr;
};

inline constexpr std::size_t host_api_v1_size = offsetof(HostApi, read_entity);
inline constexpr std::size_t host_api_v1_legacy_extent = offsetof(HostApi, request_local_first_person);
// Export a C function with this name to opt in; the host tests presence only.
inline constexpr const char* local_first_person_v1_opt_in = "vice_enable_local_first_person_v1";
inline constexpr std::size_t host_api_v1_local_first_person_extent=offsetof(HostApi, read_gamepad);
inline constexpr const char* gamepad_v1_opt_in="vice_enable_gamepad_v1";
inline constexpr std::size_t host_api_v1_gamepad_extent=offsetof(HostApi,set_visual_joint_offsets);
inline constexpr std::size_t host_api_v1_visual_joint_extent=offsetof(HostApi,read_visual_rig_node)+sizeof(decltype(HostApi::read_visual_rig_node));
inline constexpr const char* visual_joint_offsets_v1_opt_in="vice_enable_visual_joint_offsets_v1";
inline constexpr std::size_t host_api_v1_presentation_proxy_extent=offsetof(HostApi,read_presentation_proxy)+sizeof(decltype(HostApi::read_presentation_proxy));
inline constexpr const char* presentation_proxies_v1_opt_in="vice_enable_presentation_proxies_v1";

inline constexpr std::size_t host_api_v1_motor_extent = offsetof(HostApi, control_motor) + sizeof(decltype(HostApi::control_motor));
inline constexpr const char* motor_v1_opt_in = "vice_enable_motor_audio_v1";
inline constexpr const char* developer_vehicle_hud_v1_opt_in="vice_enable_developer_vehicle_hud_v1";
inline constexpr std::size_t host_api_v1_developer_vehicle_hud_extent=
    offsetof(HostApi,publish_developer_vehicle_hud)+sizeof(decltype(HostApi::publish_developer_vehicle_hud));

// Opt in to absolute camera and render-only mesh poses in on_frame, after
// physics. These writes persist in World. Do not integrate motion in on_frame.
inline constexpr const char* frame_poses_v1_opt_in = "vice_enable_frame_poses_v1";
inline constexpr const char* motor_acoustics_v1_opt_in = "vice_enable_motor_acoustics_v1";
inline constexpr std::size_t host_api_v1_motor_acoustics_extent =
    offsetof(HostApi, motor_cue) + sizeof(decltype(HostApi::motor_cue));
inline constexpr const char* motor_take_v1_opt_in = "vice_enable_motor_take_v1";
inline constexpr std::size_t host_api_v1_motor_take_extent =
    offsetof(HostApi, motor_take) + sizeof(decltype(HostApi::motor_take));

inline constexpr const char* cabin_v1_opt_in="vice_enable_cabin_v1";
inline constexpr std::size_t host_api_v1_cabin_extent=offsetof(HostApi,scaled_pose)+sizeof(decltype(HostApi::scaled_pose));
inline constexpr const char* drive_v1_opt_in="vice_enable_drive_v1";
inline constexpr std::size_t host_api_v1_drive_extent=offsetof(HostApi,motor_room)+sizeof(decltype(HostApi::motor_room));

inline constexpr const char* puppet_v1_opt_in="vice_enable_active_articulation_v1";
inline constexpr std::size_t host_api_v1_puppet_extent=offsetof(HostApi,puppet)+sizeof(decltype(HostApi::puppet));
// Preserve the released cabin tail; optional puppets must not reuse either callback slot.
static_assert(offsetof(HostApi,submit_stereo)==host_api_v1_drive_extent);
static_assert(offsetof(HostApi,scaled_pose)==host_api_v1_drive_extent+sizeof(decltype(HostApi::submit_stereo)));
static_assert(offsetof(HostApi,puppet)==host_api_v1_cabin_extent);
inline constexpr const char* puppet_physical_springs_v1_opt_in="vice_enable_articulation_physical_springs_v1";
inline constexpr std::size_t host_api_v1_puppet_springs_extent=offsetof(HostApi,bind_physical_puppet)+sizeof(decltype(HostApi::bind_physical_puppet));
static_assert(offsetof(HostApi,bind_physical_puppet)==host_api_v1_puppet_extent);
inline constexpr const char* puppet_alignment_v1_opt_in="vice_enable_grounded_articulation_alignment_v1";
inline constexpr std::size_t host_api_v1_puppet_alignment_extent=offsetof(HostApi,puppet_alignment)+sizeof(decltype(HostApi::puppet_alignment));
static_assert(offsetof(HostApi,puppet_alignment)==host_api_v1_puppet_springs_extent);
inline constexpr const char* puppet_clipped_support_v1_opt_in="vice_enable_clipped_puppet_support_v1";
inline constexpr std::size_t host_api_v1_puppet_support_extent=offsetof(HostApi,use_clipped_puppet_support)+sizeof(decltype(HostApi::use_clipped_puppet_support));
static_assert(offsetof(HostApi,use_clipped_puppet_support)==host_api_v1_puppet_alignment_extent);

inline constexpr const char* clip_contact_v1_opt_in="vice_enable_module_clip_contact_v1";
inline constexpr std::size_t host_api_v1_clip_contact_extent=offsetof(HostApi,clip_contact)+sizeof(decltype(HostApi::clip_contact));
static_assert(offsetof(HostApi,clip_contact)==host_api_v1_puppet_support_extent);

inline constexpr const char* vehicle_brakes_v1_opt_in="vice_enable_vehicle_brakes_v1";
inline constexpr std::size_t host_api_v1_vehicle_brakes_extent=
    offsetof(HostApi,vehicle_brakes)+sizeof(decltype(HostApi::vehicle_brakes));
static_assert(offsetof(HostApi,vehicle_brakes)==host_api_v1_clip_contact_extent);

struct ModuleApi {
    std::uint32_t abi_version = module::abi_version;
    std::uint32_t size = sizeof(ModuleApi);
    void* state = nullptr;
    bool (*start)(void* state, const HostApi* host) noexcept = nullptr;
    void (*event)(void* state, const HostApi* host, const Event* event) noexcept = nullptr;
    void (*update)(void* state, const HostApi* host, double delta_seconds) noexcept = nullptr;
    void (*frame)(void* state, const HostApi* host, Frame* frame) noexcept = nullptr;
    void (*stop)(void* state, const HostApi* host) noexcept = nullptr;
    void (*destroy)(void* state) noexcept = nullptr;
};

using LoadFunction = bool (*)(
    std::uint32_t host_abi_version,
    const HostApi* host,
    ModuleApi* module
) noexcept;

class Context final {
public:
    explicit Context(const HostApi* host) noexcept : host_{host} {}
    using AudioProgramSnapshot = module::AudioProgramSnapshot;
    [[nodiscard]] const PuppetApi* puppet() const noexcept {
        return host_ && host_->size>=host_api_v1_puppet_extent && host_->puppet &&
               host_->puppet->size==sizeof(PuppetApi) ? host_->puppet : nullptr;
    }
    [[nodiscard]] Result bind_puppet(EntityId actor,const PuppetProfile& profile) const noexcept {
        auto* p=puppet(); return p&&p->bind?p->bind(host_->context,actor,&profile):Result::unavailable;
    }
    [[nodiscard]] Result bind_puppet(EntityId actor,const PuppetProfile& profile,const PuppetPhysicalSprings& springs) const noexcept {
        if(!puppet()||host_->size<host_api_v1_puppet_springs_extent||!host_->bind_physical_puppet)return Result::unavailable;
        return host_->bind_physical_puppet(host_->context,actor,&profile,&springs);
    }
    // Startup only, after registering this actor's physical profile.
    [[nodiscard]] Result use_clipped_puppet_support(EntityId actor) const noexcept {
        return puppet() && host_->size >= host_api_v1_puppet_support_extent && host_->use_clipped_puppet_support
            ? host_->use_clipped_puppet_support(host_->context,actor) : Result::unavailable;
    }
    [[nodiscard]] const ClipContactApi* clip_contact() const noexcept {
        return puppet()&&host_->size>=host_api_v1_clip_contact_extent&&host_->clip_contact&&
            host_->clip_contact->size==sizeof(ClipContactApi)?host_->clip_contact:nullptr;
    }
    [[nodiscard]] Result bind_clip_contact(EntityId a,std::uint32_t slot,const ClipContactProfile& p)const noexcept{
        auto* t=clip_contact();return t&&t->bind?t->bind(host_->context,a,slot,&p):Result::unavailable;
    }
    [[nodiscard]] Result request_clip_contact(EntityId a,std::uint32_t slot,EntityId target)const noexcept{
        auto* t=clip_contact();return t&&t->request?t->request(host_->context,a,slot,target):Result::unavailable;
    }
    [[nodiscard]] Result cancel_clip_contact(EntityId a)const noexcept{
        auto* t=clip_contact();return t&&t->cancel?t->cancel(host_->context,a):Result::unavailable;
    }
    [[nodiscard]] const PuppetAlignmentApi* puppet_alignment() const noexcept {
        return puppet()&&host_->size>=host_api_v1_puppet_alignment_extent&&host_->puppet_alignment&&
            host_->puppet_alignment->size==sizeof(PuppetAlignmentApi)?host_->puppet_alignment:nullptr;
    }
    [[nodiscard]] Result bind_puppet_return_catalog(EntityId actor,const PuppetReturnCatalog& c)const noexcept {
        const auto* t=puppet_alignment();return t&&t->bind_catalog?t->bind_catalog(host_->context,actor,&c):Result::unavailable;
    }
    [[nodiscard]] Result align_puppet(EntityId actor,const PuppetReturn& candidate,std::uint32_t slot)const noexcept {
        const auto* t=puppet_alignment();return t&&t->align?t->align(host_->context,actor,&candidate,slot):Result::unavailable;
    }
    [[nodiscard]] Result observe_puppet_alignment(EntityId actor,std::uint64_t activation,PuppetAlignmentObservation& out)const noexcept {
        const auto* t=puppet_alignment();return t&&t->observe?t->observe(host_->context,actor,activation,&out):Result::unavailable;
    }
    [[nodiscard]] Result begin_puppet(EntityId actor) const noexcept {
        auto* p=puppet(); return p&&p->begin?p->begin(host_->context,actor):Result::unavailable;
    }
    [[nodiscard]] Result observe_puppet(EntityId actor,PuppetObservation& observation) const noexcept {
        auto* p=puppet(); return p&&p->observe?p->observe(host_->context,actor,&observation):Result::unavailable;
    }
    [[nodiscard]] Result recover_puppet(EntityId actor,const PuppetReturn& candidate) const noexcept {
        auto* p=puppet(); return p&&p->recover?p->recover(host_->context,actor,&candidate):Result::unavailable;
    }

    [[nodiscard]] Result read_gamepad(GamepadSnapshot& output) const noexcept {
        if (!host_ || host_->size<offsetof(HostApi,read_gamepad)+sizeof(host_->read_gamepad) || !host_->read_gamepad)
            return Result::unavailable;
        return host_->read_gamepad(host_->context,&output);
    }

    [[nodiscard]] Result set_visual_joint_offsets(EntityId root,const VisualJointOffset* offsets,std::uint32_t count) const noexcept {
        if(!host_||host_->size<offsetof(HostApi,set_visual_joint_offsets)+sizeof(host_->set_visual_joint_offsets)||!host_->set_visual_joint_offsets)
            return Result::unavailable;
        if(count>max_visual_joint_offsets||(count&&!offsets))return Result::invalid_argument;
        return host_->set_visual_joint_offsets(host_->context,root,offsets,count);
    }
    [[nodiscard]] Result read_visual_rig_node(EntityId root,std::uint32_t node,RigNodeSnapshot& output) const noexcept {
        if(!host_||host_->size<offsetof(HostApi,read_visual_rig_node)+sizeof(host_->read_visual_rig_node)||!host_->read_visual_rig_node)
            return Result::unavailable;
        return host_->read_visual_rig_node(host_->context,root,node,&output);
    }
    [[nodiscard]] Result admit_presentation_proxies(std::uint64_t activation,const PresentationProxySpec* specs,std::uint32_t count) const noexcept {
        if(!host_||host_->size<offsetof(HostApi,admit_presentation_proxies)+sizeof(host_->admit_presentation_proxies)||!host_->admit_presentation_proxies)return Result::unavailable;
        if(!activation||!specs||!count||count>max_presentation_proxy_specs)return Result::invalid_argument;
        return host_->admit_presentation_proxies(host_->context,activation,specs,count);
    }
    [[nodiscard]] Result apply_presentation_proxies(std::uint64_t activation,const PresentationProxyCommand* commands,std::uint32_t count) const noexcept {
        if(!host_||host_->size<offsetof(HostApi,apply_presentation_proxies)+sizeof(host_->apply_presentation_proxies)||!host_->apply_presentation_proxies)return Result::unavailable;
        if(!activation||!commands||!count||count>max_presentation_proxy_specs)return Result::invalid_argument;
        return host_->apply_presentation_proxies(host_->context,activation,commands,count);
    }
    [[nodiscard]] Result read_presentation_proxy(EntityId id,PresentationProxySnapshot& output) const noexcept {
        if(!host_||host_->size<offsetof(HostApi,read_presentation_proxy)+sizeof(host_->read_presentation_proxy)||!host_->read_presentation_proxy)return Result::unavailable;
        return host_->read_presentation_proxy(host_->context,id,&output);
    }
    [[nodiscard]] Result request_local_first_person(const LocalFirstPersonRequest& request) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, request_local_first_person) +
                                       sizeof(host_->request_local_first_person) ||
            !host_->request_local_first_person) {
            return Result::unavailable;
        }
        return host_->request_local_first_person(host_->context, &request);
    }

    [[nodiscard]] std::size_t entity_count() const noexcept {
        return host_ != nullptr && host_->world_entity_count != nullptr
            ? host_->world_entity_count(host_->context)
            : 0U;
    }

    [[nodiscard]] std::size_t resource_count() const noexcept {
        return host_ != nullptr && host_->world_resource_count != nullptr
            ? host_->world_resource_count(host_->context)
            : 0U;
    }

    [[nodiscard]] Result read_entity(EntityId id, EntitySnapshot& output) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, read_entity) + sizeof(host_->read_entity) || !host_->read_entity)
            return Result::unavailable;
        return host_->read_entity(host_->context, id, &output);
    }

    [[nodiscard]] Result set_body_velocity(EntityId id, Vector3 linear, Vector3 angular = {}) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, set_body_velocity) + sizeof(host_->set_body_velocity) || !host_->set_body_velocity)
            return Result::unavailable;
        return host_->set_body_velocity(host_->context, id, linear, angular);
    }

    [[nodiscard]] Result read_body_support(EntityId id, SupportSnapshot& output, Vector3 up = {0, 1, 0}, float min_up_dot = 0.7F) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, read_body_support) + sizeof(host_->read_body_support) || !host_->read_body_support)
            return Result::unavailable;
        return host_->read_body_support(host_->context, id, up, min_up_dot, &output);
    }

    [[nodiscard]] Result read_distance_link(EntityId id, DistanceLinkSnapshot& output) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, read_distance_link) + sizeof(host_->read_distance_link) || !host_->read_distance_link)
            return Result::unavailable;
        return host_->read_distance_link(host_->context, id, &output);
    }

    [[nodiscard]] Result read_dependency(EntityId id, DependencySnapshot& output) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, read_dependency) + sizeof(host_->read_dependency) || !host_->read_dependency)
            return Result::unavailable;
        return host_->read_dependency(host_->context, id, &output);
    }

    [[nodiscard]] Result read_character(EntityId id, CharacterSnapshot& output) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, read_character) + sizeof(host_->read_character) || !host_->read_character) return Result::unavailable;
        return host_->read_character(host_->context,id,&output);
    }
    [[nodiscard]] Result control_character(EntityId id, Vector3 horizontal, float jump_speed = 0) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, control_character) + sizeof(host_->control_character) || !host_->control_character) return Result::unavailable;
        return host_->control_character(host_->context,id,horizontal,jump_speed);
    }

    [[nodiscard]] Result read_causal_history(CausalHistorySnapshot& output) const noexcept {
        if(!host_ || host_->size<offsetof(HostApi,read_causal_history)+sizeof(host_->read_causal_history) || !host_->read_causal_history) return Result::unavailable;
        return host_->read_causal_history(host_->context,&output);
    }
    [[nodiscard]] Result read_causal_event(EntityId history_id,std::uint64_t sequence,CausalEventSnapshot& output) const noexcept {
        if(!host_ || host_->size<offsetof(HostApi,read_causal_event)+sizeof(host_->read_causal_event) || !host_->read_causal_event) return Result::unavailable;
        return host_->read_causal_event(host_->context,history_id,sequence,&output);
    }
    [[nodiscard]] Result set_dependency_enabled(EntityId id,bool enabled) const noexcept {
        if(!host_ || host_->size<offsetof(HostApi,set_dependency_enabled)+sizeof(host_->set_dependency_enabled) || !host_->set_dependency_enabled) return Result::unavailable;
        return host_->set_dependency_enabled(host_->context,id,enabled?1U:0U);
    }

    [[nodiscard]] Result read_material(EntityId entity,MaterialSnapshot& output) const noexcept {
        if(!host_ || host_->size<offsetof(HostApi,read_material)+sizeof(host_->read_material) || !host_->read_material)return Result::unavailable;
        return host_->read_material(host_->context,entity,&output);
    }
    [[nodiscard]] Result read_causal_materials(EntityId history,std::uint64_t sequence,CausalMaterialSnapshot& output) const noexcept {
        if(!host_ || host_->size<offsetof(HostApi,read_causal_materials)+sizeof(host_->read_causal_materials) || !host_->read_causal_materials)return Result::unavailable;
        return host_->read_causal_materials(host_->context,history,sequence,&output);
    }
    [[nodiscard]] Result read_vehicle(EntityId id,VehicleSnapshot& output) const noexcept {
        if(!host_ || host_->size<offsetof(HostApi,read_vehicle)+sizeof(host_->read_vehicle) || !host_->read_vehicle)return Result::unavailable;
        return host_->read_vehicle(host_->context,id,&output);
    }
    // Returns contact motion from the last completed physics tick.
    [[nodiscard]] Result drive_tires(EntityId id,float throttle,float steer,float brake,
                                     const TireProfile& tires,TireMotion& motion) const noexcept {
        if(!host_||host_->size<host_api_v1_drive_extent||!host_->drive_tires)return Result::unavailable;
        return host_->drive_tires(host_->context,id,throttle,steer,brake,&tires,&motion);
    }
    // One interleaved stereo block at 48 kHz for the next presentation advance.
    [[nodiscard]] Result submit_stereo(const float* samples,std::uint32_t frames) const noexcept {
        if(!host_||host_->size<host_api_v1_cabin_extent||!host_->submit_stereo)return Result::unavailable;
        return host_->submit_stereo(host_->context,samples,frames);
    }
    [[nodiscard]] Result scaled_pose(EntityId id,const RenderMeshPose& pose,Vector3 scale) const noexcept {
        if(!host_||host_->size<host_api_v1_cabin_extent||!host_->scaled_pose)return Result::unavailable;
        return host_->scaled_pose(host_->context,id,&pose,scale);
    }
    [[nodiscard]] Result motor_room(EntityId id,float send,float decay) const noexcept {
        if(!host_||host_->size<host_api_v1_drive_extent||!host_->motor_room)return Result::unavailable;
        return host_->motor_room(host_->context,id,send,decay);
    }
    [[nodiscard]] Result control_vehicle(EntityId id,float throttle,float steering,float brake) const noexcept {
        if(!host_ || host_->size<offsetof(HostApi,control_vehicle)+sizeof(host_->control_vehicle) || !host_->control_vehicle)return Result::unavailable;
        return host_->control_vehicle(host_->context,id,throttle,steering,brake);
    }
    [[nodiscard]] Result read_vehicle_brakes(EntityId id,VehicleBrakeProfile& output) const noexcept {
        if(!host_||host_->size<host_api_v1_vehicle_brakes_extent||!host_->vehicle_brakes||
           host_->vehicle_brakes->size<sizeof(VehicleBrakeApi)||!host_->vehicle_brakes->read)return Result::unavailable;
        return host_->vehicle_brakes->read(host_->context,id,&output);
    }
    [[nodiscard]] Result set_vehicle_brakes(EntityId id,const VehicleBrakeProfile& profile) const noexcept {
        if(!host_||host_->size<host_api_v1_vehicle_brakes_extent||!host_->vehicle_brakes||
           host_->vehicle_brakes->size<sizeof(VehicleBrakeApi)||!host_->vehicle_brakes->write)return Result::unavailable;
        return host_->vehicle_brakes->write(host_->context,id,&profile);
    }
    [[nodiscard]] Result read_vehicle_mass(EntityId id,float& mass_kg) const noexcept {
        if(!host_||host_->size<host_api_v1_vehicle_brakes_extent||!host_->vehicle_brakes||
           host_->vehicle_brakes->size<offsetof(VehicleBrakeApi,read_mass)+sizeof(decltype(VehicleBrakeApi::read_mass))||
           !host_->vehicle_brakes->read_mass)return Result::unavailable;
        return host_->vehicle_brakes->read_mass(host_->context,id,&mass_kg);
    }
    // Sets the authored chassis mass in kg on the live physics body. Zero returns to volume times density.
    [[nodiscard]] Result set_vehicle_mass(EntityId id,float mass_kg) const noexcept {
        if(!host_||host_->size<host_api_v1_vehicle_brakes_extent||!host_->vehicle_brakes||
           host_->vehicle_brakes->size<sizeof(VehicleBrakeApi)||!host_->vehicle_brakes->write_mass)return Result::unavailable;
        return host_->vehicle_brakes->write_mass(host_->context,id,mass_kg);
    }
    // Persisted per carrier (no global toggle, new ABI slots or input binding).
    // Adopt authored/saved state when switching cars; submit only resolved modes.
    [[nodiscard]] Result read_vehicle_lamp_mode(EntityId carrier,bool& headlamps,bool& reverse_gear,bool& service_brake) const noexcept {
        ComponentData mode{};
        const auto result=vehicle_lamp_row(carrier,mode);
        if (result==Result::success) { headlamps=mode.fields[0].boolean!=0; reverse_gear=mode.fields[1].boolean!=0; service_brake=mode.fields[2].boolean!=0; }
        return result;
    }
    [[nodiscard]] Result set_vehicle_lamp_mode(EntityId carrier,bool headlamps,bool reverse_gear,bool service_brake) const noexcept {
        ComponentData mode{};
        const auto result=vehicle_lamp_row(carrier,mode);
        if (result!=Result::success) return result;
        if (mode.fields[0].boolean==headlamps && mode.fields[1].boolean==reverse_gear && mode.fields[2].boolean==service_brake) return Result::success;
        mode.fields[0].boolean=headlamps?1U:0U;
        mode.fields[1].boolean=reverse_gear?1U:0U;
        mode.fields[2].boolean=service_brake?1U:0U;
        return set_component(carrier,mode);
    }
    [[nodiscard]] Result read_character_attachment(EntityId id,CharacterAttachmentSnapshot& output) const noexcept {
        if(!host_ || host_->size<offsetof(HostApi,read_character_attachment)+sizeof(host_->read_character_attachment)||!host_->read_character_attachment)return Result::unavailable;
        return host_->read_character_attachment(host_->context,id,&output);
    }
    [[nodiscard]] Result attach_character(EntityId id,EntityId carrier,Vector3 offset,float max_distance) const noexcept {
        if(!host_ || host_->size<offsetof(HostApi,attach_character)+sizeof(host_->attach_character)||!host_->attach_character)return Result::unavailable;
        return host_->attach_character(host_->context,id,carrier,offset,max_distance);
    }
    [[nodiscard]] Result detach_character(EntityId id,Vector3 offset,float max_speed,float max_drop) const noexcept {
        if(!host_ || host_->size<offsetof(HostApi,detach_character)+sizeof(host_->detach_character)||!host_->detach_character)return Result::unavailable;
        return host_->detach_character(host_->context,id,offset,max_speed,max_drop);
    }
    [[nodiscard]] Result read_camera_pose(EntityId id,CameraPose& output) const noexcept {
        if(!host_ || host_->size<offsetof(HostApi,read_camera_pose)+sizeof(host_->read_camera_pose)||!host_->read_camera_pose)return Result::unavailable;
        return host_->read_camera_pose(host_->context,id,&output);
    }
    [[nodiscard]] Result control_light(EntityId id, const LightControl& control) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, control_light) + sizeof(host_->control_light) ||
            !host_->control_light) return Result::unavailable;
        return host_->control_light(host_->context, id, &control);
    }
    [[nodiscard]] Result set_camera_environment(EntityId camera, EntityId environment) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, set_camera_environment) + sizeof(host_->set_camera_environment) ||
            !host_->set_camera_environment) return Result::unavailable;
        return host_->set_camera_environment(host_->context, camera, environment);
    }
    [[nodiscard]] Result set_render_material(EntityId id, EntityId material) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, set_render_material) + sizeof(host_->set_render_material) ||
            !host_->set_render_material) return Result::unavailable;
        return host_->set_render_material(host_->context, id, material);
    }
    [[nodiscard]] Result set_render_mesh_pose(EntityId id, const RenderMeshPose& pose) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, set_render_mesh_pose) + sizeof(host_->set_render_mesh_pose) ||
            !host_->set_render_mesh_pose) return Result::unavailable;
        return host_->set_render_mesh_pose(host_->context, id, &pose);
    }
    // Query solid rigid bodies in one resident region. Positions use World coordinates.
    // A valid query that misses returns success with output.hit unset.
    [[nodiscard]] Result raycast_solid(const SolidRayQuery& query, SolidRaySnapshot& output) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, raycast_solid) + sizeof(host_->raycast_solid) ||
            !host_->raycast_solid) return Result::unavailable;
        return host_->raycast_solid(host_->context, &query, &output);
    }
    [[nodiscard]] Result set_camera_pose(EntityId id,const CameraPose& pose) const noexcept {
        if(!host_ || host_->size<offsetof(HostApi,set_camera_pose)+sizeof(host_->set_camera_pose)||!host_->set_camera_pose)return Result::unavailable;
        return host_->set_camera_pose(host_->context,id,&pose);
    }
    [[nodiscard]] Result read_camera_lens(EntityId id, CameraLens& output) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, read_camera_lens) + sizeof(host_->read_camera_lens) ||
            !host_->read_camera_lens) return Result::unavailable;
        return host_->read_camera_lens(host_->context, id, &output);
    }
    [[nodiscard]] Result set_camera_lens(EntityId id, const CameraLens& lens) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, set_camera_lens) + sizeof(host_->set_camera_lens) ||
            !host_->set_camera_lens) return Result::unavailable;
        return host_->set_camera_lens(host_->context, id, &lens);
    }
    [[nodiscard]] Result read_physical_rig(EntityId id, PhysicalRigSnapshot &out) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, read_physical_rig) + sizeof(host_->read_physical_rig) ||
            !host_->read_physical_rig)
            return Result::unavailable;
        return host_->read_physical_rig(host_->context, id, &out);
    }
    [[nodiscard]] Result read_swing_twist_joint(EntityId id,
                                                SwingTwistSnapshot &out) const noexcept {
        if (!host_ ||
            host_->size <
                offsetof(HostApi, read_swing_twist_joint) + sizeof(host_->read_swing_twist_joint) ||
            !host_->read_swing_twist_joint)
            return Result::unavailable;
        return host_->read_swing_twist_joint(host_->context, id, &out);
    }
    [[nodiscard]] Result control_swing_twist_joint(EntityId id, const SwingTwistDrive &drive,
                                                   bool enabled = true) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, control_swing_twist_joint) +
                              sizeof(host_->control_swing_twist_joint) ||
            !host_->control_swing_twist_joint)
            return Result::unavailable;
        return host_->control_swing_twist_joint(host_->context, id, &drive, enabled ? 1U : 0U);
    }
    [[nodiscard]] Result read_powered_hinge(EntityId id, PoweredHingeSnapshot &out) const noexcept {
        if (!host_ ||
            host_->size <
                offsetof(HostApi, read_powered_hinge) + sizeof(host_->read_powered_hinge) ||
            !host_->read_powered_hinge)
            return Result::unavailable;
        return host_->read_powered_hinge(host_->context, id, &out);
    }
    [[nodiscard]] Result control_powered_hinge(EntityId id, const JointDrive &drive,
                                               bool enabled = true) const noexcept {
        if (!host_ ||
            host_->size <
                offsetof(HostApi, control_powered_hinge) + sizeof(host_->control_powered_hinge) ||
            !host_->control_powered_hinge)
            return Result::unavailable;
        return host_->control_powered_hinge(host_->context, id, &drive, enabled ? 1U : 0U);
    }
    [[nodiscard]] Result read_animation(EntityId id,AnimationSnapshot& output)const noexcept {
        if(!host_||host_->size<offsetof(HostApi,read_animation)+sizeof(host_->read_animation)||!host_->read_animation)return Result::unavailable;
        return host_->read_animation(host_->context,id,&output);
    }
    [[nodiscard]] Result read_rig_node(EntityId id,std::uint32_t node,RigNodeSnapshot &out,bool physical=true) const noexcept {
        if(!host_||host_->size<offsetof(HostApi,read_rig_node)+sizeof(host_->read_rig_node)||!host_->read_rig_node)return Result::unavailable;
        return host_->read_rig_node(host_->context,id,node,physical?1U:0U,&out);
    }
    [[nodiscard]] Result control_animation_mix(EntityId id, std::uint32_t base, std::uint32_t other, float weight, float rate=1) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi,control_animation_mix)+sizeof(host_->control_animation_mix) || !host_->control_animation_mix) return Result::unavailable;
        return host_->control_animation_mix(host_->context,id,base,other,weight,rate);
    }
    [[nodiscard]] Result control_animation(EntityId id,std::uint32_t clip,float rate=1,bool playing=true,bool looping=true,bool restart=false)const noexcept {
        if(!host_||host_->size<offsetof(HostApi,control_animation)+sizeof(host_->control_animation)||!host_->control_animation)return Result::unavailable;
        return host_->control_animation(host_->context,id,clip,rate,playing?1U:0U,looping?1U:0U,restart?1U:0U);
    }
    [[nodiscard]] Result read_audio(EntityId id,AudioSnapshot& output)const noexcept {
        if(!host_||host_->size<offsetof(HostApi,read_audio)+sizeof(host_->read_audio)||!host_->read_audio)return Result::unavailable;
        return host_->read_audio(host_->context,id,&output);
    }
    [[nodiscard]] Result control_audio(EntityId id,float gain,float pitch,bool playing,bool restart=false)const noexcept {
        if(!host_||host_->size<offsetof(HostApi,control_audio)+sizeof(host_->control_audio)||!host_->control_audio)return Result::unavailable;
        return host_->control_audio(host_->context,id,gain,pitch,playing?1U:0U,restart?1U:0U);
    }
    [[nodiscard]] Result bind_motor(EntityId output, const MotorLayer* layers, std::uint32_t count, float rpm) const noexcept {
        if (!host_ || host_->size < host_api_v1_motor_extent || !host_->bind_motor) return Result::unavailable;
        return host_->bind_motor(host_->context, output, layers, count, rpm);
    }
    [[nodiscard]] Result control_motor(EntityId output, float rpm, float load, float boost, float gain) const noexcept {
        if (!host_ || host_->size < host_api_v1_motor_extent || !host_->control_motor) return Result::unavailable;
        return host_->control_motor(host_->context, output, rpm, load, boost, gain);
    }
    // Positive radial speed recedes. Cabin blend 1 routes to the center.
    [[nodiscard]] Result motor_path(EntityId output, float radial_mps, float cabin, float cutoff_hz) const noexcept {
        if (!host_ || host_->size < host_api_v1_motor_acoustics_extent || !host_->motor_path)
            return Result::unavailable;
        return host_->motor_path(host_->context, output, radial_mps, cabin, cutoff_hz);
    }
    [[nodiscard]] Result motor_cue(EntityId output, EntityId sound, float gain) const noexcept {
        if (!host_ || host_->size < host_api_v1_motor_acoustics_extent || !host_->motor_cue)
            return Result::unavailable;
        return host_->motor_cue(host_->context, output, sound, gain);
    }
    // Follow a position in a recorded sweep at natural pitch. Blend 0 restores the loop bank.
    [[nodiscard]] Result motor_take(EntityId output, EntityId sound, float seconds, float blend) const noexcept {
        if (!host_ || host_->size < host_api_v1_motor_take_extent || !host_->motor_take)
            return Result::unavailable;
        return host_->motor_take(host_->context, output, sound, seconds, blend);
    }
    [[nodiscard]] Result publish_developer_vehicle_hud(const DeveloperVehicleTelemetry& value)const noexcept {
        if(!host_||host_->size<host_api_v1_developer_vehicle_hud_extent||!host_->publish_developer_vehicle_hud)return Result::unavailable;
        return host_->publish_developer_vehicle_hud(host_->context,&value);
    }
    [[nodiscard]] Result bind_audio_program(EntityId output, const EntityId *cues, std::uint32_t count,
                                            std::uint64_t initial_phase_frames = 0) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, bind_audio_program) + sizeof(host_->bind_audio_program) ||
            !host_->bind_audio_program) return Result::unavailable;
        return host_->bind_audio_program(host_->context, output, cues, count, initial_phase_frames);
    }
    [[nodiscard]] Result read_audio_program(EntityId output, AudioProgramSnapshot &snapshot) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, read_audio_program) + sizeof(host_->read_audio_program) ||
            !host_->read_audio_program) return Result::unavailable;
        return host_->read_audio_program(host_->context, output, &snapshot);
    }
    [[nodiscard]] Result set_character_facing(EntityId id,Quaternion facing)const noexcept {
        if(!host_||host_->size<offsetof(HostApi,set_character_facing)+sizeof(host_->set_character_facing)||!host_->set_character_facing)return Result::unavailable;
        return host_->set_character_facing(host_->context,id,facing);
    }
    [[nodiscard]] Result set_audio_program_listener_relative(EntityId output, bool enabled) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, set_audio_program_listener_relative) +
                sizeof(host_->set_audio_program_listener_relative) || !host_->set_audio_program_listener_relative)
            return Result::unavailable;
        return host_->set_audio_program_listener_relative(host_->context, output, enabled ? 1U : 0U);
    }
    [[nodiscard]] Result register_component_schema(const ComponentSchema &schema) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, register_component_schema) +
                              sizeof(host_->register_component_schema) ||
            !host_->register_component_schema)
            return Result::unavailable;
        return host_->register_component_schema(host_->context, &schema);
    }
    [[nodiscard]] Result read_component_schema(EntityId type,
                                               ComponentSchema &output) const noexcept {
        if (!host_ ||
            host_->size <
                offsetof(HostApi, read_component_schema) + sizeof(host_->read_component_schema) ||
            !host_->read_component_schema)
            return Result::unavailable;
        return host_->read_component_schema(host_->context, type, &output);
    }
    [[nodiscard]] Result read_component(EntityId owner, EntityId type,
                                        ComponentData &output) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, read_component) + sizeof(host_->read_component) ||
            !host_->read_component)
            return Result::unavailable;
        return host_->read_component(host_->context, owner, type, &output);
    }
    [[nodiscard]] Result set_component(EntityId owner, const ComponentData &data) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, set_component) + sizeof(host_->set_component) ||
            !host_->set_component)
            return Result::unavailable;
        return host_->set_component(host_->context, owner, &data);
    }
    [[nodiscard]] Result remove_component(EntityId owner, EntityId type) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, remove_component) + sizeof(host_->remove_component) ||
            !host_->remove_component)
            return Result::unavailable;
        return host_->remove_component(host_->context, owner, type);
    }
    [[nodiscard]] Result read_relation(RelationKey key, RelationInfo &output) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, read_relation) + sizeof(host_->read_relation) ||
            !host_->read_relation)
            return Result::unavailable;
        return host_->read_relation(host_->context, key, &output);
    }
    [[nodiscard]] Result read_relations(EntityId endpoint, RelationDirection direction,
                                        EntityId kind, RelationPage &output) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, read_relations) + sizeof(host_->read_relations) ||
            !host_->read_relations)
            return Result::unavailable;
        return host_->read_relations(host_->context, endpoint, direction, kind, &output);
    }
    [[nodiscard]] Result add_relation(RelationKey key) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, add_relation) + sizeof(host_->add_relation) ||
            !host_->add_relation)
            return Result::unavailable;
        return host_->add_relation(host_->context, key);
    }
    [[nodiscard]] Result remove_relation(RelationKey key) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, remove_relation) + sizeof(host_->remove_relation) ||
            !host_->remove_relation)
            return Result::unavailable;
        return host_->remove_relation(host_->context, key);
    }
    [[nodiscard]] Result read_relation_component(RelationKey key, EntityId type,
                                                 ComponentData &output) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, read_relation_component) +
                              sizeof(host_->read_relation_component) ||
            !host_->read_relation_component)
            return Result::unavailable;
        return host_->read_relation_component(host_->context, key, type, &output);
    }
    [[nodiscard]] Result set_relation_component(RelationKey key,
                                                const ComponentData &data) const noexcept {
        if (!host_ ||
            host_->size <
                offsetof(HostApi, set_relation_component) + sizeof(host_->set_relation_component) ||
            !host_->set_relation_component)
            return Result::unavailable;
        return host_->set_relation_component(host_->context, key, &data);
    }
    [[nodiscard]] Result remove_relation_component(RelationKey key, EntityId type) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, remove_relation_component) +
                              sizeof(host_->remove_relation_component) ||
            !host_->remove_relation_component)
            return Result::unavailable;
        return host_->remove_relation_component(host_->context, key, type);
    }
    [[nodiscard]] Result read_world_clock(WorldClockSnapshot& output)const noexcept {if(!host_||host_->size<offsetof(HostApi,read_world_clock)+sizeof(host_->read_world_clock)||!host_->read_world_clock)return Result::unavailable;return host_->read_world_clock(host_->context,&output);}
    [[nodiscard]] Result configure_world_clock(bool paused,std::uint32_t rate_milli=1000,bool automatic=true)const noexcept {if(!host_||host_->size<offsetof(HostApi,configure_world_clock)+sizeof(host_->configure_world_clock)||!host_->configure_world_clock)return Result::unavailable;return host_->configure_world_clock(host_->context,paused?1U:0U,rate_milli,automatic?1U:0U);}
    [[nodiscard]] Result step_world_clock(std::uint64_t ticks)const noexcept {if(!host_||host_->size<offsetof(HostApi,step_world_clock)+sizeof(host_->step_world_clock)||!host_->step_world_clock)return Result::unavailable;return host_->step_world_clock(host_->context,ticks);}
    [[nodiscard]] Result register_quantity_type(const QuantityTypeSnapshot &type) const noexcept {
        if (!host_ ||
            host_->size <
                offsetof(HostApi, register_quantity_type) + sizeof(host_->register_quantity_type) ||
            !host_->register_quantity_type)
            return Result::unavailable;
        return host_->register_quantity_type(host_->context, &type);
    }
    [[nodiscard]] Result remove_quantity_type(EntityId type) const noexcept {
        if (!host_ ||
            host_->size <
                offsetof(HostApi, remove_quantity_type) + sizeof(host_->remove_quantity_type) ||
            !host_->remove_quantity_type)
            return Result::unavailable;
        return host_->remove_quantity_type(host_->context, type);
    }
    [[nodiscard]] Result read_quantity_type(EntityId type,
                                            QuantityTypeSnapshot &output) const noexcept {
        if (!host_ ||
            host_->size <
                offsetof(HostApi, read_quantity_type) + sizeof(host_->read_quantity_type) ||
            !host_->read_quantity_type)
            return Result::unavailable;
        return host_->read_quantity_type(host_->context, type, &output);
    }
    [[nodiscard]] Result read_quantity_types(QuantityTypePageSnapshot &output) const noexcept {
        if (!host_ ||
            host_->size <
                offsetof(HostApi, read_quantity_types) + sizeof(host_->read_quantity_types) ||
            !host_->read_quantity_types)
            return Result::unavailable;
        return host_->read_quantity_types(host_->context, &output);
    }
    [[nodiscard]] Result create_quantity_account(QuantityKey key,
                                                 std::int64_t capacity) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, create_quantity_account) +
                              sizeof(host_->create_quantity_account) ||
            !host_->create_quantity_account)
            return Result::unavailable;
        return host_->create_quantity_account(host_->context, key, capacity);
    }
    [[nodiscard]] Result set_quantity_capacity(QuantityKey key,
                                               std::int64_t capacity) const noexcept {
        if (!host_ ||
            host_->size <
                offsetof(HostApi, set_quantity_capacity) + sizeof(host_->set_quantity_capacity) ||
            !host_->set_quantity_capacity)
            return Result::unavailable;
        return host_->set_quantity_capacity(host_->context, key, capacity);
    }
    [[nodiscard]] Result remove_quantity_account(QuantityKey key) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, remove_quantity_account) +
                              sizeof(host_->remove_quantity_account) ||
            !host_->remove_quantity_account)
            return Result::unavailable;
        return host_->remove_quantity_account(host_->context, key);
    }
    [[nodiscard]] Result read_quantity_account(QuantityKey key,
                                               QuantityAccountSnapshot &output) const noexcept {
        if (!host_ ||
            host_->size <
                offsetof(HostApi, read_quantity_account) + sizeof(host_->read_quantity_account) ||
            !host_->read_quantity_account)
            return Result::unavailable;
        return host_->read_quantity_account(host_->context, key, &output);
    }
    [[nodiscard]] Result read_quantity_accounts(EntityId holder,
                                                QuantityAccountsSnapshot &output) const noexcept {
        if (!host_ ||
            host_->size <
                offsetof(HostApi, read_quantity_accounts) + sizeof(host_->read_quantity_accounts) ||
            !host_->read_quantity_accounts)
            return Result::unavailable;
        return host_->read_quantity_accounts(host_->context, holder, &output);
    }
    [[nodiscard]] Result transact_quantity(const QuantityTransactionRequest &request,
                                           QuantityReceiptSnapshot &output) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, transact_quantity) + sizeof(host_->transact_quantity) ||
            !host_->transact_quantity)
            return Result::unavailable;
        return host_->transact_quantity(host_->context, &request, &output);
    }
    [[nodiscard]] Result add_rule(const RuleDefinition &input) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, add_rule) + sizeof(host_->add_rule) || !host_->add_rule) return Result::unavailable;
        return host_->add_rule(host_->context, &input);
    }
    [[nodiscard]] Result remove_rule(EntityId id) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, remove_rule) + sizeof(host_->remove_rule) || !host_->remove_rule) return Result::unavailable;
        return host_->remove_rule(host_->context, id);
    }
    [[nodiscard]] Result set_rule_enabled(EntityId id, std::uint32_t enabled) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, set_rule_enabled) + sizeof(host_->set_rule_enabled) || !host_->set_rule_enabled) return Result::unavailable;
        return host_->set_rule_enabled(host_->context, id, enabled);
    }
    [[nodiscard]] Result read_rule(EntityId id, RuleSnapshot &output) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, read_rule) + sizeof(host_->read_rule) || !host_->read_rule) return Result::unavailable;
        return host_->read_rule(host_->context, id, &output);
    }
    [[nodiscard]] Result read_rules(RulePageSnapshot &output) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, read_rules) + sizeof(host_->read_rules) || !host_->read_rules) return Result::unavailable;
        return host_->read_rules(host_->context, &output);
    }
    [[nodiscard]] Result read_rule_info(RuleInfoSnapshot &output) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, read_rule_info) + sizeof(host_->read_rule_info) || !host_->read_rule_info) return Result::unavailable;
        return host_->read_rule_info(host_->context, &output);
    }
    [[nodiscard]] Result dispatch_rules(std::uint32_t budget, RuleDispatchSnapshot &output) const noexcept {
        if (!host_ || host_->size < offsetof(HostApi, dispatch_rules) + sizeof(host_->dispatch_rules) || !host_->dispatch_rules) return Result::unavailable;
        return host_->dispatch_rules(host_->context, budget, &output);
    }
    [[nodiscard]] Result schedule_event(const ScheduleRequest &request,
                                        EntityId &output) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, schedule_event) + sizeof(host_->schedule_event) ||
            !host_->schedule_event)
            return Result::unavailable;
        return host_->schedule_event(host_->context, &request, &output);
    }
    [[nodiscard]] Result cancel_schedule(EntityId id) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, cancel_schedule) + sizeof(host_->cancel_schedule) ||
            !host_->cancel_schedule)
            return Result::unavailable;
        return host_->cancel_schedule(host_->context, id);
    }
    [[nodiscard]] Result read_schedule(EntityId id, ScheduleSnapshot &output) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, read_schedule) + sizeof(host_->read_schedule) ||
            !host_->read_schedule)
            return Result::unavailable;
        return host_->read_schedule(host_->context, id, &output);
    }
    [[nodiscard]] Result read_schedules(SchedulePageSnapshot &output) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, read_schedules) + sizeof(host_->read_schedules) ||
            !host_->read_schedules)
            return Result::unavailable;
        return host_->read_schedules(host_->context, &output);
    }
    [[nodiscard]] Result read_scheduler(SchedulerSnapshot &output) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, read_scheduler) + sizeof(host_->read_scheduler) ||
            !host_->read_scheduler)
            return Result::unavailable;
        return host_->read_scheduler(host_->context, &output);
    }
    [[nodiscard]] Result dispatch_schedules(std::uint32_t budget,
                                            ScheduleDispatchSnapshot &output) const noexcept {
        if (!host_ ||
            host_->size <
                offsetof(HostApi, dispatch_schedules) + sizeof(host_->dispatch_schedules) ||
            !host_->dispatch_schedules)
            return Result::unavailable;
        return host_->dispatch_schedules(host_->context, budget, &output);
    }
    [[nodiscard]] Result read_event_schedule(EventRef ref, std::uint32_t retained,
                                             EventScheduleSnapshot &output) const noexcept {
        if (!host_ ||
            host_->size <
                offsetof(HostApi, read_event_schedule) + sizeof(host_->read_event_schedule) ||
            !host_->read_event_schedule)
            return Result::unavailable;
        return host_->read_event_schedule(host_->context, ref, retained, &output);
    }
    [[nodiscard]] Result emit_world_event(const WorldEventRequest &request,
                                          EventRef &output) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, emit_world_event) + sizeof(host_->emit_world_event) ||
            !host_->emit_world_event)
            return Result::unavailable;
        return host_->emit_world_event(host_->context, &request, &output);
    }
    [[nodiscard]] Result read_world_event(EntityId history, std::uint64_t sequence,
                                          WorldEventSnapshot &output) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, read_world_event) + sizeof(host_->read_world_event) ||
            !host_->read_world_event)
            return Result::unavailable;
        return host_->read_world_event(host_->context, history, sequence, &output);
    }
    [[nodiscard]] Result read_signal_window(SignalWindowSnapshot &output) const noexcept {
        if (!host_ ||
            host_->size <
                offsetof(HostApi, read_signal_window) + sizeof(host_->read_signal_window) ||
            !host_->read_signal_window)
            return Result::unavailable;
        return host_->read_signal_window(host_->context, &output);
    }
    [[nodiscard]] Result read_world_signal(EntityId stream, std::uint64_t sequence,
                                           WorldEventSnapshot &output) const noexcept {
        if (!host_ ||
            host_->size < offsetof(HostApi, read_world_signal) + sizeof(host_->read_world_signal) ||
            !host_->read_world_signal)
            return Result::unavailable;
        return host_->read_world_signal(host_->context, stream, sequence, &output);
    }
    void log(const LogLevel level, const char* const message) const noexcept {
        if (host_ != nullptr && host_->log != nullptr) {
            host_->log(host_->context, level, message != nullptr ? message : "");
        }
    }

private:
    [[nodiscard]] Result vehicle_lamp_row(EntityId carrier, ComponentData& mode) const noexcept {
        constexpr EntityId type{{0x1d,0xb2,0xef,0x12,0xee,0xbf,0x42,0xc9,0xb6,0xb5,0x23,0x5e,0x67,0x1b,0x6c,0xfb}};
        ComponentSchema schema{};
        auto r=read_component_schema(type,schema);
        if (r!=Result::success) return r;
        const auto match=[](const auto& actual, const auto& expected) {
            for (std::size_t i=0; i<sizeof(expected); ++i) if (actual[i]!=expected[i]) return false;
            return true;
        };
        const auto same_id=[](EntityId a, EntityId b) { for (std::size_t i=0; i<16; ++i) if (a.bytes[i]!=b.bytes[i]) return false; return true; };
        if (schema.size<sizeof(ComponentSchema) || !same_id(schema.type,type) || schema.version!=1 || schema.field_count!=3 || !match(schema.name,"Vehicle lamp state") ||
            schema.fields[0].id!=1 || schema.fields[1].id!=2 ||
            schema.fields[0].kind!=ComponentKind::boolean || schema.fields[1].kind!=ComponentKind::boolean ||
            !match(schema.fields[0].name,"headlamps") || !match(schema.fields[1].name,"reverse_gear") || schema.fields[2].id!=3 ||
            schema.fields[2].kind!=ComponentKind::boolean || !match(schema.fields[2].name,"service_brake")) return Result::invalid_argument;
        r=read_component(carrier,type,mode);
        if (r!=Result::success) return r;
        if (mode.size<sizeof(ComponentData) || !same_id(mode.type,type) || mode.fields[0].boolean>1 || mode.fields[1].boolean>1 || mode.fields[2].boolean>1 || mode.version!=1 || mode.field_count!=3 || mode.fields[0].id!=1 || mode.fields[1].id!=2 ||
            mode.fields[0].kind!=ComponentKind::boolean || mode.fields[1].kind!=ComponentKind::boolean || mode.fields[2].id!=3 ||
            mode.fields[2].kind!=ComponentKind::boolean) return Result::invalid_argument;
        return Result::success;
    }

    const HostApi* host_ = nullptr;
};

// Header-only, optional driver convenience over checked typed component rows; no ABI change.
// Never creates a missing row or writes to an unconfigured carrier. Call only
// on the owning writable simulation tick after a successful driving command.
#define VICE_GAME_SDK_VEHICLE_LAMP_DRIVER_V1 1
class VehicleLampDriver {
    EntityId carrier_{};
    bool tracked_=false, available_=false, reverse_=false, brake_=false;
    [[nodiscard]] bool same(EntityId id) const noexcept {
        if(!tracked_) return false;
        for(std::size_t i=0;i<sizeof(id.bytes);++i) if(id.bytes[i]!=carrier_.bytes[i]) return false;
        return true;
    }
public:
    void forget() noexcept { *this=VehicleLampDriver{}; }
    // nullopt means gearbox unchanged, not "forward": e.g. coasting in reverse.
    // The caller releases the previous carrier before assuming another.
    template<class C>
    Result apply(C& c,EntityId carrier,bool toggle,std::optional<bool> gear,bool service) noexcept {
        if (!same(carrier)) { forget(); tracked_=true; carrier_=carrier; }
        else {
            if (!available_) return Result::unavailable;
            if (!toggle && (!gear || *gear==reverse_) && service==brake_) return Result::success;
        }
        bool head=false,rev=false,brake=false;
        auto result=c.read_vehicle_lamp_mode(carrier,head,rev,brake);
        if (result!=Result::success) {
            // A missing authoring contract is normal. Retry transient errors;
            // require an explicit re-entry for a missing capability/row.
            if(result==Result::unavailable||result==Result::no_component||result==Result::not_found||result==Result::invalid_argument)
                available_=false;
            else forget();
            return result;
        }
        const bool next=gear.value_or(rev);
        if (toggle || rev!=next || brake!=service) {
            result=c.set_vehicle_lamp_mode(carrier,toggle?!head:head,next,service);
            if (result!=Result::success) {forget();return result;}
        }
        available_=true; reverse_=next; brake_=service;
        return Result::success;
    }
    template<class C>
    void release(C& c,EntityId carrier) noexcept {
        if(same(carrier)&&available_) (void)apply(c,carrier,false,false,false);
        forget();
    }
};

class Game {
public:
    virtual ~Game() = default;

    [[nodiscard]] virtual bool on_start(Context&) { return true; }
    virtual void on_event(Context&, const Event&) {}
    virtual void on_update(Context&, double) {}
    virtual void on_frame(Context&, Frame&) {}
    virtual void on_stop(Context&) {}
};

namespace detail {

template <typename GameType>
[[nodiscard]] bool start(void* const state, const HostApi* const host) noexcept {
    if (state == nullptr || host == nullptr) return false;
    Context context{host};
    try {
        return static_cast<GameType*>(state)->on_start(context);
    } catch (...) {
        context.log(LogLevel::error, "Unhandled exception in game module on_start.");
        return false;
    }
}

template <typename GameType>
void event(
    void* const state,
    const HostApi* const host,
    const Event* const value
) noexcept {
    if (state == nullptr || host == nullptr || value == nullptr) return;
    Context context{host};
    try {
        static_cast<GameType*>(state)->on_event(context, *value);
    } catch (...) {
        context.log(LogLevel::error, "Unhandled exception in game module on_event.");
    }
}

template <typename GameType>
void update(
    void* const state,
    const HostApi* const host,
    const double delta_seconds
) noexcept {
    if (state == nullptr || host == nullptr) return;
    Context context{host};
    try {
        static_cast<GameType*>(state)->on_update(context, delta_seconds);
    } catch (...) {
        context.log(LogLevel::error, "Unhandled exception in game module on_update.");
    }
}

template <typename GameType>
void frame(
    void* const state,
    const HostApi* const host,
    Frame* const value
) noexcept {
    if (state == nullptr || host == nullptr || value == nullptr) return;
    Context context{host};
    try {
        static_cast<GameType*>(state)->on_frame(context, *value);
    } catch (...) {
        context.log(LogLevel::error, "Unhandled exception in game module on_frame.");
    }
}

template <typename GameType>
void stop(void* const state, const HostApi* const host) noexcept {
    if (state == nullptr || host == nullptr) return;
    Context context{host};
    try {
        static_cast<GameType*>(state)->on_stop(context);
    } catch (...) {
        context.log(LogLevel::error, "Unhandled exception in game module on_stop.");
    }
}

template <typename GameType>
void destroy(void* const state) noexcept {
    delete static_cast<GameType*>(state);
}

template <typename GameType>
[[nodiscard]] bool load(
    const std::uint32_t host_abi_version,
    const HostApi* const host,
    ModuleApi* const output
) noexcept {
    if (host_abi_version != abi_version || host == nullptr || output == nullptr ||
        host->abi_version != abi_version || host->size < host_api_v1_size) {
        return false;
    }

    GameType* const game = new (std::nothrow) GameType{};
    if (game == nullptr) return false;

    *output = ModuleApi{
        .abi_version = abi_version,
        .size = sizeof(ModuleApi),
        .state = game,
        .start = &detail::start<GameType>,
        .event = &detail::event<GameType>,
        .update = &detail::update<GameType>,
        .frame = &detail::frame<GameType>,
        .stop = &detail::stop<GameType>,
        .destroy = &detail::destroy<GameType>,
    };
    return true;
}

} // namespace detail

} // namespace vice::runtime::module

#define VICE_GAME_MODULE(GameType) \
    extern "C" VICE_GAME_MODULE_EXPORT bool vice_game_module_load( \
        const std::uint32_t host_abi_version, \
        const ::vice::runtime::module::HostApi* const host, \
        ::vice::runtime::module::ModuleApi* const module \
    ) noexcept { \
        return ::vice::runtime::module::detail::load<GameType>(host_abi_version, host, module); \
    }
