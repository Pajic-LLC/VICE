#include "rig_pbr_import.hpp"
#include <cgltf.h>
#include "rig_pbr_shader.hpp"
#include <vice/tools/texture_cooker.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <optional>
#include <sstream>
#include <span>
#include <string_view>

namespace vice::tools {
namespace {
using texture_cooker::ImageData;
constexpr std::size_t max_input_pixels = 16U * 1024U * 1024U;
constexpr std::size_t max_output_pixels = 16U * 1024U * 1024U;
bool fail(std::string *d, std::string why) {
    if (d) *d = std::move(why);
    return false;
}
world::ResourceId role_id(world::ResourceId seed, unsigned role, std::uint32_t index) {
    auto bytes = seed.value.bytes();
    bytes[0] ^= static_cast<std::uint8_t>(role);
    for (unsigned i=0; i<4; ++i) bytes[12+i] ^= static_cast<std::uint8_t>((index >> (8*i)) & 255U);
    return {world::PersistentId{bytes}};
}
bool unit(float v) { return std::isfinite(v) && v >= 0 && v <= 1; }
bool units(std::span<const float> values) { return std::ranges::all_of(values, unit); }
unsigned channel(const ImageData &image, std::size_t i, unsigned k) {
    return std::to_integer<unsigned>(image.rgba8[4*i+k]);
}
ImageData solid(unsigned r, unsigned g, unsigned b) {
    return {1U, 1U, {std::byte(r), std::byte(g), std::byte(b), std::byte{255}}};
}
std::string ppm(const ImageData &image) {
    // OPAQUE glTF explicitly ignores coverage. Preserve all RGB bytes with no
    // transfer-function change; the existing texture cooker owns color space.
    std::string out = "P6\n" + std::to_string(image.width) + " " + std::to_string(image.height) + "\n255\n";
    const auto count = static_cast<std::size_t>(image.width) * image.height;
    out.reserve(out.size() + count*3);
    for (std::size_t i=0; i<count; ++i)
        for (unsigned k=0; k<3; ++k)
            out.push_back(static_cast<char>(channel(image, i, k)));
    return out;
}
std::optional<std::string_view> wrap(int value) {
    switch (value) {
    case 10497: return "repeat";
    case 33071: return "clamp";
    case 33648: return "mirror";
    default: return {};
    }
}
struct Sampler {
    std::string_view u = "repeat", v = "repeat";
    friend bool operator==(const Sampler &, const Sampler &) = default;
};
std::optional<Sampler> sampler_of(const cgltf_texture &tex) {
    if (!tex.sampler) return Sampler{};
    const auto &s = *tex.sampler;
    // glTF's unspecified filter allows the normal trilinear default; explicit
    // nearest or non-mip filtering would change sampling in this VICE profile.
    if (s.extensions_count || (s.mag_filter && s.mag_filter != 9729) ||
        (s.min_filter && s.min_filter != 9987)) return {};
    const auto u=wrap(s.wrap_s), v=wrap(s.wrap_t);
    if (!u || !v) return {};
    return Sampler{*u,*v};
}

std::vector<std::byte> embedded_png_uri(std::string_view uri) {
    constexpr std::string_view prefix = "data:image/png;base64,";
    if (!uri.starts_with(prefix)) return {};
    uri.remove_prefix(prefix.size());
    if (uri.empty() || uri.size()%4 || uri.size()>((16U*1024U*1024U+2)/3)*4) return {};
    const auto value=[](char c)->int {
        if (c>='A' && c<='Z') return c-'A';
        if (c>='a' && c<='z') return c-'a'+26;
        if (c>='0' && c<='9') return c-'0'+52;
        if (c=='+') return 62;
        if (c=='/') return 63;
        return -1;
    };
    std::vector<std::byte> out;
    out.reserve(uri.size()/4*3);
    for (std::size_t i=0; i<uri.size(); i+=4) {
        const int a=value(uri[i]), b=value(uri[i+1]);
        if (a<0 || b<0) return {};
        const bool last=i+4==uri.size(), p=uri[i+2]=='=', q=uri[i+3]=='=';
        if ((p || q) && !last) return {};
        if (p && (!q || (b&15))) return {};
        const int c=p ? 0 : value(uri[i+2]), e=q ? 0 : value(uri[i+3]);
        if (c<0 || e<0 || (q && !p && (c&3))) return {};
        out.push_back(std::byte((a<<2)|(b>>4)));
        if (!p) out.push_back(std::byte(((b&15)<<4)|(c>>2)));
        if (!q) out.push_back(std::byte(((c&3)<<6)|e));
    }
    return out;
}

std::span<const std::byte> image_bytes(const cgltf_image &image, std::vector<std::byte> &owned) {
    if (image.extensions_count) return {};
    if (image.buffer_view && !image.uri) {
        const auto &view=*image.buffer_view;
        if (!image.mime_type || std::string_view(image.mime_type)!="image/png" ||
            !view.buffer || !view.buffer->data || view.data || view.has_meshopt_compression || view.extensions_count ||
            view.offset>view.buffer->size || view.size>view.buffer->size-view.offset)
            return {};
        return {static_cast<const std::byte *>(view.buffer->data)+view.offset, view.size};
    }
    if (image.uri && !image.buffer_view) {
        if (image.mime_type && std::string_view(image.mime_type)!="image/png") return {};
        owned=embedded_png_uri(image.uri);
        return owned;
    }
    return {};
}

bool read_map(const cgltf_texture_view &view, std::string_view role, std::optional<ImageData> &result,
              std::optional<Sampler> &sampling, std::size_t &pixels, std::string *d) {
    if (!view.texture) return true;
    if (view.texcoord!=0 || view.has_transform || view.texture->has_basisu || view.texture->has_webp ||
        !view.texture->image || view.texture->extensions_count)
        return fail(d, std::string(role)+": only embedded PNG, TEXCOORD_0 and untransformed sampling are supported.");
    const auto sample=sampler_of(*view.texture);
    if (!sample || (sampling && *sampling != *sample))
        return fail(d, std::string(role)+": all maps must share one supported linear trilinear sampler.");
    sampling=sample;
    std::vector<std::byte> owned;
    const auto bytes=image_bytes(*view.texture->image, owned);
    if (bytes.empty())
        return fail(d, std::string(role)+": image must be embedded 8-bit PNG; external files and other formats are rejected.");
    auto decoded=texture_cooker::decode_embedded_png(bytes,max_input_pixels-pixels);
    if (!decoded.image)
        return fail(d, std::string(role)+": "+decoded.diagnostics);
    pixels+=static_cast<std::size_t>(decoded.image->width)*decoded.image->height;
    result=std::move(decoded.image);
    return true;
}

bool unsupported(const cgltf_material &m) {
    return m.has_pbr_specular_glossiness || m.has_clearcoat || m.has_transmission || m.has_volume ||
           m.has_ior || m.has_specular || m.has_sheen || m.unlit || m.has_emissive_strength ||
           m.has_iridescence || m.has_diffuse_transmission || m.has_anisotropy || m.has_dispersion || m.extensions_count != 0 ||
           m.alpha_mode != cgltf_alpha_mode_opaque || m.double_sided;
}
} // namespace

bool RigPbrImport::prepare(const cgltf_data &data, const cgltf_mesh &mesh,
                           world::ResourceId &material, bool &requires_uv0, bool &requires_normal_frame, std::string *d) {
    material={}; requires_uv0=false; requires_normal_frame=false;
    if (!mesh.primitives_count) return fail(d,"Textured rig mesh has no primitives.");
    const auto *m=mesh.primitives[0].material;
    for (std::size_t i=0;i<mesh.primitives_count;++i) {
        if (mesh.primitives[i].material!=m)
            return fail(d,"Textured rig nodes require one shared material across their primitives; split multi-material meshes into authored skin nodes.");
        if (mesh.primitives[i].mappings_count || mesh.primitives[i].extensions_count)
            return fail(d,"Textured rig material variants or primitive extensions are unsupported.");
    }
    if (!m) return fail(d,"Textured PBR requires an explicit authored material; the implicit glTF default is unsupported.");
    const auto index=static_cast<std::size_t>(m-data.materials);
    if (index>=data.materials_count || index>=65535)
        return fail(d,"Textured rig material index is invalid.");
    if (const auto old=sources_.find(index); old!=sources_.end()) {
        material=old->second.material; requires_uv0=old->second.uv0; requires_normal_frame=old->second.normal_frame; return true;
    }
    if (unsupported(*m))
        return fail(d,"Textured rig profile supports single-sided opaque metallic/roughness only; layered optics, alpha and special material extensions need explicit native support.");
    const auto &p=m->pbr_metallic_roughness;
    if (!units(std::span<const float>(p.base_color_factor,4)) ||
        !units(std::span<const float>(m->emissive_factor,3)) || !unit(p.metallic_factor) ||
        !unit(p.roughness_factor) || (m->occlusion_texture.texture && !unit(m->occlusion_texture.scale)) ||
        (m->normal_texture.texture && (!std::isfinite(m->normal_texture.scale) ||
                                      m->normal_texture.scale<0 || m->normal_texture.scale>16)))
        return fail(d,"Textured rig material factors are invalid (color/ORM 0–1, normal scale 0–16).");
    std::optional<Sampler> sampling;
    std::optional<ImageData> color,mr,ao,emission,normal;
    if (!read_map(p.base_color_texture,"base color",color,sampling,input_pixels_,d) ||
        !read_map(p.metallic_roughness_texture,"metallic roughness",mr,sampling,input_pixels_,d) ||
        !read_map(m->occlusion_texture,"occlusion",ao,sampling,input_pixels_,d) ||
        !read_map(m->emissive_texture,"emissive",emission,sampling,input_pixels_,d) ||
        !read_map(m->normal_texture,"normal",normal,sampling,input_pixels_,d))
        return false;
    if (mr && ao && (mr->width!=ao->width || mr->height!=ao->height))
        return fail(d,"Occlusion and metallic/roughness maps must use identical dimensions before ORM packing.");
    const auto *size=mr ? &*mr : ao ? &*ao : nullptr;
    ImageData orm{size ? size->width : 1U,size ? size->height : 1U,{}};
    const auto count=static_cast<std::size_t>(orm.width)*orm.height;
    if (count>max_output_pixels-output_pixels_)
        return fail(d,"Textured rig output pixel budget exceeded.");
    orm.rgba8.resize(count*4);
    for (std::size_t i=0;i<count;++i) {
        unsigned r=255;
        if (ao) r=static_cast<unsigned>(std::lround(255.0f + m->occlusion_texture.scale *
                                                (static_cast<float>(channel(*ao,i,0))-255.0f)));
        orm.rgba8[i*4]=std::byte(r);
        orm.rgba8[i*4+1]=std::byte(mr ? channel(*mr,i,1) : 255U);
        orm.rgba8[i*4+2]=std::byte(mr ? channel(*mr,i,2) : 255U);
        orm.rgba8[i*4+3]=std::byte{255};
    }
    if (!color) color=solid(255,255,255);
    if (!emission) emission=solid(255,255,255);
    if (!normal) normal=solid(128,128,255);
    Source source;
    source.material=role_id(seed_,0x41,static_cast<std::uint32_t>(index)+1);
    source.uv0=sampling.has_value();
    source.normal_frame=m->normal_texture.texture!=nullptr;
    if (!source.material.valid()) return fail(d,"Derived rig material ID is nil.");
    const auto sampler=sampling.value_or(Sampler{});
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out<<std::setprecision(9)<<"vice-render-material 3\nid "<<source.material.value.to_string()
       <<"\nshader \"shaders/vice_surface_v3.hlsl\"\nvertex vice_surface_vs\nfragment vice_surface_fs\nbase_color "
       <<p.base_color_factor[0]<<' '<<p.base_color_factor[1]<<' '<<p.base_color_factor[2]<<" 1"
       <<"\nmetallic "<<p.metallic_factor<<"\nroughness "<<p.roughness_factor<<"\nnormal_scale "
       <<(source.normal_frame ? m->normal_texture.scale : 0.F)<<"\nemissive_color "
       <<m->emissive_factor[0]<<' '<<m->emissive_factor[1]<<' '<<m->emissive_factor[2]
       <<"\nemissive_intensity 1\nsampler linear linear linear "<<sampler.u<<' '<<sampler.v<<" repeat 1\n";
    const std::array<std::string_view,4> roles{"base_color","normal","orm","emissive"};
    const std::array<const ImageData *,4> maps{&*color,&*normal,&orm,&*emission};
    for (std::size_t i=0;i<maps.size();++i) {
        const auto &image=*maps[i];
        const auto pixels=static_cast<std::size_t>(image.width)*image.height;
        if (pixels>max_output_pixels-output_pixels_)
            return fail(d,"Textured rig output pixel budget exceeded.");
        output_pixels_+=pixels;
        const auto uid=role_id(seed_,0x42+static_cast<unsigned>(i),static_cast<std::uint32_t>(index)+1);
        if (!uid.valid()) return fail(d,"Derived rig texture ID is nil.");
        const auto id=uid.value.to_string();
        const std::string relative="textures/"+id;
        source.files.emplace(relative+".ppm",ppm(image));
        source.files.emplace(relative+".vtex","vice-texture-source 1\nid "+id+
            "\nimage \""+relative+".ppm\"\ncolor_space "+(i==0 || i==3 ? "srgb" : "linear")+"\n");
        out<<roles[i]<<"_texture "<<id<<'\n';
    }
    source.files.emplace("materials/"+source.material.value.to_string()+".vmat",out.str());
    material=source.material; requires_uv0=source.uv0; requires_normal_frame=source.normal_frame;
    sources_.emplace(index,std::move(source));
    return true;
}

std::vector<world::ResourceId> RigPbrImport::materials() const {
    std::vector<world::ResourceId> result;
    for (const auto &[index, source] : sources_) { (void)index; result.push_back(source.material); }
    return result;
}
bool RigPbrImport::write_sources(const std::filesystem::path &root, std::string *d) const {
    if (sources_.empty()) return true;
    std::error_code ec;
    auto write=[&](const auto &relative,std::string_view bytes) {
        const auto path=root/relative;
        std::filesystem::create_directories(path.parent_path(),ec);
        if (ec) return false;
        std::ofstream out(path,std::ios::binary);
        out.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));
        // A buffered write may look successful until its final flush/close.
        // Ensure no incomplete staged resource can be published by rename.
        out.close();
        return static_cast<bool>(out);
    };
    for (const auto &[index,source] : sources_) {
        (void)index;
        for (const auto &[path,bytes] : source.files)
            if (!write(path,bytes)) return fail(d,"Could not stage textured rig material or map.");
    }
    if (!write(std::filesystem::path{"shaders/vice_surface_v3.hlsl"},
               {reinterpret_cast<const char *>(rig_pbr_surface_shader), sizeof(rig_pbr_surface_shader)}))
        return fail(d,"Could not stage the standard engine PBR shader.");
    return true;
}
} // namespace vice::tools
