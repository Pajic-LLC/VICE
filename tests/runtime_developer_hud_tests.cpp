#include <vice/runtime/developer_hud.hpp>
#include <cstdlib>
#include <iostream>
#include <limits>
using namespace vice;
using namespace vice::runtime;
namespace {
void check(bool v,const char* why){if(!v){std::cerr<<why<<'\n';std::exit(1);}}
platform::Event key(platform::Key k,bool down=true,bool repeat=false,platform::WindowId window=1,platform::ModifierMask modifiers=0){return platform::Event{platform::KeyEvent{.window=window,.key=k,.modifiers=modifiers,.pressed=down,.repeat=repeat}};}
void menu(){
 using K=platform::Key;
 DeveloperHudState disabled{false};check(!disabled.handle(key(K::f10),1).consumed&&!disabled.menu_open(),"retail no developer keys");
 DeveloperHudState hud{true};check(!hud.handle(key(K::f10,true,false,2),1).consumed,"different window no action");
 check(!hud.handle(key(K::f7),1).consumed,"closed menu leaves game-owned press");
 check(hud.handle(key(K::f10),1).redraw&&hud.menu_open(),"F10 opens small menu");
 check(!hud.handle(key(K::f10,true,true),1).redraw,"repeat no toggle");
 check(hud.handle(key(K::f10,false),1).consumed,"menu key release reserved");
 check(!hud.handle(key(K::f7,true,true),1).consumed&&!hud.handle(key(K::f7,false),1).consumed,"pre-menu key ownership remains gameplay");
 auto a=hud.handle(key(K::f7),1);check(a.consumed&&a.redraw&&a.resolution==RenderResolution::p720,"F7 720p request");
 check(hud.handle(key(K::f7,true,true),1).consumed&&!hud.handle(key(K::f7,true,true),1).resolution,"resolution repeats no command");
 check(hud.handle(key(K::f8),1).resolution==RenderResolution::p1080,"F8 1080p request");
 check(hud.handle(key(K::f9),1).resolution==RenderResolution::native,"F9 native request");
 check(!hud.handle(key(K::w),1).consumed&&!hud.handle(key(K::a),1).consumed&&!hud.handle(key(K::t),1).consumed&&!hud.handle(key(K::escape),1).consumed,"normal gameplay controls untouched even while menu open");
 check(hud.handle(key(K::f10),1).redraw&&!hud.menu_open(),"F10 closes");
 check(hud.handle(key(K::f7,false),1).consumed&&hud.handle(key(K::f8,false),1).consumed&&hud.handle(key(K::f9,false),1).consumed,"developer-owned releases not leaked after close");
 (void)hud.handle(key(K::f10,false),1);
 check(!hud.handle(key(K::f10,true,false,1,platform::modifier_mask(platform::Modifier::super)),1).consumed&&!hud.menu_open(),"OS shortcuts not hijacked");
 (void)hud.handle(key(K::f10,false),1);
 check(hud.handle(key(K::f10),1).redraw,"reopen after shortcut");
 check(!hud.handle(platform::Event{platform::WindowFocusChanged{1,false}},1).consumed,"focus forwarded");
 check(hud.handle(key(K::f10,true,true),1).consumed&&hud.menu_open(),"held repeat after focus no toggle");
 check(hud.handle(key(K::f10,false),1).consumed,"focus-reacquired repeat release retained");
 check(developer_hud_enabled(true,nullptr)&&!developer_hud_enabled(false,nullptr)&&developer_hud_enabled(false,"1")&&!developer_hud_enabled(true,"0"),"explicit dev default and retail opt in/out");
}
void label(){
 DeveloperHudSnapshot s{};s.profile="balanced";s.presentation={.drawable_width=3024,.drawable_height=1701};s.scene={.drawable_width=1920,.drawable_height=1080};s.resolution=RenderResolution::p1080;
 auto l=developer_hud_label(s,false);check(l.find("Scene 1920x1080 [1080p]  Output 3024x1701")!=std::string::npos,"internal and presented pixel extents independent");
 check(l.find("F10 menu")!=std::string::npos&&l.find("Driving telemetry n/a")!=std::string::npos&&l.find("F7 720p")==std::string::npos,"initial compact unknown telemetry, collapsed menu");
 s.fps=23.5;s.frame_ms=42.6;s.p95_ms=49;s.update_ms=2.7;s.render_wall_ms=25;s.gpu_completed_ms=std::numeric_limits<double>::quiet_NaN();s.device_allocated_bytes=10485760;s.process_resident_bytes=52428800;s.status="Applied";
 DeveloperVehicleHudSample v;v.speed_mps=-5;v.throttle=-.5F;v.brake=.2F;v.steering=.1F;v.modeled_rpm=2300;v.modeled_gear=-1;v.requested_force_n=2000;v.realized_force_n=1500;s.vehicle=v;
 l=developer_hud_label(s,true);check(l.find("FPS 23.5")!=std::string::npos&&l.find("Frame 42.6ms")!=std::string::npos&&l.find("GPU completed n/a")!=std::string::npos&&l.find("Device 10MiB  Resident 50MiB")!=std::string::npos,"real timings, unavailable GPU and measured memory distinguished");
 check(l.find("-18.0km/h  Gear(est) R  RPM(est) 2300.0")!=std::string::npos&&l.find("Applied T -0.5")!=std::string::npos&&l.find("Force requested 2000.0N  wheel sum 1500.0N")!=std::string::npos,"signed speed, modeled gear/RPM, requested/applied force distinction");
 check(l.find("F7 720p   F8 1080p   F9 Native")!=std::string::npos&&l.find("Applied")!=std::string::npos,"actual preset actions/status");
 s.vehicle->modeled_rpm=std::numeric_limits<float>::infinity();s.vehicle->modeled_gear=99;s.vehicle->brake=-2;
 l=developer_hud_label(s,true);check(l.find("Gear(est) n/a  RPM(est) n/a")!=std::string::npos&&l.find(" B n/a")!=std::string::npos,"nonfinite/out-of-range telemetry cannot be displayed");
}
void packet(){
 using namespace module;
 DeveloperVehicleTelemetry p{};p.actor.bytes[0]=1;p.carrier.bytes[0]=2;p.flags=developer_vehicle_flags;p.modeled_rpm=2000;p.modeled_gear=2;p.requested_force_n=3500;
 check(valid_developer_vehicle_packet(p),"typed modeled packet");
 auto bad=p;bad.flags=8;check(!valid_developer_vehicle_packet(bad),"unknown flags rejected");bad=p;bad.size=1;check(!valid_developer_vehicle_packet(bad),"size rejected");bad=p;bad.carrier=bad.actor;check(!valid_developer_vehicle_packet(bad),"actor/carrier must differ");bad=p;bad.modeled_rpm=std::numeric_limits<float>::quiet_NaN();check(!valid_developer_vehicle_packet(bad),"NaN modeled RPM rejected");bad=p;bad.modeled_gear=11;check(!valid_developer_vehicle_packet(bad),"gear rejected");bad=p;bad.requested_force_n=1.1e7F;check(!valid_developer_vehicle_packet(bad),"force rejected");
 bad.flags=0;check(valid_developer_vehicle_packet(bad),"no modeled fields allowed, actual readbacks separately available");
 static_assert(offsetof(HostApi,publish_developer_vehicle_hud)==host_api_v1_motor_extent);
 HostApi api{};api.size=host_api_v1_motor_extent;api.publish_developer_vehicle_hud=[](void*,const DeveloperVehicleTelemetry*)noexcept{return Result::success;};Context old{&api};check(old.publish_developer_vehicle_hud(p)==Result::unavailable,"old host prefix cannot call new tail");api.size=host_api_v1_developer_vehicle_hud_extent;check(old.publish_developer_vehicle_hud(p)==Result::success,"opt-in exact extent dispatches");api.publish_developer_vehicle_hud=nullptr;check(old.publish_developer_vehicle_hud(p)==Result::unavailable,"missing extension safe");
}
}
int main(){menu();label();packet();std::cout<<"Developer HUD menu ownership, actual extents/readbacks, unknowns and append-only vehicle packet PASS\n";}
