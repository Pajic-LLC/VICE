#include "final_frame_capture.hpp"

using vice::reference::final_frame_capture;

using vice::reference::valid_final_frame_request;
static_assert(valid_final_frame_request("1", true, true, false, 2, false));
static_assert(!valid_final_frame_request("0", true, true, false, 2, false));
static_assert(!valid_final_frame_request("1", false, true, false, 2, false));
static_assert(!valid_final_frame_request("1", true, false, false, 2, false));
static_assert(!valid_final_frame_request("1", true, true, true, 2, false));
static_assert(!valid_final_frame_request("1", true, true, false, 1, false));
static_assert(!valid_final_frame_request("1", true, true, false, 2, true));

constexpr auto settle = final_frame_capture(16, 18, false);
static_assert(!settle.capture && !settle.select_diagnostic_view && !settle.read_display);
constexpr auto channel = final_frame_capture(17, 18, false);
static_assert(channel.capture && channel.select_diagnostic_view && !channel.read_display);
constexpr auto control = final_frame_capture(17, 18, true);
static_assert(control.capture && !control.select_diagnostic_view && control.read_display);
static_assert(!final_frame_capture(18, 18, true).capture);
static_assert(!final_frame_capture(0, 0, true).capture);

int main() {}
