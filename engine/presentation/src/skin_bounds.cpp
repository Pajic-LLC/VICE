#include <vice/presentation/skin_bounds.hpp>

#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <limits>

namespace vice::presentation {
namespace {
std::array<double, 3> components(math::Vec3 v) { return {v.x, v.y, v.z}; }

void include(SkinBounds &b, math::Vec3 p) {
  b.minimum = {std::min(b.minimum.x, p.x), std::min(b.minimum.y, p.y),
               std::min(b.minimum.z, p.z)};
  b.maximum = {std::max(b.maximum.x, p.x), std::max(b.maximum.y, p.y),
               std::max(b.maximum.z, p.z)};
}
} // namespace

std::optional<SkinInfluenceBounds>
SkinInfluenceBounds::build(const Skin &skin, std::span<const SkinVertex> bind) {
  if (bind.empty() || bind.size() != skin.vertices.size() ||
      bind.size() > max_skin_vertices || skin.joints.empty() ||
      skin.joints.size() > 128)
    return std::nullopt;
  SkinInfluenceBounds result;
  result.joints_.resize(skin.joints.size());
  result.min_weight_sum_ = std::numeric_limits<double>::infinity();
  for (std::size_t i = 0; i < bind.size(); ++i) {
    const auto p = bind[i].position;
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
      return std::nullopt;
    double sum = 0;
    std::bitset<128> used;
    for (std::size_t k = 0; k < max_skin_influences; ++k) {
      const auto j = skin.vertices[i].joints[k];
      const auto w = skin.vertices[i].weights[k];
      if (j >= result.joints_.size() || !std::isfinite(w) || w < 0 || w > 1)
        return std::nullopt;
      if (w == 0)
        continue;
      if (used.test(j))
        return std::nullopt;
      used.set(j);
      sum += w;
      auto &jb = result.joints_[j];
      if (!jb.used) {
        jb.box = {p, p};
        jb.used = true;
      } else
        include(jb.box, p);
    }
    if (std::abs(sum - 1.0) >= 1e-5)
      return std::nullopt;
    result.min_weight_sum_ = std::min(result.min_weight_sum_, sum);
    result.max_weight_sum_ = std::max(result.max_weight_sum_, sum);
  }
  return result;
}

std::optional<SkinBounds>
SkinInfluenceBounds::pose(std::span<const math::Mat4> palette) const {
  if (palette.empty() || palette.size() != joints_.size())
    return std::nullopt;
  std::array<double, 3> lower, upper, margin{};
  lower.fill(std::numeric_limits<double>::infinity());
  upper.fill(-std::numeric_limits<double>::infinity());
  for (std::size_t j = 0; j < palette.size(); ++j) {
    const auto &m = palette[j];
    if (!std::ranges::all_of(m.values,
                             [](float x) { return std::isfinite(x); }) ||
        std::abs(m(3, 0)) >= 1e-6F || std::abs(m(3, 1)) >= 1e-6F ||
        std::abs(m(3, 2)) >= 1e-6F || std::abs(m(3, 3) - 1) >= 1e-6F)
      return std::nullopt;
    if (!joints_[j].used)
      continue;
    const auto lo = components(joints_[j].box.minimum),
               hi = components(joints_[j].box.maximum);
    for (unsigned r = 0; r < 3; ++r) {
      double mn = m(r, 3), mx = mn, absolute = std::abs(mn),
             magnitude = 1 + std::abs(mn);
      // Sum signed extrema in double, no need to transform eight corners.
      for (unsigned c = 0; c < 3; ++c) {
        const double coefficient = m(r, c);
        const double a = coefficient * lo[c], b = coefficient * hi[c];
        mn += std::min(a, b);
        mx += std::max(a, b);
        absolute += std::max(std::abs(a), std::abs(b));
        magnitude +=
            std::max(std::abs(lo[c]), std::abs(hi[c])) + std::abs(coefficient);
        // Blending a coefficient outside floating-point range would be
        // undefined for culling, even if it cancels in the final position.
        if (std::abs(coefficient) * max_weight_sum_ >=
            std::numeric_limits<float>::max() * .99)
          return std::nullopt;
      }
      // For nonnegative weights every deformed coordinate is a weighted
      // combination of these per-joint ranges. Allow observed weight sums
      // rather than assuming exactly one for the cooked normalization
      // tolerance.
      lower[r] = std::min(lower[r], mn);
      upper[r] = std::max(upper[r], mx);
      constexpr double eps = std::numeric_limits<float>::epsilon();
      constexpr double tiny = std::numeric_limits<float>::min();
      // At most eight multiply/add terms per blended coefficient and
      // four affine terms per coordinate. An absolute (not result-relative)
      // allowance also handles cancellation and flushed subnormal terms.
      const double bound = absolute * max_weight_sum_;
      if (bound >= std::numeric_limits<float>::max() * .99)
        return std::nullopt;
      margin[r] = std::max(margin[r], 64.0 * (eps * bound + tiny * magnitude));
    }
  }
  std::array<float, 3> lo, hi;
  for (unsigned r = 0; r < 3; ++r) {
    const double a =
        std::min(lower[r] * min_weight_sum_, lower[r] * max_weight_sum_) -
        margin[r];
    const double b =
        std::max(upper[r] * min_weight_sum_, upper[r] * max_weight_sum_) +
        margin[r];
    if (!std::isfinite(a) || !std::isfinite(b) ||
        a < -std::numeric_limits<float>::max() ||
        b > std::numeric_limits<float>::max())
      return std::nullopt;
    lo[r] = std::nextafter(static_cast<float>(a),
                           -std::numeric_limits<float>::infinity());
    hi[r] = std::nextafter(static_cast<float>(b),
                           std::numeric_limits<float>::infinity());
    if (!std::isfinite(lo[r]) || !std::isfinite(hi[r]))
      return std::nullopt;
  }
  return SkinBounds{{lo[0], lo[1], lo[2]}, {hi[0], hi[1], hi[2]}};
}

} // namespace vice::presentation
