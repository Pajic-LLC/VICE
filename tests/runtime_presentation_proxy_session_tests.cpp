#include <vice/runtime/presentation_proxy_session.hpp>
#include <vice/world/snapshot_file.hpp>
#include <stdexcept>
#include <string>

// Hosted Release builds define NDEBUG; these regression checks must run.
#define CHECK(c) do{if(!(c))throw std::runtime_error(std::string(__func__)+":"+std::to_string(__LINE__)+" " #c);}while(false)
#include <fstream>
#include <iostream>
using namespace vice;
namespace sdk=runtime::module;
world::PersistentId id(unsigned v){world::PersistentId::Bytes b{};b[0]=0x52;b[6]=0x40;b[8]=0x80;b[15]=static_cast<uint8_t>(v);return world::PersistentId{b};}
sdk::EntityId sid(unsigned v){sdk::EntityId e{};auto p=id(v);std::copy(p.bytes().begin(),p.bytes().end(),e.bytes);return e;}
bool near(double a,double b){return std::abs(a-b)<1e-5;}
int main(){
    if constexpr(sizeof(void*)==8){
        static_assert(sdk::host_api_v1_legacy_extent==712U&&sdk::host_api_v1_local_first_person_extent==720U&&sdk::host_api_v1_gamepad_extent==728U&&sdk::host_api_v1_visual_joint_extent==744U&&sdk::host_api_v1_presentation_proxy_extent==768U);
    }
    sdk::HostApi host{};int calls=0;host.context=&calls;
    host.read_presentation_proxy=[](void* p,sdk::EntityId,sdk::PresentationProxySnapshot*)noexcept{++*static_cast<int*>(p);return sdk::Result::success;};
    sdk::PresentationProxySnapshot old{};
    for(auto bytes:{sdk::host_api_v1_legacy_extent,sdk::host_api_v1_local_first_person_extent,sdk::host_api_v1_gamepad_extent,sdk::host_api_v1_visual_joint_extent,sdk::host_api_v1_presentation_proxy_extent-1}){host.size=static_cast<uint32_t>(bytes);CHECK(sdk::Context(&host).read_presentation_proxy(sid(11),old)==sdk::Result::unavailable);}
    CHECK(calls==0);host.size=sizeof(host);CHECK(sdk::Context(&host).read_presentation_proxy(sid(11),old)==sdk::Result::success&&calls==1);
    const auto scratch=std::filesystem::temp_directory_path()/("vice-proxy-actual-"+world::PersistentId::random().to_string());
    CHECK(std::filesystem::create_directory(scratch));struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code ec;std::filesystem::remove_all(p,ec);}} cleanup{scratch};
    presentation::Rig rig;rig.id={id(1)};
    rig.nodes={{"base",-1,{}},{"head",0,{{0,1,0},{},1}},{"ear",1,{{0,.20F,0},{},1}},{"shirt",0,{}, {id(3)}}};
    rig.clips={{"idle",1,{}}};CHECK(presentation::valid(rig));
    {std::ofstream f(scratch/"neutral.vrigc");f<<presentation::serialize_rig(rig);CHECK(f.good());}
    world::World w;world::RegionDesc r{};r.id={1};r.simulation_island={1};CHECK(w.register_region(r));
    for(unsigned n=1;n<=3;++n)CHECK(w.create_resource({id(n)}));
    for(unsigned n=10;n<=15;++n){auto e=w.create_entity(id(n));CHECK(e&&w.set_spatial_state(*e,{{0,0,double(n-10)},{1}}));}
    auto e=[&](unsigned n){return *w.find(id(n));};
    world::AnimationPlayer player;player.rig={id(1)};player.playing=false;CHECK(w.set_animation(e(10),player));
    for(unsigned n=11;n<=15;++n)CHECK(w.set_resource_reference(e(n),{world::ResourceRole::render_mesh,{id(n==14?3:2)}}));
    CHECK(w.set_rig_part(e(14),{id(10),3}));
    const auto& schema=runtime::PresentationProxySession::authored_pool_schema();CHECK(w.register_component_type(schema));
    for(unsigned n=11;n<=14;++n)CHECK(w.set_component(e(n),{schema.id,1,{{1,true}}}));
    presentation::System system;CHECK(system.reset(w,scratch));
    runtime::ProxyMeshCatalogueView catalogue{nullptr,[](const void*,world::ResourceId id0)noexcept{return id0.value==id(2)||id0.value==id(3);}};
    runtime::PresentationProxySession proxy(catalogue,&system);CHECK(proxy.capture_authored_pool(w));
    sdk::PresentationProxySpec unauthorized{};unauthorized.entity=sid(15);unauthorized.expected_mesh=sid(2);
    CHECK(proxy.admit(w,1,&unauthorized,1)==sdk::Result::unavailable&&!proxy.active());
    // Simulate a module registering a generic tag after the owner-native
    // prestart capture. A true live tag alone cannot grant pool authority.
    CHECK(w.set_component(e(15),{schema.id,1,{{1,true}}}));
    CHECK(proxy.admit(w,1,&unauthorized,1)==sdk::Result::unavailable&&!proxy.active());
    sdk::PresentationProxySpec all[3]{};
    all[0].entity=sid(11);all[0].expected_mesh=sid(2);
    all[1].entity=sid(12);all[1].expected_mesh=sid(2);all[1].node_count=1;all[1].node_bindings[0].root=sid(10);all[1].node_bindings[0].rig=sid(1);all[1].node_bindings[0].node=2;
    all[2].entity=sid(14);all[2].expected_mesh=sid(3);
    auto wrong=all[1];wrong.node_bindings[0].node=99;CHECK(proxy.admit(w,1,&wrong,1)==sdk::Result::unavailable&&!proxy.active());
    CHECK(proxy.admit(w,1,all,3)==sdk::Result::success);
    auto encoded=world::encode_world_snapshot(w.snapshot());CHECK(encoded);
    auto scene=runtime::build_runtime_render_resident_scene(w);CHECK(scene&&proxy.project(w,scene.scene));
    auto read=[&](unsigned n){sdk::PresentationProxySnapshot v{};CHECK(proxy.read(w,sid(n),v)==sdk::Result::success);return v;};
    CHECK(read(11).listing==sdk::PresentationProxyListing::hidden&&read(12).listing==sdk::PresentationProxyListing::hidden&&read(14).listing==sdk::PresentationProxyListing::hidden);
    auto command=[&](unsigned n,bool visible){const auto v=read(n);sdk::PresentationProxyCommand c{};c.activation=v.activation;c.slot=v.slot;c.revision=v.revision;c.visible=visible;return c;};
    auto dropped=command(11,true);dropped.placement=sdk::PresentationProxyPlacement::free_pose;dropped.region=1;dropped.position[0]=.60;dropped.position[2]=.25;
    CHECK(proxy.apply(w,1,&dropped,1)==sdk::Result::success&&read(11).listing==sdk::PresentationProxyListing::pending);
    scene=runtime::build_runtime_render_resident_scene(w);CHECK(scene&&proxy.project(w,scene.scene));
    auto visible=read(11);CHECK(visible.listing==sdk::PresentationProxyListing::listed&&near(visible.position[0],.6)&&near(visible.position[2],.25)&&near(w.spatial_state(e(11))->global_position.z,1));
    // Real wardrobe-style swap from a visible dropped prop into a hidden
    // pouch, then attach to the actual currently sampled visual node.
    auto hide=command(11,false);CHECK(proxy.apply(w,1,&hide,1)==sdk::Result::success);
    scene=runtime::build_runtime_render_resident_scene(w);CHECK(scene&&proxy.project(w,scene.scene)&&read(11).listing==sdk::PresentationProxyListing::hidden);
    auto hat=command(12,true);hat.placement=sdk::PresentationProxyPlacement::rigid_node;
    auto shirt=command(14,true);std::array batch{hat,shirt};CHECK(proxy.apply(w,1,batch.data(),2)==sdk::Result::success);
    w.begin_visual_rotation_epoch();const std::array changes{world::LocalVisualRotationOffset{1,{0,0,.5F,.8660254F}}};
    CHECK(system.set_visual_rotations(id(10),changes));
    const auto final=system.visual_node_pose(id(10),2),base=system.node_pose(id(10),2,true);CHECK(final&&base&&!near(final->translation.x,base->translation.x));
    scene=runtime::build_runtime_render_resident_scene(w);CHECK(scene&&proxy.project(w,scene.scene));
    auto worn=read(12);CHECK(worn.listing==sdk::PresentationProxyListing::listed&&worn.node==2&&near(worn.position[0],final->translation.x)&&near(worn.position[1],final->translation.y));
    CHECK(read(14).listing==sdk::PresentationProxyListing::listed&&read(14).authored_rig_part==1);
    shirt=command(14,false);shirt.placement=sdk::PresentationProxyPlacement::free_pose;shirt.region=1;CHECK(proxy.apply(w,1,&shirt,1)==sdk::Result::invalid_argument);
    CHECK(read(14).requested_visible==1);
    CHECK(proxy.apply(w,1,&hat,1)==sdk::Result::not_found); // stale command revision
    auto after=world::encode_world_snapshot(w.snapshot());CHECK(after&&after.bytes==encoded.bytes);
    // A generic component mutation after admission invalidates the
    // active projection even though the World presentation revision is stable.
    CHECK(w.remove_component(e(12),schema.id));
    sdk::PresentationProxySnapshot revoked{};CHECK(proxy.read(w,sid(12),revoked)==sdk::Result::unavailable);
    CHECK(proxy.apply(w,1,&hat,1)==sdk::Result::unavailable);
    scene=runtime::build_runtime_render_resident_scene(w);CHECK(scene&&!proxy.project(w,scene.scene)&&!scene.scene.presentation_proxy_receipt);
    CHECK(proxy.active()); // no authored-visible fallback on the live route
    proxy.clear();sdk::PresentationProxySnapshot orphan{};CHECK(!proxy.active()&&proxy.read(w,sid(12),orphan)==sdk::Result::unavailable);
    std::cout<<"Actual VICE proxy session: prior ABI extents, authored role admission, projected pickup/drop and hidden pouch, final visual rig-node equip, skinned visibility-only, stale rejection and World bytes preserved PASS\n";
}
