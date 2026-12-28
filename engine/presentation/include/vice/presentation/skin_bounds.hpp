#pragma once
#include <vice/presentation/assets.hpp>

namespace vice::presentation {

struct SkinBounds {
  math::Vec3 minimum{}, maximum{};
};

// Immutable bind-space bounds of the actual vertices each joint influences.
// Must be rebuilt on any topology, bind-position, weights or joint-order
// change. Posed bounds are in rig space; null means unknown (never cull on
// null).
class SkinInfluenceBounds {
public:
  [[nodiscard]] static std::optional<SkinInfluenceBounds>
  build(const Skin &skin, std::span<const SkinVertex> bind);

  [[nodiscard]] std::optional<SkinBounds>
  pose(std::span<const math::Mat4> palette) const;

private:
  struct JointBox {
    SkinBounds box;
    bool used{};
  };
  std::vector<JointBox> joints_;
  double min_weight_sum_{}, max_weight_sum_{};
};

} // namespace vice::presentation
