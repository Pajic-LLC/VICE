#include <vice/runtime/motor_drivetrain.hpp>
#include <vice/runtime/standard_gameplay_controls.hpp>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
using namespace vice::runtime::module;
namespace g=vice::runtime::module::gameplay;
namespace v=g::vehicles;
#define CHECK(x) do {if(!(x)){std::cerr<<#x<<" failed at "<<__LINE__<<'\n';std::exit(1);}}while(false)
static v::CouplingProfile tune(){
    v::CouplingProfile p{MotorTune{},30,.5F,4.F,.25F,.55F};
    v::WheelTorqueTune a{};
    a.curve={{{800,150},{2000,300},{3500,400},{5000,350},{6000,280}}};a.count=5;
    a.actuator_force_n=18000;a.efficiency=.88F;a.converter_peak_multiplier=1.25F;
    a.pedal_rise_per_second=8;a.pedal_fall_per_second=14;
    a.maximum_forward_mps=65;a.maximum_reverse_mps=9;p.torque=a;return p;
}
static VehicleSnapshot grounded(float speed=0){VehicleSnapshot a{};a.forward_speed=speed;for(auto& w:a.wheels)w.grounded=1;return a;}
static v::LinkedDrive tick(v::MotorDrivetrain& d,g::Handling& h,VehicleSnapshot snap,float gas,float back,bool rb,bool authority=true){
    const auto c=h.update(1.F/120.F,snap.forward_speed,gas,back,0,rb);
    return d.step(snap,{gas,back,rb},{c.throttle,c.brake,c.service_brake,h.transmission_pedal()},true,authority,1./120);
}
int main(){
    auto p=tune();CHECK(v::valid(p));auto bad=p;bad.torque->actuator_force_n=0;CHECK(!v::valid(bad));
    bad=p;bad.torque->curve[2].rpm=100;CHECK(!v::valid(bad));
    bad=p;bad.torque->curve[4].rpm=5500;CHECK(!v::valid(bad));
    bad=p;bad.torque->efficiency=1.1F;CHECK(!v::valid(bad));
    v::MotorDrivetrain d;g::Handling h;CHECK(d.configure(p));
    auto snap=grounded();
    CHECK(!d.step(snap,{1,0,false},{1,0,false},true,true,1./120).valid);
    CHECK(!d.step(snap,{.3F,0,false},{.3F,0,false,.8F},true,true,1./120).valid);
    auto off=d.step(snap,{},{0,0,false,0},false,true,1./120);CHECK(off.valid&&!off.force_authorized&&off.has_requested_force&&off.requested_force_n==0);
    for(unsigned i=0;i<240;++i){auto o=tick(d,h,snap,1,0,true);CHECK(o.valid&&o.neutral_rev&&o.throttle==0&&o.requested_force_n==0&&o.brake>=.88F);}
    const auto before=d.estimate().rpm;CHECK(before>5500);
    auto first=tick(d,h,snap,1,0,false);CHECK(first.launch_active&&first.rpm>=before-.1F&&first.requested_force_n>3000&&first.brake==0);
    float min_force=first.requested_force_n,at_end=0,after=0;
    for(unsigned i=1;i<65;++i){auto o=tick(d,h,snap,1,0,false);CHECK(o.valid&&o.has_requested_force&&o.requested_force_n>0);min_force=std::min(min_force,o.requested_force_n);
        if(i==29){at_end=o.requested_force_n;}
        if(i==30){after=o.requested_force_n;}}
    CHECK(at_end>0&&after/at_end>.8F&&min_force>2000); // no hidden legacy ramp post-release
    auto brake=tick(d,h,grounded(-1),1,0,false);CHECK(brake.throttle==0&&brake.requested_force_n==0&&brake.brake>0);
    for(unsigned i=0;i<60;++i){auto o=tick(d,h,grounded(5),1,1,false);CHECK(o.throttle==0&&o.requested_force_n==0);}
    v::MotorDrivetrain rolling;g::Handling rolling_h;CHECK(rolling.configure(p));
    for(unsigned i=0;i<100;++i)tick(rolling,rolling_h,grounded(8),1,0,false);
    const auto powered=tick(rolling,rolling_h,grounded(8),1,0,false);CHECK(powered.estimated_gear==1&&powered.requested_force_n>0);
    bool shifted=false,last_cut=false;float cut_force=0,restored=0;
    for(unsigned i=0;i<300;++i){const auto o=tick(rolling,rolling_h,grounded(26),1,0,false);CHECK(o.valid);
     if(o.estimated_gear>1){shifted=true;if(o.shift_cut){last_cut=true;cut_force=o.requested_force_n;}else if(last_cut){restored=o.requested_force_n;break;}}}
    CHECK(shifted&&last_cut&&restored>cut_force*3);
    auto manual=rolling.step(grounded(8),{},{0,0,false,0},true,false,1./120);
    CHECK(manual.valid&&!manual.force_authorized&&manual.requested_force_n==0&&manual.brake==0);
    // Verify force ratio and cap against the actual independent scalar equation.
    auto T=*p.torque;
    const auto f1=v::detail::actuator_force(T,3500,3500/3.6F,3.6F,3.4F,.34F,.5F,false,10);
    const auto f2=v::detail::actuator_force(T,3500,3500/2.2F,2.2F,3.4F,.34F,.5F,false,10);
    CHECK(std::abs(f1/f2-3.6F/2.2F)<.0001F);
    CHECK(std::abs(v::detail::actuator_force(T,3500,3500/3.6F,3.6F,3.4F,.34F,.5F,true,10)/f1-.16F)<.0001F);
    CHECK(v::detail::actuator_force(T,3500,1000,3.6F,3.4F,.34F,1,false,T.maximum_forward_mps)==0);
    // Legacy command remains unchanged; transmission output independent of
    // old fixed-force falloff and a valid opposing signed speed blocks it.
    g::Handling old;for(int i=0;i<100;++i)old.update(1.F/120,26,1,0,0,false);
    CHECK(old.transmission_pedal()>.99F&&old.update(1.F/120,26,1,0,0,false).throttle<.8F);
    CHECK(old.update(1.F/120,-1,1,0,0,false).service_brake&&old.transmission_pedal()==0);
    std::cout<<"PASS torque map/ratio/cut/cap, same held launch stays powered, actual service authority, independent legacy ramp, absent force, input validation, opposite pedal\n";
}
