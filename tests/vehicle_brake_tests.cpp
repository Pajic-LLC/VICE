#include <vice/world/world.hpp>
#include <vice/world/snapshot_file.hpp>
#include <vice/tools/world_cooker.hpp>
#include <vice/rigid_body/authored_simulation.hpp>
#include <vice/jobs/jobs.hpp>
#include <vice/runtime/standard_gameplay_controls.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
namespace {
using namespace vice;
int failures=0;
void require(bool ok,const char* m){if(!ok){std::cerr<<"FAIL "<<m<<'\n';++failures;}else std::cout<<"ok   "<<m<<'\n';}
world::PersistentId id(unsigned n){char t[37];std::snprintf(t,sizeof(t),"a1000000-0000-4000-8000-%012x",n);return *world::PersistentId::parse(t);}
constexpr float mass_2050_density=2050.F/(8.F*0.85F*0.25F*1.8F);
world::World load(float friction=1,float density=mass_2050_density,world::Vehicle v={}) {
    world::World w;static_cast<void>(w.register_region({.id={1},.simulation_island={10},.origin={1e12,50,0},.fidelity=world::RegionFidelity::full}));
    w.set_material({id(100),"Road",1000,friction,0,{}});
    const auto floor=*w.create_entity(id(1));w.set_spatial_state(floor,{{1e12,49.5,0},{1}});
    world::RigidBox b;b.motion=world::RigidMotion::static_body;b.half_extents={400,0.5F,400};
    w.set_rigid_box(floor,b);w.set_entity_material(floor,id(100));
    const auto car=*w.create_entity(id(2));w.set_spatial_state(car,{{1e12,50.8,0},{1}});
    b={};b.half_extents={0.85F,0.25F,1.8F};b.friction=0;b.continuous=true;
    w.set_material({id(101),"Chassis",density,0,0,{}});
    w.set_rigid_box(car,b);w.set_entity_material(car,id(101));
    if(!w.set_vehicle(car,v)){std::cerr<<"vehicle rejected\n";std::exit(2);}
    return w;
}
struct Stop {float decel_g=0,distance=0;float front=0,rear=0;float min_front_long=0;};
// Accelerate to ~30 m/s then brake fully; measure mean decel from 25 to 5 m/s.
Stop brake_run(jobs::Scheduler& jobs,world::Vehicle v,float friction=1,float pedal=1,float density=mass_2050_density,bool tires=false) {
    auto w=load(friction,density,v);rigid_body::AuthoredSimulation sim;sim.reset(w,jobs);
    for(int i=0;i<180;++i)sim.step();
    rigid_body::TireControl tc{0.5F,0.6F,0.8F,0,100,0};
    static_cast<void>(sim.control_vehicle(id(2),1,0,0,tires?&tc:nullptr));
    for(int i=0;i<3000 && sim.vehicle(id(2))->forward_speed<30;++i)sim.step();
    static_cast<void>(sim.control_vehicle(id(2),0,0,pedal,tires?&tc:nullptr));
    const double dt=1.0/120.0;
    float start_speed=0,end_speed=0;int ticks=0;bool started=false;
    const auto p0=w.spatial_state(*w.find(id(2)))->global_position;
    Stop s;float front=0,rear=0;int n=0;
    for(int i=0;i<1200;++i){
        sim.step();
        const auto o=*sim.vehicle(id(2));
        if(!started && o.forward_speed<=25){started=true;start_speed=o.forward_speed;}
        if(started && o.forward_speed>5){++ticks;end_speed=o.forward_speed;
            front+=-(o.wheels[0].longitudinal_force+o.wheels[1].longitudinal_force);
            rear+=-(o.wheels[2].longitudinal_force+o.wheels[3].longitudinal_force);++n;}
        if(started && o.forward_speed<=5)break;
        if(o.forward_speed<0.2F)break;
    }
    if(ticks>0){s.decel_g=(start_speed-end_speed)/(static_cast<float>(ticks)*static_cast<float>(dt))/9.81F;s.front=front/static_cast<float>(n);s.rear=rear/static_cast<float>(n);}
    const auto p1=w.spatial_state(*w.find(id(2)))->global_position;
    s.distance=float(std::hypot(p1.x-p0.x,p1.z-p0.z));
    return s;
}
}
int main(){
    jobs::Scheduler jobs{jobs::SchedulerConfig{.worker_count=1}};
    // mass check
    {
        auto w=load();rigid_body::AuthoredSimulation sim;sim.reset(w,jobs);
        for(int i=0;i<120;++i)sim.step();
        const auto o=*sim.vehicle(id(2));float wheel_load=0;for(auto& x:o.wheels)wheel_load+=x.normal_force;
        std::cout<<"static wheel load sum "<<wheel_load<<" N (2050 kg -> "<<2050*9.81F<<" N)\n";
    }
    auto def=brake_run(jobs,{});
    std::cout<<"default 2050kg full brake: "<<def.decel_g<<" g, front "<<def.front<<" N rear "<<def.rear<<" N\n";
    require(def.decel_g>=1.0F&&def.decel_g<=1.1F,"2050 kg default full brake decelerates at 1.0-1.1 g");
    const float split=def.front/(def.front+def.rear);
    std::cout<<"front share "<<split<<"\n";
    require(split>0.55F&&split<0.8F,"front-biased split near authored 0.65");
    world::Vehicle even;even.brakes.front_bias=.5F;even.brakes.distribute_by_load=0;
    auto e=brake_run(jobs,even);
    std::cout<<"even bias, no redistribution: front share "<<e.front/(e.front+e.rear)<<" decel "<<e.decel_g<<"\n";
    world::Vehicle fb;fb.brakes.front_bias=.8F;fb.brakes.distribute_by_load=0;
    auto f=brake_run(jobs,fb);
    std::cout<<"0.8 bias, no redistribution: front share "<<f.front/(f.front+f.rear)<<" decel "<<f.decel_g<<"\n";
    require(std::abs(f.front/(f.front+f.rear)-.8F)<.06F,"authored 0.8 front bias splits 80/20");
    world::Vehicle noabs;noabs.brakes.abs=0;
    auto na=brake_run(jobs,noabs);
    std::cout<<"ABS off: "<<na.decel_g<<" g\n";
    require(na.decel_g<def.decel_g-.05F,"without ABS locked wheels slide below peak grip");
    world::Vehicle legacy;legacy.brakes.mode=world::BrakeMode::legacy;
    auto lg=brake_run(jobs,legacy);
    std::cout<<"legacy mode: "<<lg.decel_g<<" g\n";
    // light pedal
    auto light=brake_run(jobs,{},1,.15F);
    std::cout<<"15% pedal: "<<light.decel_g<<" g front share "<<light.front/(light.front+light.rear)<<"\n";
    // low grip
    auto wet=brake_run(jobs,{},.5F);
    std::cout<<"grip 0.5 full brake: "<<wet.decel_g<<" g\n";
    require(wet.decel_g<.62F&&wet.decel_g>.4F,"ABS respects lower surface grip");
    // fixed force honored
    world::Vehicle fixed;fixed.brake_force=6000;
    auto fx=brake_run(jobs,fixed);
    std::cout<<"authored 6000 N fixed: "<<fx.decel_g<<" g\n";
    require(fx.decel_g<.4F,"explicit non-default brake_force stays fixed");
    // physical torque
    world::Vehicle pt;pt.brakes.mode=world::BrakeMode::physical_torque;
    auto p=brake_run(jobs,pt);
    std::cout<<"physical torque defaults: "<<p.decel_g<<" g front share "<<p.front/(p.front+p.rear)<<"\n";
    // tire path
    auto tp=brake_run(jobs,{},1,1,mass_2050_density,true);
    std::cout<<"drive_tires path: "<<tp.decel_g<<" g front share "<<tp.front/(tp.front+tp.rear)<<"\n";
    // heavier / lighter mass
    for(float m:{1200.F,2400.F}){auto r=brake_run(jobs,{},1,1,m/(8.F*.85F*.25F*1.8F));std::cout<<"mass "<<m<<" default full brake "<<r.decel_g<<" g\n";}

    // authored mass overrides density
    {
        world::Vehicle m;m.mass_kg=2050;
        auto w=load(1,1000,m);
        const auto surface=*w.material_surface(*w.find(id(2)));
        std::cout<<"authored mass surface "<<surface.mass<<" density "<<surface.density<<"\n";
        require(surface.mass==2050.0,"authored mass 2050 kg is reported exactly");
        rigid_body::AuthoredSimulation mass_sim;mass_sim.reset(w,jobs);
        const auto body=mass_sim.body(id(2));
        std::cout<<"physics body mass "<<(body?body->mass:-1)<<"\n";
        require(body && body->mass==2050.F,"authored mass 2050 kg is used exactly by the physics body");
        auto dw=load(1,1000);rigid_body::AuthoredSimulation ds;ds.reset(dw,jobs);
        const auto db=ds.body(id(2));std::cout<<"density 1000 body mass "<<(db?db->mass:-1)<<"\n";
        rigid_body::AuthoredSimulation sim;sim.reset(w,jobs);
        for(int i=0;i<120;++i)sim.step();
        const auto o=*sim.vehicle(id(2));float wheel_load=0;for(auto& x:o.wheels)wheel_load+=x.normal_force;
        std::cout<<"authored 2050 mass static load "<<wheel_load<<"\n";
        auto r=brake_run(jobs,m,1,1,1000);
        std::cout<<"authored 2050 kg on density 1000 full brake "<<r.decel_g<<" g\n";
        require(r.decel_g>=1.0F&&r.decel_g<=1.1F,"authored 2050 kg mass derives 1.0-1.1 g braking");
        const auto src=tools::world_cooker::serialize_source_manifest(w.snapshot());
        const auto parsed=tools::world_cooker::parse_source_manifest(src);
        require(parsed.snapshot && parsed.snapshot->entities.back().vehicle->mass_kg==2050,"source round trip keeps authored mass");
        const auto bytes=world::encode_world_snapshot(w.snapshot());
        const auto dec=world::decode_world_snapshot(bytes.bytes);
        require(dec.snapshot && dec.snapshot->entities.back().vehicle->mass_kg==2050,"binary round trip keeps authored mass");
        std::uint32_t version=0;for(int i=0;i<4;++i)version|=std::uint32_t(std::to_integer<unsigned char>(bytes.bytes[static_cast<std::size_t>(8+i)]))<<(8*i);
        require(version==29,"authored mass writes format 29");
        world::Vehicle bad;bad.mass_kg=-1;auto bw=load();require(!bw.set_vehicle(*bw.find(id(2)),bad),"negative mass rejected");
        auto sw=load(1,1000);rigid_body::AuthoredSimulation ss;ss.reset(sw,jobs);
        require(ss.set_vehicle_mass(id(2),2050)==rigid_body::VehicleControlResult::applied&&sw.vehicle(*sw.find(id(2)))->mass_kg==2050,"set_vehicle_mass stores mass");
        require(ss.body(id(2)) && ss.body(id(2))->mass==2050.F,"set_vehicle_mass updates the live physics body");
        world::VehicleBrakes sb;sb.front_bias=.6F;
        require(ss.set_vehicle_brakes(id(2),sb,12000)==rigid_body::VehicleControlResult::applied,"brake write after mass");
        require(sw.vehicle(*sw.find(id(2)))->mass_kg==2050 && ss.body(id(2))->mass==2050.F,"omitting mass in a brake write keeps the authored mass");
        require(ss.set_vehicle_mass(id(2),-5)==rigid_body::VehicleControlResult::invalid_argument && sw.vehicle(*sw.find(id(2)))->mass_kg==2050,"invalid mass rejected and unchanged");
        require(ss.set_vehicle_mass(id(2),0)==rigid_body::VehicleControlResult::applied && ss.body(id(2))->mass==3060.F,"zero mass returns the live body to density-derived mass");
        std::cout<<world::serialize_vehicle(m)<<'\n';
    }
    // serialization round trips
    {
        world::Vehicle v;v.brakes.front_bias=.7F;v.brakes.mode=world::BrakeMode::physical_torque;
        auto w=load(1,mass_2050_density,v);
        const auto src=tools::world_cooker::serialize_source_manifest(w.snapshot());
        const auto parsed=tools::world_cooker::parse_source_manifest(src);
        require(parsed.snapshot && parsed.snapshot->entities.back().vehicle==w.vehicle(*w.find(id(2))),"source round trip keeps brake profile");
        require(parsed.snapshot && tools::world_cooker::serialize_source_manifest(*parsed.snapshot)==src,"source canonical");
        const auto bytes=world::encode_world_snapshot(w.snapshot());
        const auto dec=world::decode_world_snapshot(bytes.bytes);
        require(dec.snapshot && dec.snapshot->entities.back().vehicle==w.vehicle(*w.find(id(2))),"binary v28 round trip keeps brake profile");
        std::uint32_t version=0;for(int i=0;i<4;++i)version|=std::uint32_t(std::to_integer<unsigned char>(bytes.bytes[static_cast<std::size_t>(8+i)]))<<(8*i);
        require(version==28,"custom brakes write format 28");
        auto d=load();const auto db=world::encode_world_snapshot(d.snapshot());
        version=0;for(int i=0;i<4;++i)version|=std::uint32_t(std::to_integer<unsigned char>(db.bytes[static_cast<std::size_t>(8+i)]))<<(8*i);
        require(version==27,"default brakes keep format 27 bytes");
        const auto dd=world::decode_world_snapshot(db.bytes);require(dd.snapshot && dd.snapshot->entities.back().vehicle->brakes==world::VehicleBrakes{},"v27 loads default brakes");
        world::Vehicle bad;bad.brakes.front_bias=1.5F;auto bw=load();require(!bw.set_vehicle(*bw.find(id(2)),bad),"invalid bias rejected");
        std::cout<<world::serialize_vehicle(v)<<'\n';
    }
    // runtime setter
    {
        auto w=load();rigid_body::AuthoredSimulation sim;sim.reset(w,jobs);
        world::VehicleBrakes b;b.front_bias=.55F;
        require(sim.set_vehicle_brakes(id(2),b,12000)==rigid_body::VehicleControlResult::applied&&w.vehicle(*w.find(id(2)))->brakes.front_bias==.55F,"set_vehicle_brakes applies");
        b.front_bias=3;require(sim.set_vehicle_brakes(id(2),b,12000)==rigid_body::VehicleControlResult::invalid_argument,"set_vehicle_brakes validates");
    }
    // tap response through Handling (from #608)
    {
        using namespace vice::runtime::module::gameplay;
        Handling h;Command c{};
        for(int i=0;i<6;++i)c=h.update(1.F/120,20,0,1,0,false);
        std::cout<<"50 ms full tap brake command "<<c.brake<<"\n";
        require(c.brake>.95F,"50 ms tap reaches full brake");
        Handling h2;Command c2{};
        for(int i=0;i<12;++i)c2=h2.update(1.F/120,20,0,1,0,false);
        std::cout<<"100 ms full tap brake command "<<c2.brake<<'\n';
        require(c2.brake>.99F,"100 ms tap reaches full brake");
    }
    std::cout<<(failures?"FAILURES ":"ALL PASSED ")<<failures<<'\n';
    return failures?1:0;
}
