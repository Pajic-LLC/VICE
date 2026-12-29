#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <vice/presentation/skin_bounds.hpp>

#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::cerr << #cond << " line " << __LINE__ << '\n';                      \
      return 1;                                                                \
    }                                                                          \
  } while (false)

int main() {
  using namespace vice;
  using namespace presentation;
  std::uint32_t random = 593419U;
  auto random_signed = [&]() {
    random = 1664525U * random + 1013904223U;
    return float(static_cast<double>(random) / 2147483648.0 - 1.0);
  };
  Skin skin;
  skin.joints.resize(9);
  std::vector<SkinVertex> bind(1025);
  skin.vertices.resize(bind.size());
  for (std::size_t i = 0; i < bind.size(); ++i) {
    auto &p = bind[i];
    p.position = {3 + random_signed() * 2, -4 + random_signed(),
                  random_signed() * 2};
    for (unsigned k = 0; k < 8; ++k) {
      skin.vertices[i].joints[k] = static_cast<std::uint16_t>(k);
      skin.vertices[i].weights[k] = i % 2 ? 0.125F : (i % 8 == k ? 1.F : 0.F);
    }
    // Actual approved weights can be a few ppm off from exactly 1.
    if (i % 4 == 1)
      skin.vertices[i].weights[0] += .000007F;
    if (i % 4 == 3)
      skin.vertices[i].weights[0] -= .000007F;
  }
  const auto influences = SkinInfluenceBounds::build(skin, bind);
  CHECK(influences);
  std::array<math::Mat4, 9> palette;
  for (unsigned frame = 0; frame < 128; ++frame) {
    for (auto &m : palette) {
      m = math::identity();
      for (unsigned r = 0; r < 3; ++r) {
        for (unsigned c = 0; c < 3; ++c)
          m(r, c) = .25F * random_signed() + (c == r ? 1.F : 0.F);
        m(r, 3) = random_signed() * 100.F + (frame % 2 ? 20000.F : 0.F);
      }
    }
    // Unused 9th joint must not inflate the envelope.
    palette.back()(2, 3) = 1e9F;
    auto bounds = influences->pose(palette);
    CHECK(bounds);
    CHECK(bounds->maximum.z < 21000);
    std::vector<SkinVertex> actual;
    CHECK(deform_skin(skin, palette, bind, actual));
    for (const auto &v : actual) {
      const auto p = v.position, mn = bounds->minimum, mx = bounds->maximum;
      CHECK(p.x >= mn.x && p.y >= mn.y && p.z >= mn.z && p.x <= mx.x &&
            p.y <= mx.y && p.z <= mx.z);
    }
  }
  // Includes cancelling transformed positions and outward-rounded intervals.
  for (auto &m : palette) {
    m = math::identity();
    m(0, 3) = 1e5F;
  }
  palette[0](0, 0) = -1.F;
  palette[0](0, 3) = -1e5F;
  const auto wide = influences->pose(palette);
  CHECK(wide && wide->minimum.x < -1e5F && wide->maximum.x > 1e5F);
  CHECK(!influences->pose(std::span{palette}.first(2)));
  palette.front()(2, 0) = std::numeric_limits<float>::quiet_NaN();
  CHECK(!influences->pose(palette));
  palette.front() = math::identity();
  palette.front()(3, 0) = .01F;
  CHECK(!influences->pose(palette));
  palette.front() = math::identity();
  palette.front()(0, 0) = std::numeric_limits<float>::max();
  CHECK(!influences->pose(palette));
  skin.vertices[1].joints[1] = skin.vertices[1].joints[0];
  CHECK(!SkinInfluenceBounds::build(skin, bind));
  skin.vertices[1].joints[1] = 1;
  skin.vertices[1].weights[0] = .5F;
  CHECK(!SkinInfluenceBounds::build(skin, bind));
  skin.vertices[1].weights[0] = .125F;
  skin.vertices.back().joints[0] = 127;
  CHECK(!SkinInfluenceBounds::build(skin, bind));
  std::cout << 128 * bind.size()
            << " reference vertices inside conservative bounds\n";
}
