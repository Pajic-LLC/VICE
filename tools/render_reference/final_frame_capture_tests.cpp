#include "final_frame_capture.hpp"

using vice::reference::final_frame_capture;

constexpr auto settle = final_frame_capture(16, 18, false);
static_assert(!settle.capture && !settle.select_diagnostic_view && !settle.read_display);
constexpr auto channel = final_frame_capture(17, 18, false);
static_assert(channel.capture && channel.select_diagnostic_view && !channel.read_display);
constexpr auto control = final_frame_capture(17, 18, true);
static_assert(control.capture && !control.select_diagnostic_view && control.read_display);
static_assert(!final_frame_capture(18, 18, true).capture);
static_assert(!final_frame_capture(0, 0, true).capture);

int main() {}
