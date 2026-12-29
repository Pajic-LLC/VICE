#include "active_balance_fixture.hpp"
#include <vice/rigid_body/authored_simulation.hpp>
#include <vice/jobs/jobs.hpp>
#include <vice/presentation/system.hpp>
#include <fstream>
using namespace fixture;
#define CK(x) check(static_cast<bool>(x),#x)
static world::PersistentId id(unsigned n){world::PersistentId::Bytes b{};b[0]=0xcd;b[15]=static_cast<std::uint8_t>(n);return world::PersistentId{b};}
int main(){try{
    world::World w;world::RegionDesc r;r.id={1};r.simulation_island={9};r.origin={1e12,0,0};r.fidelity=world::RegionFidelity::full;
    CK(w.register_region(r)&&w.create_resource({id(10)})&&w.create_resource({id(11)}));
    auto actor=w.create_entity(id(1)),floor=w.create_entity(id(2)),part=w.create_entity(id(3));CK(actor&&floor&&part);
    CK(w.set_spatial_state(*actor,{{1e12,0,0},{1}})&&w.set_spatial_state(*part,{{1e12,0,0},{1}})&&w.set_spatial_state(*floor,{{1e12,-.3,0},{1}}));
    world::RigidBox g;g.motion=world::RigidMotion::static_body;g.half_extents={4,.3F,4};CK(w.set_rigid_box(*floor,g));
    world::Character ch;ch.height=1.2F;ch.radius=.22F;CK(w.set_character(*actor,ch));
    world::AnimationPlayer idle;idle.rig={id(10)};idle.playing=false;CK(w.set_animation(*actor,idle));
    CK(w.set_rig_part(*part,{id(1),2})&&w.set_resource_reference(*part,{world::ResourceRole::render_mesh,{id(11)}}));
    presentation::Rig rig;rig.id=idle.rig;rig.nodes={{"a",-1,{{0,.85F,0},{},1}},{"b",0,{{0,.44F,0},{},1}},{"skin",-1,{},{id(11)}}};
    presentation::Track base;base.path=presentation::Path::translation;base.node=0;base.keys={{0,{0,.2F,0,0}}};
    const float theta=.36F;
    presentation::Track tip;tip.path=presentation::Path::translation;tip.node=1;tip.keys={{0,{-.22F*std::sin(theta),.22F+.22F*std::cos(theta),0,0}}};
    presentation::Track rot;rot.path=presentation::Path::rotation;rot.node=1;rot.keys={{0,{0,0,std::sin(theta/2),std::cos(theta/2)}}};
    rig.clips={{"airborne",1,{}},{"aligned",1,{base,tip,rot}}};
    presentation::Skin skin;skin.node=2;skin.joints={{0,math::identity()},{1,math::identity()}};
    presentation::SkinWeights vert;vert.weights[0]=1;vert.joints[0]=1;skin.vertices={vert};rig.skins={skin};CK(presentation::valid(rig));
    const auto folder=std::filesystem::temp_directory_path()/("vice-align-world-"+world::PersistentId::random().to_string());CK(std::filesystem::create_directory(folder));
    struct Clean{std::filesystem::path p;~Clean(){std::error_code ec;std::filesystem::remove_all(p,ec);}} clean{folder};
    {std::ofstream o(folder/"r.vrigc");o<<presentation::serialize_rig(rig);CK(o.good());}
    presentation::System shown;CK(shown.reset(w,folder));jobs::Scheduler jobs{jobs::SchedulerConfig{.worker_count=1}};
    AuthoredSimulation sim;std::string why;CK(sim.reset(w,jobs,&why));for(unsigned i=0;i<35;++i)CK(sim.step(&why));
    auto p=profile();p.links[0].twist_min=-.65F;p.links[0].twist_max=.65F;p.parts[0].body_to_node={};p.parts[1].body_to_node={};p.parts[0].authored_shape=BoxShapeDesc{{.34F,.2F,.30F}};
    p.quiet_ticks=18;p.active_balance=control();auto& motor=p.active_balance->links[0];
    motor.physical_spring=AngularDriveSpring{800,16};motor.neutral=motor.brace=motor.forward_response=motor.side_response={};
    p.active_balance->no_support_grace_ticks=2;
    CK(sim.begin_articulation(id(1),rig.id,p,shown,true)==rd::Result::applied);
    const world::GlobalPosition stand{1e12,0,0};auto clip=idle;clip.clip=1;clip.looping=false;clip.playing=true;
    rd::AlignPolicy policy;policy.max_ticks=360;policy.max_target_radians_per_tick=.032F;policy.torque_fraction=.8F;
    unsigned began=0;bool falling=false;std::uint64_t token=0;
    for(unsigned i=1;i<720;++i){
        CK(sim.step(&why)&&shown.advance(1./120.,&why));auto live=w.articulated_pose(*actor);
        CK(live&&live->nodes.size()==2&&live->solver_tick&&!sim.character(id(1)));token=live->activation;
        auto phase=sim.articulation_balance_phase(id(1));falling=falling||phase==rd::BalancePhase::fallen;
        if(!began&&falling&&phase==rd::BalancePhase::return_ready){
            CK(sim.recover_matching_articulation(id(1),stand,clip,shown)==rd::Result::peer_blocked);
            CK(!sim.articulation_alignment(id(1),token+1));
            CK(sim.start_matching_articulation_alignment(id(1),token+1,stand,clip,shown,policy)==rd::Result::invalid);
            auto start=sim.start_matching_articulation_alignment(id(1),token,stand,clip,shown,policy);
            std::cout<<"world start="<<int(start)<<" at "<<i<<std::endl;CK(start==rd::Result::applied);began=i;
            CK(sim.recover_articulation(id(1),stand,clip,shown,true)==rd::Result::peer_blocked);
            continue;
        }
        if(began){auto read=sim.articulation_alignment(id(1),token);CK(read);
            if(read->state==rd::AlignState::refused||read->state==rd::AlignState::expired)throw std::runtime_error("motor alignment refused before physical match");
            if(read->state==rd::AlignState::matched&&phase==rd::BalancePhase::return_ready){
                auto result=sim.recover_matching_articulation(id(1),stand,clip,shown);
                std::cout<<"world strict result="<<int(result)<<" after "<<i-began<<" ticks, max residual "<<read->error.position<<"m/"<<read->error.orientation<<"rad"<<std::endl;
                for(unsigned verification=0;result==rd::Result::unavailable&&verification<120;++verification){
                    CK(sim.articulation_phase(id(1))==articulated_host::Phase::return_verification&&!sim.articulation_checkpoint_allowed());
                    CK(sim.recover_matching_articulation(id(1),stand,idle,shown)==rd::Result::peer_blocked);
                    CK(sim.step(&why)&&shown.advance(1./120.,&why));result=sim.recover_matching_articulation(id(1),stand,clip,shown);
                }
                CK(result==rd::Result::applied&&sim.character(id(1))&&!w.articulated_owned(*actor)&&w.animation(*actor)->clip==1&&sim.articulation_checkpoint_allowed());
                CK(!sim.articulation_alignment(id(1),token));std::cout<<"Live graph gone, selected playback acknowledged, grounded capsule restored."<<std::endl;return 0;
            }
        }
    }
    throw std::runtime_error("missed actual fall/qualified match");
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
