#include <vice/runtime/module_api.hpp>
using namespace vice::runtime::module;
namespace {
constexpr bool overlay=(VICE_OVERLAY_FIXTURE_MODE&4)!=0;
constexpr bool camera=(VICE_OVERLAY_FIXTURE_MODE&1)!=0;
constexpr bool pad=(VICE_OVERLAY_FIXTURE_MODE&2)!=0;
constexpr auto south=gamepad_mask(GamepadButton::face_south);
class Fixture final:public Game{
    unsigned offered=0;
    bool good=true,seen_press=false;
public:
    void on_update(Context& context,double) override {
        GamepadSnapshot p;
        const auto result=context.read_gamepad(p);
        good &= result==Result::unavailable ||
            (pad&&result==Result::success&&p.sequence==7&&p.pressed==south&&p.released==0);
        seen_press|=result==Result::success&&p.pressed==south;
    }
    void on_frame(Context& context,Frame& f)override{
        GamepadSnapshot p;
        const auto result=context.read_gamepad(p);
        good &= result==Result::unavailable ||
            (pad&&result==Result::success&&p.sequence==7&&p.buttons==south&&p.pressed==0&&p.released==0);
        const bool available=screen_overlay_available(f);
        good &= available ? overlay&&f.size==frame_v1_overlay_extent : f.size==frame_v1_pre_overlay_extent;
        f.clear_color={good?1.F:0.F,available?1.F:0.F,seen_press?1.F:0.F,1.F};
        if(!available)return;
        ++offered;
        if(offered==3)return;
        f.overlay_count=offered==1?1:screen_overlay_capacity+1;
        f.overlay[0]={.left=.1F,.top=.2F,.right=.3F,.bottom=.4F,.corner_fraction=.5F,.color={1,0,0,.5F}};
    }
};
}
#if (VICE_OVERLAY_FIXTURE_MODE&1)
extern "C" VICE_GAME_MODULE_EXPORT void vice_enable_local_first_person_v1() noexcept {}
#endif
#if (VICE_OVERLAY_FIXTURE_MODE&2)
extern "C" VICE_GAME_MODULE_EXPORT void vice_enable_gamepad_v1() noexcept {}
#endif
#if (VICE_OVERLAY_FIXTURE_MODE&4)
extern "C" VICE_GAME_MODULE_EXPORT void vice_enable_screen_overlay_v1() noexcept {}
#endif
extern "C" VICE_GAME_MODULE_EXPORT bool vice_game_module_load(
    std::uint32_t version,const HostApi* host,ModuleApi* out) noexcept{
    constexpr auto extent=pad?sizeof(HostApi):camera?host_api_v1_local_first_person_extent:host_api_v1_legacy_extent;
    if(!host||host->size!=extent)return false;
    if constexpr(pad||camera)if(bool(host->request_local_first_person)!=camera)return false;
    if constexpr(pad)if(!host->read_gamepad)return false;
    return detail::load<Fixture>(version,host,out);
}
