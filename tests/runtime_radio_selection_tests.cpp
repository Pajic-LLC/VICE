#include <vice/runtime/radio/wheel_selection.hpp>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

namespace {
using namespace vice::runtime;
using namespace vice::runtime::radio_ui;
void check(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
struct Receiver { std::array<bool,8> slots{true,false,true,false,true,false,true,false}; bool available(int s) const noexcept{return s>=0&&s<8&&slots[s];} };
constexpr auto bit(module::GamepadButton b){return module::gamepad_mask(b);}
constexpr auto hold=bit(module::GamepadButton::dpad_left),off=bit(module::GamepadButton::face_west),cancel=bit(module::GamepadButton::face_east);
module::GamepadSnapshot pad(std::uint64_t seq,std::uint32_t buttons=0,std::uint32_t pressed=0,std::uint32_t released=0,float x=0,float y=0){
    module::GamepadSnapshot p{};p.sequence=seq;p.connected=p.focused=p.armed=1;p.buttons=buttons;p.pressed=pressed;p.released=released;p.right_x=x;p.right_y=y;return p;
}
struct Step {
    Selector s;Receiver r;
    std::optional<int> go(module::GamepadSnapshot p,bool eligible=true,int tuned=0,KeyboardWheelIntent k={}){
        const auto a=s.keyboard(k,eligible,tuned,r);
        const auto b=s.gamepad(p,eligible,tuned,r);
        check(!(a&&b),"two owners committed in one update");return a?a:b;
    }
};
void sectors(){
    Receiver r;Selection w;constexpr float pi=3.14159265F;
    for(int i=0;i<8;++i){
        check(w.begin(Owner::pad,0,r),"begin");
        w.aim(std::sin(pi*i/4),std::cos(pi*i/4),r);
        const auto value=w.finish(Owner::pad,r);
        check(i%2?!value:value&&*value==i,"exact clockwise sparse sector and blank no tune");
    }
    check(w.begin(Owner::keyboard,0,r),"keyboard begin");
    w.cycle(r,1);check(w.preview()==2,"cycle sparse forward");
    w.cycle(r,-1);check(w.preview()==0,"cycle sparse reverse");
    w.aim(.26F,.60F,r);check(w.preview()==0,"hysteresis holds selected sector near boundary");
    w.aim(.7071F,.7071F,r);check(w.preview()==Selection::blank&&w.aimed_slot()==1&&w.last_valid()==0,"empty actual wedge distinct and retains last station");
    w.cycle(r,1);check(w.preview()==2&&w.aimed_slot()==2,"cycle from last valid after blank");
    w.choose_off();check(w.preview()==Selection::off&&w.aimed_slot()==-1,"explicit off separate from blank");
    check(!w.finish(Owner::pad,r)&&w.active(),"other owner cannot finish");
    check(w.finish(Owner::keyboard,r)==-1,"off commit");
}
void pad_edges(){
    Step a;
    check(!a.go(pad(1,hold,hold))&&!a.s.active(),"first seen held is not a new gesture");
    check(!a.go(pad(2,0,0,hold))&&!a.s.active(),"first release rearms without tuning");
    check(!a.go(pad(3,hold,hold,0,1,0))&&a.s.owner()==Owner::pad&&a.s.preview()==2,"Dpad left hold aim east, not yet tune");
    check(!a.go(pad(3,hold,hold,0,1,0))&&a.s.active(),"same update never replays edge");
    check(a.go(pad(4,0,0,hold))==2&&!a.s.active()&&a.s.owns_input(),"real release commits only preview and consumes tick");
    check(!a.go(pad(5))&&!a.s.owns_input(),"ordinary subsequent update released");
    a.go(pad(6,hold,hold,0,0,-1));
    check(a.go(pad(7,hold|off,off,0,1,0))==-1&&a.s.preview()==-1&&a.s.active()&&a.s.owns_input(),"physical X direct Off while held, even with look");
    check(!a.go(pad(8,0,0,hold|off))&&!a.s.active()&&a.s.owns_input(),"release no second tune");
    a.go(pad(9,hold,hold,0,1,0));a.go(pad(10,hold|cancel,cancel));
    check(!a.s.active()&&!a.go(pad(11,0,0,hold|cancel)),"B cancels, release not tune");
    check(!a.go(pad(12,0,hold,hold))&&!a.s.active(),"whole tick press/release never opens");
    a.go(pad(13));a.go(pad(14,hold,hold,0,1,0));
    check(!a.go(pad(15,hold,hold,hold))&&!a.s.active(),"same-tick release/repress cancels ambiguity");
    a.go(pad(16,0,0,hold));a.go(pad(17,hold,hold,0,1,0));
    check(!a.go(pad(19,0,0,hold))&&!a.s.active(),"lost sequence never fabricates commit");
    a.go(pad(20));a.go(pad(21,hold,hold,0,1,0));
    auto p=pad(22,0,0,hold);p.connected=0;
    check(!a.go(p)&&!a.s.active(),"disconnect cancels not release");
    a.go(pad(23));a.go(pad(24,hold,hold,0,1,0));
    check(!a.go(pad(25,0,0,hold),false)&&!a.s.active(),"radio eligibility loss cancels");
    a.go(pad(26));a.go(pad(27,hold,hold,0,1,0));
    p=pad(28,0,0,hold);p.right_x=std::numeric_limits<float>::quiet_NaN();
    check(!a.go(p)&&!a.s.active(),"invalid telemetry cannot commit");
    a.go(pad(29));a.go(pad(30,hold,hold,0,1,0));
    check(!a.go(pad(31,0))&&!a.s.active(),"missing authoritative release cannot tune");
    // A delayed older packet must never regress the authoritative high-water
    // mark and make its following historic neutral/edge appear fresh.
    a.go(pad(32));a.go(pad(33,hold,hold,0,1,0));
    check(!a.go(pad(10))&&!a.s.active(),"reverse sequence cancels");
    check(!a.go(pad(11))&&!a.go(pad(12,hold,hold,0,1,0))&&!a.go(pad(13,0,0,hold))&&!a.s.active(),"historic neutral and edge do not rearm");
    a.go(pad(34,0,0,hold));check(!a.go(pad(35,hold,hold))&&!a.s.active(),"release alone cannot rearm an ambiguous transport");
    a.go(pad(36));a.go(pad(37,hold,hold,0,1,0));
    check(a.go(pad(38,0,0,hold))==2,"new clean physical neutral above high-water rearms");

}
void direct_off_extended(){
    Step a;a.go(pad(1));
    a.go(pad(2,hold,hold,0,1,0));
    check(a.go(pad(3,hold|off,off,0,-1,0))==-1,"X immediate direct off");
    check(!a.go(pad(3,hold|off,off)),"duplicate X edge no retune");
    check(!a.go(pad(4,hold|off,0,0,0,1))&&a.s.preview()==-1,"held X and aim freeze Off");
    check(!a.go(pad(5,hold,0,off,-1,0))&&a.s.preview()==-1,"release X held menu freeze");
    check(!a.go(pad(6,hold|off,off,0,1,0))&&a.s.preview()==-1,"second X still no duplicate tune");
    check(!a.go(pad(7,off,0,hold))&&!a.s.active()&&a.s.owns_input(),"menu release while X held consumes");
    check(!a.go(pad(8,hold|off,hold))&&!a.s.active(),"preheld off not clean rearm");
    a.go(pad(9,0,0,hold|off));a.go(pad(10));
    check(!a.go(pad(11,off,off))&&!a.s.active(),"outside X not radio");
    check(!a.go(pad(12,hold|off,hold,0,1,0))&&a.s.preview()==2,"preheld X does not retroactively mute");
    check(!a.go(pad(13,hold,0,off,1,0))&&a.s.preview()==2,"release preheld X no tune");
    check(a.go(pad(14,0,0,hold))==2,"legacy selected station release");
    a.go(pad(15));a.go(pad(16,hold,hold,0,1,0));
    check(!a.go(pad(17,off,off,hold))&&!a.s.active(),"ambiguous same-tick X + menu release cancels");
}
void physical_keyboard(){
    using K=module::Key;using E=module::EventKind;
    Step a;KeyboardWheel key;
    const auto ev=[&](K k,bool down,bool repeat=false){
        module::Event e{};e.kind=E::key;e.code=static_cast<unsigned>(k);e.flags=(down?1U:0U)|(repeat?2U:0U);
        return key.event(e,true,a.s.owner()==Owner::pad);};
    std::uint64_t seq=0;
    const auto tick=[&]{return a.go(pad(++seq),true,0,key.take(true,a.s.owner()==Owner::pad));};
    tick();check(!ev(K::x,true),"outside x remains gameplay");
    check(ev(K::t,true)&&!tick()&&a.s.active(),"T opens");
    check(ev(K::x,true,true)&&!tick(),"preheld key repeat no immediate Off");
    check(ev(K::x,false)&&!tick(),"X release not Off");
    check(ev(K::x,true)&&tick()==-1&&a.s.active()&&a.s.preview()==-1,"T+X immediate off");
    check(ev(K::right,true)&&!tick()&&a.s.preview()==-1,"keyboard cycle frozen");
    check(ev(K::x,true,true)&&!tick(),"keyboard repeat no action");
    check(ev(K::t,false)&&!tick()&&!a.s.active(),"T release no retune");
    ev(K::x,false);tick();ev(K::t,true);tick();ev(K::digit_0,true);
    check(!tick()&&a.s.preview()==-1,"old zero tile hover");
    ev(K::t,false);check(tick()==-1,"old zero tile release commits");
    // Opening a pad-owned wheel makes keyboard X a consumed, non-owning key.
    const auto p=a.go(pad(++seq,hold,hold,0,1,0));check(!p&&a.s.owner()==Owner::pad,"physical pad owns");
    check(ev(K::x,true),"mixed X consumed by owner");
    check(!a.go(pad(++seq,hold,0,0,1,0),true,0,key.take(true,true))&&a.s.preview()==2,"keyboard cannot steal pad");
    check(a.go(pad(++seq,0,0,hold),true,0,key.take(true,true))==2,"pad own release");
}
void keyboard_ownership(){
    Step a;a.go(pad(1));
    KeyboardWheelIntent k{};k.open=k.owns_input=true;
    check(!a.go(pad(2,hold,hold,0,1,0),true,0,k)&&a.s.owner()==Owner::keyboard,"simultaneous new pad hold cannot steal keyboard");
    k={};k.owns_input=true;k.commands[0]={KeyboardWheelAction::cycle,0,0,1};k.count=1;
    check(!a.go(pad(3,hold,0,0,1,0),true,0,k)&&a.s.preview()==2,"shared keyboard ordered commands");
    k={};k.owns_input=k.commit=true;
    check(a.go({},true,0,k)==2&&!a.s.active()&&a.s.owns_input(),"pad unavailable never cancels keyboard commit");
    a.go(pad(4));a.go(pad(5,hold,hold,0,0,-1));
    k={};k.open=k.owns_input=true;check(!a.go(pad(6,hold),true,0,k)&&a.s.owner()==Owner::pad,"keyboard cannot steal active pad");
    k={};k.cancel=k.owns_input=true;check(a.go(pad(7,0,0,hold),true,0,k)==4,"other owner cancel cannot cancel actual pad release");
    a.go(pad(8));k={};k.open=k.owns_input=true;a.go(pad(9),true,0,k);
    check(!a.go(pad(10),false)&&!a.s.active(),"eligibility cancels keyboard");
    k={};k.open=k.owns_input=true;a.go(pad(11),true,0,k);
    k={};k.commit=k.owns_input=true;k.count=k.commands.size()+1;
    check(!a.go(pad(12),true,0,k)&&!a.s.active(),"malformed keyboard command queue cannot tune");
    k={};k.open=k.owns_input=true;a.go(pad(13),true,0,k);
    k={};k.commit=k.owns_input=true;
    check(!a.go(pad(14),false,0,k)&&!a.s.active(),"keyboard release after eligibility loss cannot commit before pad check");

}
}
int main(){sectors();pad_edges();keyboard_ownership();direct_off_extended();physical_keyboard();std::cout<<"PASS shared radio sector, sparse selection, exact authoritative edge/owner cancellation, immediate X Off, no late retune and physical rearm\n";}
