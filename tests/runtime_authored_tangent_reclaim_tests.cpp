#include "../engine/runtime/src/static_mesh_upload.hpp"
#include <vice/runtime/resource_residency.hpp>
#include <vice/runtime/skinning.hpp>
#include <vice/render/authored_tangent_stream.hpp>
#include <vice/tools/mesh_cooker.hpp>
#include <vice/world/snapshot_file.hpp>
#include <iostream>
#include <chrono>
#include <filesystem>
#include <fstream>
using namespace vice;
namespace at=render::authored_tangent; namespace fs=std::filesystem;
void need(bool b,const std::string& s){if(!b)throw std::runtime_error(s);}
void write(const fs::path& path,const std::vector<std::byte>& b){std::ofstream f(path,std::ios::binary);f.write(reinterpret_cast<const char*>(b.data()),static_cast<std::streamsize>(b.size()));need(f.good(),"fixture write");}
int main(){try{
 const fs::path p=fs::temp_directory_path()/("vice-authored-tangent-reclaim-"+world::PersistentId::random().to_string());
 need(!fs::exists(p),"fresh fixture");fs::create_directories(p);
 struct Cleanup { fs::path path; ~Cleanup(){std::error_code e;fs::remove_all(path,e);} } cleanup{p};
 const auto id=world::PersistentId::parse("72000000-0000-4000-8000-000000000001").value();
 const auto eid=world::PersistentId::parse("72000000-0000-4000-8000-000000000002").value();
 const auto eid2=world::PersistentId::parse("72000000-0000-4000-8000-000000000003").value();
 const auto rootid=world::PersistentId::parse("72000000-0000-4000-8000-000000000004").value();
 const world::ResourceId rid{id};
 tools::mesh_cooker::MeshSource src;src.name="Authored tangent independent actual dense triangle";src.stable_id=id.bytes();src.build_virtual_geometry_proxies=false;src.vertices.resize(3);src.vertices[0].position[0]=-1;src.vertices[1].position[0]=1;src.vertices[2].position[1]=1;for(auto& v:src.vertices){v.color[0]=v.color[1]=v.color[2]=1;v.normal[2]=1;}
 src.vertices[0].uv[0]=0;src.vertices[0].uv[1]=0;src.vertices[1].uv[0]=1;src.vertices[1].uv[1]=0;src.vertices[2].uv[0]=.5;src.vertices[2].uv[1]=1;src.indices={0,1,2};
 auto cooked=tools::mesh_cooker::cook(src);need(cooked.success,"actual cooker "+cooked.diagnostics);auto decoded=render::decode_mesh_asset(cooked.bytes);need(decoded.asset.has_value(),"actual decoder");auto& mesh=*decoded.asset;
 need(mesh.version==render::mesh_asset_format_version_v5,"exact V5 dense format");const auto mp=p/"triangle.vmeshc",tp=p/"triangle.vtangc";write(mp,cooked.bytes);
 runtime::CookedMeshCatalog catalog;need(catalog.load(p),"legacy no companion "+catalog.diagnostics());auto* rec=catalog.find(rid);need(rec&&!rec->authored_tangents&&rec->additional_resident_geometry_bytes==0&&rec->asset.indices==mesh.indices,"legacy source identity");
 at::Stream stream{mesh.stable_id,mesh.source_fingerprint,3,3,{{1,0,0,-1},{1,0,0,-1},{1,0,0,-1}}};std::string why;auto side=at::encode(mesh,stream,why);need(side.size()==100,"sidecar exact bytes "+why);write(tp,side);
 need(catalog.load(p),"actual catalog companion "+catalog.diagnostics());rec=catalog.find(rid);need(rec&&rec->additional_resident_geometry_bytes==48&&rec->authored_tangents&&rec->authored_tangents->tangents==stream.tangents&&rec->asset.source_fingerprint==mesh.source_fingerprint&&rec->asset.indices==mesh.indices,"catalog identity exact");
 // Reclaim the complete static base after initial validated admission; the
 // exact companion remains immutable and independently byte-accounted.
 catalog.release_static_upload_payloads({});catalog.release_static_upload_payloads({});
 rec=catalog.find(rid);
 need(rec&&rec->static_backing&&rec->asset.vertices.empty()&&rec->asset.indices.empty()&&
      rec->vertex_count()==3&&rec->index_count()==3&&rec->authored_tangents&&
      rec->authored_tangents->tangents==stream.tangents&&rec->additional_resident_geometry_bytes==48,
      "actual static reclamation preserved immutable tangent and base metadata");
 render::MeshAssetDecodeResult lease;
 auto reload=[&]{
   const auto* upload=runtime::detail::acquire_static_mesh_upload(*catalog.find(rid),lease,&why);
   need(upload&&upload->vertices==mesh.vertices&&upload->indices==mesh.indices&&
        runtime::detail::validate_authored_tangent_upload(*catalog.find(rid),*upload,&why),
        "exact static base upload with retained tangent "+why);
 };
 reload();
 // Source removal after successful admission must not silently drop the
 // immutable already-loaded companion on GPU eviction/reupload.
 fs::remove(tp);reload();write(tp,side);
 runtime::RuntimeRenderResidentScene scene;scene.residency.regions.push_back({{1},{1},world::RegionFidelity::full});scene.meshes.push_back({eid,rid,{},{{0,0,0},{1}}, {}});scene.meshes.push_back({eid2,rid,{},{{1,0,0},{1}},{}});
 runtime::CookedRenderMaterialCatalog mats;runtime::CookedTextureCatalog tex;
 runtime::RuntimeRenderResourceBudgets b;b.geometry_bytes=192;auto admitted=runtime::build_runtime_render_resource_residency(scene,catalog,mats,tex,b);need(admitted&&admitted.residency.geometry.resident(rid)&&admitted.residency.geometry.resident_bytes==192&&admitted.residency.geometry.resources.size()==1,"actual 44B*3+4B*3+16B*3 exact resource dedup");
 need(runtime::filter_runtime_resident_geometry(scene.meshes,admitted.residency.geometry).size()==2,"two actual render instances");
 b.geometry_bytes=191;auto evicted=runtime::build_runtime_render_resource_residency(scene,catalog,mats,tex,b);need(evicted&&!evicted.residency.geometry.resident(rid)&&evicted.residency.geometry.resident_bytes==0&&runtime::filter_runtime_resident_geometry(scene.meshes,evicted.residency.geometry).empty(),"new tangent not silently unaccounted");
 b.geometry_bytes=192;auto restored=runtime::build_runtime_render_resource_residency(scene,catalog,mats,tex,b);need(restored&&restored.residency.geometry.resident(rid)&&restored.residency.geometry.resident_bytes==192,"re-admit full geometry after eviction");reload();
 // A stale/different base cannot be used with an otherwise valid sidecar.
 auto corrupt_base=cooked.bytes;corrupt_base.back()^=std::byte{1};write(mp,corrupt_base);
 need(!runtime::detail::acquire_static_mesh_upload(*catalog.find(rid),lease,&why),
      "same-size corrupted reclaimed base rejected before companion upload");write(mp,cooked.bytes);reload();
 auto bad_tangent=*catalog.find(rid);bad_tangent.authored_tangents->mesh_fingerprint++;
 need(!runtime::detail::validate_authored_tangent_upload(bad_tangent,*lease.asset,&why),
      "strict exact sidecar/base identity during upload");
 bad_tangent=*catalog.find(rid);bad_tangent.additional_resident_geometry_bytes=0;
 need(!runtime::detail::validate_authored_tangent_upload(bad_tangent,*lease.asset,&why),
      "strict full companion residency charge during upload");
 // Actual generated-resource catalog path must not be able to inject tangent companions.
 runtime::CookedMeshRecord inject;inject.resource_id=world::ResourceId{rootid};inject.asset=mesh;inject.authored_tangents=stream;
 need(!catalog.upsert_runtime_record(std::move(inject),&why)&&catalog.records().size()==1,"generated companion rejected");
 // A corrupted exact-sized stream, alternate ID, missing base and symlink
 // must fail the actual catalog, not merely helper validation.
 auto corrupt=side;corrupt.back()^=std::byte{1};write(tp,corrupt);need(!catalog.load(p)&&catalog.diagnostics().find("fingerprint mismatch")!=std::string::npos,"actual corrupted catalog reject");
 auto wrong=side;wrong[12]^=std::byte{1};write(tp,wrong);need(!catalog.load(p)&&catalog.diagnostics().find("identity or extent")!=std::string::npos,"actual wrong ID catalog reject");
 write(tp,side);fs::rename(mp,p/"triangle.hidden");need(!catalog.load(p)&&catalog.diagnostics().find("Orphan")!=std::string::npos,"actual orphan reject");fs::rename(p/"triangle.hidden",mp);
 fs::rename(tp,p/"tangent.hidden");std::error_code ec;fs::create_symlink(p/"tangent.hidden",tp,ec);
 if(!ec){need(!catalog.load(p)&&catalog.diagnostics().find("not a regular file")!=std::string::npos,"actual symlink reject");fs::remove(tp);}
 else { // Windows development accounts may not be allowed to create symlinks.
   std::cout<<"Symlink fixture unavailable on this platform: "<<ec.message()<<"\n";
 }
 fs::rename(p/"tangent.hidden",tp);need(catalog.load(p),"exact reload");catalog.release_static_upload_payloads({});reload();
 // Actual skin cache entry path must reject before any skin mutation.
 world::World ww;world::RegionDesc region;region.id={1};region.simulation_island={1};region.streaming_cell={1};need(ww.register_region(region),"region");
 need(ww.create_resource(rid).has_value(),"mesh resource");auto r=ww.create_entity(rootid),e=ww.create_entity(eid);need(r&&e,"entities");need(ww.set_spatial_state(*r,{{0,0,0},{1}})&&ww.set_spatial_state(*e,{{0,0,0},{1}}),"spatial");
 const world::ResourceId rig_id{world::PersistentId::parse("72000000-0000-4000-8000-000000000005").value()};need(ww.create_resource(rig_id).has_value(),"actual rig resource");world::AnimationPlayer player;player.rig=rig_id;player.playing=false;need(ww.set_animation(*r,player),"root animation binding");need(ww.set_resource_reference(*e,{world::ResourceRole::render_mesh,rid})&&ww.set_rig_part(*e,{rootid,0}),"actual rig part binding");runtime::RuntimeSkinningCache skin;
 std::vector<runtime::RenderMeshInstance> instances{{eid,rid,{},{{0,0,0},{1}}, {}}};
 const auto before=world::encode_world_snapshot(ww.snapshot()).bytes;
 need(!skin.apply(ww,catalog,instances,&why)&&why.find("unsupported by animated rig parts")!=std::string::npos,"actual rig rejection "+why);
 need(world::encode_world_snapshot(ww.snapshot()).bytes==before&&instances[0].mesh==rid,"persistent skin state unchanged");
 fs::remove(tp);need(catalog.load(p)&&catalog.find(rid)->additional_resident_geometry_bytes==0,"legacy catalog reload");
 catalog.release_static_upload_payloads({});need(catalog.find(rid)->static_backing&&catalog.find(rid)->asset.vertices.empty(),"legacy reclaimed");
 auto legacy_upload=runtime::detail::acquire_static_mesh_upload(*catalog.find(rid),lease,&why);need(legacy_upload&&runtime::detail::validate_authored_tangent_upload(*catalog.find(rid),*legacy_upload,&why),"legacy behavior unchanged");
 b.geometry_bytes=144;auto legacy=runtime::build_runtime_render_resource_residency(scene,catalog,mats,tex,b);need(legacy&&legacy.residency.geometry.resident(rid)&&legacy.residency.geometry.resident_bytes==144,"legacy exact 44-byte ABI budget restored");
 std::cout<<"PASS actual VICE mesh cooker/decoder/catalog plus base static reclaim, retained immutable tangent, cold/evicted/reloaded exact base+companion, strict budget192/191, wrong/corrupt base/companion and generated/animated rejection, exact144 legacy fallback. No native GPU or actor claim.\n";
 return 0;
 }catch(const std::exception& e){std::cerr<<"HOLD "<<e.what()<<"\n";return 1;}}
