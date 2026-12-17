#pragma once

namespace vice::reference {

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
