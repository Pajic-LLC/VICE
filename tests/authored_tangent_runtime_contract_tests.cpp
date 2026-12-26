#include <vice/render/authored_tangent_file.hpp>
#include <vice/render/authored_tangent_material.hpp>
#include <vice/tools/render_material_cooker.hpp>
#include <cassert>
#include <iostream>
using namespace vice::render;
using namespace vice::render::authored_tangent;
using namespace vice::tools::render_material_cooker;

static std::string m(std::string version, std::string shader, std::string vs, std::string fs) {
    return "vice-render-material " + version + "\nid 70000000-0000-4000-8000-000000000001\nshader \"" +
        shader + "\"\nvertex " + vs + "\nfragment " + fs + "\nbase_color 1 1 1 1\nmetallic 0\nroughness .45\n"
        "base_color_texture 70000000-0000-4000-8000-000000000002\nnormal_texture 70000000-0000-4000-8000-000000000003\n"
        "orm_texture 70000000-0000-4000-8000-000000000004\nemissive_texture 70000000-0000-4000-8000-000000000005\n"
        "normal_scale 1\nemissive_color 1 1 1\nemissive_intensity 0\nsampler linear linear linear repeat repeat repeat 1\n";
}
int main(int argc,char**argv) {
    assert(argc==2); auto dir=std::filesystem::path(argv[1]);
    auto file=dir/"fixture.vtangc";
    assert(!std::filesystem::exists(file));
    MeshAsset base;
    base.version=mesh_asset_format_version_v5;base.stable_id[0]=128;base.source_fingerprint=2345;
    base.vertices.resize(3);for(auto& v:base.vertices)v.normal[2]=1; base.indices={0,1,2};
    const Stream stream{.mesh_id=base.stable_id,.mesh_fingerprint=2345,.vertex_count=3,.index_count=3,
        .tangents={{1,0,0,-1},{1,0,0,-1},{1,0,0,-1}}};
    auto absent=load(base,file);assert(!absent.stream&&absent.diagnostics.empty());
    std::string why;auto bytes=encode(base,stream,why);assert(bytes.size()==header_bytes+48);
    auto write=[&](std::span<const std::byte>b){std::ofstream f{file,std::ios::binary}; f.write(reinterpret_cast<const char*>(b.data()),static_cast<std::streamsize>(b.size()));};
    write(bytes);
    assert(load(base,file).stream->tangents==stream.tangents);
    auto other=base;other.source_fingerprint++;assert(!load(other,file).stream);
    other=base;other.version=mesh_asset_format_version_v7;assert(!load(other,file).stream);
    write(std::span(bytes).first(bytes.size()-1));assert(!load(base,file).diagnostics.empty());
    bytes.back()^=std::byte{1};write(bytes);assert(!load(base,file).diagnostics.empty());
    std::filesystem::remove(file);std::filesystem::create_symlink(dir/"missing",file);
    assert(!load(base,file).diagnostics.empty());std::filesystem::remove(file);
    assert(mesh_material_pair(false,false,false)&&mesh_material_pair(false,false,true));
    assert(mesh_material_pair(true,true,false)&&!mesh_material_pair(true,true,true));
    assert(!mesh_material_pair(true,false,false)&&!mesh_material_pair(false,true,false));
    auto build=[](const std::string& text){auto parsed=parse_source_manifest(text);if(!parsed.source)std::cerr<<parsed.diagnostics<<"\n"<<text;assert(parsed.source);
        auto c=cook(*parsed.source,"vertex/shader.vice.json","fragment/shader.vice.json");
        assert(c.success);auto d=decode_render_material_asset(c.bytes);assert(d.asset);return *d.asset;};
    std::string src(source),vs(vertex_entry),fs(fragment_entry),gs(glass_entry);
    auto opaque=m("3",src,vs,fs),blend=m("5",src,vs,fs),glass=m("5",src,vs,gs);
    auto v3=build(opaque),v5=build(blend),g5=build(glass+"thin_glass_two_sided 1\n");
    assert(v3.version==3&&v5.version==5&&g5.version==5&&g5.metallic==1);
    assert(v3.normal_texture==v5.normal_texture&&v3.normal_texture==g5.normal_texture);
    assert(!parse_source_manifest(m("3",src,vs,gs)).source);
    assert(!parse_source_manifest(m("4",src,vs,fs)).source);
    assert(!parse_source_manifest(m("3",src,vs,"legacy_fs")).source);
    assert(!parse_source_manifest(m("3","shaders/legacy.hlsl",vs,fs)).source);
    assert(!parse_source_manifest(m("3",src,"legacy_vs","legacy_fs")).source);
    auto bad=*parse_source_manifest(opaque).source; bad.fragment_entry="legacy_fs";
    assert(!cook(bad,"vertex/shader.vice.json","fragment/shader.vice.json").success);
    assert(material_contract(3,vs,fs).valid&&material_contract(3,vs,fs).enabled);
    assert(material_contract(5,vs,gs).colored_transmission&&!material_contract(3,vs,gs).valid);
    assert(tangent_layout.stride==16 && tangent_layout.attributes[0].shader_location==4);
    static_assert(sizeof(MeshVertex)==44);
    std::cout<<"Actual static sidecar load/identity/truncation/symlink guards, material parse/cook pair rules, legacy ABI and colored dielectric marker: PASS\n";
}
