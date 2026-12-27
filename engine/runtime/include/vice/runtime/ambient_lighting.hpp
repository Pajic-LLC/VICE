#pragma once
#include <vice/runtime/module_api.hpp>
#include <algorithm>
#include <cmath>

namespace vice::runtime::module {
// The fixture is a separate, non-physical render mesh with a point or
// spot light. Author its beam direction in carrier-local metres (+Y up).
struct AmbientFixture {
    EntityId entity{};
    Vector3 offset{}, color{1, 1, 1};
    float intensity = 1;
};

// One instance per lighting circuit. Step once per fixed update and apply
// to each fixture, even at zero brightness, to keep the housings attached.
class AmbientLighting {
    float level_ = 0;
public:
    [[nodiscard]] float level() const noexcept { return level_; }

    void step(float target, float fade_seconds, float dt) noexcept {
        if (!(dt > 0 && std::isfinite(dt) && fade_seconds >= 0 &&
              std::isfinite(fade_seconds) && std::isfinite(target))) return;
        target = std::clamp(target, 0.F, 1.F);
        const float delta = fade_seconds > 0 ? dt / fade_seconds : 1.F;
        level_ += std::clamp(target - level_, -delta, delta);
    }

    template<class Host>
    [[nodiscard]] Result apply(Host& host, const EntitySnapshot& carrier,
                               const AmbientFixture& fixture) const noexcept {
        if (!(carrier.flags & 1)) return Result::no_component;
        const auto& c = fixture.color;
        const auto& v = fixture.offset;
        if (!(fixture.intensity >= 0 && c.x >= 0 && c.y >= 0 && c.z >= 0 &&
              std::isfinite(fixture.intensity) && std::isfinite(c.x) &&
              std::isfinite(c.y) && std::isfinite(c.z))) return Result::invalid_argument;

        const auto* q = carrier.rotation;
        const float norm = q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3];
        if (!(std::abs(norm - 1.F) < .001F)) return Result::invalid_argument;
        // Rotate only the small local vector in float. Keep the world origin in double.
        const float x = 2*(q[1]*v.z - q[2]*v.y);
        const float y = 2*(q[2]*v.x - q[0]*v.z);
        const float z = 2*(q[0]*v.y - q[1]*v.x);
        RenderMeshPose pose;
        pose.position[0] = carrier.position[0] + (v.x + q[3]*x + q[1]*z - q[2]*y);
        pose.position[1] = carrier.position[1] + (v.y + q[3]*y + q[2]*x - q[0]*z);
        pose.position[2] = carrier.position[2] + (v.z + q[3]*z + q[0]*y - q[1]*x);
        for (double p : pose.position)
            if (!std::isfinite(p)) return Result::invalid_argument;

        LightControl light;
        std::copy_n(q, 4, pose.rotation);
        std::copy_n(q, 4, light.rotation);
        light.color = c;
        light.intensity = level_ * fixture.intensity;
        light.enabled = light.intensity > 0;
        const auto moved = host.set_render_mesh_pose(fixture.entity, pose);
        if (moved != Result::success) return moved;
        return host.control_light(fixture.entity, light);
    }
};
} // namespace vice::runtime::module
