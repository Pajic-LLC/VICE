# Shared module radio wheel

The original eight-slot radial radio selector presentation is available to
game modules under `vice/runtime/radio/`. It is a module-local, header-only SDK
helper, not a new host ABI, platform polling system, station catalogue, or mixer.
The same station program remains authoritative in each game's existing radio
receiver. Modules own their existing track admission and tune/Off callbacks.

* `keyboard_wheel.hpp` produces ordered semantic T hold/release, mouse aim, arrow
  cycle, 0 Off, Escape cancel. It cannot open outside an authoritative eligible
  cabin or steal a controller-owned wheel. Arrow releases still clear movement.
* `wheel_selection.hpp` provides the pure original clockwise sector, .48 radial deadzone,
  .59 sector hysteresis, empty-versus-Off, cycle and modal ownership logic.
  Modules with an existing observed pad router consume its pure Selection;
  modules with raw authoritative GamepadSnapshot support can consume Selector
  exactly once per update, with explicit eligibility and observed sequence/edges.
* `wheel_view.hpp` is a borrowed, validated sparse eight-slot view. Empty is not
  Off; tuned and hover are distinct. Hover metadata must come from the admitted
  receiver's actual current program, not a fabricated preview. No names/media
  are embedded in the SDK.
* `native_wheel.hpp` uses the owner process's current native game window: the
  Cocoa CAMetalLayer on the main thread or the Win32 foreground VICE platform
  window, without touching unrelated windows or global hooks. It reports
  presented, hidden or unavailable; a failed render or reposition closes the
  stale overlay. Unsupported platforms must never claim visible presentation.
* `request_focus` requests the original local offline focus/blur only after
  actual presented status and an available host capability. The host remains
  authoritative about gameplay timing; the UI never changes radio clock time.

Keep borrowed strings valid for the synchronous call, and each cached PNG
immutable and alive for its catalogue lifetime. Call `shutdown` on catalogue
replacement/module unload, on the owning UI thread. Game pad ownership and the
actual selection/commit path must use observed controls and existing receiver
admission; do not treat a missing catalogue, empty wedge or unsupported device
as a successful receiver.

The portable test exercises semantic edge order, sparse validation and explicit
capability behavior. Native Mac/Windows build checks compile the real presentation
implementation, but do not establish that a real window or audio device rendered
or played. Those require an actual qualified interactive test. The SDK contains
no protected tracks, local catalogue paths, branding assets or private scene data.
