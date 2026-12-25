#include <vice/runtime/module_api.hpp>

namespace {
using namespace vice::runtime::module;
constexpr bool wants_pad=(VICE_GAMEPAD_FIXTURE_MODE&2)!=0;
constexpr bool wants_camera=(VICE_GAMEPAD_FIXTURE_MODE&1)!=0;
constexpr auto south=gamepad_mask(GamepadButton::face_south);

class GamepadFixture final : public Game {
    bool good_=true, keyboard_=false, edge_=false;
public:
    bool on_start(Context& context) override {
        GamepadSnapshot p;
        const auto r=context.read_gamepad(p);
        return r==Result::unavailable || (wants_pad && r==Result::success &&
            p.pressed==0 && p.released==0 && p.sequence==7);
    }
    void on_event(Context& context,const Event& event) override {
        if (event.kind==EventKind::key && (event.flags&1U)) keyboard_=true;
        GamepadSnapshot p;
        const auto r=context.read_gamepad(p);
        good_ &= r==Result::unavailable ||
            (wants_pad && r==Result::success && p.pressed==0 && p.released==0);
    }
    void on_update(Context& context,double) override {
        GamepadSnapshot a,b;
        const auto r=context.read_gamepad(a);
        const auto s=context.read_gamepad(b);
        if (r==Result::unavailable) {
            good_ &= s==r;
            return;
        }
        good_ &= wants_pad && r==Result::success && s==r &&
            a.sequence==b.sequence && a.buttons==b.buttons &&
            a.pressed==b.pressed && a.released==b.released &&
            a.connected==1 && a.focused==1 && a.armed==1 &&
            a.left_x==.5F && a.right_trigger==.75F;
        if (a.sequence==7) {
            good_ &= a.pressed==south && a.buttons==south && a.released==0;
            edge_=edge_ || a.pressed==south;
        } else if (a.sequence==8) {
            good_ &= a.pressed==0 && a.buttons==0 && a.released==south;
        } else {
            good_=false;
        }
        GamepadSnapshot too_small;
        too_small.size=1;
        good_ &= context.read_gamepad(too_small)==Result::invalid_argument;
    }
    void on_frame(Context& context,Frame& frame) override {
        GamepadSnapshot p;
        const auto r=context.read_gamepad(p);
        good_ &= r==Result::unavailable ||
            (wants_pad && r==Result::success && p.pressed==0 && p.released==0);
        frame.clear_color={good_?1.F:0.F, keyboard_?1.F:0.F, edge_?1.F:0.F, 1.F};
    }
};
}
#if (VICE_GAMEPAD_FIXTURE_MODE&1)
extern "C" VICE_GAME_MODULE_EXPORT void vice_enable_local_first_person_v1() noexcept {}
#endif
#if (VICE_GAMEPAD_FIXTURE_MODE&2)
extern "C" VICE_GAME_MODULE_EXPORT void vice_enable_gamepad_v1() noexcept {}
#endif
extern "C" VICE_GAME_MODULE_EXPORT bool vice_game_module_load(
    std::uint32_t version,const HostApi* host,ModuleApi* out) noexcept {
    constexpr auto extent=wants_pad?host_api_v1_gamepad_extent:
        wants_camera?host_api_v1_local_first_person_extent:host_api_v1_legacy_extent;
    if (!host || host->size!=extent) return false;
    if constexpr (wants_pad || wants_camera)
        if (bool(host->request_local_first_person)!=wants_camera) return false;
    if constexpr (wants_pad)
        if (!host->read_gamepad) return false;
    return detail::load<GamepadFixture>(version,host,out);
}
