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
    rig.clips={{"rest",1,{}},{"return",1,{{4,presentation::Path::translation,presentation::Interpolation::linear,
        {{0,{0,3,0,0}},{1,{0,3,0,0}}}}}}};presentation::Skin skin;skin.node=0;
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
    CK(!w.articulated_render_hold(root));
    std::vector<presentation::Pose> unobserved;
    CK(!presentation::sample_world_render_pose(w,root,rig,*w.animation(root),unobserved));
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

    std::vector<presentation::Pose> before, held;
    CK(presentation::sample_world_render_pose(w,root,rig,p,before));
    CK(w.transition_articulated_pose(root,1,world::ArticulatedPosePhase::return_verification));
    const auto hold=w.articulated_render_hold(root);
    CK(hold && hold->activation==1 && hold->solver_tick==12 && hold->nodes.size()==2);
    CK(w.articulated_pose(root)->nodes.empty() && !w.articulated_render_hold(e(2)));
    CK(!presentation::sample_world_visual_pose(w,root,rig,p,output));
    CK(presentation::sample_world_render_pose(w,root,rig,p,held) && held.size()==before.size());
    for(std::size_t k=0;k<held.size();++k) {
        CK(near(before[k].translation.x,held[k].translation.x)&&near(before[k].translation.y,held[k].translation.y));
    }
#if defined(VICE_ARTICULATED_FULL_RUNTIME_TEST)
    rendered=instances();CK(full.apply(w,catalog,rendered)&&rendered.size()==4);
    CK(near(full.find(rendered[0].mesh)->asset->vertices[0].position[0],2.35));
    CK(near(full.find(rendered[1].mesh)->asset->vertices[0].position[0],0));
#endif

    CK(!w.release_articulated_pose(root,1)&&!presentation::sample_world_pose(w,root,rig,0,0,output)&&!world::encode_world_snapshot(w.snapshot()));
    c=*w.character(root);
    const auto from=*w.spatial_state(root);
    auto relocated=from; relocated.global_position.x+=4.;
    p.clip=1; // distinctly different rigid accessory, but the held base must stay the published frame
    CK(w.stage_articulated_return(root,1,relocated,c,p)&&w.articulated_owned(root));
    CK(!w.articulated_pose(root)->return_presentation_ready && w.articulated_pose(root)->nodes.empty());
    CK(!presentation::sample_world_pose(w,root,rig,p,output));
    CK(presentation::sample_world_render_pose(w,root,rig,p,held));
    for(std::size_t k=0;k<held.size();++k) {
        CK(near(before[k].translation.x,held[k].translation.x+4.)&&near(before[k].translation.y,held[k].translation.y));
    }
    auto wrong_rig=p; wrong_rig.rig={id(11)};CK(!presentation::sample_world_render_pose(w,root,rig,wrong_rig,held));
#if defined(VICE_ARTICULATED_FULL_RUNTIME_TEST)
    rendered=instances();CK(full.apply(w,catalog,rendered)&&rendered.size()==4);
    CK(near(full.find(rendered[0].mesh)->asset->vertices[0].position[0]+4.,2.35));
    CK(std::abs(rendered[2].spatial.global_position.x-from.global_position.x-before[4].translation.x)<.0002);
#endif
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
    CK(!w.articulated_render_hold(root));
    frame();CK(cache.info().evaluated_vertices==3&&near(a.asset->vertices[0].position[0],0)&&near(a.previous[0].position[0],0));
    CK(!w.reserve_articulated_pose(root,1,node_ids)); // stale activation
    CK(w.reserve_articulated_pose(root,2,node_ids)&&w.transition_articulated_pose(root,2,world::ArticulatedPosePhase::quarantined));
    CK(!w.articulated_render_hold(root)&&!presentation::sample_world_render_pose(w,root,rig,p,output));
    CK(!w.transition_articulated_pose(root,2,world::ArticulatedPosePhase::return_verification)&&!w.release_articulated_pose(root,2));
    // Nonidentity root: render held world positions remain identical in all axes
    // before and after relocation. Neither caller nor lease may change its rotation.
    const auto second=e(2);
    world::AuthoredTransform turned{};turned.rotation={0,.70710678F,0,.70710678F};
    CK(w.set_authored_transform(second,turned)&&w.reserve_articulated_pose(second,3,node_ids));
    CK(!w.set_authored_transform(second,{}));
    CK(w.publish_articulated_pose(second,3,1,nodes));
    const auto q=*w.animation(second);CK(presentation::sample_world_render_pose(w,second,rig,q,before));
    const auto sf=*w.spatial_state(second);auto st=sf;
    st.global_position.x+=2.;st.global_position.y+=.3;st.global_position.z-=4.;
    CK(w.transition_articulated_pose(second,3,world::ArticulatedPosePhase::return_verification));
    CK(!w.set_authored_transform(second,{}));
    CK(w.stage_articulated_return(second,3,st,*w.character(second),q));
    CK(presentation::sample_world_render_pose(w,second,rig,q,held)&&held.size()==before.size());
    presentation::Pose turn{{},{0,.70710678F,0,.70710678F},1};
    for(std::size_t k=0;k<held.size();++k){
        const auto a0=presentation::compose(turn,before[k]).translation;
        const auto a1=presentation::compose(turn,held[k]).translation;
        CK(near(a0.x,a1.x+2.) && near(a0.y,a1.y+.3) && near(a0.z,a1.z-4.));
    }
    CK(w.transition_articulated_pose(second,3,world::ArticulatedPosePhase::quarantined));
    CK(!w.articulated_render_hold(second)&&!presentation::sample_world_render_pose(w,second,rig,q,held));
    // No prior solver publication: verification alone must never produce a frame.
    const auto third=w.create_entity(id(7));CK(third);
    CK(w.set_spatial_state(*third,sf)&&w.set_character(*third,{})&&w.set_animation(*third,q));
    CK(w.reserve_articulated_pose(*third,4,node_ids));
    CK(w.transition_articulated_pose(*third,4,world::ArticulatedPosePhase::return_verification));
    CK(!w.articulated_render_hold(*third)&&!presentation::sample_world_render_pose(w,*third,rig,q,held));
    CK(!w.set_region_fidelity({1},world::RegionFidelity::reduced)&&!world::encode_world_snapshot(w.snapshot()));

    // A completed lease is the only source of an optional, render-only decaying
    // residual. Exercise active, default, stale, unobserved and cancelled paths.
    {
        const auto trial = [&](bool enable,auto check,bool change_facing=false) {
            world::World local;
            CK(local.restore(base_snapshot));
            const auto actor=*local.find(id(1)); const auto other=*local.find(id(2));
            const auto wp=*local.find(id(3)),rp=*local.find(id(5));
            auto sp=*local.spatial_state(actor); const auto original=sp;
            world::AuthoredTransform yaw{};yaw.rotation={0,.70710678F,0,.70710678F};
            CK(local.set_authored_transform(actor,yaw));
            CK(local.reserve_articulated_pose(actor,11,node_ids));
            CK(!local.arm_articulated_render_return(actor,11)); // reserved, no observed physics
            CK(local.publish_articulated_pose(actor,11,19,nodes));
            CK(!local.arm_articulated_render_return(other,11)&&!local.arm_articulated_render_return(actor,10));
            if(enable) CK(local.arm_articulated_render_return(actor,11));
            CK(local.transition_articulated_pose(actor,11,world::ArticulatedPosePhase::return_verification));
            CK(!local.arm_articulated_render_return(actor,11));
            auto p=*local.animation(actor);p.clip=1;p.playing=true;p.looping=false;p.rate=1.0F;
            std::vector<presentation::Pose> before_facing;
            CK(presentation::sample_world_render_pose(local,actor,rig,p,before_facing));
            sp.global_position.x+=.125;sp.global_position.z-=.25;
            std::optional<world::AuthoredRotation> final_yaw;
            if(change_facing){
                CK(!local.stage_articulated_return(actor,11,sp,*local.character(actor),p,world::AuthoredRotation{})); // 90 degrees from original
                CK(!local.stage_articulated_return(actor,11,sp,*local.character(actor),p,world::AuthoredRotation{.1F,0,0,.9949874F}));
                final_yaw=world::AuthoredRotation{0,std::sin(.72F),0,std::cos(.72F)};
            }
            CK(local.stage_articulated_return(actor,11,sp,*local.character(actor),p,final_yaw));
            if(change_facing)CK(!local.stage_articulated_return(actor,11,sp,*local.character(actor),p,yaw.rotation)); // immutable on successive staging
            std::array<world::ArticulatedReturnPart,2> handoff{{{wp,sp,{}},{rp,sp,{}}}};
            CK(!local.release_articulated_pose(actor,11)&&!local.articulated_render_return(actor));
            CK(local.publish_articulated_return_parts(actor,11,handoff));
            std::vector<presentation::Pose> last,target,display;
            CK(presentation::sample_world_render_pose(local,actor,rig,p,last));
            if(change_facing){
                auto rotate=[](math::Vec3 a,world::AuthoredRotation q){
                    const float c=1-2*q.y*q.y,s=2*q.y*q.w;
                    return math::Vec3{c*a.x+s*a.z,a.y,-s*a.x+c*a.z};};
                for(unsigned n=0;n<last.size();++n){
                    auto x=rotate(before_facing[n].translation,yaw.rotation),y=rotate(last[n].translation,*final_yaw);
                    CK(near(x.x,(sp.global_position.x-original.global_position.x)+y.x)&&near(x.y,y.y)&&near(x.z,(sp.global_position.z-original.global_position.z)+y.z));
                }
            }
            CK(local.release_articulated_pose(actor,11)&&local.articulated_solver_clear()&&world::encode_world_snapshot(local.snapshot()));
            CK(!local.articulated_render_hold(actor)&&!local.articulated_owned(actor)&&!local.articulated_pose(actor)&&!local.articulated_render_return(other));
            CK(presentation::sample_world_pose(local,actor,rig,p,target));
            CK(presentation::sample_world_render_pose(local,actor,rig,p,display));
            for (std::size_t n=0;n<display.size();++n) {
                const auto a=display[n].translation,b=(enable?last:target)[n].translation;
                CK(near(a.x,b.x)&&near(a.y,b.y)&&near(a.z,b.z));
            }
            CK(local.articulated_render_return(actor).has_value()==enable);
            check(local,actor,sp,p,last,target);
        };
        const auto noop=[](auto&&...){};
        trial(true,noop,true);trial(false,noop,true);
        trial(false,noop);
        trial(true,[&](auto& local,auto actor,auto,auto p,auto& last,auto& target){
            runtime::RuntimeSkinningCache hold_cache;CK(hold_cache.reset(folder));
            const auto draw=[&](){runtime::SkinningMeshView result;hold_cache.begin_frame();CK(hold_cache.evaluate(local,id(3),mesh,result));hold_cache.end_frame();const auto& pos=result.asset->vertices[0].position;return std::array{pos[0],pos[1],pos[2]};};
            const auto initial=draw();
            p.time=.1;CK(local.set_animation(actor,p));
            CK(near(local.articulated_render_return(actor)->fraction,.5));
            std::vector<presentation::Pose> render,expected,regular;
            CK(presentation::sample_world_visual_pose(local,actor,rig,p,regular));
            CK(presentation::sample_world_render_pose(local,actor,rig,p,render));
            CK(presentation::blend_rig_space_poses(rig,last,regular,.5F,expected));
            for (std::size_t n=0;n<render.size();++n) {
                const auto a=render[n].translation,b=expected[n].translation;
                CK(near(a.x,b.x)&&near(a.y,b.y)&&near(a.z,b.z));
            }
            const auto midpoint=draw();CK(initial!=midpoint);
            auto foreign=p;foreign.clip=0;
            CK(presentation::sample_world_render_pose(local,actor,rig,foreign,render));
            CK(presentation::sample_world_visual_pose(local,actor,rig,foreign,expected));
            CK(near(render[4].translation.y,expected[4].translation.y));
            auto alternate=p;alternate.time+=.007; // render request is not this playback clock
            CK(presentation::sample_world_render_pose(local,actor,rig,alternate,render));
            CK(presentation::sample_world_visual_pose(local,actor,rig,alternate,expected));
            for(std::size_t n=0;n<render.size();++n) {
                const auto a=render[n].translation,b=expected[n].translation;
                CK(near(a.x,b.x)&&near(a.y,b.y)&&near(a.z,b.z));
            }
            p.time=world::render_return_duration;CK(local.set_animation(actor,p)&&!local.articulated_render_return(actor));
            CK(presentation::sample_world_render_pose(local,actor,rig,p,render));
            CK(near(render[4].translation.y,target[4].translation.y));
            p.time=0;CK(local.set_animation(actor,p)&&!local.articulated_render_return(actor)); // no resurrection
        });
        trial(true,[&](auto& local,auto actor,auto sp,auto,auto&,auto&){
            sp.global_position.y+=1;CK(local.set_spatial_state(actor,sp));sp.global_position.y-=1;
            CK(local.set_spatial_state(actor,sp)&&!local.articulated_render_return(actor));});
        trial(true,[&](auto& local,auto actor,auto,auto p,auto&,auto&){
            p.clip=0;CK(local.set_animation(actor,p));p.clip=1;
            CK(local.set_animation(actor,p)&&!local.articulated_render_return(actor));});
        trial(true,[&](auto& local,auto actor,auto,auto,auto&,auto&){
            CK(local.reserve_articulated_pose(actor,12,node_ids)&&!local.articulated_render_return(actor));
            CK(local.transition_articulated_pose(actor,12,world::ArticulatedPosePhase::quarantined));
            CK(!local.articulated_render_return(actor));});
        trial(true,[&](auto& local,auto actor,auto,auto,auto&,auto&){
            auto snap=local.snapshot();CK(local.restore(snap));
            CK(!local.articulated_render_return(*local.find(id(1)))&&!local.articulated_render_return(actor));
        });
        trial(true,[&](auto& local,auto actor,auto,auto,auto&,auto&){
            CK(local.set_region_fidelity({1},world::RegionFidelity::reduced));
            CK(local.set_region_fidelity({1},world::RegionFidelity::full)&&!local.articulated_render_return(actor));
        });
    }
    std::cout<<"Actual World lease/serialization & CPU runtime skinning revision/history (typed synthetic solver samples, no native GPU) PASS\n";
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
