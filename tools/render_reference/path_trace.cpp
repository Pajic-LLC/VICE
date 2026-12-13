#include <vice/render/environment_asset.hpp>
#include <vice/render/shader_asset.hpp>
#include <vice/render/texture_asset.hpp>
#include <vice/runtime/runtime.hpp>
#include <vice/runtime/scene.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <vector>

namespace {
using namespace vice;
using V = math::Vec3;
namespace fs = std::filesystem;
constexpr float pi = std::numbers::pi_v<float>;
constexpr float infinity = std::numeric_limits<float>::infinity();
constexpr float epsilon = 0.0001F;
constexpr V white{1, 1, 1};

V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V operator*(V a, float b) { return {a.x * b, a.y * b, a.z * b}; }
V operator*(V a, V b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
V& operator+=(V& a, V b) { return a = a + b; }
float max_channel(V a) { return std::max({a.x, a.y, a.z}); }
float luminance(V a) { return dot(a, {0.2126F, 0.7152F, 0.0722F}); }
float sat(float x) { return std::clamp(x, 0.0F, 1.0F); }
V rgb(render::Color c) { return {c.red, c.green, c.blue}; }
float axis(V a, unsigned i) { return i == 0 ? a.x : (i == 1 ? a.y : a.z); }

struct Rng {
    std::uint64_t state;
    float next() {
        state += 0x9e3779b97f4a7c15ULL;
        auto x = state;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
        return static_cast<float>((x ^ (x >> 31)) >> 40) * 0x1p-24F;
    }
};

struct Ray { V origin, direction; };
struct Bounds {
    V low{infinity, infinity, infinity}, high{-infinity, -infinity, -infinity};
    void grow(V v) {
        low = {std::min(low.x,v.x), std::min(low.y,v.y), std::min(low.z,v.z)};
        high = {std::max(high.x,v.x), std::max(high.y,v.y), std::max(high.z,v.z)};
    }
    bool hit(const Ray& ray, V reciprocal, float near, float far) const {
        for (unsigned i = 0; i < 3; ++i) {
            const float origin = axis(ray.origin, i);
            if (axis(ray.direction, i) == 0) {
                if (origin < axis(low, i) || origin > axis(high, i)) return false;
                continue;
            }
            const float a = (axis(low,i) - origin) * axis(reciprocal,i);
            const float b = (axis(high,i) - origin) * axis(reciprocal,i);
            near = std::max(near, std::min(a,b));
            far = std::min(far, std::max(a,b));
            if (near > far) return false;
        }
        return true;
    }
};

struct Vertex { V p, n, color; float u, v; };
struct Triangle {
    std::array<Vertex,3> v;
    const render::RenderMaterialAsset* material;
    bool thin_dielectric = false;
    double emission_cumulative = 0;
    double emission_area_weight = 0;
    V center() const { return (v[0].p + v[1].p + v[2].p) * (1.0F / 3); }
};
struct Hit { const Triangle* triangle = nullptr; float t, u = 0, v = 0; };
struct Node { Bounds bounds; std::size_t right = 0, begin = 0, count = 0; };

struct Geometry {
    std::vector<Triangle> triangles;
    std::vector<Node> nodes;

    void build(std::size_t begin, std::size_t end) {
        const auto index = nodes.size();
        Bounds bounds, centers;
        for (auto i = begin; i < end; ++i) {
            for (auto& vertex : triangles[i].v) bounds.grow(vertex.p);
            centers.grow(triangles[i].center());
        }
        nodes.push_back({bounds, 0, begin, end - begin});
        if (end - begin <= 6) return;
        const V extents = centers.high - centers.low;
        const unsigned split = extents.x >= std::max(extents.y,extents.z) ? 0 :
            (extents.y >= extents.z ? 1 : 2);
        const auto middle = begin + (end - begin) / 2;
        auto at = [&](std::size_t i) { return triangles.begin() + static_cast<std::ptrdiff_t>(i); };
        std::nth_element(at(begin), at(middle), at(end), [&](const Triangle& a, const Triangle& b) {
            return axis(a.center(),split) < axis(b.center(),split);
        });
        nodes[index].count = 0;
        build(begin, middle);
        nodes[index].right = nodes.size();
        build(middle, end);
    }

    Hit trace(const Ray& ray, float near, float far, bool shadow = false) const {
        Hit result{nullptr, far};
        const V reciprocal{1/ray.direction.x, 1/ray.direction.y, 1/ray.direction.z};
        std::array<std::size_t,64> deferred{};
        std::size_t size = 1;
        while (size) {
            const auto id = deferred[--size];
            const auto& node = nodes[id];
            if (!node.bounds.hit(ray, reciprocal, near, result.t)) continue;
            if (!node.count) {
                deferred[size++] = node.right;
                deferred[size++] = id + 1;
                continue;
            }
            for (auto i = node.begin; i < node.begin + node.count; ++i) {
                const auto& tri = triangles[i];
                const V e1 = tri.v[1].p - tri.v[0].p, e2 = tri.v[2].p - tri.v[0].p;
                const V p = cross(ray.direction,e2);
                const float det = dot(e1,p);
                if (std::abs(det) < 1e-12F) continue;
                const V offset = ray.origin - tri.v[0].p;
                const float u = dot(offset,p)/det;
                if (u < 0 || u > 1) continue;
                const V q = cross(offset,e1);
                const float v = dot(ray.direction,q)/det;
                const float t = dot(e2,q)/det;
                if (v < 0 || u + v > 1 || t <= near || t >= result.t) continue;
                result = {&tri, t, u, v};
                if (shadow) return result;
            }
        }
        return result;
    }
};

int address(int i, int n, render::AddressMode mode) {
    if (mode == render::AddressMode::clamp_to_edge) return std::clamp(i, 0, n-1);
    const int period = mode == render::AddressMode::repeat ? n : n*2;
    const int index = ((i % period) + period) % period;
    return index < n ? index : period - index - 1;
}

template<class Read>
V sample_image(int width, int height, float u, float v, render::AddressMode x_address,
               render::AddressMode y_address, bool nearest, Read read) {
    const float x = u * static_cast<float>(width) - 0.5F;
    const float y = v * static_cast<float>(height) - 0.5F;
    if (nearest) return read(address(static_cast<int>(std::floor(x + 0.5F)),width,x_address),
                             address(static_cast<int>(std::floor(y + 0.5F)),height,y_address));
    const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
    const float tx = x - static_cast<float>(ix), ty = y - static_cast<float>(iy);
    const int x0 = address(ix,width,x_address), x1 = address(ix+1,width,x_address);
    const int y0 = address(iy,height,y_address), y1 = address(iy+1,height,y_address);
    return (read(x0,y0)*(1-tx) + read(x1,y0)*tx)*(1-ty) +
           (read(x0,y1)*(1-tx) + read(x1,y1)*tx)*ty;
}

float half(std::uint16_t bits) {
    const auto exponent = (bits >> 10) & 31;
    const auto mantissa = bits & 1023;
    if (exponent == 0) return std::ldexp(static_cast<float>(mantissa),-24) *
        ((bits & 32768)!=0 ? -1.0F : 1.0F);
    const auto sign = static_cast<std::uint32_t>(bits & 32768) << 16;
    return std::bit_cast<float>(sign | (static_cast<std::uint32_t>(exponent==31 ? 255 : exponent+112) << 23) |
                               (static_cast<std::uint32_t>(mantissa) << 13));
}

struct Sky {
    int w = 0, h = 0;
    float rotation = 0, light = 0, background = 0;
    std::vector<V> pixels;
    std::vector<double> cdf;
    std::vector<float> solid_angle;

    explicit Sky(const render::EnvironmentAsset& env)
        : w(static_cast<int>(env.specular_width)), h(static_cast<int>(env.specular_height)),
          rotation(env.rotation_radians), light(env.intensity), background(env.background_intensity) {
        auto& bytes = env.specular_rgba16f;
        cdf.push_back(0);
        for (int y = 0; y < h; ++y) {
            const float area = (2*pi/static_cast<float>(w)) *
                (std::cos(pi*static_cast<float>(y)/static_cast<float>(h)) -
                 std::cos(pi*static_cast<float>(y+1)/static_cast<float>(h)));
            solid_angle.push_back(area);
            for (int x = 0; x < w; ++x) {
                auto channel = [&](unsigned c) {
                    const auto i = (pixels.size() * 4 + c)*2;
                    return half(static_cast<std::uint16_t>(std::to_integer<unsigned>(bytes[i]) |
                        (std::to_integer<unsigned>(bytes[i+1]) << 8)));
                };
                const V pixel{channel(0),channel(1),channel(2)};
                if (!std::isfinite(max_channel(pixel))) throw std::runtime_error("Invalid HDR environment texel");
                pixels.push_back(pixel);
                // A uniform support term covers the bilinear footprint between texels.
                cdf.push_back(cdf.back() + static_cast<double>(std::max(0.0F,luminance(pixel)) + 0.0001F)*area);
            }
        }
    }
    std::array<float,2> uv(V d) const {
        const float u = (std::atan2(d.z,d.x)+rotation)/(2*pi)+0.5F;
        return {u-std::floor(u),std::acos(std::clamp(d.y,-1.0F,1.0F))/pi};
    }
    V radiance(V d, bool primary = false) const {
        const auto [u,v] = uv(d);
        return sample_image(w,h,u,v,render::AddressMode::repeat,render::AddressMode::clamp_to_edge,
            false,[&](int x,int y) { return pixels[static_cast<std::size_t>(y*w+x)]; }) *
            (primary ? background : light);
    }
    float pdf(V d) const {
        const auto [u,v] = uv(d);
        const int x = std::min(w-1,static_cast<int>(u*static_cast<float>(w)));
        const int y = std::min(h-1,static_cast<int>(v*static_cast<float>(h)));
        const auto i = static_cast<std::size_t>(y*w+x);
        return static_cast<float>((cdf[i+1]-cdf[i])/cdf.back()/solid_angle[static_cast<std::size_t>(y)]);
    }
    V sample(Rng& rng) const {
        const auto at = std::upper_bound(cdf.begin(),cdf.end(),rng.next()*cdf.back());
        const int i = static_cast<int>(at-cdf.begin())-1;
        const float u = (static_cast<float>(i%w)+rng.next())/static_cast<float>(w);
        const float row = static_cast<float>(i/w)/static_cast<float>(h);
        const float y = std::lerp(std::cos(pi*row),
            std::cos(pi*(row+1.0F/static_cast<float>(h))),rng.next());
        const float phi = (u - 0.5F)*2*pi-rotation;
        const float radius = std::sqrt(std::max(0.0F,1-y*y));
        return {radius*std::cos(phi),y,radius*std::sin(phi)};
    }
};

using Textures = std::map<render::TextureStableId,render::TextureAsset>;
V texel(const Textures& textures, const render::RenderMaterialAsset& material,
        const render::TextureStableId& id, float u, float v, V fallback, bool alpha = false) {
    const auto found = textures.find(id);
    if (found == textures.end()) return fallback;
    const auto& a = found->second;
    const auto bytes = render::texture_mip_rgba8(a,0);
    const bool srgb = a.color_space == render::TextureColorSpace::srgb;
    static const auto linear = [] {
        std::array<float,256> table{};
        for (unsigned i = 0; i < table.size(); ++i) {
            const float x = static_cast<float>(i)/255;
            table[i] = x <= 0.04045F ? x/12.92F : std::pow((x+0.055F)/1.055F,2.4F);
        }
        return table;
    }();
    return sample_image(static_cast<int>(a.width),static_cast<int>(a.height),u,v,
        material.address_u,material.address_v,material.mag_filter == render::Filter::nearest,
        [&](int x,int y) {
            const auto offset = (static_cast<std::size_t>(y)*a.width+static_cast<unsigned>(x))*4;
            if (alpha) return white*(static_cast<float>(std::to_integer<unsigned>(bytes[offset+3]))/255);
            auto c = [&](unsigned n) {
                const auto index = std::to_integer<unsigned>(bytes[offset+n]);
                return srgb ? linear[index] : static_cast<float>(index)/255;
            };
            return V{c(0),c(1),c(2)};
        });
}

V emitted(const Triangle& triangle, const Textures& textures, float u, float v) {
    const auto& m = *triangle.material;
    const V factor = rgb(m.emissive_color)*m.emissive_intensity;
    if (max_channel(factor)<=0) return {};
    const auto& vertices = triangle.v;
    const float a = 1-u-v;
    const float x = vertices[0].u*a+vertices[1].u*u+vertices[2].u*v;
    const float y = vertices[0].v*a+vertices[1].v*u+vertices[2].v*v;
    return factor*texel(textures,m,m.emissive_texture,x,y,white);
}

struct Emitters {
    std::vector<const Triangle*> entries;
    double weight = 0;

    explicit Emitters(Geometry& geometry) {
        for (auto& triangle : geometry.triangles) {
            const auto& v = triangle.v;
            const V n = cross(v[1].p-v[0].p,v[2].p-v[0].p);
            const auto& m = *triangle.material;
            const float area = 0.5F*std::sqrt(dot(n,n));
            const float strength = luminance(rgb(m.emissive_color))*m.emissive_intensity;
            if (area<=0 || strength<=0) continue;
            weight += static_cast<double>(area)*strength;
            triangle.emission_cumulative = weight;
            triangle.emission_area_weight = strength;
            entries.push_back(&triangle);
        }
    }

    float pdf(const Triangle& triangle, V wi, float distance) const {
        if (triangle.emission_area_weight<=0 || weight<=0) return 0;
        const auto& v = triangle.v;
        const V normal = normalize(cross(v[1].p-v[0].p,v[2].p-v[0].p));
        const float projected = std::abs(dot(normal,wi));
        if (projected<=0) return 0;
        return static_cast<float>(triangle.emission_area_weight/weight)*distance*distance/projected;
    }

    const Triangle& sample(Rng& rng) const {
        const auto pick = std::upper_bound(entries.begin(),entries.end(),weight*rng.next(),
            [](double value, const Triangle* t) { return value<t->emission_cumulative; });
        return **pick;
    }
};

struct Surface { V normal, geometric, color, emission, f0; float metallic, alpha; };
Surface surface(Hit hit, V outgoing, const Textures& textures) {
    const auto& v = hit.triangle->v;
    const auto& m = *hit.triangle->material;
    const float a = 1-hit.u-hit.v;
    const float u = v[0].u*a+v[1].u*hit.u+v[2].u*hit.v;
    const float w = v[0].v*a+v[1].v*hit.u+v[2].v*hit.v;
    const V e1 = v[1].p-v[0].p, e2 = v[2].p-v[0].p;
    V ng = normalize(cross(e1,e2));
    V n = normalize(v[0].n*a+v[1].n*hit.u+v[2].n*hit.v);
    if (dot(ng,outgoing) < 0) { ng = ng*(-1); n = n*(-1); }
    if (dot(n,ng) < 0.01F) n = ng;
    const float du1 = v[1].u-v[0].u, du2 = v[2].u-v[0].u;
    const float dv1 = v[1].v-v[0].v, dv2 = v[2].v-v[0].v;
    const float determinant = du1*dv2-du2*dv1;
    if (m.normal_scale != 0 && std::abs(determinant)>1e-10F) {
        const V direction = (e1*dv2-e2*dv1)*std::copysign(1.0F,determinant);
        const V t = normalize(direction-n*dot(n,direction));
        V b = cross(n,t);
        if (dot(b,(e2*du1-e1*du2)*std::copysign(1.0F,determinant))<0) b=b*(-1);
        const V map = texel(textures,m,m.normal_texture,u,w,{0.5F,0.5F,1})*2-white;
        const V mapped = normalize(n*map.z+(t*map.x+b*map.y)*m.normal_scale);
        if (dot(mapped,ng)>0.01F && dot(mapped,outgoing)>0.01F) n=mapped;
    }
    if (dot(n,outgoing) <= 0) n = ng;
    const V base = rgb(m.base_color)*texel(textures,m,m.base_color_texture,u,w,white) *
        (v[0].color*a+v[1].color*hit.u+v[2].color*hit.v);
    const V orm = texel(textures,m,m.orm_texture,u,w,white);
    const float metal = sat(m.metallic*orm.z);
    const float rough = std::clamp(m.roughness*orm.y,0.04F,1.0F);
    return {n,ng,base,emitted(*hit.triangle,textures,hit.u,hit.v),white*(0.04F*(1-metal))+base*metal,metal,rough*rough};
}

struct Lobes { V diffuse{}, specular{}; float pdf = 0; };
float specular_probability(const Surface& s) { return std::lerp(0.35F,1.0F,s.metallic); }
Lobes bsdf(const Surface& s, V view, V light) {
    const float nl = dot(s.normal,light), nv = dot(s.normal,view);
    if (nl <= 0 || nv <= 0 || dot(s.geometric,light) <= 0) return {};
    const V h = normalize(view+light);
    const float nh = sat(dot(s.normal,h)), vh = sat(dot(view,h));
    const float aa = s.alpha*s.alpha;
    const float denominator = (1-nh*nh)+nh*nh*aa;
    const float d = aa/(pi*denominator*denominator);
    const float visibility = 0.5F/(nl*std::sqrt(nv*nv*(1-aa)+aa)+
                                  nv*std::sqrt(nl*nl*(1-aa)+aa));
    const float grazing = std::pow(1-vh,5.0F);
    const V f = s.f0+(white-s.f0)*grazing;
    const float p = specular_probability(s);
    return {s.color*(white-f)*((1-s.metallic)*nl/pi),
            f*(d*visibility*nl), (1-p)*nl/pi+(vh>0?p*d*nh/(4*vh):0)};
}

V sample_bsdf(const Surface& s, V view, bool specular, Rng& rng) {
    const V t = normalize(cross(std::abs(s.normal.y)<0.999F ? V{0,1,0} : V{1,0,0},s.normal));
    const V b = cross(s.normal,t);
    const float u = rng.next(), phi = 2*pi*rng.next();
    const float z = specular ? std::sqrt((1-u)/((1-u)+s.alpha*s.alpha*u)) : std::sqrt(1-u);
    const float r = std::sqrt(std::max(0.0F,1-z*z));
    const V d = t*(r*std::cos(phi))+b*(r*std::sin(phi))+s.normal*z;
    return specular ? d*(2*dot(d,view))-view : d;
}

float mis(float a, float b) {
    if (a<=0) return 0;
    const float ratio=b/a;
    return 1/(1+ratio*ratio);
}

// Exact incoherent Fresnel series for the smooth, plane-parallel legacy pane.
std::array<float,2> slab(float incidence, float absorptance) {
    constexpr float ior = 1.5F;
    const float cosine = sat(incidence);
    const float inside = std::sqrt(1-(1-cosine*cosine)/(ior*ior));
    const float rs = (cosine-ior*inside)/(cosine+ior*inside);
    const float rp = (ior*cosine-inside)/(ior*cosine+inside);
    const float single = (rs*rs+rp*rp)*0.5F;
    const float medium = std::pow(1-sat(absorptance),1/inside);
    const float internal = single*medium;
    const float through = 1-single;
    const float transmission = through*through*medium/std::max(1e-7F,1-internal*internal);
    return {single+transmission*internal,transmission};
}

enum Pass { beauty, albedo, direct_diffuse, direct_specular, indirect_diffuse,
            indirect_specular, emission, background, sky_visibility, via_transmission, pass_count };
constexpr std::array names{"beauty","albedo","direct-diffuse","direct-specular",
    "indirect-diffuse","indirect-specular","emission","background","sky-visibility","via-transmission"};
using Pixel = std::array<V,pass_count>;

Pixel trace(const Geometry& geometry, const Textures& textures, const Sky& sky,
            const Emitters& emitters, const std::vector<runtime::RuntimeLight>& lights, Ray ray, float near, float far,
            unsigned depth, Rng& rng) {
    Pixel out{};
    V beta = white;
    float previous_pdf = 0;
    bool first_specular = false;
    bool transmitted = false;
    auto add = [&](Pass pass,V contribution) {
        out[pass] += contribution;
        if (transmitted) out[via_transmission] += contribution;
    };
    for (unsigned bounce=0; bounce <= depth; ++bounce) {
        const auto hit = geometry.trace(ray,bounce?epsilon:near,bounce?infinity:far);
        if (!hit.triangle) {
            const auto contribution = beta*sky.radiance(ray.direction,bounce==0);
            add(bounce==0?background:(bounce==1?(first_specular?direct_specular:direct_diffuse):
                (first_specular?indirect_specular:indirect_diffuse)),
                previous_pdf==0 ? contribution : contribution*mis(previous_pdf,sky.pdf(ray.direction)));
            break;
        }
        const V view = ray.direction*(-1);
        const Surface s = surface(hit,view,textures);
        const V point = ray.origin+ray.direction*hit.t;
        const V origin = point+s.geometric*epsilon;
        if (bounce==0) out[albedo] = s.color;
        auto store = [&](V diffuse, V specular) {
            if (bounce==0) { add(direct_diffuse,diffuse); add(direct_specular,specular); }
            else add(first_specular?indirect_specular:indirect_diffuse,diffuse+specular);
        };
        if (max_channel(s.emission)>0) {
            const float pdf = emitters.pdf(*hit.triangle,ray.direction,hit.t);
            const float weight = previous_pdf>0 && pdf>0 ? mis(previous_pdf,pdf) : 1;
            add(bounce==0?emission:(bounce==1?(first_specular?direct_specular:direct_diffuse):
                (first_specular?indirect_specular:indirect_diffuse)),beta*s.emission*weight);
        }
        if (bounce==depth) break;
        if (hit.triangle->thin_dielectric) {
            const auto& v = hit.triangle->v;
            const auto& material = *hit.triangle->material;
            const float a = 1-hit.u-hit.v;
            const float u = v[0].u*a+v[1].u*hit.u+v[2].u*hit.v;
            const float t = v[0].v*a+v[1].v*hit.u+v[2].v*hit.v;
            const float absorptance = material.base_color.alpha *
                texel(textures,material,material.base_color_texture,u,t,white,true).x;
            const auto [r,through] = slab(dot(s.geometric,view),absorptance);
            const float total = r+through;
            if (total <= 0) break;
            beta = beta*total;
            if (rng.next()*total < r) {
                ray = {origin,s.geometric*(2*dot(s.geometric,view))-view};
            } else {
                ray = {point-s.geometric*epsilon,ray.direction};
                transmitted = true;
            }
            if (bounce==0) first_specular = true;
            previous_pdf = 0;
            continue;
        }

        const V light_direction = sky.sample(rng);
        const auto eval = bsdf(s,view,light_direction);
        const auto visible = eval.pdf>0 &&
            !geometry.trace({origin,light_direction},epsilon,infinity,true).triangle;
        if (visible) {
            const float pdf = sky.pdf(light_direction);
            const auto weight = beta*sky.radiance(light_direction)*(mis(pdf,eval.pdf)/pdf);
            store(weight*eval.diffuse,weight*eval.specular);
        }

        if (!emitters.entries.empty()) {
            const Triangle& emitter = emitters.sample(rng);
            const float sample_root = std::sqrt(rng.next());
            const float light_u = sample_root*(1-rng.next());
            const float light_v = sample_root-light_u;
            const V target = emitter.v[0].p*(1-sample_root)+emitter.v[1].p*light_u+
                emitter.v[2].p*light_v;
            const V delta = target-origin;
            const float distance = std::sqrt(dot(delta,delta));
            if (distance>2*epsilon) {
                const V wi = delta*(1/distance);
                const auto f = bsdf(s,view,wi);
                const float pdf = emitters.pdf(emitter,wi,distance);
                if (f.pdf>0 && pdf>0 &&
                    !geometry.trace({origin,wi},epsilon,distance-epsilon,true).triangle) {
                    const auto w = beta*emitted(emitter,textures,light_u,light_v)*(mis(pdf,f.pdf)/pdf);
                    store(w*f.diffuse,w*f.specular);
                }
            }
        }

        if (bounce==0) {
            const V ambient = sample_bsdf(s,view,false,rng);
            if (dot(s.geometric,ambient)>0 &&
                !geometry.trace({origin,ambient},epsilon,infinity,true).triangle) out[sky_visibility]=white;
        }
        for (const auto& l : lights) {
            const bool sun = l.light.type == world::LightType::directional;
            const V delta = l.position-point;
            const float distance = sun ? infinity : std::sqrt(dot(delta,delta));
            if (distance<=epsilon) continue;
            const V wi = sun ? normalize(l.direction*(-1)) : delta*(1/distance);
            const auto f = bsdf(s,view,wi);
            if (f.pdf<=0 || geometry.trace({origin,wi},epsilon,distance-epsilon,true).triangle) continue;
            const float falloff = sun ? 1 : sat(1-distance/l.light.range);
            const auto& c = l.light.color;
            const V e = beta*V{c.red,c.green,c.blue}*(l.light.intensity*falloff*falloff);
            store(e*f.diffuse,e*f.specular);
        }

        const bool specular = rng.next()<specular_probability(s);
        const V wi = normalize(sample_bsdf(s,view,specular,rng));
        const auto f = bsdf(s,view,wi);
        if (f.pdf<=0) break;
        if (bounce==0) first_specular=specular;
        // Sample one lobe with its own PDF so the first-lobe AOVs add without
        // leaking glossy energy into diffuse (and vice versa).
        const V h = normalize(view+wi);
        const float nh=sat(dot(s.normal,h)), vh=sat(dot(view,h));
        const float aa=s.alpha*s.alpha, p=specular_probability(s);
        const float denom=(1-nh*nh)+nh*nh*aa;
        const float selected_pdf=specular ? (vh>0 ? p*aa*nh/(4*vh*pi*denom*denom) : 0) :
            (1-p)*sat(dot(s.normal,wi))/pi;
        if (selected_pdf<=0) break;
        beta=beta*(specular?f.specular:f.diffuse)*(1/selected_pdf);
        previous_pdf=f.pdf;
        ray={origin,wi};
        if (bounce>=3) {
            const float survive=std::clamp(max_channel(beta),0.05F,0.95F);
            if (rng.next()>=survive) break;
            beta=beta*(1/survive);
        }
    }
    out[beauty]=out[direct_diffuse]+out[direct_specular]+out[indirect_diffuse]+out[indirect_specular]+
        out[emission]+out[background];
    return out;
}

V column(const math::Mat4& m, unsigned k) { return {m(0,k),m(1,k),m(2,k)}; }

Geometry load_geometry(const world::World& world, const runtime::CookedMeshCatalog& meshes,
                       const runtime::CookedRenderMaterialCatalog& materials) {
    Geometry geometry;
    std::map<world::ResourceId,bool,decltype([](const auto& a,const auto& b) {
        return a.value.bytes()<b.value.bytes();
    })> glass_materials;
    for (const auto& instance : runtime::collect_render_mesh_instances(world)) {
        const auto* mesh=meshes.find(instance.mesh);
        const auto* material=instance.material ? materials.find(*instance.material) : nullptr;
        if (!mesh || !material) throw std::runtime_error("Missing cooked mesh or material");
        bool glass = false;
        if (!render::render_material_uses_gpu_scene_pbr(material->asset.version)) {
            auto [entry,inserted] = glass_materials.try_emplace(*instance.material,false);
            if (inserted) {
                std::ifstream shader(material->path.parent_path()/material->asset.fragment_shader_manifest);
                const std::string json((std::istreambuf_iterator<char>(shader)),{});
                const auto manifest = render::parse_cooked_shader_manifest(json);
                entry->second = render::render_material_uses_alpha_blending(material->asset.version) &&
                    manifest.valid && manifest.entry_point=="vice_architectural_glass_fs" &&
                    material->asset.roughness<=0.04F && material->asset.normal_scale==0;
            }
            glass = entry->second;
            if (!glass) throw std::runtime_error("Progressive reference supports indexed PBR and smooth legacy panes");
        }
        const auto matrix=runtime::runtime_model_matrix(instance);
        const V a=column(matrix,0), b=column(matrix,1), c=column(matrix,2), o=column(matrix,3);
        const float determinant = dot(a,cross(b,c));
        if (std::abs(determinant)<1e-15F) throw std::runtime_error("Singular instance transform");
        const V nx=cross(b,c)*(1/determinant), ny=cross(c,a)*(1/determinant), nz=cross(a,b)*(1/determinant);
        std::vector<Vertex> vertices;
        vertices.reserve(mesh->asset.vertices.size());
        for (const auto& v : mesh->asset.vertices) {
            vertices.push_back({o+a*v.position[0]+b*v.position[1]+c*v.position[2],
                normalize(nx*v.normal[0]+ny*v.normal[1]+nz*v.normal[2]),
                {v.color[0],v.color[1],v.color[2]},v.uv[0],v.uv[1]});
        }
        const auto& indices=mesh->asset.indices;
        for (std::size_t i=0;i+2<indices.size();i+=3) {
            Triangle triangle{{vertices.at(indices[i]),vertices.at(indices[i+1]),vertices.at(indices[i+2])},
                &material->asset,glass};
            if (determinant<0) std::swap(triangle.v[1],triangle.v[2]);
            geometry.triangles.push_back(triangle);
        }
    }
    if (geometry.triangles.empty()) throw std::runtime_error("The World has no traceable triangles");
    geometry.build(0,geometry.triangles.size());
    return geometry;
}

unsigned integer(std::string_view value, unsigned maximum) {
    unsigned result{};
    const auto [end, error]=std::from_chars(value.data(),value.data()+value.size(),result);
    if (error != std::errc{} || end != value.data()+value.size() || !result || result>maximum)
        throw std::runtime_error("Numeric argument outside supported range");
    return result;
}

void save(const fs::path& path, const std::vector<Pixel>& pixels, unsigned width, unsigned height,
          unsigned samples, Pass layer) {
    std::ofstream stream(path,std::ios::binary);
    stream << width << ' ' << height << ' ' << samples << '\n';
    std::vector<float> values;
    values.reserve(pixels.size()*3);
    for (const auto& p : pixels) {
        const auto value=p[layer]*(1/static_cast<float>(samples));
        values.insert(values.end(),{value.x,value.y,value.z});
    }
    stream.write(reinterpret_cast<const char*>(values.data()),
        static_cast<std::streamsize>(values.size()*sizeof(float)));
    if (!stream) throw std::runtime_error("Could not save reference buffer");
}

int run(char** argv) {
    auto scene=runtime::load_project({.manifest=argv[1],.cooked_cache_root=argv[2]});
    if (!scene.project) throw std::runtime_error(scene.diagnostics);
    const fs::path output=argv[3];
    if (!fs::create_directory(output)) throw std::runtime_error("Use a new reference output directory");
    const unsigned w=integer(argv[4],4096), h=integer(argv[5],4096);
    const unsigned spp=integer(argv[6],16384), depth=integer(argv[7],64), batch=integer(argv[8],16384);
    const unsigned threads=integer(argv[9],128);
    auto& world=*scene.project->world;
    const auto camera=runtime::primary_camera_view(world,static_cast<float>(w)/static_cast<float>(h));
    if (!camera || camera->camera.projection!=world::CameraProjection::perspective)
        throw std::runtime_error("Progressive reference requires a perspective World camera");
    runtime::CookedMeshCatalog meshes;
    runtime::CookedRenderMaterialCatalog materials;
    const auto& root=scene.project->cooked_content_root;
    if (!meshes.load(root) || !materials.load(root)) throw std::runtime_error(meshes.diagnostics()+materials.diagnostics());
    Textures textures;
    std::optional<render::EnvironmentAsset> environment;
    std::vector<fs::path> panoramas;
    for (const auto& entry : fs::recursive_directory_iterator(root)) {
        if (!entry.is_regular_file()) continue;
        if (entry.path().extension()==".venvc") panoramas.push_back(entry.path());
        if (entry.path().extension()!=".vtexc") continue;
        auto texture=render::load_texture_asset(entry.path());
        if (!texture) throw std::runtime_error(texture.diagnostics);
        const auto id=texture.asset->stable_id;
        if (!textures.try_emplace(id,std::move(*texture.asset)).second)
            throw std::runtime_error("Duplicate cooked texture ID");
    }
    const auto camera_entity=world.primary_camera();
    const auto sky_id=camera_entity ? world.resource_reference(*camera_entity,world::ResourceRole::sky_environment)
        : std::nullopt;
    std::sort(panoramas.begin(),panoramas.end());
    for (const auto& path : panoramas) {
        auto asset=render::load_environment_asset(path);
        if (!asset) throw std::runtime_error(asset.diagnostics);
        if (asset.asset->scope!=render::EnvironmentScope::global ||
            (sky_id && sky_id->value!=world::PersistentId{asset.asset->stable_id})) continue;
        environment=std::move(*asset.asset);
        break;
    }
    if (!environment) throw std::runtime_error("Progressive reference requires a cooked global HDR environment");
    const Sky sky(*environment);
    const auto lights=runtime::collect_runtime_lights(world);
    if (std::ranges::any_of(lights,[](const auto& light) {return light.light.type==world::LightType::spot;}))
        throw std::runtime_error("Progressive reference does not yet support spot lights");
    auto geometry=load_geometry(world,meshes,materials);
    const Emitters emitters(geometry);
    std::cout << geometry.triangles.size() << " triangles, " << emitters.entries.size()
              << " emissive triangles, " << lights.size() << " analytic lights\n" << std::flush;
    const V right=normalize(cross(camera->forward,camera->up));
    const float tan=std::tan(camera->camera.vertical_fov_radians*0.5F);
    std::vector<Pixel> out(static_cast<std::size_t>(w)*h);
    for (unsigned completed=0;completed<spp;) {
        const unsigned stop=std::min(completed+batch,spp);
        std::atomic<unsigned> next_row=0;
        const auto start=std::chrono::steady_clock::now();
        auto render_rows=[&] {
            for (auto y=next_row.fetch_add(1);y<h;y=next_row.fetch_add(1)) {
                for (unsigned x=0;x<w;++x) {
                    const auto i=static_cast<std::size_t>(y)*w+x;
                    for (unsigned sample=completed;sample<stop;++sample) {
                        Rng rng{(static_cast<std::uint64_t>(i)<<32)|sample};
                        const float u=(2*(static_cast<float>(x)+rng.next())/static_cast<float>(w)-1)*tan*
                            camera->aspect_ratio;
                        const float v=(1-2*(static_cast<float>(y)+rng.next())/static_cast<float>(h))*tan;
                        const V direction=normalize(camera->forward+right*u+camera->up*v);
                        const float c=dot(direction,camera->forward);
                        const auto pixel=trace(geometry,textures,sky,emitters,lights,{camera->position,direction},
                            camera->camera.near_plane/c,camera->camera.far_plane/c,depth,rng);
                        for (std::size_t layer=0;layer<pass_count;++layer) out[i][layer]+=pixel[layer];
                    }
                }
            }
        };
        {
            std::vector<std::jthread> workers;
            for (unsigned i=0;i<threads;++i) workers.emplace_back(render_rows);
        }
        completed=stop;
        const auto seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        if (completed<spp) save(output/("beauty-"+std::to_string(completed)+".rgb32f"),out,w,h,completed,beauty);
        std::cout << completed << " samples per pixel, last batch " << seconds << " s\n" << std::flush;
    }
    for (unsigned layer=0;layer<pass_count;++layer)
        save(output/(std::string(names[layer])+".rgb32f"),out,w,h,spp,static_cast<Pass>(layer));
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    if (argc!=10) {
        std::cerr << "Usage: vice_trace_reference PROJECT CONTENT NEW_OUTPUT WIDTH HEIGHT SPP BOUNCES BATCH THREADS\n";
        return 2;
    }
    try { return run(argv); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
