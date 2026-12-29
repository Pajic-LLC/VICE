#include <vice/runtime/module_api.hpp>
namespace {
using namespace vice::runtime::module;
class CabinOnly final : public Game {};
// Known #548 cabin layout, deliberately independent of the new puppet extent.
// This fixture also compiles and loads with the actual unmodified #548 SDK header.
constexpr std::size_t released_extent=offsetof(HostApi,motor_room)+sizeof(decltype(HostApi::motor_room))+
    sizeof(decltype(HostApi::submit_stereo))+sizeof(decltype(HostApi::scaled_pose));
}
extern "C" VICE_GAME_MODULE_EXPORT void vice_enable_cabin_v1() noexcept {}
extern "C" VICE_GAME_MODULE_EXPORT bool vice_game_module_load(std::uint32_t version,const HostApi* host,ModuleApi* out) noexcept {
    if(!host||host->size!=released_extent||!host->submit_stereo||!host->scaled_pose||host->drive_tires||host->motor_take)return false;
    return detail::load<CabinOnly>(version,host,out);
}
