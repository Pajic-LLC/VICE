# ADR 0050: Engine vehicle brakes, brake bias and authored vehicle mass

Status: Accepted

## Context

Every Pajic game drives through the VICE vehicle solver, so brake behavior belongs in the engine. The previous solver applied half of the authored total brake force to each wheel, scaled by the brake input, and split it evenly between the axles. The default 12000 N is sized for a light chassis, so a roughly 2050 kg car stopped well below 1 g at full brake. Games worked around the missing mass field by tuning chassis material density, for example density 670 on a 3.06 m^3 chassis box for about 2050 kg. There was no authored front/rear brake bias and no slip limiting, so a strong brake could lock wheels and lose grip.

## Decision

Add a persisted `VehicleBrakes` profile to every authored vehicle, plus an optional authored chassis mass.

- `mode`: `automatic` (default), `mass_derived`, `fixed_force`, `physical_torque` or `legacy`.
- `front_bias`: fraction of brake force sent to the front axle, default 0.65, range 0 to 1.
- `deceleration_g`: target full-brake deceleration for mass-derived capacity, default 1.10 g.
- `front_torque_nm`, `rear_torque_nm`: per-wheel brake torque for `physical_torque`.
- `abs`: slip-limited brake torque, on by default.
- `distribute_by_load`: move brake demand from saturated wheels to wheels with spare grip, on by default.
- `authored_bias_only`: ignore the tire-control brake split and use the authored bias.
- `locked_grip`: fraction of peak grip kept by a locked wheel when ABS is off, default 0.75.
- `mass_kg` on the vehicle: chassis mass in kilograms. Zero keeps the mass derived from box volume, scale and material density. A positive value sets the physics body mass exactly and scales inertia with it.

Capacity rules:

- `automatic` with the default brake force 12000 N, and `mass_derived`, use mass times 9.81 times `deceleration_g`. The mass is the physics body mass, so an authored `mass_kg` is honored.
- `automatic` with any other brake force, and `fixed_force`, use the authored brake force in newtons.
- `physical_torque` converts axle torque to force through the wheel radius, and the bias follows the torque split.
- `legacy` reproduces the previous even split and force exactly.

ABS limits each wheel's longitudinal brake force to the grip left inside the friction circle, so full braking stays near peak grip. With ABS off, a wheel whose brake torque exceeds grip while moving keeps `locked_grip` of its peak longitudinal grip and loses lateral grip in proportion.

## Authoring and API

In `.vworld` source, the brake force token may be `auto`, which selects `mass_derived` unless a `brakes` extension follows. The optional suffix is `brakes <mode> <front_bias> <deceleration_g> <front_torque_nm> <rear_torque_nm> <abs> <distribute_by_load> <authored_bias_only> <locked_grip>`, and the optional suffix `mass <kg>` may follow the base fields or the brake extension. Default vehicles serialize exactly as before.

The binary snapshot writes format 27 for default vehicles, 28 when only the brake profile is non-default, and 29 when any vehicle has an authored mass. Readers accept 27 and 28 and load defaults for the missing fields.

The public module API appends `HostApi::vehicle_brakes`, offered only to modules that export `vice_enable_vehicle_brakes_v1`, so existing modules keep their ABI.

- `read` and `write` of `VehicleBrakeProfile` carry the brake profile and `brake_force`. The profile's `mass_kg` is read-only: writing a brake profile never changes the authored mass, so a module that builds a fresh profile cannot reset it by omission.
- `read_mass` and `write_mass`, appended to the same table, read and set the authored mass. `Context::read_vehicle_mass` and `Context::set_vehicle_mass` wrap them, and check the table size before calling.

The simulation entry points are `AuthoredSimulation::set_vehicle_brakes`, which changes only brakes, and `AuthoredSimulation::set_vehicle_mass`.

A mass set at runtime applies to the live physics body immediately. `Domain::set_body_mass` scales the body's mass and inertia by the same ratio and keeps its velocity, so no simulation reset is needed. Setting 0 returns the body to volume times material density. Mass authored before the simulation is created is applied when the body is created.

## Consequences

A 2050 kg car with default brakes and tire grip 1.0 decelerates at about 1.07 g at full brake, and the same result holds with an authored mass of 2050 kg on any density. Games can drop density workarounds and their own brake ramp copies. Existing content keeps its bytes and, for explicitly tuned non-default brake forces, its force. Legacy behavior remains available by mode.

## Verification

`vice_vehicle_brake_tests` covers 50 ms and 100 ms tap response, the authored 0.8 bias split, ABS against locked wheels, full-brake deceleration of a 2050 kg car within 1.0 to 1.1 g using only mass-derived defaults, lower grip, fixed force, and an authored mass of 2050 kg used exactly by the physics body, including source and binary round trips. It also checks that a brake write leaves an authored mass unchanged, that `set_vehicle_mass` updates the live body, and that zero returns it to the density-derived mass.
