#include <vice/runtime/resource_residency.hpp>

#include <cstdlib>
#include <iostream>
#include <string_view>

namespace {

void require(const bool condition, const std::string_view message) {
    if (condition) return;
    std::cerr << "runtime resource residency test failed: " << message << '\n';
    std::exit(1);
}

[[nodiscard]] vice::world::ResourceId resource(const char* const text) {
    const auto parsed = vice::world::PersistentId::parse(text);
    require(parsed.has_value(), "fixed UUID parses");
    return vice::world::ResourceId{*parsed};
}

} // namespace

int main() {
    using namespace vice;

    const auto low_id = resource("90000000-0000-4000-8000-000000000001");
    const auto high_id = resource("90000000-0000-4000-8000-000000000002");
    const auto reduced_id = resource("90000000-0000-4000-8000-000000000003");

    {
        const runtime::RuntimeResourceResidencyCandidate candidates[]{
            {.resource = reduced_id, .bytes = 5U, .fidelity = world::RegionFidelity::reduced},
            {.resource = high_id, .bytes = 5U, .fidelity = world::RegionFidelity::full},
            {.resource = low_id, .bytes = 5U, .fidelity = world::RegionFidelity::full},
        };
        const auto plan = runtime::build_runtime_resource_residency_plan(candidates, 10U);
        require(static_cast<bool>(plan), "priority plan builds");
        require(plan.plan.resident_bytes == 10U, "priority plan fills exact budget");
        require(plan.plan.resources.size() == 2U, "two resources admitted");
        require(plan.plan.resident(low_id), "lower full-fidelity stable ID admitted");
        require(plan.plan.resident(high_id), "higher full-fidelity stable ID admitted");
        require(!plan.plan.resident(reduced_id), "reduced-fidelity resource loses under pressure");
    }

    {
        const runtime::RuntimeResourceResidencyCandidate candidates[]{
            {.resource = high_id, .bytes = 6U, .fidelity = world::RegionFidelity::full},
            {.resource = low_id, .bytes = 6U, .fidelity = world::RegionFidelity::full},
        };
        const auto plan = runtime::build_runtime_resource_residency_plan(candidates, 6U);
        require(static_cast<bool>(plan), "stable-tie plan builds");
        require(plan.plan.resources.size() == 1U, "one equal-priority resource admitted");
        require(plan.plan.resident(low_id), "stable ID deterministically breaks equal-priority tie");
        require(!plan.plan.resident(high_id), "higher stable ID loses equal-priority tie");
    }

    {
        const runtime::RuntimeResourceResidencyCandidate candidates[]{
            {.resource = low_id, .bytes = 4U, .fidelity = world::RegionFidelity::reduced},
            {.resource = low_id, .bytes = 4U, .fidelity = world::RegionFidelity::full},
        };
        const auto plan = runtime::build_runtime_resource_residency_plan(candidates, 4U);
        require(static_cast<bool>(plan), "shared-resource plan builds");
        require(plan.plan.resources.size() == 1U, "shared resource charged once");
        require(plan.plan.resident_bytes == 4U, "shared resource uses one copy of bytes");
    }

    {
        const runtime::RuntimeResourceResidencyCandidate candidates[]{
            {.resource = low_id, .bytes = 4U, .fidelity = world::RegionFidelity::full},
        };
        const auto plan = runtime::build_runtime_resource_residency_plan(candidates, 0U);
        require(static_cast<bool>(plan), "zero-budget plan builds");
        require(plan.plan.resources.empty(), "zero budget admits nothing");
        require(plan.plan.resident_bytes == 0U, "zero budget charges nothing");
    }

    {
        const runtime::RuntimeResourceResidencyCandidate candidates[]{
            {.resource = low_id, .bytes = 4U, .fidelity = world::RegionFidelity::full},
            {.resource = low_id, .bytes = 5U, .fidelity = world::RegionFidelity::full},
        };
        const auto plan = runtime::build_runtime_resource_residency_plan(candidates, 10U);
        require(!static_cast<bool>(plan), "conflicting shared-resource byte sizes are rejected");
    }

    // The actual renderer assigns generated skin aliases late UUIDs. A full
    // region's static map must not win merely because its ID sorts first.
    const auto skin_alias = resource("fadf534b-494e-4000-8000-000000000001");
    using Priority = runtime::RuntimeResourceResidencyPriority;
    {
        const runtime::RuntimeResourceResidencyCandidate candidates[]{
            {.resource = low_id, .bytes = 6U, .fidelity = world::RegionFidelity::full},
            {.resource = skin_alias, .bytes = 6U, .fidelity = world::RegionFidelity::full,
                 .priority = Priority::interactive},
        };
        const auto plan = runtime::build_runtime_resource_residency_plan(candidates, 6U);
        require(static_cast<bool>(plan) && plan.plan.resident(skin_alias) && !plan.plan.resident(low_id),
            "interactive high-ID skin stays resident in constrained same-region budget");
        require(plan.plan.resident_bytes == 6U && plan.plan.budget_bytes == 6U, "priority never exceeds budget");
    }
    {
        const runtime::RuntimeResourceResidencyCandidate candidates[]{
            {.resource = low_id, .bytes = 4U, .fidelity = world::RegionFidelity::full},
            {.resource = skin_alias, .bytes = 4U, .fidelity = world::RegionFidelity::full},
            {.resource = skin_alias, .bytes = 4U, .fidelity = world::RegionFidelity::full,
                 .priority = Priority::interactive},
        };
        const auto plan = runtime::build_runtime_resource_residency_plan(candidates, 4U);
        require(static_cast<bool>(plan) && plan.plan.resident(skin_alias) && plan.plan.resident_bytes == 4U,
            "shared interactive resource elevates priority without double charging");
    }
    {
        const runtime::RuntimeResourceResidencyCandidate candidates[]{
            {.resource = low_id, .bytes = 4U, .fidelity = world::RegionFidelity::full},
            {.resource = skin_alias, .bytes = 4U, .fidelity = world::RegionFidelity::reduced,
                 .priority = Priority::interactive},
        };
        const auto plan = runtime::build_runtime_resource_residency_plan(candidates, 4U);
        require(static_cast<bool>(plan) && plan.plan.resident(low_id) && !plan.plan.resident(skin_alias),
            "existing full-versus-reduced fidelity ordering retained");
    }
    {
        const runtime::RuntimeResourceResidencyCandidate candidates[]{
            {.resource = low_id, .bytes = 4U, .fidelity = world::RegionFidelity::full},
            {.resource = skin_alias, .bytes = 8U, .fidelity = world::RegionFidelity::full,
                 .priority = Priority::interactive},
        };
        const auto plan = runtime::build_runtime_resource_residency_plan(candidates, 4U);
        require(static_cast<bool>(plan) && plan.plan.resident(low_id) && !plan.plan.resident(skin_alias),
            "oversized interactive resource does not violate hard cap");
    }
    {
        const runtime::RuntimeResourceResidencyCandidate candidates[]{
            {.resource = low_id, .bytes = 4U, .fidelity = world::RegionFidelity::full,
                 .priority = Priority::interactive, .interactive_distance = 50.0},
            {.resource = skin_alias, .bytes = 4U, .fidelity = world::RegionFidelity::full,
                 .priority = Priority::interactive, .interactive_distance = 4.0},
        };
        const auto plan = runtime::build_runtime_resource_residency_plan(candidates, 4U);
        require(static_cast<bool>(plan) && plan.plan.resident(skin_alias) && !plan.plan.resident(low_id),
            "near-camera interactive asset wins even with a later UUID");
    }
    {
        const runtime::RuntimeResourceResidencyCandidate candidates[]{
            {.resource = low_id, .bytes = 4U, .fidelity = world::RegionFidelity::full,
                 .interactive_distance = 0.0}, // ordinary proximity must not elevate
            {.resource = high_id, .bytes = 4U, .fidelity = world::RegionFidelity::full,
                 .priority = Priority::interactive, .interactive_distance = 5.0},
            {.resource = low_id, .bytes = 4U, .fidelity = world::RegionFidelity::full,
                 .priority = Priority::interactive, .interactive_distance = 15.0},
        };
        const auto plan = runtime::build_runtime_resource_residency_plan(candidates, 4U);
        require(static_cast<bool>(plan) && plan.plan.resident(high_id) && !plan.plan.resident(low_id),
            "shared ordinary occurrence does not fabricate nearer interactive distance");
    }
    {
        const runtime::RuntimeResourceResidencyCandidate candidates[]{
            {.resource = low_id, .bytes = 4U, .fidelity = world::RegionFidelity::full,
                 .priority = Priority::interactive, .interactive_distance = -1.0},
        };
        require(!runtime::build_runtime_resource_residency_plan(candidates, 4U), "invalid interactive distance rejected");
    }
    {
        runtime::RuntimeRenderResidentScene scene;
        auto actor = resource("90000000-0000-4000-8000-000000000011").value;
        auto skin = resource("90000000-0000-4000-8000-000000000012").value;
        auto car = resource("90000000-0000-4000-8000-000000000013").value;
        auto wheel = resource("90000000-0000-4000-8000-000000000014").value;
        auto unrelated = resource("90000000-0000-4000-8000-000000000015").value;
        auto nonspatial = resource("90000000-0000-4000-8000-000000000016").value;
        auto unknown = resource("90000000-0000-4000-8000-000000000017").value;
        const world::SpatialState spatial{{0,0,0},world::RegionId{1}};
        world::SnapshotEntity actor_row{};actor_row.persistent_id=actor;actor_row.spatial_state=spatial;actor_row.character=world::Character{};
        world::SnapshotEntity skin_row{};skin_row.persistent_id=skin;skin_row.spatial_state=spatial;skin_row.rig_part=world::RigPart{actor,1};
        world::SnapshotEntity car_row{};car_row.persistent_id=car;car_row.spatial_state=spatial;car_row.vehicle=world::Vehicle{};
        world::SnapshotEntity wheel_row{};wheel_row.persistent_id=wheel;wheel_row.spatial_state=spatial;
        world::SnapshotEntity unrelated_row{};unrelated_row.persistent_id=unrelated;unrelated_row.spatial_state=spatial;
        world::SnapshotEntity nonspatial_row{};nonspatial_row.persistent_id=nonspatial;nonspatial_row.character=world::Character{};
        scene.snapshot.entities={unrelated_row,wheel_row,skin_row,actor_row,nonspatial_row,car_row};
        scene.additional_interactive_entities={wheel,wheel,unknown};
        const auto actual=runtime::runtime_interactive_render_entities(scene);
        require(actual==std::vector<world::PersistentId>{actor,skin,car,wheel},
            "typed roots, their rig parts and admitted vehicle child IDs only; unknown and nonspatial excluded");
    }

    return 0;
}
