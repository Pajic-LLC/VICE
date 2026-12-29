#pragma once
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <vice/presentation/assets.hpp>

namespace vice::presentation::experimental {
// Sufficient (not necessary) numerical admission for the 8-influence
// deformation kernel. Build only from immutable validated bind data; rebuild
// on weights, vertex order, bind or rig revision. The caller must submit the
// exact palette tested. A refusal takes the existing checked CPU path.
class SkinGpuDomain {
  SkinGpuDomain() = default;
  using Group = std::array<unsigned, 8>;
  using M = std::array<std::array<double, 3>, 3>;
  struct Cell {
    std::array<double, 8> lower{}, upper{};
  };
  struct Family {
    Group joints;
    std::vector<Cell> cells;
  };
  std::vector<Family> groups_;
  std::size_t joints_{};
  static_assert(std::numeric_limits<float>::is_iec559 &&
                std::numeric_limits<double>::digits >= 53);
  static double frobenius(const M &m) {
    double sum = 0;
    for (const auto &r : m)
      for (double x : r)
        sum += x * x;
    return std::sqrt(sum);
  }
  struct Range {
    double lo, hi;
  };
  static Range add(Range a, Range b) { return {a.lo + b.lo, a.hi + b.hi}; }
  static Range sub(Range a, Range b) { return {a.lo - b.hi, a.hi - b.lo}; }
  static Range mul(Range a, Range b) {
    auto q = std::array{a.lo * b.lo, a.lo * b.hi, a.hi * b.lo, a.hi * b.hi};
    auto [lo, hi] = std::minmax_element(q.begin(), q.end());
    return {*lo, *hi};
  }

public:
  [[nodiscard]] static std::optional<SkinGpuDomain>
  build(const Skin &s, std::span<const SkinVertex> bind) {
    if (s.joints.empty() || s.joints.size() > 128 || s.vertices.empty() ||
        s.vertices.size() > max_skin_vertices ||
        bind.size() != s.vertices.size())
      return {};
    // Strictly bounded import-time metadata; arbitrary content can decline.
    constexpr std::size_t cell_budget = 4096;
    std::size_t cells = 0;
    std::map<Group, std::map<Group, Cell>> unique;
    SkinGpuDomain o;
    o.joints_ = s.joints.size();
    for (std::size_t i = 0; i < bind.size(); i++) {
      const auto &v = bind[i];
      for (auto p : {v.position.x, v.position.y, v.position.z})
        if (!std::isfinite(p) || std::abs(p) > 1e4)
          return {};
      const double n2 = double(v.normal.x) * v.normal.x +
                        double(v.normal.y) * v.normal.y +
                        double(v.normal.z) * v.normal.z;
      if (!(n2 >= .25 && n2 <= 4))
        return {};
      Group g;
      g.fill(128);
      unsigned count = 0;
      double sum = 0;
      for (unsigned k = 0; k < 8; ++k) {
        const auto j = s.vertices[i].joints[k];
        const auto w = s.vertices[i].weights[k];
        if (j >= o.joints_ || !std::isfinite(w) || w < 0 || w > 1)
          return {};
        if (w > 0) {
          if (std::find(g.begin(), g.begin() + count, j) != g.begin() + count)
            return {};
          g[count++] = j;
          sum += w;
        }
      }
      if (std::abs(sum - 1) >= 1e-5)
        return {};
      std::sort(g.begin(), g.begin() + count);
      std::array<double, 8> ws{};
      Group bin{};
      for (unsigned k = 0; k < count; k++) {
        for (unsigned lane = 0; lane < 8; lane++)
          if (s.vertices[i].weights[lane] > 0 &&
              s.vertices[i].joints[lane] == g[k])
            ws[k] = s.vertices[i].weights[lane];
        bin[k] = unsigned(ws[k] * 8);
      }
      auto [it, inserted] = unique[g].try_emplace(bin, Cell{ws, ws});
      if (inserted && ++cells > cell_budget)
        return {};
      if (!inserted)
        for (unsigned k = 0; k < count; k++) {
          it->second.lower[k] = std::min(it->second.lower[k], ws[k]);
          it->second.upper[k] = std::max(it->second.upper[k], ws[k]);
        }
    }
    for (const auto &[joints, bins] : unique) {
      Family f{joints, {}};
      for (const auto &[key, v] : bins) {
        (void)key;
        f.cells.push_back(v);
      }
      o.groups_.push_back(std::move(f));
    }
    return o;
  }

  [[nodiscard]] bool proves(std::span<const math::Mat4> p) const {
    if (!joints_ || groups_.empty() || p.size() != joints_)
      return false;
    std::array<M, 128> a{};
    for (unsigned j = 0; j < p.size(); j++) {
      const auto &m = p[j];
      if (m(3, 0) != 0 || m(3, 1) != 0 || m(3, 2) != 0 || m(3, 3) != 1)
        return false;
      for (unsigned r = 0; r < 3; r++) {
        if (!std::isfinite(m(r, 3)) || std::abs(m(r, 3)) > 1e4)
          return false;
        for (unsigned c = 0; c < 3; c++) {
          if (!std::isfinite(m(r, c)))
            return false;
          a[j][r][c] = m(r, c);
        }
      }
      if (frobenius(a[j]) > 3)
        return false;
    }
    for (const auto &fam : groups_) {
      const auto &g = fam.joints;
      unsigned n = 0;
      while (n < 8 && g[n] != 128)
        n++;
      auto enclosed = [&](const Cell *cell) {
        std::array<std::array<Range, 3>, 3> m{};
        for (unsigned r = 0; r < 3; r++)
          for (unsigned c = 0; c < 3; c++) {
            // A = A0*sum(w) + sum[k>0] wk*(Ak-A0). We bound the
            // admitted float-weight-sum discrepancy and float multiply/add
            // errors (eight nonnegative weights, each |Ak| <= 3).
            const auto base = a[g[0]][r][c];
            const auto bias = std::abs(base) * 1.01e-5 + 2e-5;
            Range v{base - bias, base + bias};
            for (unsigned j = 1; j < n; j++) {
              double d = a[g[j]][r][c] - base;
              Range weight =
                  cell ? Range{cell->lower[j], cell->upper[j]} : Range{0, 1};
              v = add(v, mul({d, d}, weight));
            }
            m[r][c] = v;
          }
        Range det{0, 0};
        for (unsigned r = 0; r < 3; r++) {
          const auto u = (r + 1) % 3, v = (r + 2) % 3;
          det = add(det, mul(m[r][0], sub(mul(m[u][1], m[v][2]),
                                          mul(m[v][1], m[u][2]))));
        }
        // The conservative 0.02 floor dwarfs float cofactor/dot
        // roundoff at norms <= 3, and the shader's relative 1e-8
        // determinant test. Thus inverse-transpose is finite, and
        // 0.5..2 bind normals cannot normalize from zero.
        return det.lo > 0.02 || det.hi < -0.02;
      };
      if (enclosed(nullptr))
        continue;
      for (const auto &cell : fam.cells)
        if (!enclosed(&cell))
          return false;
    }
    return true;
  }
};
} // namespace vice::presentation::experimental
