#include <vice/runtime/vehicle_ignition.hpp>
#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>
namespace v=vice::runtime::module::gameplay::vehicles::ignition;
namespace sdk=vice::runtime::module;
void ck(bool b,const char* why){if(!b){std::cerr<<why<<'\n';std::exit(1);}}
v::Profile ice(unsigned ticks=60){return {v::Powertrain::combustion,ticks,.15F,.12F,.04F,.18F};}
v::Profile ev(unsigned ticks=12){return {v::Powertrain::electric,ticks,.15F,.12F,.04F,0};}
v::Input empty(float speed=0){return {v::Driver::none,true,false,false,false,0,speed};}
v::Input player(float request=0,float speed=0){return {v::Driver::player,true,true,false,false,request,speed};}
v::Input npc(float speed=0){return {v::Driver::npc,true,false,false,false,0,speed};}
sdk::EntityId id(unsigned n){sdk::EntityId e{};e.bytes[15]=static_cast<std::uint8_t>(n);return e;}
void parked_and_start(){
    v::Lifecycle x;ck(x.configure(ice(3)),"valid explicit combustion timing");
    auto a=x.step(empty());ck(a.mode==v::Mode::off&&!a.traction_allowed&&a.combustion_voice_gain==0,"parked nobody engine off");
    a=x.step(player());ck(a.mode==v::Mode::off&&!a.began_start,"enter no throttle remains off");
    a=x.step(player(.11F));ck(a.mode==v::Mode::off,"below press threshold no start");
    a=x.step(player(.13F));ck(a.began_start&&a.mode==v::Mode::starting&&!a.traction_allowed&&a.combustion_voice_gain>0,"fresh accelerator starts audible existing voice, no torque");
    a=x.step(player(.8F));ck(!a.began_start&&a.mode==v::Mode::starting&&!a.traction_allowed,"one held press does not restart");
    a=x.step(player());ck(a.mode==v::Mode::starting&&!a.traction_allowed,"release during starter continues, not premature torque");
    a=x.step(player(.8F));ck(a.became_ready&&a.mode==v::Mode::ready&&a.traction_allowed&&a.combustion_voice_gain==1,"exact authored tick delay before traction");
    a=x.step(empty());ck(a.stopped&&a.mode==v::Mode::off&&a.combustion_voice_gain==0,"parked exit shuts engine off");
    ck(x.step(player()).mode==v::Mode::off&&x.step(player(.8F)).began_start,"reenter requires fresh accelerator");
}
void entry_and_modal(){
    v::Lifecycle x;ck(x.configure(ice(4)),"configure");
    ck(x.step(empty()).mode==v::Mode::off,"empty");
    ck(x.step(player(.8F)).mode==v::Mode::off&&x.step(player(.8F)).mode==v::Mode::off,"held pedal through mount never phantom starts");
    ck(x.step(player(.06F)).mode==v::Mode::off&&x.step(player(.8F)).mode==v::Mode::off,"hysteresis prevents rearm until release");
    ck(x.step(player(.01F)).mode==v::Mode::off,"physical release");
    auto a=player(.8F);a.player_controls=false;
    ck(x.step(a).mode==v::Mode::off&&x.step(player(.8F)).mode==v::Mode::off,"radio or modal consumes fresh accelerator; no late start on modal close");
    x.step(player());ck(x.step(player(.8F)).began_start,"next physical press after release starts");
    // Changing a radio/wheel modal never cancels an already admitted starter.
    a=player(.8F);a.player_controls=false;
    for(int j=0;j<4;++j)ck(!x.step(a).traction_allowed,"modal never authorizes drive");
    ck(x.mode()==v::Mode::ready,"already valid starter continues independently of modal ownership");
    auto radio=player(.8F);radio.starter_input=false;
    ck(x.step(radio).traction_allowed&&x.mode()==v::Mode::ready,"starter-only modal does not stop a running car");
    ck(x.step(player(.8F)).traction_allowed,"ready, no additional starter");
}
void cancellation_and_npc(){
    v::Lifecycle x;ck(x.configure(ice(5)),"configure");x.step(player());
    ck(x.step(player(1)).began_start,"start");
    auto a=x.step(empty());ck(a.stopped&&a.start_cancelled&&a.mode==v::Mode::off&&!a.traction_allowed,"cancellation when driver exits");
    x.step(player());ck(x.step(player(1)).began_start,"repeat");
    auto bad=player(1);bad.observation_valid=false;
    a=x.step(bad);ck(a.start_cancelled&&!a.traction_allowed&&a.combustion_voice_gain==0,"ambiguous owner cancels starter and blocks commands");
    ck(x.step(player(1)).mode==v::Mode::off,"no stale press");
    x.step(player());ck(x.step(player(1)).began_start,"rearmed");
    auto cancel=player(1);cancel.cancel_start=true;
    ck(x.step(cancel).start_cancelled&&x.step(player(1)).mode==v::Mode::off,"device/focus cancellation with held accelerator");
    x.step(player());x.step(player(1));
    a=x.step(npc());ck(a.start_cancelled&&a.became_ready&&a.mode==v::Mode::ready&&a.traction_allowed,"actual NPC takeover already running, no inherited partial starter");
    a=x.step(player());ck(a.mode==v::Mode::ready&&a.traction_allowed,"direct takeover keeps already running car");
    a=x.step(empty(2));ck(a.mode==v::Mode::ready&&!a.traction_allowed,"unoccupied moving vehicle can coast but no driver torque");
    a=x.step(empty(.1F));ck(a.mode==v::Mode::off&&a.stopped,"settled unoccupied shuts off");
}
void distinct_and_manual(){
    v::Lifecycle a,b;ck(a.configure(ice(6))&&b.configure(ev(2)),"distinct authored profiles");
    a.step(player());b.step(player());auto x=a.step(player(.7F));auto y=b.step(player(.7F));
    ck(x.combustion_voice_gain>0&&y.combustion_voice_gain==0&&!x.traction_allowed&&!y.traction_allowed,"quiet EV startup and combustion voice separated");
    a.step(player(.7F));b.step(player(.7F));
    x=a.step(player(.7F));y=b.step(player(.7F));
    ck(!x.traction_allowed&&y.traction_allowed&&y.combustion_voice_gain==0,"actual distinct configured delays");
    for(int i=0;i<4;++i)a.step(player(.7F));
    ck(a.mode()==v::Mode::ready,"ICE later ready");
    auto stop_request=player(.7F,5);stop_request.manual_shutdown=true;
    ck(a.step(stop_request).mode==v::Mode::ready,"moving manual shutdown rejected");
    stop_request.forward_speed=0;
    x=a.step(stop_request);ck(x.stopped&&x.mode==v::Mode::off&&!x.traction_allowed,"explicit parked manual shutdown");
    ck(a.step(player(.7F)).mode==v::Mode::off,"held throttle cannot undo manual shutdown");
    a.step(player());ck(a.step(player(.7F)).began_start,"manual shutdown rearm");
}
void invalid_and_fleet(){
    v::Lifecycle x;ck(!x.configure({})&&!x.configured(),"unconfigured profile denied");
    auto bad=ev();bad.starter_gain_floor=.1F;ck(!x.configure(bad),"EV cannot invent combustion gain");
    bad=ice();bad.release_threshold=.2F;ck(!x.configure(bad),"hysteresis invalid");
    ck(x.configure(ice()),"valid");
    auto in=player();in.accelerator=std::numeric_limits<float>::quiet_NaN();
    ck(!x.step(in).traction_allowed&&x.mode()==v::Mode::off,"NaN invalid");
    in=player();in.driver=static_cast<v::Driver>(99);
    ck(!x.step(in).traction_allowed,"unknown driver enum");
    v::Fleet f;std::array bindings{v::Binding{id(1),ice(10)},v::Binding{id(2),ev(2)},v::Binding{id(3),ice(20)}};
    ck(f.configure(bindings)&&f.size()==3&&!f.find(id(9)),"actual identities separate");
    f.find(id(1))->step(player());f.find(id(1))->step(player(1));
    ck(f.find(id(2))->mode()==v::Mode::off&&f.find(id(3))->mode()==v::Mode::off,"one car start not broadcast");
    f.find(id(2))->step(npc());ck(f.find(id(2))->mode()==v::Mode::ready&&f.find(id(1))->mode()==v::Mode::starting,"NPC authority per carrier");
    bindings[2].carrier=id(2);ck(!f.configure(bindings)&&f.size()==0,"duplicate fleet identity fails closed");
    std::array<v::Binding,v::max_vehicles+1> too_many{};ck(!f.configure(too_many)&&!f.find(id(1)),"bounded fleet");
}
int main(){parked_and_start();entry_and_modal();cancellation_and_npc();distinct_and_manual();invalid_and_fleet();std::cout<<"PASS 5 ignition groups: parked/enter/exit, exact variable delay, held/rearm/modal, NPC takeover, cancellation, manual parked shutdown, quiet EV and per-car isolation\n";}
