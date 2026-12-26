#include <vice/runtime/motor_drivetrain.hpp>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
namespace g=vice::runtime::module::gameplay::vehicles;
namespace sdk=vice::runtime::module;
void ck(bool b,const char*why){if(!b){std::cerr<<why<<'\n';std::exit(1);}}
g::CouplingProfile profile(){g::CouplingProfile p{};p.motor={};p.motor.induction_start=1100;p.motor.induction_full=2800;p.launch_ticks=30;p.neutral_rev_speed=.5F;p.launch_max_speed=4;p.launch_min_pedal=.25F;p.launch_min_rpm_fraction=.55F;return p;}
sdk::VehicleSnapshot observation(float speed=0,bool contact=true){sdk::VehicleSnapshot v{};v.forward_speed=speed;for(auto& w:v.wheels)w.grounded=contact;return v;}
constexpr double dt=1./120;
int main(){
 g::MotorDrivetrain link;ck(link.configure(profile()),"explicit game tune");
 auto p=profile();
 auto out=link.step(observation(),{1,0,true},{0,.88F},false,dt);
 ck(out.valid&&!out.neutral_rev&&!out.launch_active&&out.throttle==0&&out.brake==1&&out.rpm==p.motor.idle,"ignition gate prevents rev or force");
 for(int j=0;j<300;++j)out=link.step(observation(),{1,0,true},{0,.88F},true,dt);
 ck(out.valid&&out.neutral_rev&&out.throttle==0&&out.brake>=.88F&&out.rpm>p.motor.limit*.92F&&out.boost>.2&&out.estimated_gear==0,"stationary held handbrake free rev, no traction");
 float rpm=out.rpm;out=link.step(observation(),{1,0,false},{0,.8F},true,dt);
 ck(out.launch_active&&!out.neutral_rev&&out.throttle>.95F&&out.brake==0&&out.rpm>=rpm-.001F&&out.load>.6,"first release strong positive launch and continuous existing RPM/load");
 for(int j=0;j<29;++j){out=link.step(observation(static_cast<float>(j)*.11F),{1,0,false},{.15F,.3F},true,dt);ck(out.launch_active&&out.throttle<=1&&out.brake==0,"bounded release phase retains authorized throttle; no extra solver torque");}
 out=link.step(observation(3.5F),{1,0,false},{.65F,0},true,dt);
 ck(!out.launch_active&&out.throttle<=.65F,"launch window ends; original Handling resumed");
 bool shifted=false;int gear=out.estimated_gear;
 // Measured accelerating chassis (portable simulated observations, not an
 // actual car recording/gear readback); shift load and propulsion share phase.
 for(int j=0;j<1800;++j){float s=std::min(55.F,3.5F+j*.035F);out=link.step(observation(s),{1,0,false},{.7F,0},true,dt);
   ck(out.valid&&std::isfinite(out.rpm)&&out.rpm>=p.motor.idle&&out.rpm<=p.motor.limit+.001F,"RPM finite within authored limit");
   if(out.shift_cut){shifted=true;ck(out.throttle<=.7F*.16F+1e-6F,"estimated shift cuts actual propulsion consistently");}
   gear=std::max(gear,out.estimated_gear);
 }
 ck(shifted&&gear>=4,"multiple gear changes observed as chassis increases speed");
 for(int j=0;j<120;++j)out=link.step(observation(40),{0,0,false},{0,.04F},true,dt);
 ck(out.load<.02F&&out.boost<.02F&&out.throttle==0,"coast preserves road-speed pitch while load/boost decay");
 link.reset_running();for(int j=0;j<300;++j)out=link.step(observation(),{1,0,true},{0,.88F},true,dt);
 out=link.step(observation(),{1,1,false},{0,.9F},true,dt);
 ck(!out.launch_active&&out.throttle==0&&out.brake>.8F,"conflicting pedals cannot launch");
 link.reset_running();for(int j=0;j<300;++j)out=link.step(observation(),{1,0,true},{0,.88F},true,dt);
 out=link.step(observation(0,false),{1,0,false},{0,.8F},true,dt);
 ck(!out.launch_active&&out.throttle==0,"no grounded contact, no synthetic launch");
 link.reset_running();for(int j=0;j<300;++j)out=link.step(observation(),{1,0,true},{0,.88F},true,dt);
 out=link.step(observation(),{.8F,0,false},{0,.8F},true,dt);
 ck(out.launch_active&&out.throttle<=.8F,"launch never exceeds actual accelerator demand");
 out=link.step(observation(1),{0,0,false},{0,.2F},true,dt);
 ck(!out.launch_active&&out.throttle==0,"release during launch cancels immediately");
 out=link.step(observation(std::numeric_limits<float>::quiet_NaN()),{1,0,false},{1,0},true,dt);
 ck(!out.valid&&out.throttle==0&&out.brake==1,"invalid measured state fails closed");
 std::cout<<"PASS measured-speed estimated motor/traction coupling, shifted torque, neutral rev, continuous bounded stationary launch, lift/reverse conflict/contact gates, ignition and invalid-input denial\n";
}
