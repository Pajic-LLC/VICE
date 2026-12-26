# 0039 Crank-synchronous vehicle audio

Status — local candidate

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
