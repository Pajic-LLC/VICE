#pragma once

#include <string_view>

namespace vice::reference {

// A multi-view sequence carries temporal history across different poses and
// cannot be treated as a settled sample of one view.
[[nodiscard]] constexpr bool valid_final_frame_request(std::string_view setting,
    bool gameplay, bool single_fixed_camera, bool timing_only, unsigned count,
    bool realtime) noexcept {
    return setting == "1" && gameplay && single_fixed_camera && !timing_only && count >= 2U && !realtime;
}

// In this optional schedule earlier frames stay in beauty mode. The terminal
// frame is the only readback and may switch to a lighting diagnostic.
struct FinalFrameCapture {
    bool capture = false;
    bool select_diagnostic_view = false;
    bool read_display = false;
};

[[nodiscard]] constexpr FinalFrameCapture final_frame_capture(
    const unsigned frame, const unsigned frame_count, const bool beauty
) noexcept {
    if (frame_count == 0U || frame != frame_count - 1U) return {};
    return {.capture = true, .select_diagnostic_view = !beauty, .read_display = beauty};
}

} // namespace vice::reference
