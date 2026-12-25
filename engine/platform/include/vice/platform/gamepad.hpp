#pragma once
#include <cstdint>
#include <memory>

namespace vice::platform {
// Physical positions, not a game's actions or platform-specific labels.
enum class GamepadButton : std::uint32_t {
    face_south=1U<<0U, face_east=1U<<1U, face_west=1U<<2U, face_north=1U<<3U,
    left_shoulder=1U<<4U, right_shoulder=1U<<5U, dpad_up=1U<<6U, dpad_down=1U<<7U,
    dpad_left=1U<<8U, dpad_right=1U<<9U, view=1U<<10U, menu=1U<<11U,
    left_thumb=1U<<12U, right_thumb=1U<<13U,
};
[[nodiscard]] constexpr std::uint32_t gamepad_mask(GamepadButton b) noexcept {
    return static_cast<std::uint32_t>(b);
}
struct RawGamepad {
    bool connected=false;
    std::uint32_t buttons=0;
    float left_x=0,left_y=0,right_x=0,right_y=0,left_trigger=0,right_trigger=0;
};
// A single sticky local controller; no global hook, pairing, game actions,
// haptics or background polling. Only an opted-in interactive host creates it.
class GamepadDevice {
public:
    virtual ~GamepadDevice() = default;
    [[nodiscard]] static std::unique_ptr<GamepadDevice> create();
    // Axes right/up positive, triggers unipolar. An observed removal always
    // emits one disconnected sample before another controller is selected.
    [[nodiscard]] virtual RawGamepad sample() noexcept=0;
};
} // namespace vice::platform
