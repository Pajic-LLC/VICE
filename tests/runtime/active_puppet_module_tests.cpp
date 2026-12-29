#include <vice/jobs/jobs.hpp>
#include "../active_balance_fixture.hpp"
#include <vice/presentation/system.hpp>
#include <vice/runtime/module_loader.hpp>
#include <vice/rigid_body/authored_simulation.hpp>
#include <fstream>
using namespace vice;
using namespace fixture;
#define CK(...) do{if(!(__VA_ARGS__))throw std::runtime_error(# __VA_ARGS__);}while(0)
namespace {
world::PersistentId id(unsigned n){world::PersistentId::Bytes b{};b[0]=0xaf;b[15]=static_cast<std::uint8_t>(n);return world::PersistentId{b};}
void actual(bool mismatch,const char* module_path=VICE_ACTIVE_PUPPET_TEST_DYLIB,bool alignment=false,bool contact=false){
    world::World w;world::RegionDesc r;r.id={1};r.simulation_island={9};r.origin={1e12,0,0};r.fidelity=world::RegionFidelity::full;
    CK(w.register_region(r)&&w.create_resource({id(10)})&&w.create_resource({id(11)}));
    const auto floor=w.create_entity(id(2)), root=w.create_entity(id(1)), part=w.create_entity(id(4));CK(floor&&root&&part);
    CK(w.set_spatial_state(*floor,{{1e12,-.3,0},{1}})&&w.set_spatial_state(*root,{{1e12,0,0},{1}})&&w.set_spatial_state(*part,{{1e12,0,0},{1}}));
    world::RigidBox box;box.motion=world::RigidMotion::static_body;box.half_extents={4,.3F,4};CK(w.set_rigid_box(*floor,box));
    world::Character ch;ch.height=1.2F;ch.radius=.22F;CK(w.set_character(*root,ch));
    world::AnimationPlayer p;p.rig={id(10)};p.playing=false;CK(w.set_animation(*root,p));
    CK(w.set_rig_part(*part,{id(1),2})&&w.set_resource_reference(*part,{world::ResourceRole::render_mesh,{id(11)}}));
    presentation::Rig rig;rig.id={id(10)};rig.nodes={{"lower",-1,{{0,.20F,0},{},1}},{"upper",0,{{0,.40F,0},{},1}},{"skin",-1,{}, {id(11)}}};
    rig.clips={{"neutral",1,{}},{"authored_return",1,{}}};
    if(alignment){
        rig.nodes[0].rest.translation.y=.85F;rig.nodes[1].rest.translation.y=.44F;
        const float angle=.36F;
        presentation::Track base;base.path=presentation::Path::translation;base.node=0;base.keys={{0,{0,.2F,0,0}}};
        presentation::Track tip;tip.path=presentation::Path::translation;tip.node=1;
        tip.keys={{0,{-.22F*std::sin(angle),.22F+.22F*std::cos(angle),0,0}}};
        presentation::Track rotation;rotation.path=presentation::Path::rotation;rotation.node=1;
        rotation.keys={{0,{0,0,std::sin(.5F*angle),std::cos(.5F*angle)}}};
        rig.clips[1].tracks={base,tip,rotation};
    }
    if(mismatch&&alignment)rig.clips[1].tracks[1].keys[0].value[0]=1.5F;
    if(mismatch&&!alignment){presentation::Track t;t.path=presentation::Path::translation;t.node=1;t.keys={{0,{1.5F,.40F,0,0}}};rig.clips[1].tracks.push_back(t);}
    presentation::Skin skin;skin.node=2;skin.joints={{0,math::identity()},{1,math::identity()}};
    presentation::SkinWeights weights;weights.weights[0]=1;weights.joints[0]=1;skin.vertices={weights};rig.skins={skin};
    if(contact){auto actor=w.create_entity(id(7));CK(actor&&w.set_spatial_state(*actor,{{1e12+2,0,0},{1}}));
        CK(w.set_character(*actor,ch)&&w.set_animation(*actor,p));}
    CK(presentation::valid(rig));const auto folder=std::filesystem::temp_directory_path()/("vice-puppet-"+world::PersistentId::random().to_string());
    CK(std::filesystem::create_directory(folder));struct Clean{std::filesystem::path x;~Clean(){std::error_code ec;std::filesystem::remove_all(x,ec);}} clean{folder};
    {std::ofstream out(folder/"two.vrigc");out<<presentation::serialize_rig(rig);CK(out.good());}
    presentation::System presentation;CK(presentation.reset(w,folder));jobs::Scheduler jobs{jobs::SchedulerConfig{.worker_count=1}};
    rigid_body::AuthoredSimulation sim;std::string why;CK(sim.reset(w,jobs,&why));for(unsigned i=0;i<45;++i)CK(sim.step(&why));
    auto loaded=runtime::load_game_module(module_path);CK(loaded);
    project::Manifest manifest;runtime::GameContext c{manifest,w};c.presentation=&presentation;c.physics=&sim;
    auto& m=*loaded.module;CK(m.on_start(c)&&sim.articulation_checkpoint_allowed());m.on_event(c,platform::Event{platform::WindowFocusChanged{.focused=true}});
    m.on_update(c,0);CK(!w.articulated_owned(*root));unsigned projected=0;bool acquired=false,measured=false,refused=false,done=false;
    for(unsigned i=0;i<720;++i){
        if(contact){
            if(i==1)m.on_event(c,platform::Event{platform::WindowFocusChanged{.focused=false}});
            if(i==3)m.on_event(c,platform::Event{platform::WindowFocusChanged{.focused=true}});
            if(i==0||i==6){auto e=*w.find(id(7));auto ap=*w.animation(e);ap.playing=true;ap.looping=false;ap.time=0;CK(w.set_animation(e,ap));}
        }
        m.on_update(c,1./120.);render::Color result{};m.on_frame(c,result);CK(result.red==1);
        if(result.green==1){done=true;break;}
        if(result.blue==1)refused=true;
        if(w.articulated_owned(*root)){acquired=true;CK(!sim.character(id(1))&&!sim.articulation_checkpoint_allowed());}
        CK(sim.step(&why)&&presentation.advance(1./120.,&why));
        if(contact){auto receipt=sim.clip_contact(id(7));
            if(i==0||i==6){CK(receipt&&receipt->actor==id(7)&&receipt->target==id(1)&&!receipt->solver_contact);++projected;}
            if(i>=1&&i<6)CK(!receipt);
        }
        auto pose=w.articulated_pose(*root);if(pose&&pose->nodes.size()==2&&pose->solver_tick)measured=true;
    }
    CK(acquired&&measured&&(!contact||projected==2));
    if(mismatch){CK(refused&&!done&&w.articulated_owned(*root)&&!sim.character(id(1)));}
    else{CK(done&&sim.character(id(1))&&!w.articulated_owned(*root)&&sim.articulation_checkpoint_allowed()&&w.animation(*root)->clip==1);
        if(!contact){CK(sim.reset(w,jobs,&why));m.on_update(c,1./120.);render::Color result{};m.on_frame(c,result);CK(result.red==1&&result.alpha==1);}}
    if(contact){
        const auto old=*w.find(id(7));CK(w.destroy_entity(old));
        const auto replacement=w.create_entity(id(7));CK(replacement&&*replacement!=old);
        CK(!sim.unbind_clip_contact(id(7),0,*replacement));
        auto extra=rigid_body::ClipContactProfile{};extra.rig=p.rig;extra.clip_name="neutral";extra.duration=1;
        extra.to_node=1;extra.end_tick=120;extra.fraction=.5F;extra.half_extent=.01F;extra.surface_clearance=.04F;extra.max_step=.2F;
        CK(w.set_spatial_state(*replacement,{{1e12+2,0,0},{1}})&&w.set_character(*replacement,ch)&&w.set_animation(*replacement,p));
        CK(!sim.bind_clip_contact(id(7),1,extra,presentation)); // new actor not registered in this simulation
        m.on_stop(c);
        CK(!sim.unbind_clip_contact(id(7),0,old)); // stale slot was genuinely removed by stop
        CK(sim.reset(w,jobs,&why)&&presentation.reset(w,folder));
        CK(sim.bind_clip_contact(id(7),0,extra,presentation));
        CK(!sim.unbind_clip_contact(id(7),0,old)&&sim.unbind_clip_contact(id(7),0,*replacement));
    }else
    m.on_stop(c);std::cout<<"native module + current pose / solver / presentation, mismatched="<<mismatch<<" acquired="<<acquired<<" measured="<<measured<<" recovered="<<done<<" refused="<<refused<<'\n';
}
}
int main(){try{CK(runtime::load_game_module(VICE_PRIOR_CABIN_DYLIB));actual(false);actual(true);actual(false,VICE_PHYSICAL_PUPPET_TEST_DYLIB);actual(true,VICE_PHYSICAL_PUPPET_TEST_DYLIB);actual(false,VICE_ALIGNMENT_PUPPET_TEST_DYLIB,true);actual(true,VICE_ALIGNMENT_PUPPET_TEST_DYLIB,true);
    actual(false,VICE_CLIPPED_PUPPET_TEST_DYLIB,true);actual(true,VICE_CLIPPED_PUPPET_TEST_DYLIB,true);actual(false,VICE_CONTACT_PUPPET_TEST_DYLIB,true,true);return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
