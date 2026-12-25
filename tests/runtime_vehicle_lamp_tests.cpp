// Renderer integration fixture, no game content or offline approximation of the beam.
#include <vice/runtime/render_streaming.hpp>
#include <vice/tools/world_cooker.hpp>
#include <vice/world/snapshot_file.hpp>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <sstream>

namespace {
using namespace vice;
void require(bool ok,const char* msg){if(!ok){std::cerr<<msg<<'\n';std::exit(1);}}
world::PersistentId pid(const char* s){return *world::PersistentId::parse(s);}
constexpr auto car="a1000000-0000-4000-8000-000000000002", front="a1000000-0000-4000-8000-000000000040",
    rear="a1000000-0000-4000-8000-000000000041", back="a1000000-0000-4000-8000-000000000042",
    glass="a1000000-0000-4000-8000-000000000043",mesh="94000000-0000-4000-8000-000000000101",
    off="94000000-0000-4000-8000-000000000102",lit="94000000-0000-4000-8000-000000000103",
    stop="94000000-0000-4000-8000-000000000104", mode="1db2ef12-eebf-42c9-b6b5-235e671b6cfb",
    mount="ccf4f149-ba8b-4ea9-83fc-bd75fe219781";
std::string source(){
    std::ostringstream v; v<<"vice-world-source 1\n";
    for(auto r:{mesh,off,lit,stop})v<<"resource "<<r<<"\n";
    v<<"component "<<mount<<" 1 \"Vehicle lamp mount\" fields 8 1 id \"carrier\" 2 integer \"role\" 3 real \"x\" 4 real \"y\" 5 real \"z\" 6 id \"lit_material\" 7 id \"brake_material\" 8 real \"tail_fraction\"\n"
     <<"component "<<mode<<" 1 \"Vehicle lamp state\" fields 3 1 bool \"headlamps\" 2 bool \"reverse_gear\" 3 bool \"service_brake\"\n"
     <<"region 1 1 1000000000000 0 0 0 0 0 full none\nregion 2 1 1000000000000 0 0 1 0 0 inactive none\n"
     <<"entity "<<car<<" spatial 1000000000000 0 0 1 transform 0 0 0 1 3 2 5 rigid_box dynamic 0.5 0.5 0.5 0 0 0 0 0 0 0 0 continuous solid vehicle 2.5 1.5 0 0.32 0.5 30000 3500 6000 12000 4000 0.5 1 -1 0 0 0 state "<<mode<<" 1 3 2 bool 0 1 bool 0 3 bool 0\n";
    int role=0; for(auto lamp:{front,rear,back}){
        ++role; v<<"entity "<<lamp<<" spatial 0 0 0 2 transform 0 0 0 1 .1 .2 .3 light ";
        if(role==1)v<<"spot 1 .95 .85 20 30 20 0 -.2 1 0";
        else v<<"point 1 .1 .05 8 3";
        v<<" enabled resource render_mesh "<<mesh<<" resource render_material "<<off<<" state "<<mount<<" 1 8 8 real .25 1 id "<<car
         <<" 2 integer "<<role<<" 3 real .75 4 real .5 5 real "<<(role==1?2:-2)<<" 6 id "<<lit<<" 7 id "<<stop<<"\n";
    }
    v<<"entity "<<glass<<" spatial 1000000000000 0 0 1 resource render_mesh "<<mesh<<" resource render_material "<<off<<"\n";
    return v.str();
}
bool near(double a,double b){return std::abs(a-b)<1e-4;}
const auto& instance(const auto& list,const char* id){auto i=std::find_if(list.begin(),list.end(),[&](const auto& l){return l.entity==pid(id);});require(i!=list.end(),"missing expected lamp");return *i;}
void signal(world::World& w,bool head,bool reverse,bool service=false){
    require(w.set_component(*w.find(pid(car)),{{pid(mode)},1,{{2,reverse},{1,head},{3,service}}}),"signal update");
}
}
int main(){using namespace vice; world::World w;
    const auto parsed=tools::world_cooker::parse_source_manifest(source());
    if(!parsed.snapshot)std::cerr<<parsed.diagnostics<<'\n';
    require(parsed.snapshot && w.restore(*parsed.snapshot),"ordinary authored source loads");
    const auto ego=*w.find(pid(car));const auto shader=[&](const auto& s,const char* id){return instance(s.scene.meshes,id).material->value;};
    auto scene=runtime::build_runtime_render_resident_scene(w);
    require(bool(scene)&&scene.scene.lights.empty()&&scene.scene.meshes.size()==4,"off: all emitters visible and none illuminate despite negative throttle");
    signal(w,true,false);scene=runtime::build_runtime_render_resident_scene(w);
    require(scene.scene.lights.size()==2&&shader(scene,front)==pid(lit)&&shader(scene,rear)==pid(lit)&&shader(scene,back)==pid(off),"head and rear running but no reverse");
    const auto head=instance(scene.scene.lights,front);
    require(near(head.global_position.x,1e12+.75)&&near(head.global_position.z,2)&&head.direction.z>.97&&head.direction.y<-.19,"front beam follows physical metre offset and is pitched toward road +Z");
    require(head.light.type==world::LightType::spot && near(head.light.range,30) && near(head.light.spot_half_angle_degrees,20),"actual render collector supplies a finite cone, not an ambient glow");
    require(near(instance(scene.scene.lights,rear).light.intensity,2)&&shader(scene,glass)==pid(off),"dim rear, cover unaffected");
    auto phys=*w.vehicle(ego);phys.brake=.5F;require(w.set_vehicle(ego,phys),"brake");
    signal(w,false,false);scene=runtime::build_runtime_render_resident_scene(w);
    require(scene.scene.lights.empty(),"physical engine drag or holding force alone must never signal braking");
    signal(w,false,true,true);scene=runtime::build_runtime_render_resident_scene(w);
    require(scene.scene.lights.size()==2&&shader(scene,front)==pid(off)&&shader(scene,rear)==pid(stop)&&shader(scene,back)==pid(lit)&&near(instance(scene.scene.lights,rear).light.intensity,8),"braking works with headlights off; reverse gear independent");
    auto chassis=*w.authored_transform(ego);float q=std::sqrt(.5F);chassis.rotation={0,q,0,q};
    require(w.set_authored_transform(ego,chassis)&&w.set_spatial_state(ego,{{1e12+10,5,7},{1}}),"yaw and move chassis");
    signal(w,true,false,true);scene=runtime::build_runtime_render_resident_scene(w);
    const auto& turned=instance(scene.scene.lights,front);
    require(near(turned.global_position.x,1e12+12)&&near(turned.global_position.y,5.5)&&near(turned.global_position.z,6.25)&&turned.direction.x>.97,"mounted beam follows moved yawed chassis");
    const auto models=runtime::collect_render_mesh_instances(w);
    require(instance(models,front).spatial==instance(scene.scene.meshes,front).spatial&&instance(models,rear).material==instance(scene.scene.meshes,rear).material,"legacy and resident emitter projections match");
    require(near(instance(runtime::collect_runtime_lights(w),front).direction.x,turned.direction.x),"legacy spot projection matches");
    require(w.resource_reference(*w.find(pid(rear)),world::ResourceRole::render_material)->value==pid(off)&&w.spatial_state(*w.find(pid(front)))->region.value==2,"render never changes authored resources, position or region");
    auto bytes=world::encode_world_snapshot(w.snapshot());require(bool(bytes),"checkpoint");
    auto decoded=world::decode_world_snapshot(bytes.bytes);world::World restored;require(decoded.snapshot&&restored.restore(*decoded.snapshot),"restore");
    require(shader(runtime::build_runtime_render_resident_scene(restored),rear)==pid(stop),"restored signals project correctly");
    require(w.remove_component(ego,{pid(mode)}),"remove state");scene=runtime::build_runtime_render_resident_scene(w);
    require(scene.scene.lights.empty()&&shader(scene,rear)==pid(off),"no signal fails dark");
    require(w.set_spatial_state(ego,{{1e12,0,0},{2}}),"move into inactive region");
    scene=runtime::build_runtime_render_resident_scene(w);require(scene.scene.meshes.size()==1&&shader(scene,glass)==pid(off),"residency follows chassis, not spawn");
    // Two vehicles may use one asset/material set but must not share modes or endpoints.
    auto other_car=pid("a1000000-0000-4000-8000-000000000005"),other_head=pid("a1000000-0000-4000-8000-000000000050");
    auto b=*w.create_entity(other_car), beam=*w.create_entity(other_head);
    require(w.set_spatial_state(b,{{20,0,30},{1}}) && w.set_rigid_box(b,*w.rigid_box(ego)) && w.set_vehicle(b,{}),"second car");
    require(w.set_spatial_state(beam,{{-100,0,0},{2}}) && w.set_light(beam,*w.light(*w.find(pid(front)))),"second light");
    for(auto ref:w.resource_references(*w.find(pid(front)))) require(w.set_resource_reference(beam,ref),"second bindings");
    auto binding=*w.component(*w.find(pid(front)),{pid(mount)});
    for(auto& f:binding.fields) if(f.id==1) f.value=other_car;
    require(w.set_component(beam,binding) && w.set_component(b,{{pid(mode)},1,{{1,true},{2,false},{3,false}}}),"independent lamp drive");
    scene=runtime::build_runtime_render_resident_scene(w);
    require(scene.scene.lights.size()==1 && scene.scene.lights[0].entity==other_head &&
        near(scene.scene.lights[0].global_position.x,20.75) && near(scene.scene.lights[0].global_position.z,32),"only second car emits and at its own mount");
    require(w.clear_vehicle(b),"orphan the optical mount");scene=runtime::build_runtime_render_resident_scene(w);
    require(scene.scene.lights.empty() && scene.scene.meshes.size()==1,"orphan: no bulb or light left behind");
    std::cout<<"vehicle lamps: authored cook, render, spot cone, controls, transform, glass, residency, checkpoint passed\n";
}
