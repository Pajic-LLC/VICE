#include <vice/runtime/module_api.hpp>
#include <limits>
namespace {
using namespace vice::runtime::module;
constexpr EntityId id(std::uint8_t n){EntityId e{};e.bytes[0]=0xa2;e.bytes[6]=0x40;e.bytes[8]=0x80;e.bytes[15]=n;return e;}
std::uint32_t mode=1;
Result update_result=Result::unavailable,frame_result=Result::unavailable,start_result=Result::unavailable;
DeveloperVehicleTelemetry packet(Context& c){WorldClockSnapshot clock;DeveloperVehicleTelemetry p;p.actor=id(3);p.carrier=id(2);p.flags=developer_vehicle_flags;p.modeled_rpm=1750;p.modeled_gear=2;p.requested_force_n=1500;
 if(c.read_world_clock(clock)==Result::success)p.world_ticks=clock.ticks;
 return p;}
class HudFixture final:public Game {
public:
 bool on_start(Context& c) override {start_result=c.publish_developer_vehicle_hud(packet(c));return start_result==Result::unavailable||start_result==Result::wrong_phase;}
 void on_update(Context& c,double) override {
  if(mode==0)return;
  auto p=packet(c);
  if(mode==2)++p.world_ticks;
  if(mode==3)p.flags=8U;
  if(mode==4)p.actor=id(4);
  if(mode==5)p.carrier=id(1);
  if(mode==6)p.modeled_rpm=std::numeric_limits<float>::quiet_NaN();
  if(mode==7)p.flags=0;
  update_result=c.publish_developer_vehicle_hud(p);
 }
 void on_frame(Context& c,Frame&) override {frame_result=c.publish_developer_vehicle_hud(packet(c));}
};
}
extern "C" VICE_GAME_MODULE_EXPORT void vice_enable_developer_vehicle_hud_v1() noexcept {}
extern "C" VICE_GAME_MODULE_EXPORT void vice_developer_hud_fixture_mode(std::uint32_t value) noexcept {mode=value;}
extern "C" VICE_GAME_MODULE_EXPORT std::uint32_t vice_developer_hud_fixture_result(std::uint32_t phase) noexcept {return static_cast<std::uint32_t>(phase==0?start_result:phase==1?update_result:frame_result);}
VICE_GAME_MODULE(HudFixture)
