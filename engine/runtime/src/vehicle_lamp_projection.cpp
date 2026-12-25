#include "vehicle_lamp_projection.hpp"
#include <vice/math/math.hpp>
#include <algorithm>
#include <cmath>

namespace vice::runtime::detail {
namespace {
using namespace world;
using K = ComponentValueKind;
const ComponentTypeDesc& mount_schema() {
    static const ComponentTypeDesc value{{*PersistentId::parse("ccf4f149-ba8b-4ea9-83fc-bd75fe219781")}, "Vehicle lamp mount", 1,
        {{1,K::identifier,"carrier"},{2,K::integer,"role"},{3,K::real,"x"},{4,K::real,"y"},{5,K::real,"z"},
         {6,K::identifier,"lit_material"},{7,K::identifier,"brake_material"},{8,K::real,"tail_fraction"}}};
    return value;
}
const ComponentTypeDesc& state_schema() {
    static const ComponentTypeDesc value{{*PersistentId::parse("1db2ef12-eebf-42c9-b6b5-235e671b6cfb")}, "Vehicle lamp state", 1,
        {{1,K::boolean,"headlamps"},{2,K::boolean,"reverse_gear"},{3,K::boolean,"service_brake"}}};
    return value;
}
// World enforces each field ID's kind but permits arbitrary payload ordering.
template<class T> const T& field(const ComponentPayload& p, std::uint32_t id) {
    return std::get<T>(std::find_if(p.fields.begin(),p.fields.end(),[&](const auto& f){ return f.id==id; })->value);
}
AuthoredRotation compose(AuthoredRotation a, AuthoredRotation b) {
    const AuthoredRotation q{a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,
                             a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w,a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z};
    const float inv=1.F/std::sqrt(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w);
    return {q.x*inv,q.y*inv,q.z*inv,q.w*inv};
}
}
// Resolve a rigid optical mount in physical meters, not collider scale. The
// emitter mesh and beam all sample the *same* current chassis pose, before residency/culling.
world::WorldSnapshot vehicle_lamp_render_snapshot(const World& world) {
    auto snapshot=world.snapshot(ComponentPayloadSnapshot::render);
    const auto registered=[&](const ComponentTypeDesc& expected) -> const ComponentTypeDesc* {
        const auto found=std::lower_bound(snapshot.component_types.begin(),snapshot.component_types.end(),expected.id,
            [](const auto& row,ComponentTypeId id){return row.id.value.bytes()<id.value.bytes();});
        return found!=snapshot.component_types.end() && found->id==expected.id ? &*found : nullptr;
    };
    const auto* mount=registered(mount_schema());
    if (!mount) return snapshot; // No opt-in: retain the original snapshot exactly.
    const bool valid_mount_schema=*mount==mount_schema();
    const auto* state=registered(state_schema());
    const bool valid_state_schema=state && *state==state_schema();
    for (auto& e:snapshot.entities) {
        if (!e.light || !e.spatial_state) continue;
        const auto owner=world.find(e.persistent_id);
        if (!owner) continue;
        const auto binding=world.component_view(*owner,mount->id);
        if (!binding) continue;
        const bool master=e.light->enabled;
        e.light->enabled=false;
        if (!valid_mount_schema || e.light->type==LightType::directional || !e.material.is_nil() || e.rigid_box || e.character || e.camera || e.reflection_probe ||
            !world.resource_reference(*owner,ResourceRole::render_mesh) ||
            world.resource_reference(*owner,ResourceRole::static_collision_mesh)) continue;
        // Only an isolated nonphysical emitter draw qualifies. Glass/reflectors/body
        // should stay attached normally, never receive this declaration.
        auto mat=std::find_if(e.resource_references.begin(),e.resource_references.end(),
                             [](auto& r){return r.role==ResourceRole::render_material;});
        const auto carrier=world.find(field<PersistentId>(*binding,1));
        const auto vehicle=carrier ? world.vehicle(*carrier) : std::nullopt;
        const auto spatial=carrier ? world.spatial_state(*carrier) : std::nullopt;
        const auto role=field<std::int64_t>(*binding,2);
        const double x=field<double>(*binding,3), y=field<double>(*binding,4), z=field<double>(*binding,5);
        const ResourceId lit{field<PersistentId>(*binding,6)}, brake{field<PersistentId>(*binding,7)};
        const double tail=field<double>(*binding,8);
        if (!vehicle || !spatial ||
            mat==e.resource_references.end() || !(role>=1 && role<=3) || (role==1 && e.light->type!=LightType::spot) ||
            std::hypot(x,y,z)>100. || !(tail>0. && tail<1.) || !world.find_resource(lit) ||
            !world.find_resource(brake) || lit==mat->resource || (role==2 && (brake==lit || brake==mat->resource))) {
            // Never leave an invalid or orphaned lamp burning at its authored spawn.
            e.spatial_state.reset();
            continue;
        }
        auto orientation=world.authored_transform(*carrier).value_or(AuthoredTransform{}).rotation;
        orientation=compose(orientation,{});
        const auto rotation=math::rotation({orientation.x,orientation.y,orientation.z,orientation.w});
        auto frame=*spatial;
        frame.global_position.x+=rotation(0,0)*x+rotation(0,1)*y+rotation(0,2)*z;
        frame.global_position.y+=rotation(1,0)*x+rotation(1,1)*y+rotation(1,2)*z;
        frame.global_position.z+=rotation(2,0)*x+rotation(2,1)*y+rotation(2,2)*z;
        auto visual=e.authored_transform.value_or(AuthoredTransform{});
        visual.rotation=compose(orientation,visual.rotation);
        e.spatial_state=frame;
        e.authored_transform=visual;
        if (!master || !valid_state_schema || (e.dependency && !world.dependency_available(*owner)) ||
            (world.dependency(*carrier) && !world.dependency_available(*carrier))) continue;
        const auto mode=world.component_view(*carrier,state->id);
        if (!mode) continue;
        const bool head=field<bool>(*mode,1), reverse=field<bool>(*mode,2);
        const bool braking=role==2 && field<bool>(*mode,3);
        if (!(role==3 ? reverse : head || braking)) continue;
        mat->resource=braking ? brake : lit;
        if (role==2 && !braking) e.light->intensity*=static_cast<float>(tail);
        e.light->enabled=true;
    }
    return snapshot;
}
} // namespace vice::runtime::detail
