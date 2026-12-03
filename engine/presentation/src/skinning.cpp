#include <algorithm>
#include <bitset>
#include <cmath>
#include <unordered_set>
#include <vice/presentation/assets.hpp>
namespace vice::presentation {
namespace {
bool finite(math::Vec3 p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
bool affine(const math::Mat4 &m) {
    return std::all_of(m.values.begin(), m.values.end(),
                       [](float v) { return std::isfinite(v); }) &&
           std::abs(m(3, 0)) < 1e-6F && std::abs(m(3, 1)) < 1e-6F && std::abs(m(3, 2)) < 1e-6F &&
           std::abs(m(3, 3) - 1) < 1e-6F;
}
constexpr std::size_t joint_limit = 128;
bool weights_valid(const Skin &skin, const SkinWeights &v, std::size_t *unit_joint = nullptr) {
    double total = 0;
    std::bitset<joint_limit> used;
    std::size_t full_weight_joint = joint_limit;
    for (std::size_t i = 0; i < max_skin_influences; ++i) {
        const auto joint = v.joints[i];
        const auto weight = v.weights[i];
        if (joint >= skin.joints.size() || !std::isfinite(weight) || weight < 0 || weight > 1)
            return false;
        if (weight == 0) continue;
        if (used[joint]) return false;
        used[joint] = true;
        total += weight;
        if (weight == 1) full_weight_joint = joint;
    }
    if (unit_joint)
        *unit_joint = full_weight_joint != joint_limit && used.count() == 1
            ? full_weight_joint : joint_limit;
    return std::abs(total - 1) < 1e-5;
}
struct NormalBasis {
    math::Vec3 x{}, y{}, z{};
    double determinant = 0;
};
NormalBasis normal_basis(const math::Mat4 &m) {
    // Cofactor matrix / determinant is the inverse transpose of the affine linear part.
    const math::Vec3 a{m(0, 0), m(1, 0), m(2, 0)}, b{m(0, 1), m(1, 1), m(2, 1)},
        c{m(0, 2), m(1, 2), m(2, 2)};
    const auto x = math::cross(b, c), y = math::cross(c, a), z = math::cross(a, b);
    const double det = static_cast<double>(math::dot(a, x));
    const double scale =
        std::sqrt(static_cast<double>(math::dot(a, a)) * math::dot(b, b) * math::dot(c, c));
    if (!std::isfinite(det) || !std::isfinite(scale) || scale == 0 || std::abs(det) < 1e-8 * scale)
        return {};
    return {x, y, z, det};
}
bool normal_transform(const NormalBasis &basis, math::Vec3 n, math::Vec3 &out) {
    const auto &[x, y, z, det] = basis;
    if (det == 0) return false;
    out = {static_cast<float>((x.x * n.x + y.x * n.y + z.x * n.z) / det),
           static_cast<float>((x.y * n.x + y.y * n.y + z.y * n.z) / det),
           static_cast<float>((x.z * n.x + y.z * n.y + z.z * n.z) / det)};
    return finite(out);
}
} // namespace
const Skin *find_skin(const Rig &r, std::uint32_t node) noexcept {
    const auto i =
        std::find_if(r.skins.begin(), r.skins.end(), [&](const auto &s) { return s.node == node; });
    return i == r.skins.end() ? nullptr : &*i;
}
bool valid_skin(const Rig &r, const Skin &s, std::string *d) {
    const auto fail = [&](const char *message) {
        if (d)
            *d = message;
        return false;
    };
    if (s.node >= r.nodes.size() || !r.nodes[s.node].mesh.valid() || s.joints.empty() ||
        s.joints.size() > joint_limit || s.vertices.empty() || s.vertices.size() > max_skin_vertices)
        return fail("Invalid skin node, joint or vertex counts.");
    std::unordered_set<std::uint32_t> joints;
    for (const auto &j : s.joints) {
        math::Vec3 n;
        if (j.node >= r.nodes.size() || !joints.insert(j.node).second || !affine(j.inverse_bind) ||
            !normal_transform(normal_basis(j.inverse_bind), {0, 1, 0}, n))
            return fail("Invalid/duplicate skin joint or inverse-bind matrix.");
    }
    for (const auto &v : s.vertices)
        if (!weights_valid(s, v))
            return fail("Skin weights must be finite, normalized, unique and in joint range.");
    return true;
}
bool skin_palette(const Skin &skin, std::span<const Pose> pose, std::vector<math::Mat4> &out) {
    if (skin.joints.empty() || skin.joints.size() > joint_limit)
        return false;
    std::vector<math::Mat4> result;
    result.reserve(skin.joints.size());
    for (const auto &j : skin.joints) {
        if (j.node >= pose.size())
            return false;
        const auto &p = pose[j.node];
        if (!finite(p.translation) ||
            !world::valid(
                world::AuthoredRotation{p.rotation.x, p.rotation.y, p.rotation.z, p.rotation.w}) ||
            !std::isfinite(p.scale) || p.scale <= 0)
            return false;
        auto m = math::rotation(p.rotation);
        for (unsigned c = 0; c < 3; ++c)
            for (unsigned r = 0; r < 3; ++r)
                m(r, c) *= p.scale;
        m(0, 3) = p.translation.x;
        m(1, 3) = p.translation.y;
        m(2, 3) = p.translation.z;
        m = math::multiply(m, j.inverse_bind);
        if (!affine(m))
            return false;
        result.push_back(m);
    }
    out = std::move(result);
    return true;
}
bool deform_skin(const Skin &skin, std::span<const math::Mat4> palette,
                 std::span<const SkinVertex> bind, std::vector<SkinVertex> &out) {
    if (bind.empty() || bind.size() != skin.vertices.size() || bind.size() > max_skin_vertices ||
        palette.size() != skin.joints.size() || palette.empty() || palette.size() > joint_limit)
        return false;
    std::array<NormalBasis, joint_limit> joint_normals;
    for (std::size_t j = 0; j < palette.size(); ++j) {
        if (!affine(palette[j]))
            return false;
        joint_normals[j] = normal_basis(palette[j]);
    }
    std::vector<SkinVertex> result;
    result.reserve(bind.size());
    for (std::size_t i = 0; i < bind.size(); ++i) {
        std::size_t unit_joint;
        if (!weights_valid(skin, skin.vertices[i], &unit_joint) || !finite(bind[i].position) ||
            !finite(bind[i].normal))
            return false;
        math::Mat4 blended;
        if (unit_joint == joint_limit) {
            for (std::size_t k = 0; k < max_skin_influences; ++k) {
                const auto w = skin.vertices[i].weights[k];
                if (w == 0) continue;
                const auto &m = palette[skin.vertices[i].joints[k]];
                for (unsigned c = 0; c < 16; ++c)
                    blended.values[c] += w * m.values[c];
            }
        }
        const auto &matrix = unit_joint == joint_limit ? blended : palette[unit_joint];
        const auto p = bind[i].position;
        SkinVertex v;
        v.position = {
            matrix(0, 0) * p.x + matrix(0, 1) * p.y + matrix(0, 2) * p.z + matrix(0, 3),
            matrix(1, 0) * p.x + matrix(1, 1) * p.y + matrix(1, 2) * p.z + matrix(1, 3),
            matrix(2, 0) * p.x + matrix(2, 1) * p.y + matrix(2, 2) * p.z + matrix(2, 3)};
        const auto basis = unit_joint == joint_limit ? normal_basis(blended) : joint_normals[unit_joint];
        if (!normal_transform(basis, bind[i].normal, v.normal)) {
            // LBS may collapse at opposing rotations. Use weighted joint normals at that
            // singularity.
            v.normal = {};
            for (std::size_t k = 0; k < max_skin_influences; ++k)
                if (skin.vertices[i].weights[k] > 0) {
                    math::Vec3 n;
                    if (!normal_transform(joint_normals[skin.vertices[i].joints[k]], bind[i].normal, n))
                        return false;
                    const auto w = skin.vertices[i].weights[k];
                    v.normal.x += w * n.x;
                    v.normal.y += w * n.y;
                    v.normal.z += w * n.z;
                }
        }
        if (math::dot(v.normal, v.normal) < 1e-20F) {
            const auto strongest =
                std::max_element(skin.vertices[i].weights.begin(), skin.vertices[i].weights.end());
            const auto slot =
                static_cast<std::size_t>(strongest - skin.vertices[i].weights.begin());
            if (!normal_transform(joint_normals[skin.vertices[i].joints[slot]], bind[i].normal, v.normal))
                return false;
        }
        const auto length = math::dot(v.normal, v.normal);
        if (!finite(v.position) || !std::isfinite(length) || length < 1e-20F)
            return false;
        v.normal = math::normalize(v.normal);
        result.push_back(v);
    }
    out = std::move(result);
    return true;
}
} // namespace vice::presentation
