# Vehicle cabin and contact feedback

Export vice_enable_cabin_v1 in a game module to use submit_stereo and scaled_pose. The two callbacks extend the host table. Old hosts and modules without the extension keep their existing interface. Include vice/runtime/vehicle_cabin.hpp for reusable steering, stereo, thermal and plume helpers.

## Radio path

Supply one interleaved stereo block of finite floats in [-1,1] at 48 kHz per update, 400 frames at 120 Hz. The next nonzero presentation advance consumes the block once. Last valid submission wins. Preview reads are repeatable. Missing frames are silent and surplus frames are discarded. The maximum is 12000 frames. The bus is transient, shares the existing device mix, and applies a soft peak knee only while supplied. No private media belongs in the engine.

StereoCursor reads seekable interleaved little-endian signed PCM16 cue files on little-endian systems. Use a cue under 2 GiB for portability. Select the track from a game-owned program clock and supply a frame offset. Read only audible stations and advance the others logically. Open and read are synchronous on the calling thread. Stage files locally or provide asynchronous prefetch for slow media. The game owns playlists and restores their phase after a save. CabinStereo accepts normalized stereo, an inside fraction and volume. Each listener owns its own filter state. Bass, presence, width and early reflections are game tunable.

## Transient effects and steering

Use scaled_pose for visual-only entities with absolute positive scales up to 100. Normal pose updates leave scale unchanged. TireHeat integrates slip speed in m/s and normal force in N at each tire, accumulating fractional emission credit. Store particles in world coordinates. Sample plume over their life to obtain size, rise and a density envelope for game-selected material variants. Do not apply tire emission to unloaded contacts. Separate exhaust rate and energy from tire heating.

RoadSteering takes a signed intent, longitudinal speed in m/s and seconds. Calibrate wheelbase in metres and lock in radians to the simulated chassis. Corner acceleration and compliance limit the steering request. No force or automatic yaw correction is applied. Use drive_tires to tune axle bias, braking, breakaway and handbrake separately.

## Monitoring and friction

Set CabinVoicing::direct_outside to crossfade back to the original stereo program at zero cabin mix. Leave it false for a source heard through a closed vehicle shell. The optional rear_fill adds delayed energy from the same side. Select the cabin fraction from the active listener and keep program transport running across view changes.

Include vice/runtime/brake_contact.hpp and use a BrakeContact with a distinct seed per wheel. Call step once per 48 kHz sample with normalized applied effort, tread speed in metres per second and wheel radius in metres. Feed zero effort for unloaded wheels. Mix the returned signal with other stereo sources before submitting one block. Tire slide is a separate source. The model excites damped resonances with speed-modulated friction and releases on stopping.

Motor room sends use two early wall paths and four damped feedback delays. Keep updating the spatial voice after leaving an enclosure with zero send and nonzero decay to hear the remaining tail.

## Recorded engine and brake layers

For a softer transition between idle and load, keep an `ExhaustLoad` from
`combustion_voice.hpp` per motor. At 120 Hz pass normalized demand, shaft
RPM and the shift cut flag to `step`. Use its output for the load crossfade
only. Preserve the actual RPM and independent induction gain. The response
builds faster at high RPM and releases quickly during a shift. Author both
banks down to idle with a common firing phase so the first pedal movement
does not switch to an unrelated recording.

For recorded friction, keep one `BrakePressure` from `brake_contact.hpp`
per vehicle. At 120 Hz pass normalized effort, speed in m/s and the fraction
of wheels touching the road. Continue updates when coasting. The returned
gain follows pressure and measured slowing, releases progressively and fades
to zero at rest. Apply it to the additional friction layers. Keep ordinary
road noise separate. Neither envelope changes vehicle controls or physics.

## Service braking

Call `ServiceBrake::step` from `drive_feedback.hpp` once per 120 Hz update
with the latest vehicle observation, normalized pedal travel, configured
brake force in newtons, estimated tire friction coefficient and front bias.
Pass the resulting pressure and front share to the tire controls. Keep
parking, reverse admission and the stationary hold under driver policy.

Pressure uses the same `BrakePedalSettings` and pedal curve as `Handling`,
configurable with `ServiceBrake::configure`. It builds full pressure in
40 ms by default and releases at 9/s. Pass raw pedal travel, not the output
of another brake ramp, so the curve is applied only once. Pressure responds
to load transfer and tapers at walking speed. The controller estimates remaining longitudinal grip from
the previous lateral forces. It cannot predict a surface change or detect
individual wheel lock. The tire solver still enforces the contact limits.

Use `grip_use` to blend tire recordings under braking or cornering. It
measures the fraction of the estimated force capacity in use by grounded
wheels, including longitudinal forces when wheel spin is zero. Gate friction
audio separately with speed and pedal effort. Coast and release updates
are required even when the service brake is disengaged.

### Driver seat and rolling sound

At 48 kHz, set `CabinVoicing::speaker_mix` from zero (existing voicing)
to one for a front pair with delayed, filtered opposite-ear paths, a
shared bass path and early glass, door and rear reflections. Set
`seat_offset` in [-1,1] (negative for a seat on the left). In this
path bass, reflection and rear_fill control the sub and reflections.
The legacy presence and width controls apply to the legacy path.
Set direct_outside for stereo pass-through and use the actual driver
camera as the cabin target. Keep feeding the processor during camera
changes so the transition can finish.

Step `RoadTexture` at 120 Hz with the vehicle snapshot and solved tire
motion. Use tread to scale rolling noise from loaded wheels, air to
scale airflow with speed and breakaway to blend rear slip response.
These values have no automatic effect on the mixer or tire forces.

### Tire recordings and smoke

Call `BrakeSlip::step` once per 120 Hz update, including at rest. Pass
normalized brake effort, grip utilization, signed speed in metres per
second and grounded fraction. A true return starts a recording on an
independent emitter. Use level and pitch on subsequent updates, including
release. Bound broadcast programs keep their own transport and cannot
follow pitch. This event represents high tire loading, not a wheel lock.

For smoke use `TireHeat` at the contact patch to drive a bounded wake.
Pass elapsed age and lifetime in seconds, normalized energy at emission
and a suspended flag to `tire_plume`. It returns radius, opacity and
additional vertical offset. Assign short lifetimes to dense cores and
longer ones to suspended particles. Existing plume behavior is unchanged.
