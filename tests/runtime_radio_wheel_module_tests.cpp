#include <vice/runtime/radio/keyboard_wheel.hpp>
#include <vice/runtime/radio/native_wheel.hpp>
#include <cstdlib>
#include <iostream>
#include <cmath>
namespace {
using namespace vice::runtime;
namespace ui=radio_ui;
void require(bool b,const char* note){if(!b){std::cerr<<note<<'\n';std::exit(1);}}
module::Event key(module::Key key,bool down,bool repeat=false){
    module::Event e{};e.kind=module::EventKind::key;e.code=static_cast<std::uint32_t>(key);
    e.flags=(down?1U:0U)|(repeat?2U:0U);return e;
}
}
int main(){
    ui::KeyboardWheel wheel;
    require(wheel.event(key(module::Key::t,true),false,false),"T consumed on foot, cannot open");
    require(!wheel.take(false).open,"no on-foot car selector");
    wheel.event(key(module::Key::t,false),false,false);
    wheel.event(key(module::Key::t,true),true,false);
    require(wheel.owns_input()&&wheel.take(true).open,"seated T opens keyboard wheel");
    module::Event mouse{};mouse.kind=module::EventKind::mouse_move;mouse.delta_x=12;mouse.delta_y=-15;
    require(wheel.event(mouse,true,false),"wheel owns mouse");
    require(wheel.event(key(module::Key::right,true),true,false),"arrow down consumed");
    require(!wheel.event(key(module::Key::right,false),true,false),"arrow up clears driving");
    wheel.event(key(module::Key::digit_0,true),true,false);
    auto a=wheel.take(true);
    require(a.owns_input&&a.count==3,"ordered wheel events preserved");
    require(a.commands[0].action==ui::KeyboardWheelAction::aim&&std::abs(a.commands[0].x-.48F)<1e-5F&&std::abs(a.commands[0].y-.6F)<1e-5F,"original mouse scale/axis");
    require(a.commands[1].action==ui::KeyboardWheelAction::cycle&&a.commands[1].cycle==1&&a.commands[2].action==ui::KeyboardWheelAction::off,"original arrow and zero commands");
    wheel.event(key(module::Key::t,false),true,false);
    a=wheel.take(true);require(a.commit&&a.owns_input&&!wheel.owns_input(),"release commits only previously open interval");
    wheel.event(key(module::Key::t,true),true,false);wheel.event(key(module::Key::t,false),true,false);
    a=wheel.take(true);require(a.cancel&&!a.open&&!a.commit,"unobserved complete click never tunes");
    wheel.event(key(module::Key::t,true),true,true);
    require(!wheel.take(true,true).open,"pad owner cannot be stolen");
    wheel.event(key(module::Key::t,false),true,true);
    wheel.event(key(module::Key::t,true),true,false);require(wheel.take(true).open,"re-open");
    wheel.event(key(module::Key::t,false),true,false);
    a=wheel.take(false);require(a.cancel&&!a.commit,"seat lost before release consumption cancels");
    wheel.event(key(module::Key::t,true),true,false);wheel.take(true);
    module::Event focus{};focus.kind=module::EventKind::window_focus_changed;focus.flags=0;
    wheel.event(focus,true,false);a=wheel.take(true);require(a.cancel&&!a.commit,"focus loss cancels");
    focus.flags=1;wheel.event(focus,true,false);wheel.event(key(module::Key::t,true,true),true,false);
    require(!wheel.take(true).open,"autorepeat after focus does not reopen");
    wheel.reset();require(!wheel.event(key(module::Key::x,true),true,false),"ordinary X remains gameplay");
    wheel.event(key(module::Key::t,true),true,false);require(wheel.take(true).open,"T with preheld X opens only");
    wheel.event(key(module::Key::x,true,true),true,false);require(wheel.take(true).count==0,"preheld X repeat ignored");
    wheel.event(key(module::Key::x,false),true,false);wheel.event(key(module::Key::x,true),true,false);
    a=wheel.take(true);require(a.count==1&&a.commands[0].action==ui::KeyboardWheelAction::off_now&&a.owns_input,"fresh modal X direct Off command");
    wheel.event(key(module::Key::t,false),true,false);a=wheel.take(true);require(a.commit&&a.count==0,"old release envelope retained");
    wheel.reset();
    ui::View v{};v.slots[0]={"Synthetic 1",nullptr,0,true};v.slots[2]={"Synthetic 2",nullptr,0,true};
    v.visible=true;v.tuned=0;v.hover=2;require(ui::valid(v)&&v.has_preview(),"sparse exact view shape");
    v.hover=1;require(!ui::valid(v),"empty cannot masquerade as selected");
    v.hover=-2;require(ui::valid(v)&&!v.has_preview(),"empty wedge distinct from off");
    v.hover=-1;require(ui::valid(v)&&!v.has_preview(),"off distinct from station");
    module::Frame frame{};frame.offline_focus_available=1;
    ui::request_focus(frame,true);require(frame.offline_focus_held==1&&frame.background_blur_pixels==3.25F,"original focus effect only actual visible wheel");
    ui::request_focus(frame,false);require(frame.offline_focus_held==0&&frame.background_blur_pixels==0,"disabled/closed HUD never slows world");
    frame.size=offsetof(module::Frame,offline_focus_available);frame.background_blur_pixels=9;
    ui::request_focus(frame,true);require(frame.background_blur_pixels==9,"old ABI no write");
#if !defined(__APPLE__) && !defined(_WIN32)
    require(ui::present(v)==ui::PresentResult::unavailable,"non-native renderer cannot claim visibility");
    v.visible=false;require(ui::present(v)==ui::PresentResult::hidden,"closed wheel hidden");
#endif
    std::cout<<"PASS original shared T/mouse/arrow/0 and direct X wheel semantics, sparse view, explicit presentation/focus\n";
}
