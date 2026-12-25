#include <vice/platform/gamepad.hpp>
#include <windows.h>
#include <xinput.h>
#include <bit>
#include <chrono>
#include <initializer_list>

namespace vice::platform {
namespace {
class WindowsGamepad final : public GamepadDevice {
public:
    WindowsGamepad(){
        // Never search a game or working directory for the platform provider.
        for (auto name : {L"xinput1_4.dll",L"xinput9_1_0.dll"}) {
            library_=LoadLibraryExW(name,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (!library_) continue;
            state_=std::bit_cast<GetState>(GetProcAddress(library_,"XInputGetState"));
            if (state_) break;
            FreeLibrary(library_);library_=nullptr;
        }
    }
    ~WindowsGamepad() override { if (library_) FreeLibrary(library_); }
    [[nodiscard]] bool available() const noexcept { return state_!=nullptr; }
    RawGamepad sample() noexcept override {
        if (!state_) return {};
        XINPUT_STATE state{};
        if (bound_!=XUSER_MAX_COUNT) {
            if (state_(bound_,&state)==ERROR_SUCCESS) return read(state.Gamepad);
            bound_=XUSER_MAX_COUNT;
            next_scan_={};
            return {};
        }
        const auto now=std::chrono::steady_clock::now();
        if (now<next_scan_) return {};
        next_scan_=now+std::chrono::milliseconds(400);
        for (DWORD i=0;i<XUSER_MAX_COUNT;++i)
            if (state_(i,&state)==ERROR_SUCCESS) {
                bound_=i;
                return read(state.Gamepad);
            }
        return {};
    }
private:
    static float axis(SHORT v) noexcept {
        return v<0?float(v)/32768.F:float(v)/32767.F;
    }
    static RawGamepad read(const XINPUT_GAMEPAD& g) noexcept {
        RawGamepad p;
        p.connected=true;
        auto mark=[&](GamepadButton b,WORD native){
            if (g.wButtons&native) p.buttons|=gamepad_mask(b);
        };
        mark(GamepadButton::face_south,XINPUT_GAMEPAD_A);
        mark(GamepadButton::face_east,XINPUT_GAMEPAD_B);
        mark(GamepadButton::face_west,XINPUT_GAMEPAD_X);
        mark(GamepadButton::face_north,XINPUT_GAMEPAD_Y);
        mark(GamepadButton::left_shoulder,XINPUT_GAMEPAD_LEFT_SHOULDER);
        mark(GamepadButton::right_shoulder,XINPUT_GAMEPAD_RIGHT_SHOULDER);
        mark(GamepadButton::dpad_up,XINPUT_GAMEPAD_DPAD_UP);
        mark(GamepadButton::dpad_down,XINPUT_GAMEPAD_DPAD_DOWN);
        mark(GamepadButton::dpad_left,XINPUT_GAMEPAD_DPAD_LEFT);
        mark(GamepadButton::dpad_right,XINPUT_GAMEPAD_DPAD_RIGHT);
        mark(GamepadButton::view,XINPUT_GAMEPAD_BACK);
        mark(GamepadButton::menu,XINPUT_GAMEPAD_START);
        mark(GamepadButton::left_thumb,XINPUT_GAMEPAD_LEFT_THUMB);
        mark(GamepadButton::right_thumb,XINPUT_GAMEPAD_RIGHT_THUMB);
        p.left_x=axis(g.sThumbLX);p.left_y=axis(g.sThumbLY);
        p.right_x=axis(g.sThumbRX);p.right_y=axis(g.sThumbRY);
        p.left_trigger=float(g.bLeftTrigger)/255.F;p.right_trigger=float(g.bRightTrigger)/255.F;
        return p;
    }
    HMODULE library_=nullptr;
    using GetState=DWORD (WINAPI *)(DWORD,XINPUT_STATE*);
    GetState state_=nullptr;
    DWORD bound_=XUSER_MAX_COUNT;
    std::chrono::steady_clock::time_point next_scan_{};
};
}
std::unique_ptr<GamepadDevice> GamepadDevice::create(){
    auto device=std::make_unique<WindowsGamepad>();
    if (!device->available()) return {};
    return device;
}
} // namespace vice::platform
