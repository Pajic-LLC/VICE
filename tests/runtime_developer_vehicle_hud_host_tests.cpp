#include <vice/runtime/developer_hud_host.hpp>
#include <vice/runtime/module_loader.hpp>
#include <vice/platform/dynamic_library.hpp>
#include <vice/jobs/jobs.hpp>
#include <vice/rigid_body/authored_simulation.hpp>
#include <cstdlib>
#include <cstdio>
#include <iostream>
#include <cmath>
namespace {
using namespace vice;
using namespace vice::runtime;
using R=module::Result;
void check(bool v,const char* why){if(!v){std::cerr<<why<<'\n';std::exit(1);}}
world::PersistentId id(unsigned n){char text[37];std::snprintf(text,sizeof(text),"a2000000-0000-4000-8000-%012x",n);return *world::PersistentId::parse(text);}
}
int main(){
 using namespace vice;using namespace vice::runtime;
 world::World w;check(w.register_region({.id={1},.simulation_island={10},.origin={0,0,0},.fidelity=world::RegionFidelity::full}),"region");
 for(unsigned i=1;i<=4;i++)check(w.create_entity(id(i)).has_value(),"world identity");
 const auto floor=*w.find(id(1)),car=*w.find(id(2)),actor=*w.find(id(3)),other=*w.find(id(4));
 world::RigidBox b;b.motion=world::RigidMotion::static_body;b.half_extents={100,.5F,100};
 check(w.set_spatial_state(floor,{{0,-.5,0},{1}})&&w.set_rigid_box(floor,b),"physical floor");
 b={};b.half_extents={.85F,.25F,1.8F};b.friction=0;b.continuous=true;
 world::MaterialDefinition steel{id(100),"Chassis",400,0,0,{}};
 check(w.set_material(steel)&&w.set_spatial_state(car,{{0,.8,0},{1}})&&w.set_rigid_box(car,b)&&w.set_entity_material(car,steel.id)&&w.set_vehicle(car,{}),"actual vehicle");
 check(w.set_spatial_state(actor,{{0,.4,0},{1}})&&w.set_character(actor,{})&&w.set_character_attachment(actor,{id(2),{0,-.4F,0}}),"actual attached actor");
 check(w.set_spatial_state(other,{{6,0,0},{1}})&&w.set_character(other,{}),"unattached actor");
 jobs::Scheduler jobs{jobs::SchedulerConfig{.worker_count=1}};rigid_body::AuthoredSimulation physics;check(physics.reset(w,jobs),"native Jolt reset");
 for(unsigned i=0;i<120;i++)check(physics.step(),"native suspension settle");
 auto mod=load_game_module(VICE_DEVELOPER_HUD_FIXTURE);check(bool(mod),"compiled opt-in module load");
 std::string diagnostic;auto lib=platform::DynamicLibrary::load(VICE_DEVELOPER_HUD_FIXTURE,&diagnostic);check(bool(lib),"fixture probe load");
 using Set=void(*)(std::uint32_t) noexcept;using Probe=std::uint32_t(*)(std::uint32_t) noexcept;
 auto set=reinterpret_cast<Set>(lib->symbol("vice_developer_hud_fixture_mode",&diagnostic));auto probe=reinterpret_cast<Probe>(lib->symbol("vice_developer_hud_fixture_result",&diagnostic));check(set&&probe,"actual fixture probe symbols");
 project::Manifest manifest;OfflineFocus focus{SessionAuthority::offline_local};std::optional<module::DeveloperVehicleTelemetry> pending;
 GameContext context{.project=manifest,.world=w,.physics=&physics,.offline_focus=&focus,.developer_vehicle_hud=&pending};
 GameModuleLifecycle life{*mod.module,context};check(life.start()&&probe(0)==static_cast<std::uint32_t>(R::wrong_phase),"start phase not allowed");
 auto update=[&](unsigned mode){set(mode);check(w.advance_world_clock(1./120.),"world clock");life.update(1./120.);};
 check(physics.control_vehicle(id(2),.4F,.1F,.2F)==rigid_body::VehicleControlResult::applied,"actual applied vehicle inputs");
 update(1);check(probe(1)==static_cast<std::uint32_t>(R::success)&&pending&&pending->modeled_rpm==1750,"actual host accepts only attached current tick");check(physics.step(),"actual force step");
 const auto sample=read_developer_vehicle_hud(w,&physics,pending,true);const auto observed=physics.vehicle(id(2));check(sample&&observed&&sample->speed_mps&&*sample->speed_mps==observed->forward_speed&&sample->throttle==observed->state.throttle&&sample->steering==observed->state.steering&&sample->brake==observed->state.brake,"host independently samples actual post-step speed/controls");
 float sum=0;for(const auto& wheel:observed->wheels)sum+=wheel.longitudinal_force;check(sample->realized_force_n==sum&&sample->modeled_rpm==1750&&sample->modeled_gear==2&&sample->requested_force_n==1500,"modeled packet values distinct from actual wheel readback");
 render::Color color;life.frame(color);check(probe(2)==static_cast<std::uint32_t>(R::wrong_phase)&&pending,"frame cannot alter tick sample");
 check(w.advance_world_clock(1./120.)&&!read_developer_vehicle_hud(w,&physics,pending,true),"stale epoch rejected even without new update");
 for(unsigned mode=2;mode<=6;++mode){update(mode);check(probe(1)==static_cast<std::uint32_t>(R::invalid_argument)&&!pending,"stale tick, flags, attachment, carrier or nonfinite rejected");}
 update(7);auto only_actual=read_developer_vehicle_hud(w,&physics,pending,true);check(only_actual&&only_actual->speed_mps&&!only_actual->modeled_rpm&&!only_actual->modeled_gear&&!only_actual->requested_force_n,"unknown modeled fields remain absent");
 update(0);check(!pending,"per-update missing publication clears previous sample");
 update(1);check(pending.has_value(),"recovery after missing sample");focus.window_focused(false);life.event(platform::Event{platform::WindowFocusChanged{1,false}});check(!pending,"focus loss immediate mailbox clear");update(1);check(probe(1)==static_cast<std::uint32_t>(R::wrong_phase)&&!pending,"unfocused update cannot publish");
 focus.window_focused(true);life.event(platform::Event{platform::WindowFocusChanged{1,true}});update(1);check(pending.has_value(),"focused fresh sample");
 check(!read_developer_vehicle_hud(w,&physics,pending,false),"unfocused readback rejects sample");life.stop();check(!pending,"stop clears developer mailbox");
 auto retail=load_game_module(VICE_DEVELOPER_HUD_FIXTURE);check(bool(retail),"retail same opted-in module");GameModuleLifecycle retail_life{*retail.module,{manifest,w,&physics}};check(retail_life.start()&&probe(0)==static_cast<std::uint32_t>(R::unavailable),"retail no mailbox");retail_life.update(1./120.);check(probe(1)==static_cast<std::uint32_t>(R::unavailable),"retail callback unavailable without changing module prefix");
 std::cout<<"Actual opt-in module -> current typed World attachment -> native Jolt readback -> developer HUD PASS\n";
}
