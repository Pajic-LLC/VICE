#include <vice/tools/shader_cooker.hpp>
#include <cassert>
#include <fstream>
#include <iostream>
using namespace vice::tools::shader_cooker;
int main(int argc,char**argv){
 assert(argc==3);std::filesystem::path tmp=argv[1],dxc=argv[2], source=std::filesystem::absolute("assets/shaders");
 std::filesystem::create_directories(tmp);
 auto wrapper=tmp/"vice_surface_authored_tangent.hlsl", shared=tmp/"vice_surface_v3.hlsl";
 std::filesystem::copy_file(source/wrapper.filename(),wrapper,std::filesystem::copy_options::overwrite_existing);
 std::filesystem::copy_file(source/shared.filename(),shared,std::filesystem::copy_options::overwrite_existing);
 CookRequest r;
 r.input=wrapper;r.output_directory=tmp/"output";r.entry_point="vice_surface_authored_tangent_vs";
 r.stage=ShaderStage::vertex;r.target=CookTarget::direct3d12;r.toolchain.dxc=dxc;
 auto a=cook(r);if(!a.success)std::cerr<<a.diagnostics;assert(a.success&&!a.cache_hit);
 auto b=cook(r);assert(b.success&&b.cache_hit&&b.cache_key==a.cache_key);
 {std::ofstream f{shared,std::ios::app}; f<<"\n// actual authored tangent dependency invalidation test\n";}
 auto c=cook(r);if(!c.success)std::cerr<<c.diagnostics;assert(c.success&&!c.cache_hit&&c.cache_key!=a.cache_key);
 std::filesystem::remove(shared);
 auto d=cook(r);assert(!d.success&&d.diagnostics.find("missing its required shared shader")!=std::string::npos);
 std::filesystem::copy_file(source/shared.filename(),shared);
 for(const std::string ep:{"vice_surface_authored_tangent_fs","vice_imported_thin_glass_authored_tangent_fs"}){
  r.stage=ShaderStage::fragment;r.entry_point=ep;r.output_directory=tmp/ep;
  auto f=cook(r);if(!f.success)std::cerr<<f.diagnostics;assert(f.success&&!f.cache_hit); 
 }
 r.entry_point="vice_surface_fs";
 assert(make_cache_key("legacy",r,"dxc","msc")==make_cache_key("legacy",r,"dxc","msc","unrelated"));
 std::cout<<"Actual DXC cooker: dedicated wrapper compiles, cache hits, real shared-source change forces recompile, missing source holds, both real fragment entries compile, unrelated cache identity unchanged. Native Metal converter still unrun.\n";
}
