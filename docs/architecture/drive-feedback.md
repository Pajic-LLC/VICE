# Opt-in drive feedback

Export `vice_enable_drive_v1` and include `vice/runtime/drive_feedback.hpp`.
The original vehicle callback and saved world format remain supported. A
legacy control command clears transient wheel spin. A restored simulation
starts with rolling tires. Reapply the profile on every authorized update.

* Use `driving_pad` on armed snapshots. The radio selector owns the look
  stick while open. The driving axes remain independent. Use Handling to
  brake through zero before reversing. A brake stand must be admitted
  explicitly by the game, with driven torque and service brake together.
* Use `drive_tires` in place of control_vehicle. Front fractions of drive
  and brake force are independent. A rear parking brake can lock the rear
  without braking the front. Effective mass is reflected rotating inertia
  divided by squared tire radius in kg per wheel. Grip falls toward
  sliding_grip times the load-dependent bound. Roll relief moves a fraction
  of the lateral impulse up to chassis height. It never corrects orientation.
* Feed the returned prior contact speeds to RoadFeedback once per step.
  Use scrub for tire effects, spin_mps plus road speed for wheel phase,
  and couple after drivetrain estimation and before submitting force and
  audio. The optional governor adds a bounded fraction of measured spin to
  road speed for earlier shifts. VehicleWake stores expiring world-space
  exhaust and tire particles for game-authored meshes. This approximates wheel overspeed,
  without differential simulation or a physical clutch. Tune each vehicle.
* Enable motor acoustics and establish motor_path before motor_room.
  Supply a continuous per-emitter send (0–1) and feedback (0–0.88) from
  authored enclosure geometry. Return send to zero outside. Early wall
  reflections and damped late reflections decay across blocks. Radio
  programs stay dry. Use receiver() on pre-normalized stations to duck
  music with load. The defaults leave existing motors dry.
