#include "../engine/runtime/src/static_mesh_upload.hpp"
#include "../engine/runtime/src/gpu_pbr_batches.hpp"
#include "../engine/runtime/src/gpu_shadow_batches.hpp"
#include <vice/runtime/presentation_proxies.hpp>
#include <vice/runtime/ray_tracing_scene.hpp>
#include <vice/runtime/resource_residency.hpp>
#include <vice/tools/mesh_cooker.hpp>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
using namespace vice;
namespace fs = std::filesystem;
void expect(bool ok, const char* why) { if (!ok) { std::cerr << why << '\n'; std::exit(1); } }
auto id(const char* text) { return *world::PersistentId::parse(text); }
void write(const fs::path& path, const std::vector<std::byte>& b) { std::ofstream f(path,std::ios::binary); f.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size())); expect(bool(f),"write fixture"); }
auto cook(const char* name, bool proxy, int x=2) {
    auto s=tools::mesh_cooker::parse_source_manifest("vice-mesh-source 1\nname surface\nid "+std::string(name)+
        "\ncollision triangle_mesh\nvertex 0 0 0 1 1 1\nvertex 0 0 2 1 1 1\nvertex "+std::to_string(x)+" 2 2 1 1 1\nvertex 2 2 0 1 1 1\ntriangle 0 1 2\ntriangle 0 2 3\n");
    expect(s.source.has_value(),"parse");s.source->build_virtual_geometry_proxies=proxy;
    auto c=tools::mesh_cooker::cook(*s.source); expect(c.success,"real cook");return c.bytes;
}
int main() {
    const char* s="91000000-0000-4000-8000-000000000012", *r="91000000-0000-4000-8000-000000000013", *v="91000000-0000-4000-8000-000000000014";
    const auto root=fs::temp_directory_path()/("vice-static-reclaim-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    expect(fs::create_directory(root),"fixture folder");
    struct Clean { fs::path p; ~Clean(){std::error_code e;fs::remove_all(p,e);} } clean{root};
    const auto bytes=cook(s,false); const auto p=root/"static.vmeshc";write(p,bytes);
    write(root/"rig.vmeshc",cook(r,false)); write(root/"virtual.vmeshc",cook(v,true));
    runtime::CookedMeshCatalog c;
    expect(c.load(root),"full decoder accepts real files");
    world::ResourceId sid{id(s)}, rid{id(r)}, vid{id(v)};
    const auto original=c.find(sid)->asset;
    const auto before_bounds=runtime::runtime_mesh_bounding_sphere(original.vertices);
    runtime::RenderMeshInstance i{.entity=id(r),.mesh=sid,.material=vid};
    const auto instances=std::span{&i,1U};
    const auto ray_before=runtime::build_runtime_ray_tracing_scene_plan(instances,c.records());
    expect(bool(ray_before)&&ray_before.blases.size()==1,"initial BLAS");
    c.release_static_upload_payloads(std::span{&rid,1U});
    c.release_static_upload_payloads(std::span{&rid,1U});
    const auto& row=*c.find(sid);
    expect(row.static_backing&&row.asset.vertices.capacity()==0&&row.asset.indices.capacity()==0,"release capacities");
    expect(row.asset.meshlet_geometry==original.meshlet_geometry&&row.asset.virtual_geometry_pages==original.virtual_geometry_pages,"preserve clusters");
    expect(row.vertex_count()==4&&row.index_count()==6,"counts");
    auto b=row.static_backing->bounds;
    expect(b.center.x==before_bounds.center.x&&b.center.y==before_bounds.center.y&&b.center.z==before_bounds.center.z&&b.radius==before_bounds.radius&&row.static_backing->origin_radius==std::sqrt(12.0F),"exact culling and camera bounds");
    expect(!c.find(rid)->static_backing&&!c.find(rid)->asset.vertices.empty()&&!c.find(vid)->static_backing&&!c.find(vid)->asset.vertices.empty(),"rig/virtual carve-outs");
    const auto ray_after=runtime::build_runtime_ray_tracing_scene_plan(instances,c.records());
    expect(bool(ray_after)&&ray_after.blases==ray_before.blases&&ray_before.instances==ray_after.instances,"BLAS/TLAS unchanged");
    auto shadows=runtime::detail::build_runtime_gpu_shadow_batch_plan(instances,c.records());
    expect(bool(shadows)&&shadows.plan.batches.size()==1&&shadows.plan.batches.front().index_count==6,"shadow draw");
    runtime::CookedRenderMaterialRecord mat;mat.resource_id=vid;mat.asset.version=render::render_material_asset_format_version_v4;
    auto pbr=runtime::detail::build_runtime_gpu_pbr_batch_plan(instances,c.records(),std::span{&mat,1U});
    expect(bool(pbr)&&pbr.plan.batches.size()==1&&pbr.plan.batches.front().index_count==6,"PBR draw");
    expect(runtime::presentation_proxy_catalogue(c).contains(sid),"static cosmetic meshes still resolve");
    runtime::RuntimeRenderResidentScene world_scene;
    world_scene.meshes.push_back(i);
    world_scene.meshes.back().material.reset();
    world_scene.meshes.back().spatial.region=world::RegionId{1};
    world_scene.residency.regions.push_back({.region=world::RegionId{1},.cell=world::StreamingCellId{1},.fidelity=world::RegionFidelity::full});
    runtime::CookedRenderMaterialCatalog materials;
    runtime::CookedTextureCatalog textures;
    constexpr std::uint64_t exact=4U*sizeof(render::MeshVertex)+6U*sizeof(std::uint32_t);
    for (auto budget : {exact,exact-1U,exact}) {
        auto plan=runtime::build_runtime_render_resource_residency(world_scene,c,materials,textures,{.geometry_bytes=budget});
        expect(bool(plan)&&plan.residency.geometry.resident(sid)==(budget==exact)&&
            plan.residency.geometry.resident_bytes==(budget==exact?exact:0),"admit/evict/readmit by exact original bytes");
    }
    runtime::CookedMeshCatalog editor;
    expect(editor.load(root)&&!editor.find(sid)->static_backing&&editor.find(sid)->asset.vertices==original.vertices,"full CPU catalogue unaffected");
    std::string d;
    for(int pass=0;pass<3;++pass){
        render::MeshAssetDecodeResult lease;
        const auto* a=runtime::detail::acquire_static_mesh_upload(row,lease,&d);
        expect(a&&a->vertices==original.vertices&&a->indices==original.indices,"all upload bytes after cold/eviction/reupload");
    }
    render::MeshAssetDecodeResult lease;
    for (std::size_t at : {0U,8U,12U,16U,20U,28U}) {
        auto mismatched=bytes;
        mismatched[at]=(at==8U)?std::byte{7}:mismatched[at]^std::byte{0xff};
        write(p,mismatched);
        expect(!runtime::detail::acquire_static_mesh_upload(row,lease,&d)&&
            d.find("identity prefix")!=std::string::npos&&!lease.asset,"wrong same-size magic/version/counts/fingerprint/UUID rejected before dispatch");
    }
    write(p,cook(r,false));expect(!runtime::detail::acquire_static_mesh_upload(row,lease,&d),"renamed wrong id rejected");
    write(p,cook(s,false,4));expect(!runtime::detail::acquire_static_mesh_upload(row,lease,&d),"same-id changed valid payload rejected");
    auto corrupt=bytes;corrupt.back()^=std::byte{1};write(p,corrupt);expect(!runtime::detail::acquire_static_mesh_upload(row,lease,&d),"corrupt payload rejected");
    write(p,bytes); fs::resize_file(p,bytes.size()+262144U); expect(!runtime::detail::acquire_static_mesh_upload(row,lease,&d)&&d.find("changed size")!=std::string::npos,"growing file rejected before allocation");
    fs::remove(p);expect(!runtime::detail::acquire_static_mesh_upload(row,lease,&d),"missing file rejected");
    expect(runtime::detail::acquire_static_mesh_upload(*c.find(rid),lease,&d)==&c.find(rid)->asset,"pinned geometry stays immediate");
    std::cout<<"Verified real v5/v7 catalogue, CPU payload release, pinned exclusions, native-format reuploads, bounds, shadow/PBR/BLAS parity and corrupt/changed/missing backing rejection.\n";
}
