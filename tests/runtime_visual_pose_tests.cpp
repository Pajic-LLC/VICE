#include <vice/presentation/system.hpp>
#include <vice/runtime/skinning.hpp>
#include <vice/world/snapshot_file.hpp>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
using namespace vice;
#define CHECK(c) do{if(!(c))throw std::runtime_error(std::string(__func__)+":"+std::to_string(__LINE__)+" " #c);}while(false)
world::PersistentId id(unsigned n){world::PersistentId::Bytes b{};b[0]=0xac;b[6]=0x40;b[8]=0x80;b[15]=static_cast<std::uint8_t>(n);return world::PersistentId{b};}
bool near(double a,double b){return std::abs(a-b)<1e-4;}
int main(){try{
    auto folder=std::filesystem::temp_directory_path()/("vice-vis-pose-test-"+world::PersistentId::random().to_string());
    CHECK(std::filesystem::create_directory(folder));struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code ec;std::filesystem::remove_all(p,ec);}}cleanup{folder};
    presentation::Rig rig;rig.id={id(10)};
    rig.nodes={{"mesh",-1,{}, {id(11)}},{"base",-1,{}},{"flex",1,{{0,1,0},{},1}},{"tip",2,{{0,1,0},{},1}},{"accessory",3,{{0,1,0},{},1},{id(12)}}};
    rig.clips={{"rest",1,{}}};presentation::Skin s;s.node=0;auto inverse=math::identity();inverse(1,3)=-2;s.joints={{3,inverse}};
    presentation::SkinWeights wt;wt.weights[0]=1;s.vertices.assign(3,wt);rig.skins={s};CHECK(presentation::valid(rig));
    {std::ofstream out(folder/"neutral.vrigc");out<<presentation::serialize_rig(rig);CHECK(out.good());}
    world::World w;world::RegionDesc region;region.id={1};region.simulation_island={1};region.origin={1e12,0,0};
    CHECK(w.register_region(region));for(unsigned n=10;n<=12;++n)CHECK(w.create_resource({id(n)}));
    for(unsigned n=1;n<=6;++n){auto e=w.create_entity(id(n));CHECK(e&&w.set_spatial_state(*e,{{1e12,0,0},{1}}));}
    const auto e=[&](unsigned n){return *w.find(id(n));};
    for(unsigned n=1;n<=2;++n){world::AnimationPlayer player;player.rig={id(10)};player.playing=false;CHECK(w.set_animation(e(n),player));
        CHECK(w.set_rig_part(e(n+2),{id(n),0})&&w.set_resource_reference(e(n+2),{world::ResourceRole::render_mesh,{id(11)}}));
        CHECK(w.set_rig_part(e(n+4),{id(n),4})&&w.set_resource_reference(e(n+4),{world::ResourceRole::render_mesh,{id(12)}}));}
    presentation::System service;CHECK(service.reset(w,folder));
    runtime::RuntimeSkinningCache cache;CHECK(cache.reset(folder));
    runtime::CookedMeshCatalog catalog;
    for(unsigned n=11;n<=12;++n){render::MeshAsset mesh;mesh.version=2;mesh.stable_id=id(n).bytes();mesh.source_fingerprint=n;
        mesh.vertices.resize(3);mesh.vertices[1].position[1]=1;mesh.vertices[2].position[0]=1;mesh.indices={0,1,2};
        CHECK(catalog.upsert_runtime_record({{id(n)}, {},mesh,true}));}
    auto instances=[&](){std::vector<runtime::RenderMeshInstance> a;for(unsigned n=3;n<=6;++n)a.push_back({id(n),{id(n<5?11:12)},{},*w.spatial_state(e(n)),w.authored_transform(e(n)).value_or(world::AuthoredTransform{})});return a;};
    auto before=world::encode_world_snapshot(w.snapshot());CHECK(before);
    auto first=instances();CHECK(cache.apply(w,catalog,first)&&cache.info().evaluated_vertices==6);
    const auto unaffected_fingerprint=cache.find(first[1].mesh)->asset->source_fingerprint;
    const std::array delta={world::LocalVisualRotationOffset{2,{0,0,.5F,.8660254F}}};
    w.begin_visual_rotation_epoch();CHECK(service.set_visual_rotations(id(1),delta));
    auto next=instances();CHECK(cache.apply(w,catalog,next)&&cache.info().evaluated_vertices==3);
    const auto read=service.visual_node_pose(id(1),4),base=service.node_pose(id(1),4,true);CHECK(read&&base);
    CHECK(near(read->translation.x,-1.7320508)&&near(base->translation.x,0)&&near(read->rotation.z,.5F));
    CHECK(near(next[2].spatial.global_position.x-1e12,read->translation.x)&&near(next[2].spatial.global_position.y,read->translation.y)&&near(next[2].authored.rotation.z,read->rotation.z));
    CHECK(near(next[3].spatial.global_position.x-1e12,0)&&near(next[3].spatial.global_position.y,3));
    CHECK(near(cache.find(next[0].mesh)->asset->vertices[0].position[0],.8660254F));
    CHECK(cache.find(next[1].mesh)->asset->source_fingerprint==unaffected_fingerprint);
    CHECK(near(cache.find(next[0].mesh)->previous[0].position[0],0));
    auto after=world::encode_world_snapshot(w.snapshot());CHECK(after&&after.bytes==before.bytes);
    w.begin_visual_rotation_epoch();CHECK(service.set_visual_rotations(id(1),delta));
    next=instances();CHECK(cache.apply(w,catalog,next)&&cache.info().evaluated_vertices==0);
    w.begin_visual_rotation_epoch();next=instances();CHECK(cache.apply(w,catalog,next)&&cache.info().evaluated_vertices==3);
    CHECK(near(cache.find(next[0].mesh)->asset->vertices[0].position[0],0)&&near(next[2].spatial.global_position.x-1e12,0));
    CHECK(world::encode_world_snapshot(w.snapshot()).bytes==before.bytes);
    std::cout<<"Actual CPU renderer skin/rigid-instance common pose, local revision, unaffected instance and snapshot isolation passed.\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
