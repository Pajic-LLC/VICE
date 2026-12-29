#include "active_balance_fixture.hpp"
#include <vice/rigid_body/authored_simulation.hpp>
#include <vice/jobs/jobs.hpp>
#include <vice/presentation/assets.hpp>
#include <vice/presentation/system.hpp>
#include <fstream>
#include <vice/world/snapshot_file.hpp>
using namespace fixture;
#define CK(x) check(static_cast<bool>(x),#x)
static world::PersistentId id(unsigned n){world::PersistentId::Bytes b{};b[0]=0xaf;b[15]=static_cast<std::uint8_t>(n);return world::PersistentId{b};}
static world::RegionDesc region(){
    world::RegionDesc r;r.id={1};r.simulation_island={9};r.origin={1e12,0,0};r.fidelity=world::RegionFidelity::full;return r;
}
static world::EntityId actor(world::World& w,unsigned n,double x){
    auto e=w.create_entity(id(n));CK(e);CK(w.set_spatial_state(*e,{{1e12+x,0,0},{1}}));
    world::Character ch;ch.height=1.2F;ch.radius=.22F;CK(w.set_character(*e,ch));
    world::AnimationPlayer animation;animation.rig={id(10)};animation.playing=false;CK(w.set_animation(*e,animation));return *e;
}
static presentation::Rig neutral_rig(){
    presentation::Rig rig;rig.id={id(10)};
    const auto p=profile();const auto sampled=poses();
    const auto a=rd::detail::compose(sampled[0],p.parts[0].body_to_node);
    const auto b=rd::detail::compose(sampled[1],p.parts[1].body_to_node);
    const math::Quat inverse{-a.orientation.x,-a.orientation.y,-a.orientation.z,a.orientation.w};
    const auto relative=rd::detail::rotate(inverse,b.position-a.position);
    rig.nodes={{"bench-axis-A",-1,{a.position,a.orientation,1}},{"bench-axis-B",0,{relative,{},1}},{"mesh",-1,{}, {id(11)}}};
    rig.clips={{"bench-rest",1,{}}};
    presentation::Skin skin;skin.node=2;skin.joints={{0,math::identity()},{1,math::identity()}};
    presentation::SkinWeights weight;weight.weights[0]=1;weight.joints[0]=1;skin.vertices={weight};rig.skins={skin};CK(presentation::valid(rig));return rig;
}
static void actual_host_lifecycle(bool active=false){
    world::World w;CK(w.register_region(region()));CK(w.create_resource({id(10)}));CK(w.create_resource({id(11)}));
    auto floor=w.create_entity(id(2));CK(floor);CK(w.set_spatial_state(*floor,{{1e12,-.30,0},{1}}));
    world::RigidBox box;box.motion=world::RigidMotion::static_body;box.half_extents={4,.30F,4};CK(w.set_rigid_box(*floor,box));
    auto root=actor(w,1,0);auto peer=actor(w,3,3);
    (void)peer;
    const auto rig=neutral_rig();
    auto part=w.create_entity(id(4));CK(part&&w.set_spatial_state(*part,{{1e12,0,0},{1}}));
    CK(w.set_rig_part(*part,{id(1),2})&&w.set_resource_reference(*part,{world::ResourceRole::render_mesh,{id(11)}}));
    const auto folder=std::filesystem::temp_directory_path()/("vice-articulated-authored-test-"+world::PersistentId::random().to_string());
    CK(std::filesystem::create_directory(folder));struct Clean{std::filesystem::path p;~Clean(){std::error_code ec;std::filesystem::remove_all(p,ec);}}clean{folder};
    {std::ofstream out(folder/"neutral.vrigc");out<<presentation::serialize_rig(rig);CK(out.good());}
    presentation::System presentation_system;CK(presentation_system.reset(w,folder));
    jobs::Scheduler jobs{jobs::SchedulerConfig{.worker_count=1}};
    AuthoredSimulation sim;std::string d;CK(sim.reset(w,jobs,&d));
    // Actual grounded neutral capsule readback before explicit host lease.
    for(unsigned i=0;i<36;++i){CK(sim.step(&d));}
    CK(sim.character(id(1))&&sim.character(id(1))->state.ground_state==CharacterGroundState::grounded);
    CK(sim.articulation_checkpoint_allowed());
    auto p=profile();p.quiet_ticks=24;if(active)p.active_balance=control();
    auto q=poses();
    std::vector<presentation::Pose> sampled;
    CK(presentation::sample_world_pose(w,root,rig,0,0,sampled));
    for(unsigned i=0;i<p.count;++i){
        const auto expected=rd::detail::compose(q[i],p.parts[i].body_to_node);
        CK(rd::detail::norm(sampled[i].translation-expected.position)<.00001F);
    }
    // Convert that exact local neutral authored sample to the *actual*
    // current domain-local capsule base before physical admission.
    const auto base=sim.character(id(1))->state.position;
    for(auto& pose:q)pose.position=rd::detail::add(pose.position,base);
    // Reject exact malformed authored catalog/scale BEFORE transfer of any
    // capsule, World owner, or ledger. Normal actor remains usable.
    auto wrong_nodes=p;wrong_nodes.rig_node_count=4;
    CK(sim.begin_articulation(id(1),rig.id,wrong_nodes,presentation_system,true)==rd::Result::invalid);
    auto nonexistent=p;nonexistent.parts[1].node=99;
    CK(sim.begin_articulation(id(1),rig.id,nonexistent,presentation_system,true)==rd::Result::invalid);
    CK(w.set_authored_transform(root,{{},{2,2,2}}));
    CK(sim.begin_articulation(id(1),rig.id,p,presentation_system,true)==rd::Result::invalid);
    CK(w.set_authored_transform(root,{}));
    CK(sim.articulation_checkpoint_allowed()&&w.articulated_solver_clear()&&sim.character(id(1))&&sim.step(&d));
    // Only the real bound PresentationSystem can supply current visual nodes
    // and exact actual catalog. A reviewed return clip stays static.
    CK(sim.begin_articulation(id(1),rig.id,p,presentation_system,true)==rd::Result::applied);
    CK(sim.articulation_phase(id(1))==articulated_host::Phase::physical&&w.articulated_owned(root));
    CK(!sim.articulation_checkpoint_allowed()&&!world::encode_world_snapshot(w.snapshot())&&!sim.character(id(1)));
    CK(sim.bridge().character_reserved(id(1))&&!sim.bridge().character_id(w,sim.coordinator(),root));
    CK(sim.control_character(id(1),{1,0,0})==CharacterControlResult::temporarily_owned);
    CK(sim.control_character(id(3),{},0)==CharacterControlResult::applied); // unrelated actor stays live
    CK(!sim.reset(w,jobs,&d));CK(!w.set_region_fidelity({1},world::RegionFidelity::reduced));
    bool moved=false,recovered=false,saw_active=false;double first_y=0;unsigned live_ticks=0;
    const auto playback=*w.animation(root);
    auto wrong_clip=playback;wrong_clip.clip=999;
    CK(sim.recover_articulation(id(1),{1e12,0,0},wrong_clip,presentation_system,true)==rd::Result::invalid);
    CK(sim.articulation_phase(id(1))==articulated_host::Phase::physical&&!sim.character(id(1)));
    world::GlobalPosition candidate{1e12,0,0};
    for(unsigned i=0;i<780;++i){
        CK(sim.step(&d));CK(presentation_system.advance(1./120.,&d));
        const auto balance=sim.articulation_balance_phase(id(1));
        if(active&&balance&&*balance!=rd::BalancePhase::inactive)saw_active=true;
        if(!active)CK(!balance);
        const auto view=w.articulated_pose(root);CK(view);
        if(view->phase==world::ArticulatedPosePhase::live){
            CK(view->nodes.size()==2&&view->solver_tick==sim.coordinator().step_index());
            const double y=view->nodes[0].domain_position.y;
            if(!live_ticks)first_y=y;
            ++live_ticks;moved=moved||std::abs(y-first_y)>.12;
            std::vector<presentation::Pose> pose;CK(presentation::sample_world_visual_pose(w,root,rig,0,0,pose));
            std::vector<math::Mat4> palette;CK(presentation::skin_palette(rig.skins[0],pose,palette));
            CK(std::isfinite(palette[1](1,3)));
            candidate={1e12+view->nodes[0].domain_position.x,0,view->nodes[0].domain_position.z};
        }
        if(i>15){
            const auto result=sim.recover_articulation(id(1),candidate,playback,presentation_system,true);
            if(result==rd::Result::applied){recovered=true;break;}
            CK(result==rd::Result::not_settled||result==rd::Result::unavailable||result==rd::Result::collision||result==rd::Result::no_support);
        }
    }
    CK(moved&&live_ticks>24&&recovered);
    CK(sim.articulation_phase(id(1))==articulated_host::Phase::unowned&&w.articulated_solver_clear()&&sim.articulation_checkpoint_allowed());
    const auto restored=sim.character(id(1));CK(restored&&restored->state.ground_state==CharacterGroundState::grounded);
    // The native recovery was held until the real presentation service
    // acknowledged the staged return rig part at the corrected World root.
    CK(w.spatial_state(*part)==w.spatial_state(root));
    CK(presentation_system.visual_node_pose(id(1),1));
    CK(!sim.bridge().character_reserved(id(1))&&sim.bridge().character_id(w,sim.coordinator(),root)==restored->id);
    CK(sim.control_character(id(1),{},0)==CharacterControlResult::applied&&world::encode_world_snapshot(w.snapshot()));
    CK(!active||saw_active);
    std::cout<<"Native Jolt AuthoredSimulation actual solver→World pose→CPU skin palette→explicit grounded capsule return PASS (neutral fixture)\n";
}
static void actual_reserved_absent_native_id(){
    world::World w;CK(w.register_region(region()));CK(w.create_resource({id(10)}));
    auto a=actor(w,1,0);auto b=actor(w,3,2);
    auto domain=Domain::create({1},"reserved.capsule.fixture",DomainConfig{.worker_threads=1});CK(domain);
    simulation::Coordinator coordinator{1./120.};CK(coordinator.register_domain(*domain));
    WorldBridge bridge;CK(bridge.register_region(w,coordinator,{1},*domain));
    auto c=capsule();c.id={7};CK(bridge.create_character(w,coordinator,a,c));
    const std::array<std::uint32_t,2> nodes{0,1};CK(w.reserve_articulated_pose(a,1,nodes));
    const auto original=bridge.reserve_character(w,coordinator,a);CK(original&&original->id==CharacterId{7});
    CK(domain->destroy_character(original->id)&&!domain->character_state(original->id)&&!bridge.character_id(w,coordinator,a));
    // Old available_character_id() would return absent ID 7 here.
    CK(bridge.create_character(w,coordinator,b,c));
    CK(bridge.character_id(w,coordinator,b)&&*bridge.character_id(w,coordinator,b)!=CharacterId{7});
    CK(!bridge.handoff_character(w,coordinator,a,{2})&&!bridge.unregister_region({1}));
    // Explicit terminal fixture unload, never claims a returned actor here.
    std::cout<<"Native WorldBridge absent reserved capsule ID cannot be stolen PASS\n";
}
int main(){try{actual_host_lifecycle();actual_host_lifecycle(true);actual_reserved_absent_native_id();return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
