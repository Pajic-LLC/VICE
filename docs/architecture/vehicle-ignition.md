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

## Optional authored crank torque on force-driven vehicles

The fixed-force compatibility controller has no gear-dependent traction:
a normalized throttle is multiplied by the scene's authored `Vehicle.drive_force`.
Games that author an actual torque curve can explicitly opt in to
`CouplingProfile::torque` (`WheelTorqueTune`). The force-actuator envelope
must equal that exact authored vehicle's drive_force in Newtons; it is not a
universal vehicle default. The authored torque knots, driveline efficiency,
converter approximation, pedal response and speed envelope are per-car data.

When opted in, pass the existing authoritative `Handling::transmission_pedal()`
as the fourth `ResolvedDrive` value. That signed pedal preserves reverse/service
braking and skid authority, but does not reuse the legacy fixed-force speed
attenuation or power ramp. Invalid or opposite commands still cannot authorize
force; the currently admitted neutral rev uses raw demand, brake-release
launch remains explicit and continuous, and unoccupied coast does not acquire
driver force or brakes. Legacy callers and default opt-out retain prior
behavior.

One simulated crank and gear estimate drives both the existing motor-bank
parameters and the force command: map the authored torque at modeled RPM through
the actual chosen gear ratio, final drive, wheel radius, efficiency and a
bounded converter approximation, with the same shift cut as audible load.
Normalize the result by the proven authored actuator cap. `requested_force_n`
is that signed requested force before the existing native per-wheel grip limit,
not a measured wheel force. Realized normal/lateral/longitudinal force and
actual speed are authoritative solver readbacks. This remains a four-contact
ray-suspended force model, not a detailed gearbox, physical crank sensor,
individual driven axle simulation, or licensed real-vehicle calibration.
No sound data or radio behavior changes.

### Brake-sensitive automatic shifts

An optional `MotorTune::brake_downshift_rpm` specifies the closed-throttle
downshift point at full braking, from 1.5 times idle up to (exclusive) the
RPM limit. Zero retains the original coast behavior. The threshold and
permitted lower-gear shaft speed interpolate with brake pressure, with a
ceiling of 91% of the limiter at full brake. The existing grounded check,
hold timer and shift cut still apply. This changes the gear estimate without
injecting throttle. A CombustionVoice can independently accent the shift.
