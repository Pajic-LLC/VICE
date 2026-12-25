#include <vice/tools/presentation_cooker.hpp>
#include <vice/tools/mesh_cooker.hpp>
#include <vice/tools/render_material_cooker.hpp>
#include <vice/tools/texture_cooker.hpp>
#include <vice/tools/world_cooker.hpp>
#include <vice/runtime/skinning.hpp>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>

namespace {
using namespace vice;
std::string text(const std::filesystem::path &p) {
    std::ifstream file(p,std::ios::binary);
    assert(file);
    return {std::istreambuf_iterator<char>{file},{}};
}
void write(const std::filesystem::path &p,std::string_view s) {
    std::ofstream file(p,std::ios::binary); file.write(s.data(),static_cast<std::streamsize>(s.size()));
    assert(file);
}
std::string changed(std::string s,std::string_view a,std::string_view b) {
    const auto at=s.find(a); assert(at!=std::string::npos);s.replace(at,a.size(),b);return s;
}
auto inventory(const std::filesystem::path &root) {
    std::map<std::string,std::string> out;
    for (const auto &f:std::filesystem::recursive_directory_iterator(root))
        if (f.is_regular_file()) out.emplace(f.path().lexically_relative(root).generic_string(),text(f.path()));
    return out;
}
}
int main() {
    const auto tmp = std::filesystem::temp_directory_path()/("vice-rig-pbr-"+world::PersistentId::random().to_string());
    std::filesystem::create_directory(tmp);
    struct Cleanup {std::filesystem::path p;~Cleanup(){std::error_code ec;std::filesystem::remove_all(p,ec);}} cleanup{tmp};
    const auto source=std::filesystem::path{VICE_TEXTURED_RIG_FIXTURE};
    const auto good=text(source);
    const world::ResourceId rig{*world::PersistentId::parse("a4000000-0000-4000-8000-000000000200")};
    const auto root=*world::PersistentId::parse("a2000000-0000-4000-8000-000000000003");
    std::string d;
    auto import=[&](const std::filesystem::path &from,const std::filesystem::path &to,bool pbr=true,bool derived=false) {
        return tools::import_rig(from,to,rig,root,&d,{.textured_pbr=pbr,.derive_normal_tangents=derived});
    };
    assert(!import(source,tmp/"legacy-reject",false)&&!std::filesystem::exists(tmp/"legacy-reject"));
    const auto out=tmp/"textured";
    if (!import(source,out)) {std::cerr<<d<<'\n';return 1;}
    assert(import(source,tmp/"repeated"));
    assert(inventory(out)==inventory(tmp/"repeated"));
    assert(!import(source,out));
    const auto rig_asset=presentation::read_rig(out/"character.vrig",&d);
    assert(rig_asset&&rig_asset->skins.size()==1&&rig_asset->skins[0].vertices.size()==6);
    auto authored=tools::mesh_cooker::parse_source_manifest(text(out/"node_0.vmesh"));
    assert(authored.source&&authored.source->vertices.size()==6&&authored.source->indices.size()==6);
    assert(!authored.source->build_virtual_geometry_proxies);
    const auto &v=authored.source->vertices[1];
    assert(v.uv[0]==1&&v.uv[1]==0&&v.color[0]==.25F&&v.color[1]==.5F&&v.color[2]==.75F);
    const auto mesh_bytes=tools::mesh_cooker::cook(*authored.source);
    assert(mesh_bytes.success);
    const auto decoded_mesh=render::decode_mesh_asset(mesh_bytes.bytes);
    assert(decoded_mesh.asset&&decoded_mesh.asset->vertices==authored.source->vertices);
    const auto world_source=tools::world_cooker::parse_source_manifest(text(out/"bindings.vworld"));
    assert(world_source.snapshot);
    world::World w;
    assert(w.restore(*world_source.snapshot));
    const auto child=std::find_if(world_source.snapshot->entities.begin(),world_source.snapshot->entities.end(),
        [](const auto &e){return e.rig_part.has_value();});
    assert(child!=world_source.snapshot->entities.end());
    const auto entity=*w.find(child->persistent_id);
    const auto material=w.resource_reference(entity,world::ResourceRole::render_material);
    assert(material&&material->valid());
    const auto descriptor=tools::render_material_cooker::parse_source_manifest(
        text(out/"materials"/(material->value.to_string()+".vmat")));
    assert(descriptor.source);
    const auto &m=*descriptor.source;
    assert(m.version==3&&m.fragment_entry=="vice_surface_fs"&&m.vertex_entry=="vice_surface_vs");
    assert(m.base_color.red==.5F&&m.base_color.green==.7F&&m.base_color.blue==.9F&&m.base_color.alpha==1.F);
    assert(m.metallic==.4F&&m.roughness==.8F&&m.normal_scale==0.F&&m.emissive_color.blue==.6F);
    assert(m.address_u==render::AddressMode::clamp_to_edge&&m.address_v==render::AddressMode::mirrored_repeat);
    assert(text(out/"shaders/vice_surface_v3.hlsl").find("vice_surface_vs")!=std::string::npos);
    auto mat_bytes=tools::render_material_cooker::cook(m,"test/vertex/shader.vice.json","test/fragment/shader.vice.json");
    assert(mat_bytes.success&&render::decode_render_material_asset(mat_bytes.bytes).asset);
    auto map_pixels=[&](auto uid,render::TextureColorSpace space){
        const auto id=world::PersistentId{uid}.to_string();
        const auto manifest=tools::texture_cooker::parse_source_manifest(text(out/"textures"/(id+".vtex")));
        assert(manifest.source&&manifest.source->color_space==space);
        const auto image=text(out/manifest.source->image_source);
        const auto cooked=tools::texture_cooker::cook(*manifest.source,std::as_bytes(std::span{image}));
        assert(cooked.success);
        const auto decoded=render::decode_texture_asset(cooked.bytes);
        assert(decoded.asset&&decoded.asset->color_space==space);
        std::vector<unsigned> result;
        for (const auto byte:render::texture_mip_rgba8(*decoded.asset,0)) result.push_back(std::to_integer<unsigned>(byte));
        return result;
    };
    const auto base=map_pixels(m.base_color_texture,render::TextureColorSpace::srgb);
    const auto orm=map_pixels(m.orm_texture,render::TextureColorSpace::linear);
    const auto emission=map_pixels(m.emissive_texture,render::TextureColorSpace::srgb);
    const auto normal=map_pixels(m.normal_texture,render::TextureColorSpace::linear);
    assert((base==std::vector<unsigned>{10,20,30,255,40,50,60,255,70,80,90,255,100,110,120,255}));
    assert((orm==std::vector<unsigned>{128,32,64,255,160,96,128,255,192,160,192,255,255,224,255,255}));
    assert((emission==std::vector<unsigned>{11,21,31,255,41,51,61,255,71,81,91,255,101,111,121,255}));
    assert((normal==std::vector<unsigned>{128,128,255,255}));
    write(out/"runtime.vrigc",text(out/"character.vrig"));
    runtime::RuntimeSkinningCache cache;
    assert(cache.reset(out,&d));
    runtime::SkinningMeshView first, second;
    cache.begin_frame();
    assert(cache.evaluate(w,child->persistent_id,*decoded_mesh.asset,first,&d)&&first.asset&&first.changed);
    const auto initial=first.asset->vertices;
    cache.end_frame();
    const auto owner=*w.find(root);
    auto playback=*w.animation(owner);playback.time=.75;
    assert(w.set_animation(owner,playback));
    cache.begin_frame();
    assert(cache.evaluate(w,child->persistent_id,*decoded_mesh.asset,second,&d)&&second.asset&&second.changed);
    assert(first.resource==second.resource&&w.resource_reference(entity,world::ResourceRole::render_material)==material);
    assert(initial.size()==second.asset->vertices.size()&&std::abs(second.asset->vertices[1].position[0]-initial[1].position[0]-.375F)<1e-5F);
    for (std::size_t i=0;i<initial.size();++i) {
        const auto &a=initial[i],&b=second.asset->vertices[i];
        assert(a.uv[0]==b.uv[0]&&a.uv[1]==b.uv[1]&&a.color[0]==b.color[0]&&a.color[1]==b.color[1]&&a.color[2]==b.color[2]);
        assert(second.previous[i]==a);
    }
    cache.end_frame();

    const auto with_normal=changed(good,R"("emissiveFactor":)",R"("normalTexture":{"index":3,"scale":0.6},"emissiveFactor":)");
    const auto normal_source=tmp/"normal-map.gltf";write(normal_source,with_normal);
    assert(!import(normal_source,tmp/"undeclared-normal-derivation")&&!std::filesystem::exists(tmp/"undeclared-normal-derivation"));
    assert(import(normal_source,tmp/"derived-normal",true,true));
    auto authored_normal=with_normal;
    const std::string marker=R"("TEXCOORD_0":2)";
    const std::string insert=marker+R"(,"TANGENT":9)";
    const auto first_marker=authored_normal.find(marker);
    assert(first_marker!=std::string::npos);
    authored_normal.replace(first_marker,marker.size(),insert);
    const auto second_marker=authored_normal.find(marker,first_marker+insert.size());
    assert(second_marker!=std::string::npos);
    authored_normal.replace(second_marker,marker.size(),insert);
    write(tmp/"authored-normal.gltf",authored_normal);
    assert(import(tmp/"authored-normal.gltf",tmp/"matching-normal"));
    assert(inventory(tmp/"derived-normal")==inventory(tmp/"matching-normal"));
    const auto dmat=tools::render_material_cooker::parse_source_manifest(text(tmp/"derived-normal/materials"/(material->value.to_string()+".vmat")));
    assert(dmat.source&&dmat.source->normal_scale==.6F);
    const auto norm_manifest=tools::texture_cooker::parse_source_manifest(
        text(tmp/"derived-normal/textures"/(world::PersistentId{dmat.source->normal_texture}.to_string()+".vtex")));
    assert(norm_manifest.source&&norm_manifest.source->color_space==render::TextureColorSpace::linear);
    const auto norm_image=text(tmp/"derived-normal"/norm_manifest.source->image_source);
    const auto norm_cooked=tools::texture_cooker::cook(*norm_manifest.source,std::as_bytes(std::span{norm_image}));
    assert(norm_cooked.success);
    const auto norm_decoded=render::decode_texture_asset(norm_cooked.bytes);
    assert(norm_decoded.asset);
    std::vector<unsigned> normal_bytes;
    for (const auto byte:render::texture_mip_rgba8(*norm_decoded.asset,0)) normal_bytes.push_back(std::to_integer<unsigned>(byte));
    assert((normal_bytes==std::vector<unsigned>{128,128,255,255,150,112,245,255,90,160,240,255,190,130,230,255}));
    auto collapsed=changed(changed(with_normal,marker,R"("TEXCOORD_0":10)"),marker,R"("TEXCOORD_0":10)");
    write(tmp/"collapsed.gltf",collapsed);
    assert(!import(tmp/"collapsed.gltf",tmp/"collapsed-output",true,true)&&!std::filesystem::exists(tmp/"collapsed-output"));
    auto bad_tangent=changed(changed(authored_normal,R"("TANGENT":9)",R"("TANGENT":11)"),R"("TANGENT":9)",R"("TANGENT":11)");
    write(tmp/"bad-tangent.gltf",bad_tangent);
    assert(!import(tmp/"bad-tangent.gltf",tmp/"bad-tangent-output",true,true)&&!std::filesystem::exists(tmp/"bad-tangent-output"));

    const auto negative=[&](const std::string &name,const std::string &document) {
        const auto path=tmp/(name+".gltf");write(path,document);
        assert(!import(path,tmp/name)&&!std::filesystem::exists(tmp/name));
    };
    negative("alpha",changed(good,"\"alphaMode\":\"OPAQUE\"","\"alphaMode\":\"BLEND\""));
    negative("external",changed(good,"data:image/png;base64,","../external.png?"));
    negative("uv1",changed(good,"\"texCoord\":0","\"texCoord\":1"));
    negative("no-uv",changed(changed(good,",\"TEXCOORD_0\":2",""),",\"TEXCOORD_0\":2",""));
    negative("normal",changed(good,"\"emissiveTexture\"","\"normalTexture\""));
    negative("nearest",changed(good,"\"minFilter\":9987","\"minFilter\":9728"));
    negative("variant",changed(good,"\"alphaMode\":\"OPAQUE\"","\"doubleSided\":true,\"alphaMode\":\"OPAQUE\""));
    negative("scale",changed(good,"\"name\":\"joint\"","\"name\":\"joint\",\"scale\":[1,2,1]"));
    negative("split-material",changed(good,"\"indices\":6,\"material\":0","\"indices\":6"));
    negative("required-extension",changed(good,"\"scene\":0","\"extensionsRequired\":[\"KHR_texture_transform\"],\"scene\":0"));
    const auto actual_instances=changed(good,R"("mesh":0,"skin":0)",
        R"("mesh":0,"skin":0,"extensions":{"EXT_mesh_gpu_instancing":{"attributes":{"TRANSLATION":8}}})");
    const auto rejected_with=[&](const std::string &name,const std::string &document,std::string_view why) {
        negative(name,document);
        assert(d.find(why)!=std::string::npos);
    };
    rejected_with("optional-instancing",changed(actual_instances,R"("scene":0)",
        R"("extensionsUsed":["EXT_mesh_gpu_instancing"],"scene":0)"),"declared extensions");
    rejected_with("undeclared-instancing",actual_instances,"GPU instancing");
    rejected_with("unknown-optional-extension",changed(good,R"("scene":0)",
        R"("extensionsUsed":["EXT_unsupported_neutral"],"scene":0)"),"declared extensions");
    const auto materialless=changed(changed(good,R"("indices":6,"material":0)",R"("indices":6)"),
        R"("indices":6,"material":0)",R"("indices":6)");
    rejected_with("implicit-material",materialless,"explicit authored material");
    // This opt-in is stricter; the ordinary materialless rig stays supported.
    assert(import(tmp/"implicit-material.gltf",tmp/"legacy-materialless",false));
    assert(!std::filesystem::exists(tmp/"legacy-materialless/materials"));
    for (const auto &row:std::filesystem::directory_iterator(tmp))
        assert(row.path().filename().string().rfind(".vice-rig-import-",0)!=0);
    std::cout<<"Textured rig: deterministic opaque PBR staging, four cooked texture maps, material binding, moving skin UV/color stability, explicit normal frames and atomic rejection cases.\n";
}
