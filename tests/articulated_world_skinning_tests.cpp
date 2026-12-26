#include <vice/presentation/assets.hpp>
#include <vice/runtime/skinning.hpp>
#include <vice/world/snapshot_file.hpp>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace vice;
#define CK(x) do{if(!(x))throw std::runtime_error(std::string(__func__)+":"+std::to_string(__LINE__)+" "+#x);}while(false)
static world::PersistentId id(unsigned n){world::PersistentId::Bytes b{};b[0]=0xae;b[15]=static_cast<std::uint8_t>(n);return world::PersistentId{b};}
static bool near(double a,double b){return std::abs(a-b)<1e-4;}
int main(){try{
    const auto folder=std::filesystem::temp_directory_path()/("vice-articulation-typed-test-"+world::PersistentId::random().to_string());
    CK(std::filesystem::create_directory(folder));struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code ec;std::filesystem::remove_all(p,ec);}}cleanup{folder};
    presentation::Rig rig;rig.id={id(10)};
    rig.nodes={{"mesh",-1,{}, {id(11)}},{"base",-1,{}},{"axis_a",1,{{0,1,0},{},1}},{"axis_b",2,{{0,1,0},{},1}},{"accessory",3,{{0,1,0},{},1},{id(12)}}};
    rig.clips={{"rest",1,{}}};presentation::Skin skin;skin.node=0;
    auto first_inv=math::identity(),second_inv=math::identity();first_inv(1,3)=-1;second_inv(1,3)=-2;
    skin.joints={{2,first_inv},{3,second_inv}};
    presentation::SkinWeights wt;wt.weights[0]=1;wt.joints[0]=1;skin.vertices.assign(3,wt);rig.skins={skin};CK(presentation::valid(rig));
    {std::ofstream out(folder/"neutral.vrigc");out<<presentation::serialize_rig(rig);CK(out.good());}
    world::World w;world::RegionDesc region;region.id={1};region.simulation_island={1};region.origin={1e12,0,0};CK(w.register_region(region));
    region.id={2};region.simulation_island={2};region.origin={0,0,0};CK(w.register_region(region));
    for(unsigned n=10;n<=12;++n){CK(w.create_resource({id(n)}));}
    for(unsigned n=1;n<=6;++n){auto e=w.create_entity(id(n));CK(e&&w.set_spatial_state(*e,{{1e12+.25,0,0},{1}}));}
    const auto e=[&](unsigned n){return *w.find(id(n));};
    for(unsigned n=1;n<=2;++n){
        CK(w.set_character(e(n),{}));
        world::AnimationPlayer player;player.rig={id(10)};player.playing=false;CK(w.set_animation(e(n),player));
        CK(w.set_rig_part(e(n+2),{id(n),0})&&w.set_resource_reference(e(n+2),{world::ResourceRole::render_mesh,{id(11)}}));
        CK(w.set_rig_part(e(n+4),{id(n),4})&&w.set_resource_reference(e(n+4),{world::ResourceRole::render_mesh,{id(12)}}));
    }
    runtime::RuntimeSkinningCache cache;CK(cache.reset(folder));
    render::MeshAsset mesh;mesh.version=2;mesh.stable_id=id(11).bytes();mesh.source_fingerprint=11;
    mesh.vertices.resize(3);mesh.vertices[1].position[1]=1;mesh.vertices[2].position[0]=1;mesh.indices={0,1,2};
    auto base_snapshot=w.snapshot();CK(world::encode_world_snapshot(base_snapshot));
    runtime::SkinningMeshView a,b;
    auto frame=[&]{cache.begin_frame();CK(cache.evaluate(w,id(3),mesh,a));CK(cache.evaluate(w,id(4),mesh,b));cache.end_frame();};
    frame();CK(cache.info().evaluated_vertices==6);
    const auto unaffected=b.asset->source_fingerprint;const auto root=e(1);
    std::vector<presentation::Pose> base;CK(presentation::sample_world_pose(w,root,rig,0,0,base));
    const std::array<std::uint32_t,2> node_ids{2,3};
    CK(w.reserve_articulated_pose(root,1,node_ids)&&w.articulated_owned(root)&&!w.articulated_solver_clear());
    CK(!w.set_local_position(root,{.4F,0,0})&&!w.destroy_entity(root)&&!w.destroy_entity(e(3))&&!w.clear_character(root));
    CK(!w.set_region_fidelity({1},world::RegionFidelity::reduced)&&!w.handoff_spatial(root,{2}));
    CK(w.set_region_fidelity({2},world::RegionFidelity::reduced)); // other region unaffected
    CK(!w.restore(base_snapshot)&&!w.snapshot().articulated_solver_ownership_clear&&!world::encode_world_snapshot(w.snapshot()));
    auto c=*w.character(root);c.horizontal_velocity.x=1;CK(!w.set_character(root,c));
    auto p=*w.animation(root);p.time=.25;CK(!w.set_animation(root,p));p.time=0;
    std::array cosmetic={world::LocalVisualRotationOffset{2,{0,0,.5F,.8660254F}}};
    w.begin_visual_rotation_epoch();CK(!w.store_visual_rotations(root,cosmetic));
    auto output=base;CK(!presentation::sample_world_pose(w,root,rig,0,0,output)&&near(output[3].translation.y,base[3].translation.y));
    std::array nodes={world::ArticulatedNodePose{2,{.25F,.3F,0},{}},world::ArticulatedNodePose{3,{.5F,.6F,0},{0,0,.70710678F,.70710678F}}};
    auto wrong=nodes;wrong[1].node=2;CK(!w.publish_articulated_pose(root,1,11,wrong));
    CK(w.publish_articulated_pose(root,1,11,nodes));
    CK(!w.publish_articulated_pose(root,1,11,nodes)&&!w.publish_articulated_pose(root,1,13,nodes));
    CK(presentation::sample_world_visual_pose(w,root,rig,0,0,output));
    CK(near(output[3].translation.x,.25)&&near(output[4].translation.x,-.75)&&near(output[4].translation.y,.6));
    frame();CK(cache.info().evaluated_vertices==3&&b.asset->source_fingerprint==unaffected&&a.changed);
    CK(near(a.asset->vertices[0].position[0],2.25)); // actual weighted pose vs bind inverse
    CK(near(a.previous[0].position[0],a.asset->vertices[0].position[0])); // boundary history reset
    const auto physical_rev=w.articulated_pose_revision(root);
    frame();CK(cache.info().evaluated_vertices==0&&w.articulated_pose_revision(root)==physical_rev);
    nodes[1].domain_position.x+=.10F;CK(w.publish_articulated_pose(root,1,12,nodes));
    frame();CK(cache.info().evaluated_vertices==3&&near(a.asset->vertices[0].position[0],2.35)&&near(a.previous[0].position[0],2.25));
    CK(near(b.asset->vertices[0].position[0],0)&&b.asset->source_fingerprint==unaffected);
#if defined(VICE_ARTICULATED_FULL_RUNTIME_TEST)
    // Full runtime catalog path: weighted and rigid parts from the same
    // actual admitted pose, and unavailable leased actor excluded alone.
    runtime::RuntimeSkinningCache full;CK(full.reset(folder));
    runtime::CookedMeshCatalog catalog;
    render::MeshAsset accessory=mesh;accessory.stable_id=id(12).bytes();accessory.source_fingerprint=12;
    CK(catalog.upsert_runtime_record({{id(11)}, {},mesh,true}));
    CK(catalog.upsert_runtime_record({{id(12)}, {},accessory,true}));
    const auto instances=[&](){
        std::vector<runtime::RenderMeshInstance> result;
        for(unsigned n=3;n<=6;++n)result.push_back({id(n),{id(n<5?11:12)},{},*w.spatial_state(e(n)),w.authored_transform(e(n)).value_or(world::AuthoredTransform{})});
        return result;
    };
    auto rendered=instances();CK(full.apply(w,catalog,rendered)&&rendered.size()==4);
    CK(near(full.find(rendered[0].mesh)->asset->vertices[0].position[0],2.35));
    CK(presentation::sample_world_visual_pose(w,root,rig,0,0,output));
    CK(std::abs((rendered[2].spatial.global_position.x-(1e12+.25))-output[4].translation.x)<.0002&&
       near(rendered[2].spatial.global_position.y,output[4].translation.y));
#endif

    CK(w.transition_articulated_pose(root,1,world::ArticulatedPosePhase::return_verification));
#if defined(VICE_ARTICULATED_FULL_RUNTIME_TEST)
    rendered=instances();CK(full.apply(w,catalog,rendered)&&rendered.size()==2&&rendered[0].entity==id(4)&&rendered[1].entity==id(6));
#endif

    CK(!w.release_articulated_pose(root,1)&&!presentation::sample_world_pose(w,root,rig,0,0,output)&&!world::encode_world_snapshot(w.snapshot()));
    c=*w.character(root);
    CK(w.stage_articulated_return(root,1,*w.spatial_state(root),c,p)&&w.articulated_owned(root));
    CK(!w.release_articulated_pose(root,1)); // actual complete rig part handoff required
    std::vector<presentation::Pose> returned;
    CK(presentation::sample_pose(rig,p.clip,p.time,returned));
    const auto position=*w.spatial_state(root);
    const auto rigid=returned[4];
    std::array<world::ArticulatedReturnPart,2> parts{{{e(3),position,{}},
        {e(5),{{position.global_position.x+rigid.translation.x,position.global_position.y+rigid.translation.y,position.global_position.z+rigid.translation.z},position.region},
         {{rigid.rotation.x,rigid.rotation.y,rigid.rotation.z,rigid.rotation.w},{rigid.scale,rigid.scale,rigid.scale}}}}};
    CK(!w.publish_articulated_return_parts(root,1,std::span{parts.data(),1}));
    CK(w.publish_articulated_return_parts(root,1,parts));
    CK(w.release_articulated_pose(root,1)&&w.articulated_solver_clear()&&world::encode_world_snapshot(w.snapshot()));
    frame();CK(cache.info().evaluated_vertices==3&&near(a.asset->vertices[0].position[0],0)&&near(a.previous[0].position[0],0));
    CK(!w.reserve_articulated_pose(root,1,node_ids)); // stale activation
    CK(w.reserve_articulated_pose(root,2,node_ids)&&w.transition_articulated_pose(root,2,world::ArticulatedPosePhase::quarantined));
    CK(!w.transition_articulated_pose(root,2,world::ArticulatedPosePhase::return_verification)&&!w.release_articulated_pose(root,2));
    CK(!w.set_region_fidelity({1},world::RegionFidelity::reduced)&&!world::encode_world_snapshot(w.snapshot()));
    std::cout<<"Actual World lease/serialization & CPU runtime skinning revision/history (typed synthetic solver samples, no native GPU) PASS\n";
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
