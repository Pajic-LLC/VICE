#pragma once
#include <vice/runtime/developer_hud.hpp>
#include <vice/world/world.hpp>
namespace vice::rigid_body {class AuthoredSimulation;}
namespace vice::runtime {
[[nodiscard]] world::PersistentId current_developer_vehicle_carrier(
    const world::World&,const std::optional<module::DeveloperVehicleTelemetry>&,bool local_focused) noexcept;
[[nodiscard]] std::optional<DeveloperVehicleHudSample> read_developer_vehicle_hud(
    const world::World&,const rigid_body::AuthoredSimulation*,
    const std::optional<module::DeveloperVehicleTelemetry>&,bool local_focused) noexcept;
}
