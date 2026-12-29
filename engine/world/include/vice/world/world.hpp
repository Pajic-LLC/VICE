#pragma once

#include <vice/world/camera.hpp>
#include <vice/world/component.hpp>
#include <vice/world/clock.hpp>
#include <vice/world/entity.hpp>
#include <vice/world/light.hpp>
#include <vice/world/persistent_id.hpp>
#include <vice/world/reflection_probe.hpp>
#include <vice/world/relation.hpp>
#include <vice/world/resource.hpp>
#include <vice/world/snapshot.hpp>
#include <vice/world/spatial.hpp>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace vice::world {

class World {
public:
    [[nodiscard]] EntityId create_entity();
    [[nodiscard]] std::optional<EntityId> create_entity(PersistentId persistent_id);

    bool destroy_entity(EntityId entity);

    [[nodiscard]] bool alive(EntityId entity) const noexcept;
    [[nodiscard]] std::size_t entity_count() const noexcept;

    [[nodiscard]] std::optional<PersistentId> persistent_id(EntityId entity) const noexcept;
    [[nodiscard]] std::optional<EntityId> find(PersistentId persistent_id) const noexcept;

    bool set_material(const MaterialDefinition& material);
    bool remove_material(PersistentId material);
    [[nodiscard]] std::optional<MaterialDefinition> material(PersistentId id) const;
    bool set_entity_material(EntityId entity,PersistentId material);
    [[nodiscard]] PersistentId entity_material(EntityId entity) const noexcept;
    [[nodiscard]] std::optional<MaterialSurface> material_surface(EntityId entity) const noexcept;
    // Opaque process-local generation. Compare for equality; do not persist.
    [[nodiscard]] std::uint64_t material_revision() const noexcept { return material_revision_; }

    bool register_component_type(ComponentTypeDesc type);
    // Atomic whole-payload upsert. Schemas are immutable; exact versions/fields are required.
    bool set_component(EntityId entity,ComponentPayload payload);
    bool remove_component(EntityId entity,ComponentTypeId type);
    [[nodiscard]] std::optional<ComponentPayload> component(EntityId entity,ComponentTypeId type) const;
    // Borrowed for read-only traversal. Invalidated by World mutation; never store in a render frame.
    [[nodiscard]] const ComponentPayload* component_view(EntityId entity, ComponentTypeId type) const noexcept;
    [[nodiscard]] std::vector<ComponentPayload> components(EntityId entity) const;
    [[nodiscard]] std::size_t component_payload_count() const noexcept {return component_payload_count_;}
    bool unregister_component_type(ComponentTypeId id);
    [[nodiscard]] std::optional<ComponentTypeDesc> component_type(ComponentTypeId id) const;
    [[nodiscard]] std::size_t component_type_count() const noexcept;

    [[nodiscard]] ResourceHandle create_resource();
    [[nodiscard]] std::optional<ResourceHandle> create_resource(ResourceId resource_id);
    bool destroy_resource(ResourceHandle resource);
    [[nodiscard]] bool resource_alive(ResourceHandle resource) const noexcept;
    [[nodiscard]] std::size_t resource_count() const noexcept;
    [[nodiscard]] std::optional<ResourceId> resource_id(ResourceHandle resource) const noexcept;
    [[nodiscard]] std::optional<ResourceHandle> find_resource(ResourceId resource_id) const noexcept;

    bool set_resource_reference(EntityId entity, ResourceReference reference);
    bool clear_resource_reference(EntityId entity, ResourceRole role);
    [[nodiscard]] std::optional<ResourceId> resource_reference(EntityId entity, ResourceRole role) const noexcept;
    [[nodiscard]] std::span<const ResourceReference> resource_references(EntityId entity) const noexcept;

    bool add_relation(Relation relation);
    bool add_relation(RelationKey key);
    bool remove_relation(RelationKey key);
    [[nodiscard]] std::optional<RelationKey> relation_key(Relation relation) const noexcept;
    [[nodiscard]] bool has_relation(RelationKey key) const noexcept;
    [[nodiscard]] std::vector<RelationKey> relations_for(PersistentId endpoint,RelationDirection direction=RelationDirection::both,PersistentId kind={}) const;
    [[nodiscard]] std::optional<RelationPageSlice> relation_page(PersistentId endpoint,RelationDirection direction,PersistentId kind={},std::optional<RelationKey> after={},std::size_t limit=64) const;
    bool set_relation_component(RelationKey key,ComponentPayload payload);
    bool remove_relation_component(RelationKey key,ComponentTypeId type);
    [[nodiscard]] std::optional<ComponentPayload> relation_component(RelationKey key,ComponentTypeId type) const;
    [[nodiscard]] std::vector<ComponentPayload> relation_components(RelationKey key) const;
    [[nodiscard]] std::uint64_t relation_revision() const noexcept {return relation_revision_;}
    [[nodiscard]] std::size_t relation_payload_count() const noexcept {return relation_payload_count_;}
    bool remove_relation(const Relation& relation);
    [[nodiscard]] std::span<const Relation> relations() const noexcept;

    bool register_region(RegionDesc region);
    bool remove_region(RegionId region);
    bool set_region_fidelity(RegionId region, RegionFidelity fidelity);
    [[nodiscard]] std::optional<RegionDesc> region(RegionId region) const noexcept;
    [[nodiscard]] std::optional<RegionId> region_containing(GlobalPosition position) const noexcept;

    bool set_spatial_state(EntityId entity, SpatialState state);
    bool clear_spatial_state(EntityId entity);
    bool set_local_position(EntityId entity, LocalPosition position);
    bool handoff_spatial(EntityId entity, RegionId target_region);

    bool set_authored_transform(EntityId entity, AuthoredTransform transform);
    bool clear_authored_transform(EntityId entity);

    bool set_camera(EntityId entity, Camera camera);
    bool clear_camera(EntityId entity);
    [[nodiscard]] std::optional<Camera> camera(EntityId entity) const noexcept;
    [[nodiscard]] std::optional<EntityId> primary_camera() const noexcept;

    bool set_light(EntityId entity, Light light);
    bool clear_light(EntityId entity);
    [[nodiscard]] std::optional<Light> light(EntityId entity) const noexcept;

    bool set_reflection_probe(EntityId entity, ReflectionProbe probe);
    bool clear_reflection_probe(EntityId entity);
    [[nodiscard]] std::optional<ReflectionProbe> reflection_probe(EntityId entity) const noexcept;

    bool set_rigid_box(EntityId entity, const RigidBox& box);
    bool clear_rigid_box(EntityId entity);
    [[nodiscard]] std::optional<RigidBox> rigid_box(EntityId entity) const noexcept;
    [[nodiscard]] std::uint64_t powered_hinge_revision() const noexcept {
        return powered_hinge_revision_;
    }
    bool set_powered_hinge(EntityId entity, const PoweredHinge &joint);
    bool set_swing_twist_joint(EntityId, const PoweredSwingTwist &);
    bool clear_swing_twist_joint(EntityId);
    bool publish_swing_twist_break(EntityId, float impulse, std::uint64_t solver_step);
    [[nodiscard]] std::optional<PoweredSwingTwist> swing_twist_joint(EntityId) const noexcept;
    bool clear_powered_hinge(EntityId entity);
    [[nodiscard]] std::optional<PoweredHinge> powered_hinge(EntityId entity) const noexcept;
    bool set_distance_link(EntityId entity, const DistanceLink& link);
    bool clear_distance_link(EntityId entity);
    [[nodiscard]] std::optional<DistanceLink> distance_link(EntityId entity) const noexcept;
    bool set_vehicle(EntityId entity, const Vehicle& vehicle);
    bool clear_vehicle(EntityId entity);
    [[nodiscard]] std::optional<Vehicle> vehicle(EntityId entity) const noexcept;
    [[nodiscard]] std::uint64_t vehicle_revision() const noexcept { return vehicle_revision_; }
    bool set_animation(EntityId entity,const AnimationPlayer& player);
    bool clear_animation(EntityId entity);
    [[nodiscard]] std::optional<AnimationPlayer> animation(EntityId entity) const noexcept;
    bool set_physical_rig_binding(EntityId, const PhysicalRigBinding &);
    bool clear_physical_rig_binding(EntityId);
    [[nodiscard]] std::optional<PhysicalRigBinding> physical_rig_binding(EntityId) const noexcept;
    [[nodiscard]] std::vector<OwnedPhysicalRigBinding>
    physical_rig_bindings(PersistentId root) const;
    [[nodiscard]] bool has_physical_rig_bindings(PersistentId root) const noexcept;
    bool set_rig_part(EntityId entity,const RigPart& part);
    bool clear_rig_part(EntityId entity);
    [[nodiscard]] std::optional<RigPart> rig_part(EntityId entity) const noexcept;
    bool set_audio_emitter(EntityId entity,const AudioEmitter& emitter);
    bool clear_audio_emitter(EntityId entity);
    [[nodiscard]] std::optional<AudioEmitter> audio_emitter(EntityId entity) const noexcept;
    [[nodiscard]] std::uint64_t presentation_revision() const noexcept {return presentation_revision_;}
    // Runtime-only presentation overlay: one update epoch, never restored or
    // saved. Only the presentation system may supply rig/topology-validated batches.
    void begin_visual_rotation_epoch() noexcept;
    void clear_visual_rotations() noexcept;
    bool store_visual_rotations(EntityId,std::span<const LocalVisualRotationOffset>);
    [[nodiscard]] std::span<const LocalVisualRotationOffset> visual_rotations(EntityId) const noexcept;
    [[nodiscard]] std::uint64_t visual_rotation_revision(EntityId) const noexcept;
    // Engine-internal host operations; no consumer-game SDK exposure.
    // The caller must own the true solver/character lifecycle (a World
    // reservation alone is not proof that a capsule or graph has changed).
    [[nodiscard]] bool can_reserve_articulated_pose(EntityId,std::span<const std::uint32_t> nodes) const noexcept;
    bool reserve_articulated_pose(EntityId,std::uint64_t activation,std::span<const std::uint32_t> nodes);
    bool publish_articulated_pose(EntityId,std::uint64_t activation,std::uint64_t solver_tick,
                                  std::span<const ArticulatedNodePose>);
    bool transition_articulated_pose(EntityId,std::uint64_t activation,ArticulatedPosePhase);
    bool stage_articulated_return(EntityId,std::uint64_t activation,SpatialState,const Character&,const AnimationPlayer&,std::optional<AuthoredRotation> facing = {});
    // Only actual PresentationSystem evaluation may publish all staged
    // return rig-part transforms; no partial publication or unchecked
    // normal-owner release before current presentation is restored.
    bool publish_articulated_return_parts(EntityId,std::uint64_t activation,std::span<const ArticulatedReturnPart>);
    bool release_articulated_pose(EntityId,std::uint64_t activation);
    [[nodiscard]] std::optional<ArticulatedPoseView> articulated_pose(EntityId) const noexcept;
    // Opt in for exactly one live solver lease; never modifies physics or playback.
    bool arm_articulated_render_return(EntityId,std::uint64_t activation);
    [[nodiscard]] std::optional<ArticulatedRenderReturn> articulated_render_return(EntityId) const noexcept;
    [[nodiscard]] std::optional<ArticulatedRenderHold> articulated_render_hold(EntityId) const noexcept;
    [[nodiscard]] std::uint64_t articulated_pose_revision(EntityId) const noexcept;
    [[nodiscard]] bool articulated_owned(EntityId)const noexcept;
    [[nodiscard]] bool articulated_region_owned(RegionId)const noexcept;
    [[nodiscard]] bool articulated_solver_clear()const noexcept{return articulated_poses_.empty();}
    [[nodiscard]] std::uint64_t last_articulated_activation()const noexcept{return last_articulated_activation_;}
    // Runtime-only World ownership epoch: unlike the per-root solver stamp,
    // this cannot return to zero after reserve and release in one frame.
    [[nodiscard]] std::uint64_t articulated_ownership_revision()const noexcept{return articulated_ownership_serial_;}
    bool set_character_attachment(EntityId entity, const CharacterAttachment& attachment);
    bool clear_character_attachment(EntityId entity);
    bool sync_character_attachment(EntityId entity);
    [[nodiscard]] std::optional<CharacterAttachment> character_attachment(EntityId entity) const noexcept;
    [[nodiscard]] std::uint64_t attachment_revision() const noexcept { return attachment_revision_; }
    bool set_character(EntityId entity, const Character& character);
    bool clear_character(EntityId entity);
    [[nodiscard]] std::optional<Character> character(EntityId entity) const noexcept;
    [[nodiscard]] std::uint64_t character_revision() const noexcept { return character_revision_; }
    [[nodiscard]] WorldClock world_clock() const noexcept {return clock_;}
    bool configure_world_clock(bool paused,std::uint32_t rate_milli,bool automatic);
    bool step_world_clock(std::uint64_t ticks);
    bool advance_world_clock_ticks(std::uint64_t input_ticks);
    bool advance_world_clock(double seconds);
    [[nodiscard]] WorldEventEmission emit_world_event(WorldEventRequest request,
                                                      CausalOrigin origin = CausalOrigin::gameplay);
    [[nodiscard]] SignalInfo signal_info() const noexcept;
    [[nodiscard]] std::optional<CausalEvent> world_signal(std::uint64_t sequence) const;
    [[nodiscard]] SignalContext signal_context(PersistentId subject = {},
                                               std::size_t budget = causal_query_max_events) const;
    void clear_world_signals();
    bool register_quantity_type(QuantityTypeDesc type);
    bool remove_quantity_type(QuantityTypeId type);
    [[nodiscard]] std::optional<QuantityTypeDesc> quantity_type(QuantityTypeId type) const;
    [[nodiscard]] QuantityTypePage
    quantity_type_page(PersistentId after = {}, std::size_t limit = quantity_query_limit) const;
    [[nodiscard]] std::size_t quantity_type_count() const noexcept {
        return quantity_types_.size();
    }
    [[nodiscard]] std::size_t quantity_account_count() const noexcept {
        return quantity_accounts_.size();
    }
    QuantityResult create_quantity_account(QuantityKey key, std::int64_t capacity);
    QuantityResult set_quantity_capacity(QuantityKey key, std::int64_t capacity);
    QuantityResult remove_quantity_account(QuantityKey key);
    [[nodiscard]] std::optional<QuantityAccount> quantity_account(QuantityKey key) const;
    [[nodiscard]] std::vector<QuantityAccount> quantity_accounts(PersistentId holder) const;
    [[nodiscard]] QuantityReceipt transact_quantity(const QuantityTransaction &transaction);
    [[nodiscard]] ScheduleCreation
    schedule_event(WorldEventRequest event, std::uint64_t due_ticks,
                   std::uint64_t interval_ticks = 0,
                   ScheduleCatchUp catch_up = ScheduleCatchUp::coalesce, PersistentId id = {});
    bool cancel_schedule(PersistentId id);
    [[nodiscard]] std::optional<WorldSchedule> schedule(PersistentId id) const;
    [[nodiscard]] SchedulerInfo scheduler_info() const noexcept;
    [[nodiscard]] SchedulePage schedule_page(PersistentId after = {},
                                             std::size_t limit = world_schedule_query_limit) const;
    [[nodiscard]] ScheduleContext
    schedule_context(PersistentId endpoint = {},
                     std::size_t budget = world_schedule_query_limit) const;
    ScheduleDispatch dispatch_schedules(std::size_t budget = world_schedule_dispatch_budget);
    RuleResult add_rule(WorldRule rule);
    bool remove_rule(PersistentId id);
    bool set_rule_enabled(PersistentId id, bool enabled);
    [[nodiscard]] std::optional<WorldRule> rule(PersistentId id) const;
    [[nodiscard]] RuleInfo rule_info() const noexcept;
    [[nodiscard]] RulePage rule_page(PersistentId after = {}, std::size_t limit = world_rule_query_limit) const;
    RuleDispatch dispatch_rules(std::size_t budget = world_rule_dispatch_budget);
    bool begin_causal_recording(bool new_segment = false);
    [[nodiscard]] CausalInfo causal_info() const noexcept;
    [[nodiscard]] CausalHistory causal_snapshot() const;
    [[nodiscard]] std::optional<CausalEvent> causal_event(std::uint64_t sequence) const;
    [[nodiscard]] CausalContext causal_context(PersistentId subject = {}, std::size_t latest = 8, std::size_t budget = causal_query_max_events) const;
    bool publish_distance_link_break(EntityId entity,float impulse,std::uint64_t solver_step);
    bool set_dependency_enabled(EntityId entity,bool enabled);
    bool set_dependency(EntityId entity, const Dependency& dependency);
    bool clear_dependency(EntityId entity);
    [[nodiscard]] std::optional<Dependency> dependency(EntityId entity) const noexcept;
    [[nodiscard]] std::optional<DependencyState> dependency_state(EntityId entity) const;
    // No component means no supply requirement. Allocation-free, bounded render predicate.
    [[nodiscard]] bool dependency_available(EntityId entity) const noexcept;
    [[nodiscard]] std::uint64_t distance_link_revision() const noexcept { return distance_link_revision_; }

    [[nodiscard]] std::optional<SpatialState> spatial_state(EntityId entity) const noexcept;
    [[nodiscard]] std::optional<AuthoredTransform> authored_transform(EntityId entity) const noexcept;
    [[nodiscard]] std::optional<LocalPosition> local_position(EntityId entity) const noexcept;
    [[nodiscard]] std::optional<SimulationIslandId> simulation_island(EntityId entity) const noexcept;
    [[nodiscard]] std::optional<StreamingCellId> streaming_cell(EntityId entity) const noexcept;

    [[nodiscard]] WorldSnapshot snapshot(ComponentPayloadSnapshot payloads=ComponentPayloadSnapshot::include) const;
    bool restore(const WorldSnapshot& snapshot);

private:
    struct Slot {
        PersistentId persistent_id;
        std::optional<SpatialState> spatial_state;
        std::optional<AuthoredTransform> authored_transform;
        std::optional<Camera> camera;
        std::optional<Light> light;
        std::optional<ReflectionProbe> reflection_probe;
        std::optional<RigidBox> rigid_box;
        std::optional<DistanceLink> distance_link;
        std::optional<Dependency> dependency;
        std::optional<Character> character;
        std::optional<Vehicle> vehicle;
        std::optional<CharacterAttachment> character_attachment;
        std::optional<AnimationPlayer> animation;
        std::optional<RigPart> rig_part;
        std::optional<AudioEmitter> audio_emitter;
        PersistentId material{};
        std::vector<ResourceReference> resource_references;
        std::vector<ComponentPayload> components;
        std::uint32_t generation = 1;
        bool alive = false;
    };

    struct ResourceSlot {
        ResourceId resource_id;
        std::uint32_t generation = 1;
        bool alive = false;
    };

    [[nodiscard]] EntityId allocate(PersistentId persistent_id);
    [[nodiscard]] ResourceHandle allocate_resource(ResourceId resource_id);

    [[nodiscard]] bool link_endpoint_change_allowed(EntityId entity, std::optional<RegionId> region,
        std::optional<RigidMotion> motion) const;
    struct CausalKey { std::uint64_t sequence = 0; PersistentId id{}; };
    using CausalBefore = std::vector<std::pair<EntityId,std::optional<DependencyState>>>;
    [[nodiscard]] bool causal_room(std::size_t count) const noexcept;
    [[nodiscard]] CausalBefore observe_causal_dependents(EntityId entity,bool include_self) const;
    [[nodiscard]] RegionId causal_region(EntityId entity,PersistentId root = {}) const noexcept;
    CausalKey append_causal(CausalEvent event,CausalKey parent);
    void finish_causal_change(CausalBefore before,CausalEvent producer);
    bool set_distance_link_impl(EntityId entity,const DistanceLink& link,CausalKind kind);
    std::unordered_map<PersistentId,MaterialDefinition,PersistentIdHash> materials_;
    std::uint64_t material_revision_=0;
    bool advance_material_revision() noexcept;
    struct ScheduleIdLess {
        bool operator()(PersistentId a, PersistentId b) const noexcept {
            return a.bytes() < b.bytes();
        }
    };
    struct ScheduleDueLess {
        bool operator()(const std::pair<std::uint64_t, PersistentId> &a,
                        const std::pair<std::uint64_t, PersistentId> &b) const noexcept {
            return a.first != b.first ? a.first < b.first : a.second.bytes() < b.second.bytes();
        }
    };
    struct QuantityKeyLess {
        bool operator()(const QuantityKey &a, const QuantityKey &b) const noexcept {
            return a.holder != b.holder ? a.holder.bytes() < b.holder.bytes()
                                        : a.type.value.bytes() < b.type.value.bytes();
        }
    };
    std::map<PersistentId, QuantityTypeDesc, ScheduleIdLess> quantity_types_;
    std::map<QuantityKey, QuantityAccount, QuantityKeyLess> quantity_accounts_;
    std::unordered_map<PersistentId, std::size_t, PersistentIdHash> quantity_type_uses_;
    bool install_quantity_account(QuantityAccount account);
    [[nodiscard]] bool valid_quantity_receipt(const CausalEvent &event) const;
    void retain_quantity_receipt(const CausalEvent &event);
    void release_quantity_type(QuantityTypeId type);
    std::map<PersistentId, WorldSchedule, ScheduleIdLess> schedules_;
    std::set<std::pair<std::uint64_t, PersistentId>, ScheduleDueLess> schedule_due_;
    ScheduleCreation install_schedule(WorldSchedule schedule, bool restoring);
    WorldEventResult validate_event_request(const WorldEventRequest &request, bool live,
                                            bool allow_pruned) const;
    WorldEventEmission emit_world_event_impl(WorldEventRequest request, CausalOrigin origin,
                                             bool scheduled, bool quantity_receipt = false);
    std::map<PersistentId, WorldRule, ScheduleIdLess> rules_;
    std::map<PersistentId, std::set<PersistentId, ScheduleIdLess>, ScheduleIdLess> rule_subscribers_;
    std::set<std::pair<std::uint64_t, PersistentId>, ScheduleDueLess> rule_pending_;
    RuleResult install_rule(WorldRule rule, bool restoring);
    [[nodiscard]] bool valid_rule(const WorldRule &rule, bool restoring) const;
    [[nodiscard]] bool rules_use_component(ComponentTypeId type) const;
    [[nodiscard]] bool rules_use_quantity(QuantityTypeId type) const;
    [[nodiscard]] std::size_t rule_enabled_count() const noexcept;
    void queue_rules(ComponentTypeId type, PersistentId subject, EventRef trigger);
    WorldClock clock_;
    PersistentId causal_id_{}, capture_id_{};
    std::uint64_t next_causal_sequence_ = 1;
    std::deque<CausalEvent> causal_events_;
    bool capturing_causality_ = false;
    PersistentId signal_stream_{};
    std::uint64_t next_signal_sequence_ = 1;
    std::deque<CausalEvent> signals_;
    void prune_world_signals();
    void release_event_schema(const CausalEvent &event);
    void install_dependency(EntityId entity, const Dependency& dependency);
    void remove_dependency_references(EntityId entity);
    std::unordered_map<PersistentId, std::vector<EntityId>, PersistentIdHash> dependency_provider_users_;
    std::unordered_map<PersistentId, std::vector<EntityId>, PersistentIdHash> dependency_gate_users_;
    std::uint64_t character_revision_ = 0;
    std::uint64_t presentation_revision_=0;
    bool advance_presentation_revision() noexcept;
    struct EphemeralVisualRotations {
        EntityId root{};
        ResourceId rig{};
        RegionId region{};
        std::uint64_t epoch=0,revision=0;
        std::vector<LocalVisualRotationOffset> offsets;
    };
    std::unordered_map<PersistentId,EphemeralVisualRotations,PersistentIdHash> visual_rotations_;
    std::uint64_t visual_epoch_=0,visual_serial_=0;
    [[nodiscard]] const EphemeralVisualRotations* current_visual_rotations(EntityId) const noexcept;
    struct EphemeralArticulatedPose {
        EntityId root{};
        ResourceId rig{};
        RegionId region{};
        std::uint64_t activation=0,solver_tick=0,revision=0;
        ArticulatedPosePhase phase=ArticulatedPosePhase::reserved;
        bool return_prepared=false,return_presentation_ready=false;
        bool blend_on_return=false;
        std::optional<AnimationPlayer> published_base;
        SpatialState published_root{};
        AuthoredRotation published_rotation{};
        std::vector<std::uint32_t> expected_nodes;
        std::vector<ArticulatedNodePose> nodes;
    };
    std::unordered_map<PersistentId,EphemeralArticulatedPose,PersistentIdHash> articulated_poses_;
    // Capacity is acquired on visual opt-in, never allocated during physics release.
    struct RenderReturn {
        EntityId root;
        AnimationPlayer source, target;
        SpatialState captured_root, accepted_root;
        AuthoredRotation captured_rotation;
        AuthoredTransform transform;
        std::uint64_t activation, solver_tick;
        std::vector<ArticulatedNodePose> nodes;
    };
    std::vector<RenderReturn> render_returns_;
    void discard_render_return(EntityId) noexcept;
    void check_render_return_position(EntityId, SpatialState) noexcept;
    std::uint64_t articulated_serial_=0,last_articulated_activation_=0,articulated_ownership_serial_=0;
    [[nodiscard]] EphemeralArticulatedPose* find_articulated(EntityId) noexcept;
    [[nodiscard]] const EphemeralArticulatedPose* find_articulated(EntityId)const noexcept;
    [[nodiscard]] bool articulated_rig_part_owned(EntityId)const noexcept;
    bool has_rig_parts(EntityId entity) const noexcept;
    bool physical_rig_region_allowed(EntityId, RegionId) const;
    std::unordered_map<PersistentId, PhysicalRigBinding, PersistentIdHash> physical_rigs_;
    std::unordered_map<PersistentId, std::vector<EntityId>, PersistentIdHash> physical_rig_users_;
    std::uint64_t attachment_revision_ = 0;
    bool advance_attachment_revision() noexcept;
    bool has_attached_characters(EntityId carrier) const noexcept;
    std::uint64_t vehicle_revision_ = 0;
    bool advance_vehicle_revision() noexcept;
    bool advance_powered_hinge_revision() noexcept;
    std::uint64_t powered_hinge_revision_ = 0;
    std::unordered_map<PersistentId, PoweredHinge, PersistentIdHash> powered_hinges_;
    std::unordered_map<PersistentId, PoweredSwingTwist, PersistentIdHash> swing_twist_joints_;
    std::unordered_map<PersistentId, std::vector<EntityId>, PersistentIdHash> powered_hinge_users_;
    std::uint64_t distance_link_revision_ = 0;
    std::unordered_map<PersistentId, std::vector<EntityId>, PersistentIdHash> distance_link_users_;
    std::vector<Slot> slots_;
    std::vector<std::uint32_t> free_indices_;
    std::unordered_map<PersistentId, EntityId, PersistentIdHash> persistent_lookup_;
    std::unordered_map<ComponentTypeId, ComponentTypeDesc, ComponentTypeIdHash> component_types_;
    std::unordered_map<ComponentTypeId,std::size_t,ComponentTypeIdHash> component_users_;
    std::size_t component_payload_count_=0;
    void clear_components(EntityId entity);
    std::vector<ResourceSlot> resource_slots_;
    std::vector<std::uint32_t> free_resource_indices_;
    std::unordered_map<ResourceId, ResourceHandle, ResourceIdHash> resource_lookup_;
    std::vector<Relation> relations_;
    std::unordered_map<RelationKey,std::size_t,RelationKeyHash> relation_index_;
    std::unordered_map<PersistentId,std::set<RelationKey>,PersistentIdHash> relation_endpoints_;
    std::unordered_map<RelationKey,std::vector<ComponentPayload>,RelationKeyHash> relation_states_;
    std::size_t relation_payload_count_=0;
    std::uint64_t relation_revision_=0;
    bool advance_relation_revision() noexcept;
    bool remove_entity_relations(PersistentId endpoint);
    void remove_relation_record(RelationKey key);
    bool validate_payload_upsert(const std::vector<ComponentPayload>& data,const ComponentPayload& payload,std::size_t total) const;
    bool upsert_payload(std::vector<ComponentPayload>& data,ComponentPayload payload,std::size_t& total);
    bool erase_payload(std::vector<ComponentPayload>& data,ComponentTypeId type,std::size_t& total);
    void clear_payloads(std::vector<ComponentPayload>& data,std::size_t& total);
    std::unordered_map<RegionId, RegionDesc, RegionIdHash> regions_;
    std::size_t entity_count_ = 0;
    std::size_t resource_count_ = 0;
};

} // namespace vice::world
