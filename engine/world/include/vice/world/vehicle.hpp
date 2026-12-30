#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
namespace vice::world {
enum class BrakeMode : std::uint32_t {
    automatic = 0,       // Derive from mass for the default brake force; honor other authored forces.
    mass_derived = 1,    // Always derive from chassis mass.
    fixed_force = 2,     // Always use Vehicle::brake_force.
    physical_torque = 3, // Use maximum brake torque per wheel on each axle.
    legacy = 4           // Previous fixed-force solver, without ABS.
};

inline constexpr float brake_standard_gravity = 9.81F;
inline constexpr float default_brake_force = 12000.F;

struct VehicleBrakes {
    BrakeMode mode = BrakeMode::automatic;
    float front_bias = .65F;             // Fraction of service braking on the front axle.
    float deceleration_g = 1.10F;        // Mass-derived capacity; tire grip remains the limit.
    float front_torque_nm = 4000.F;      // Maximum physical brake torque per front wheel.
    float rear_torque_nm = 2150.F;       // Maximum physical brake torque per rear wheel.
    std::uint32_t abs = 1;
    std::uint32_t distribute_by_load = 1;// Blend toward current axle loads under hard braking.
    std::uint32_t authored_bias_only = 0;// Ignore dynamic bias supplied by drive_tires.
    float locked_grip = .75F;            // Sliding grip fraction when ABS is disabled.
    friend bool operator==(const VehicleBrakes&, const VehicleBrakes&) = default;
};

// Four ray-suspended wheels, Y-up, +Z forward. Physical meters, independent of
// visual scale. The owning dynamic, solid RigidBox supplies mass and inertia.
struct Vehicle {
    float wheelbase = 2.5F;
    float track = 1.5F;
    float mount_height = 0;
    float wheel_radius = 0.32F;
    float suspension_travel = 0.5F;
    float spring = 30000;
    float damping = 3500;
    float drive_force = 6000;
    float brake_force = 12000;
    float lateral_stiffness = 4000;
    float max_steer = 0.5F;
    float tire_friction = 1;
    float throttle = 0; // [-1,1], reverse is negative
    float steering = 0; // [-1,1], positive turns toward +X
    float brake = 0;    // [0,1]
    double distance = 0; // integrated chassis travel in meters
    VehicleBrakes brakes{};
    // Authored chassis mass in kg. Zero keeps the mass from box volume and material density.
    float mass_kg = 0;
    friend bool operator==(const Vehicle&, const Vehicle&) = default;
};
[[nodiscard]] inline bool valid(const VehicleBrakes& b) noexcept {
    const auto bounded=[](float x,float lo,float hi){return std::isfinite(x)&&x>=lo&&x<=hi;};
    return static_cast<std::uint32_t>(b.mode)<=static_cast<std::uint32_t>(BrakeMode::legacy) &&
        bounded(b.front_bias,0,1) && bounded(b.deceleration_g,.1F,3) &&
        bounded(b.front_torque_nm,0,1e7F) && bounded(b.rear_torque_nm,0,1e7F) &&
        b.abs<=1 && b.distribute_by_load<=1 && b.authored_bias_only<=1 && bounded(b.locked_grip,.1F,1);
}

[[nodiscard]] inline bool valid(const Vehicle& v) noexcept {
    const auto bounded=[](float x,float lo,float hi){return std::isfinite(x)&&x>=lo&&x<=hi;};
    return valid(v.brakes) && bounded(v.mass_kg,0,1e7F) && bounded(v.wheelbase,0.1F,100) && bounded(v.track,0.1F,100) && bounded(v.mount_height,-100,100) &&
        bounded(v.wheel_radius,0.01F,10) && bounded(v.suspension_travel,0.01F,10) &&
        bounded(v.spring,1,1e7F) && bounded(v.damping,0,1e6F) && bounded(v.drive_force,0,1e7F) &&
        bounded(v.brake_force,0,1e7F) && bounded(v.lateral_stiffness,0,1e6F) &&
        bounded(v.max_steer,0,1.2F) && bounded(v.tire_friction,0,10) &&
        bounded(v.throttle,-1,1) && bounded(v.steering,-1,1) && bounded(v.brake,0,1) &&
        std::isfinite(v.distance) && v.distance>=0;
}
struct BrakeCapacity {
    float total = 0;       // Full-pedal force for all four wheels, N.
    float front_bias = 0;
};
[[nodiscard]] inline BrakeCapacity brake_capacity(const Vehicle& v,float mass) noexcept {
    const auto& b=v.brakes;
    if(b.mode==BrakeMode::physical_torque) {
        const float front=2.F*b.front_torque_nm/v.wheel_radius;
        const float rear=2.F*b.rear_torque_nm/v.wheel_radius;
        const float total=front+rear;
        return {total,total>0?front/total:b.front_bias};
    }
    const bool derived=b.mode==BrakeMode::mass_derived ||
        (b.mode==BrakeMode::automatic && v.brake_force==default_brake_force);
    if(derived)return {std::clamp(mass*brake_standard_gravity*b.deceleration_g,0.F,1e7F),b.front_bias};
    return {v.brake_force,b.mode==BrakeMode::legacy?.5F:b.front_bias};
}

[[nodiscard]] std::string serialize_vehicle(const std::optional<Vehicle>& vehicle);
}
