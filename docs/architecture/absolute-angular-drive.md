# Opt-in physical angular spring

A native swing/twist drive may set `physical_spring` on creation or during a validated motor update. Stiffness is torque per radian (N m/rad); damping is torque per angular velocity (N m s/rad). The existing per-axis torque limits, stops, collision solver and motor modes still govern the result. Nonfinite, out-of-range or nonpositive stiffness is rejected without replacing the live settings. A thin, light member supporting a heavier connected assembly may need physical spring units rather than a frequency computed from the local inertia pair.

The absent option selects the original frequency/damping-ratio model. The option does not enable any actor, grant an external torque, freeze a body or change an existing asset, save schema or module ABI. The neutral regression measures loaded free-arm deflection with the same physical bodies under gravity, for both constructor and runtime setter, and checks a capped drive really yields under load.
