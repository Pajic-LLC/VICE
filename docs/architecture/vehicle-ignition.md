# Optional vehicle ignition and force-driven powertrain linkage

The header `vice/runtime/vehicle_ignition.hpp` provides a per-instance, opt-in
ignition lifecycle. Existing consumers keep their current control behavior
unless they opt in. Supply a validated carrier identity, authoritative driver
ownership, actual measured signed vehicle speed, and an explicit authored
startup duration in 120-Hz simulation ticks. No default game input bindings,
vehicle-specific settings, resource identities, audio banks or timing are
inferred. The shared actor/vehicle registry remains the authority for attachment
and genuine game-owned NPC driver admission.

- A settled unoccupied vehicle is off. A player taking an off vehicle stays off
  until a new eligible accelerator edge. A held pedal through entry, modal
  ownership or lost input must release before starting.
- A verified NPC-driven vehicle is already ready. Direct takeover preserves a
  running vehicle; a stopped and unoccupied vehicle powers down. A coasting
  unoccupied vehicle gets no driver torque and goes off when settled.
- Each vehicle supplies its own startup timing, powertrain kind and optional
  combustion gain floor. An electric profile uses a quiet ready transition, not
  a combustion voice. Startup remains independent of radio transport. While
  starting, traction is blocked; valid starter time is simulation time, not
  render frames or wall clock.
- Leaving, an invalid owner observation, or explicit input-authority cancellation
  cancels a partially completed start. A caller can explicitly request manual
  shutdown while parked; moving shutdown is rejected. Do not bind a new button
  without consumer design.
- The ignition output's combustion voice gain is only a presentation multiplier.
  Keep the game radio on its existing listener and program clock. With the
  current optional motor V1 API, a muted voice may advance its silent internal
  crank angle; engine-off here means no authorized traction or audible motor.

`vice/runtime/motor_drivetrain.hpp` is a separate opt-in adapter for **force-driven
game vehicles**. The current solver provides measured chassis m/s and wheel
contacts/forces; it does not simulate a physical crank, gearbox or individual
wheel angular RPM. The adapter uses one existing `MotorDrive` estimated
powertrain state, preserving the caller's audio bank and its crank phase.
Its estimated gear shift cut is also applied to the existing accepted Handling
force demand; the audio load and vehicle torque no longer pretend to change
gear independently. Ordinary consumer speed/steering/braking control and
actual tire grip remain authoritative. Engine readiness and authority to apply
force are separate arguments. A ready but unoccupied/coasting vehicle keeps its
speed-coupled estimate with zero driver demand and no authorized force/brake
command; never apply an output when `force_authorized` is false. A parked
off/starting driver's torque hold remains the ignition caller's explicit policy.

A game may explicitly enable a bounded arcade stationary neutral-rev launch:
the held handbrake stops propulsion while the existing motor estimate revs.
A fresh release with the same forward pedal held, low measured speed and
actual ground contact retains pitch through a brief authored converter-take-up
window. It bypasses only the generic brake-release ramp, never exceeds the
player's requested throttle, and ends on release, opposing demand, loss of
contact, speed limit or elapsed simulation ticks. Reverse and ordinary
driving remain on the game's existing controller. This is a virtual force
model and not a measured mechanical transmission or operating procedure for a
real car.

A caller chooses induction onset/full RPM in its explicit MotorTune to match
the desired response of its own licensed or user-provided bank. Do not create
replacement recordings to mask control mismatch. Use actual input/torque/gear
logs and separate native listening to evaluate behavior. Existing bank data,
audio program clock and user-provided media are unchanged.
