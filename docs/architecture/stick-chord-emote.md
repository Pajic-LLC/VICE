# Optional observed stick-click chord and gesture intent

`vice/runtime/stick_chord.hpp` and `vice/runtime/gesture_emote.hpp` are
header-only game-facing helpers. They neither change the module ABI nor poll a
device. Opt-in consumers read the existing accepted-update `GamepadSnapshot`
and supply the actual monotonic update-observation timestamp in microseconds.
Read once per fixed gameplay update, not at render time. An unavailable,
noncontiguous, ambiguous, unarmed or unfocused sample cancels. The caller
supplies cancellation for modal/context loss and explicitly resets a replaced
input session. No synthetic release arises from device loss.

Only two stick clicks still both held together in a valid observed sample
within the 80 ms reservation window authorize the chord. Original single-click
actions consume only the returned ordinary fields, not both those fields and
raw snapshot edges. A lone click can be delayed to disambiguate; a late second
click cannot steal a forwarded hold. No click can be inferred during an
unobserved interval, and the sampled snapshot cannot establish precise raw
hardware edge timing or capture short taps entirely between provider polls.
An observed gap longer than the window never authorizes a simultaneous
combined press. An explicit disabled chord gate forwards ordinary observed clicks immediately
(after normal neutral rearm); cancel any already reserved hold on disable.
Consumers must not substitute an arbitrary render timestamp or
fake controller hardware support.

The gesture machine advances one step per accepted 120 Hz gameplay update.
A reviewed intro plus recovery must last 48–72 ticks (about half a second), and
the reviewed periodic loop must last 1–600 ticks. Release during intro completes
a tap; genuine release during loop returns the recovery phase with the last
observed loop phase. Hold emits a single loop entry, never repeated restarts.
Ordinary movement or another owning context may cancel immediately. Unreviewed
clips disable the gesture. The consumer must independently verify authored
clip durations, seamless loop endpoints, visible pose recovery and playback
blending. This interface has no rig IDs, animation writes, body/movement
authority, assets, or audio. No native rendering, hardware timing or specific
gesture/choreography validation is implied.

Portable tests: compile `tests/runtime_stick_emote_tests.cpp` as C++20 with
`engine/runtime/include` on the include path, assertions enabled, or configure
`tests/stick_emote` with CMake and run CTest. Exact runtime polling and native
device/playback verification remain separate release gates.

Games with distinct tap and held-dance assets use the `StickChord` observation
routing directly and select their own reviewed tap/hold state machine. In
particular a hands-only tap must be decided on genuine short release; neither
intro footwork nor locomotion should be started merely by pressing the chord.
The shared generic `GestureEmote` intro/recover option is not a mandate to use
the same clip for a short tap. No gameplay or specific animation is enabled by
installing these headers.
