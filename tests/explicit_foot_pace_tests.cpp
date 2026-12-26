#include <vice/runtime/explicit_foot_pace.hpp>
#include <vice/runtime/standard_gameplay_controls.hpp>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
using namespace vice::runtime::module::gameplay;
#define CK(x) do{if(!(x))throw std::runtime_error(std::string(#x)+" at line "+std::to_string(__LINE__));}while(false)
static bool same(Stick a,Stick b){return std::bit_cast<std::uint32_t>(a.x)==std::bit_cast<std::uint32_t>(b.x)&&std::bit_cast<std::uint32_t>(a.y)==std::bit_cast<std::uint32_t>(b.y);}
static Stick legacy(Stick measured,Stick world,bool analog,bool sprint,bool jog,float seconds) noexcept{
    if(!std::isfinite(measured.x)||!std::isfinite(measured.y)||!std::isfinite(seconds)||seconds<0)return {};
    const auto m=normalize_demand(world);const float dt=std::min(seconds,.25F);
    const float mag=std::hypot(m.x,m.y),speed=walk_speed(mag,analog,sprint,jog);
    const float x=m.x*speed,y=m.y*speed,dx=x-measured.x,dy=y-measured.y,d=std::hypot(dx,dy),dot=measured.x*x+measured.y*y;
    if(!std::isfinite(d))return {};
    const float demand=std::hypot(x,y);
    const float accel=(demand<.05F||!analog)?((demand<.05F||dot<0)?5.2F:3.15F):(dot<0?7.F:5.F);
    const float f=d>0?std::min(1.F,accel*dt/d):0.F;
    return {measured.x+dx*f,measured.y+dy*f};
}
int main(){try{
    using P=FootPace;RepeatedPressPace p;
    CK(p.step({},true,true)==P::walk);
    CK(p.step({true,true,false},true,true)==P::jog);
    for(unsigned i=0;i<121;++i)CK(p.step({true,false,false},true,true)==P::jog);
    CK(p.step({false,false,true},true,true)==P::walk);
    CK(p.step({true,true,false},true,true)==P::jog); // previous long hold is not a tap
    CK(p.step({false,false,true},true,true)==P::walk);
    CK(p.step({true,true,false},true,true)==P::sprint);
    for(unsigned i=0;i<20;++i)CK(p.step({true,false,false},true,true)==P::sprint);
    CK(p.step({false,false,true},true,true)==P::sprint);
    CK(p.step({false,true,true},true,true)==P::sprint); // compressed valid action
    for(unsigned i=0;i<70;++i)(void)p.step({},true,true);
    CK(p.step({},true,true)==P::walk);
    // Focus, modal and contextual ownership suppress the ordinary pace;
    // physical release required, repeat while held cannot fabricate a tap.
    p.reset();CK(p.step({false,true,true},true,true)==P::walk);
    CK(p.step({true,true,false},true,true)==P::sprint);
    CK(p.step({true,false,false},false,true)==P::walk);
    CK(p.step({true,false,false},true,true)==P::walk);
    CK(p.step({true,true,false},true,true)==P::walk);
    CK(p.step({false,false,true},true,true)==P::walk);
    CK(p.step({true,true,false},true,true)==P::jog);
    CK(p.step({false,false,true},true,true)==P::walk);
    CK(p.step({true,true,false},true,true)==P::sprint);
    // No stationary tap memory or movement-triggered sprint.
    CK(p.step({true,false,false},true,false)==P::jog);
    CK(p.step({true,false,false},true,true)==P::jog);
    CK(p.step({false,false,true},true,false)==P::walk);
    CK(p.step({true,true,false},true,true)==P::jog);
    // Inconsistent edges fail closed rather than creating a press.
    CK(p.step({true,true,false},true,true)==P::walk);
    CK(p.step({true,false,false},true,true)==P::walk);
    CK(p.step({false,false,true},true,true)==P::walk);
    CK(p.step({true,true,false},true,true)==P::jog);
    // Every old consumer retains bit-identical original measured acceleration.
    unsigned values=0;
    for(unsigned n=0;n<256;++n)for(unsigned mode=0;mode<8;++mode){
        const float x=static_cast<float>(n);
        Stick measured{std::sin(x*.113F)*8.F,std::cos(x*.293F)*6.F};
        Stick input{std::sin(x*.739F)*2.F,std::cos(x*.347F)*2.F};
        const float dt=(n%17==0)?.4F:1.F/120.F;
        const bool analog=(mode&1U)!=0,sprint=(mode&2U)!=0,jog=(mode&4U)!=0;
        CK(same(legacy(measured,input,analog,sprint,jog,dt),ground_velocity_command(measured,input,analog,sprint,jog,dt)));++values;
    }
    const float nan=std::numeric_limits<float>::quiet_NaN();
    CK(same(ground_velocity_command({nan,0},{1,0},true,false,false,.1F),{}));
    CK(same(ground_velocity_command({},{nan,0},true,false,false,.1F),{}));
    CK(same(ground_velocity_command_at_pace({},{1,0},true,nan,.1F),{}));
    CK(same(ground_velocity_command_at_pace({},{1,0},true,-1,.1F),{}));
    const auto explicit_jog=ground_velocity_command_at_pace({},{1,0},true,2.43F,.1F);
    CK(explicit_jog.x>0&&explicit_jog.x<=.501F&&explicit_jog.y==0);
    CK(ground_velocity_command_at_pace({2,0},{},true,4.1F,.1F).x<2);
    std::cout<<"Opt-in repeated press / held jog / modal cancellation / bad edge and "<<values<<" legacy bit-exact measured control cases PASS\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
