# 0039 Crank-synchronous vehicle audio

Status — opt-in development API

## Context

A single speed-pitched loop cannot distinguish neutral revs, acceleration,
closed throttle and shifts. Starting each recording when it becomes audible
also loses the firing phase and creates discontinuities.

## Decision

Modules exporting `vice_enable_motor_audio_v1` can bind a world emitter to
a bounded set of existing mono 48 kHz sound resources. The optional callbacks
are appended to the host API. Earlier modules retain their original extent.
Bind in initialization, including after restoring a checkpoint. Each layer
has a gain, a positive integer count of crank revolutions and a bank number.
Order each bank by increasing RPM, computed from turns and sample count.
Supply coast (0) and drive (1). Induction (2) is optional. Author phase-aligned
loops spanning a whole number of firing cycles.

The module supplies RPM, load, induction and master gain via control_motor.
The mixer ramps between commands over one audio block, integrates speed once
per sample, then reads the two adjacent recordings per bank at that crank
angle. It crossfades coast and drive by load, adds induction independently
and applies the emitter's normal distance and stereo gains. Emitters bound
as motors are exclusive with conventional controls and broadcast programs.

## Consequences

For a bound motor, emitter time stores accumulated revolutions divided by
60. This survives world snapshots. Module transient state, including gear
and throttle smoothing, is reconstructed by the game. No new asset format
or mandatory device dependency is needed. The optional MotorDrive helper
estimates speed and load from a force-driven vehicle. It never commands
physics. Games with a simulated crank can send measured values directly.

The implementation assumes periodic PCM with compatible phase and bandwidth.
Very short recordings can still expose repeated noise. Test steady throttle
and lift in addition to verifying the sample clock and invalid input handling.

## Optional motor acoustics extension

Export `extern "C" VICE_GAME_MODULE_EXPORT void vice_enable_motor_acoustics_v1() {}`
to enable the original bank callbacks plus the two new callbacks below.
The previous motor and developer HUD extents stay unchanged.

* After binding a motor, call `motor_path(output, radial_mps, cabin, cutoff_hz)`.
  Supply signed relative radial speed along the listener-to-source axis in
  [-150,150] m/s, positive receding. Supply zero for co-moving cameras or
  cuts. The received phase rate scales by 343/(343+radial_mps). Bank selection
  still uses mechanical RPM. The emitter clock now represents received turns.
  Cabin routing blends from normal world panning (0) to centered (1) for an
  active emitter. The one-pole low pass accepts 50–24000 Hz, with 24000
  bypassing it. Controls and stereo gains ramp across the next audio block.
* Call `motor_cue(output, sound, gain)` on an event edge to play one cooked
  mono sound once through the same path, independent of the looping bank gain.
  Gain is in [0,1]. A new cue replaces the old one. Use zero with a valid
  resource to cancel. Author soft edges. The cue advances even out of earshot.
  Rebind after restore. Filter memory, cue position and paths are transient.
* Optional `vice/runtime/combustion_voice.hpp` maps the ignition lifecycle
  and linked drive into cue edges and a bank envelope. Configure one
  CombustionVoice per combustion car. Start with emitter gain zero. Call
  step once per 120 Hz tick, trigger the authored starter on start_cue,
  cancel on cancel_cue and trigger release on stop_cue. Feed returned RPM,
  load, boost and scaled gain to control_motor. Time the starter recording
  to cover the full ignition delay plus blend_ticks. Author fast idle,
  idle decay, rundown time and downshift load per car. These presentation
  transients never authorize traction or override the simulated gear.
  No environmental reflections, propagation delay or physical cabin model
  are inferred from the scene.

## Optional belt-driven induction control

Include `vice/runtime/induction_voice.hpp` for a belt-driven induction layer
whose audible pressure follows admitted pedal and RPM separately from the
torque cut. Configure an InductionVoice per car. Step once per 120 Hz tick
with the linked drive, absolute authorized pedal before the cut (zero on
service brake) and engine readiness. Use the output gain for the induction
input to control_motor. The envelope has separate opening and closing times,
a free-rev scale and a retention fraction during a loaded shift. Releasing
the pedal vents even during a shift. Loss of authority silences it immediately.
The optional tip_in edge can trigger a short intake cue. The caller selects
the sound and decides priority over other cues. The existing crank clock
still determines the pitch of the bank. No measured boost, extra torque or
turbocharger inertia is implied by this envelope.

## Recorded sweeps

A module exporting `vice_enable_motor_take_v1` gets the motor and acoustics
extensions plus `motor_take(output, sound, seconds, blend)`. The module maps
its load, gear and RPM to a target time each tick. Keep at least 100 ms of PCM
on either side of the target. Invalid commands leave the prior target intact.
The installed command persists until replaced. Blend zero restores the
underlying bank, whose crank clock continues throughout.

The mono 48 kHz recording plays at its recorded pitch with the same Doppler
as the bank. When drift exceeds 60 ms or the source changes, a bounded
correlation search within 10 ms of the request selects the next read position.
A 14 ms overlap eases the transition. The recording replaces a fraction of
the bank before motor gain, events and the listener filter. Preview and advance
share the existing transactional history. Long holds can repeat small parts
of a sweep. Use steady bank layers where the recording has no matching pull.

## Sustained induction and pedal release

Bank 3 is optional independent induction. Its crank-synchronous layers use
the same boost command as bank 2, but enter after the recorded sweep blend.
This keeps a separately recorded rotating assembly audible even when the
body comes entirely from a sweep. Bank 2 still fades with the looped body.
Leave headroom when mixing independent layers with a full-scale take.
The existing motor gain, listener path and Doppler apply to both routes.

For modules driving a take at 120 Hz, the optional `SweepMotion` helper
returns a blend multiplier. Feed it the source time and whether the vehicle
is pulling. It falls back to sustained loops when progress stalls, rejects
alternating seek jitter, and resets on lift. It does not control pitch.
`InductionVoice` also exposes the pre-decay gain once when the pedal drops
below the rearm threshold after an opening. Use this value to scale a
recorded release. A transmission cut alone does not trigger that event.

## Automatic shift recovery

An optional positive `InductionProfile::shift_recovery_seconds` sets the
attack time constant after a torque cut. The normal closing envelope still
applies during the cut. A pedal edge during the cut can trigger once after
re-engagement if the pedal remains open. Release cancels the pending attack.
The default zero preserves the original response.

For a recording with a clearly audible rotating tone, keep one source for
that tone. A crank-synchronous bank 3 layer can run with a body-only sweep
and no bank 2. Check the recorded body for residual whine before adding an
independent layer. Unsynchronized recordings of the same assembly can
produce two distinct pitches even when both follow the same RPM command.

### Holding induction under load

With a single crank-synchronous layer, set InductionProfile::pressure_variation
to a fractional depth in [0, 0.5] to add filtered pressure drift and flutter.
This modulates presentation gain only, bounded at unity. Allow headroom
with the pedal or free-rev gain for positive excursions. Use distinct nonzero
pressure_seed values for nearby vehicles. The default zero depth preserves
existing playback. The release value is still stored bypass pressure.

### Shift direction

Set `upshift_fall_seconds` to give powered upshifts a faster bypass decay
than a pedal lift. An optional `downshift_gain` models the brief intake
opening of an automatic rev match. It follows positive crank acceleration
during the lower-gear cut and fades when the shaft settles. Both controls
default to zero. Drive one induction layer with the resulting gain. These
settings never modify gear, torque, crank phase or pedal events.

### Crossfading independent RPM recordings

The default linear RPM fade preserves the level of matching waveforms.
Two unrelated recordings at the same RMS lose about 3 dB halfway through
that fade. For an independent pair, OR `MotorLayer::equal_power` into the
higher layer's `bank` field. The mixer divides both linear weights by their
Euclidean length so their squared sum stays at unity. The flag affects
only the interval below that layer. It changes neither the coast/drive
load fade nor the crank clock. Leave headroom for coincident peaks and
keep phase-aligned pairs linear.

The first layer of each bank must have no flags. Unsupported bits reject
the binding. The layout is unchanged. Older engines reject flagged banks,
so use the matching engine when opting in.

### Native playback start

A fixed-step host can set `VICE_GAMEPLAY_AUDIO_SYNC=1` to exclude cold
first-frame rendering and device setup from the next simulation interval.
Previously a long first draw could enqueue 30 ticks of obsolete sound
before the device consumed a single gameplay block. On successful device
start only, rebase the wall clock once and prime 6,144 silent stereo frames
(128 ms at 48 kHz) instead of 2,048. The reserve covers initial update
jitter. It is a queue target, not a measurement of speaker latency.

Pending input is delivered on its next eligible tick. No samples are
dropped to catch up. Subsequent stalls and the completion-to-completion
frame trace remain observable. Variable-step, unavailable-device, offline
and default launches keep their previous timing.
