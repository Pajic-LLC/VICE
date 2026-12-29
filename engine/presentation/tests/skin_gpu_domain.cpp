#include <iostream>
#include <numbers>
#include <random>
#include <vice/presentation/skin_gpu_domain.hpp>
#define CHECK(c)                                                               \
  do {                                                                         \
    if (!(c)) {                                                                \
      std::cerr << __LINE__ << ": " #c << '\n';                                \
      return 1;                                                                \
    }                                                                          \
  } while (false)
int main() {
  using namespace vice;
  using namespace presentation;
  using experimental::SkinGpuDomain;
  Skin s;
  s.joints.resize(8);
  s.vertices.resize(64);
  std::mt19937 rng(882);
  std::vector<SkinVertex> bind(64);
  for (unsigned i = 0; i < s.vertices.size(); i++) {
    auto &v = s.vertices[i];
    float sum = 0;
    for (unsigned k = 0; k < 8; k++) {
      v.joints[k] = static_cast<std::uint16_t>(k);
      v.weights[k] = float(1 + rng() % 16);
      sum += v.weights[k];
    }
    for (float &w : v.weights)
      w /= sum;
    bind[i] = {{float(i) * .3F, float(i) * -.17F, -.1F}, {0, 0, 1}};
  }
  auto domain = SkinGpuDomain::build(s, bind);
  CHECK(domain);
  auto temp = s;
  temp.vertices[0].joints[1] = temp.vertices[0].joints[0];
  CHECK(!SkinGpuDomain::build(temp, bind));
  temp = s;
  temp.vertices[0].weights[2] = -.1F;
  CHECK(!SkinGpuDomain::build(temp, bind));
  temp = s;
  temp.vertices[0].weights[3] = 0;
  CHECK(!SkinGpuDomain::build(temp, bind));
  auto bad = bind;
  bad[0].normal = {};
  CHECK(!SkinGpuDomain::build(s, bad));
  bad = bind;
  bad[0].position.x = 1e9F;
  CHECK(!SkinGpuDomain::build(s, bad));
  bad = bind;
  bad[0].normal.x = std::numeric_limits<float>::quiet_NaN();
  CHECK(!SkinGpuDomain::build(s, bad));
  std::array<math::Mat4, 8> palette;
  palette.fill(math::identity());
  CHECK(domain->proves(palette));
  CHECK(!domain->proves(std::span{palette}.first(7)));
  palette[0](3, 1) = 1e-9F;
  CHECK(!domain->proves(palette));
  palette.fill(math::identity());
  palette[0](0, 3) = std::numeric_limits<float>::infinity();
  CHECK(!domain->proves(palette));
  palette.fill(math::identity());
  palette[0](0, 0) = 3;
  CHECK(!domain->proves(palette));
  palette.fill(math::identity());
  for (auto &m : palette)
    m(2, 2) = .001F;
  CHECK(!domain->proves(palette));
  // Mirrored (but invertible) transforms must remain eligible.
  for (auto &m : palette) {
    m = math::identity();
    m(2, 2) = -1;
  }
  CHECK(domain->proves(palette));
  std::uniform_real_distribution<float> small(-.8F, .8F), wide(-3.14F, 3.14F);
  unsigned accepted = 0;
  for (unsigned i = 0; i < 1000; i++) {
    for (auto &m : palette) {
      float angle = i % 2 ? small(rng) : wide(rng);
      m = math::identity();
      m(0, 0) = m(1, 1) = std::cos(angle);
      m(0, 1) = -std::sin(angle);
      m(1, 0) = std::sin(angle);
      m(0, 2) = small(rng) * .1F;
      m(0, 3) = small(rng);
    }
    if (domain->proves(palette)) {
      std::vector<SkinVertex> reference;
      CHECK(deform_skin(s, palette, bind, reference));
      CHECK(reference.size() == bind.size());
      ++accepted;
    }
  }
  CHECK(accepted >= 500);
  // An exact two-joint collapse may be accepted by the CPU's checked normal
  // fallback. This certificate deliberately refuses it rather than claiming
  // that every semantically valid pose is numerically pre-proven.
  s.vertices.assign(64, {});
  for (auto &v : s.vertices) {
    v.joints[1] = 1;
    v.weights[0] = v.weights[1] = .5F;
  }
  domain = SkinGpuDomain::build(s, bind);
  CHECK(domain);
  palette.fill(math::identity());
  palette[1](0, 0) = palette[1](1, 1) = -1;
  CHECK(!domain->proves(palette));
  std::vector<SkinVertex> reference;
  CHECK(deform_skin(s, palette, bind, reference));
  std::cout << "admitted random poses: " << accepted << "/1000\n";
}
