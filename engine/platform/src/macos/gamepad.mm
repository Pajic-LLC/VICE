#include <vice/platform/gamepad.hpp>
#import <GameController/GameController.h>

namespace vice::platform {
namespace {
class AppleGamepad final : public GamepadDevice {
public:
    RawGamepad sample() noexcept override {
        @autoreleasepool {
            NSArray<GCController*>* controllers=[GCController controllers];
            if (bound_!=nil) {
                for (GCController* controller in controllers)
                    if (controller==bound_ && controller.extendedGamepad!=nil)
                        return read(controller.extendedGamepad);
                bound_=nil;
                return {}; // Never turn a disconnected gesture into a replacement.
            }
            for (GCController* controller in controllers) {
                if (controller.extendedGamepad==nil) continue;
                bound_=controller;
                return read(controller.extendedGamepad);
            }
            return {};
        }
    }
private:
    static RawGamepad read(GCExtendedGamepad* pad) noexcept {
        RawGamepad p;
        p.connected=true;
        auto mark=[&](GamepadButton b,GCControllerButtonInput* button){
            if (button!=nil && button.isPressed) p.buttons|=gamepad_mask(b);
        };
        mark(GamepadButton::face_south,pad.buttonA);
        mark(GamepadButton::face_east,pad.buttonB);
        mark(GamepadButton::face_west,pad.buttonX);
        mark(GamepadButton::face_north,pad.buttonY);
        mark(GamepadButton::left_shoulder,pad.leftShoulder);
        mark(GamepadButton::right_shoulder,pad.rightShoulder);
        mark(GamepadButton::dpad_up,pad.dpad.up);
        mark(GamepadButton::dpad_down,pad.dpad.down);
        mark(GamepadButton::dpad_left,pad.dpad.left);
        mark(GamepadButton::dpad_right,pad.dpad.right);
        if (@available(macOS 11.0, *)) {
            mark(GamepadButton::left_thumb,pad.leftThumbstickButton);
            mark(GamepadButton::right_thumb,pad.rightThumbstickButton);
        }
        if (@available(macOS 11.0, *)) {
            mark(GamepadButton::view,pad.buttonOptions);
            mark(GamepadButton::menu,pad.buttonMenu);
        }
        p.left_x=pad.leftThumbstick.xAxis.value;
        p.left_y=pad.leftThumbstick.yAxis.value;
        p.right_x=pad.rightThumbstick.xAxis.value;
        p.right_y=pad.rightThumbstick.yAxis.value;
        p.left_trigger=pad.leftTrigger.value;
        p.right_trigger=pad.rightTrigger.value;
        return p;
    }
    __strong GCController* bound_=nil;
};
}
std::unique_ptr<GamepadDevice> GamepadDevice::create(){
    return std::make_unique<AppleGamepad>();
}
} // namespace vice::platform
