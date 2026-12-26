#pragma once
// Explicit dense companion proof format. The base VICEMESH V1--V7 file and
// MeshVertex (44 bytes) are unchanged. This is not yet runtime registered.
#include <vice/render/mesh_asset.hpp>
#include <array>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <vector>
namespace vice::render::authored_tangent {
inline constexpr std::uint32_t format_version=1;
inline constexpr std::size_t header_bytes=52;
inline constexpr std::size_t max_vertices=4'000'000U;
inline constexpr std::size_t max_indices=12'000'000U;
inline constexpr std::array<std::byte,8> magic{std::byte{'V'},std::byte{'I'},std::byte{'C'},std::byte{'E'},std::byte{'T'},std::byte{'A'},std::byte{'N'},std::byte{'G'}};
struct VertexTangent { float x=0,y=0,z=0,w=0; friend bool operator==(const VertexTangent&,const VertexTangent&)=default; };
static_assert(sizeof(VertexTangent)==16);
static_assert(sizeof(MeshVertex)==44);
struct Stream { MeshStableId mesh_id{};std::uint64_t mesh_fingerprint=0;std::uint32_t vertex_count=0,index_count=0;std::vector<VertexTangent> tangents; };
struct Result {std::optional<Stream> stream;std::string diagnostics;};
namespace detail {
inline std::uint64_t fingerprint(std::span<const std::byte> b)noexcept{
 std::uint64_t h=14'695'981'039'346'656'037ULL;
 for(auto x:b){h^=std::to_integer<std::uint8_t>(x);h*=1'099'511'628'211ULL;}return h;
}
inline void put32(std::vector<std::byte>& b,std::uint32_t x){for(unsigned j=0;j<4;++j)b.push_back(static_cast<std::byte>((x>>(j*8))&0xff));}
inline void put64(std::vector<std::byte>& b,std::uint64_t x){for(unsigned j=0;j<8;++j)b.push_back(static_cast<std::byte>((x>>(j*8))&0xff));}
inline std::uint32_t get32(std::span<const std::byte> b,std::size_t o)noexcept{std::uint32_t x=0;for(unsigned j=0;j<4;++j)x|=static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(b[o+j]))<<(j*8);return x;}
inline std::uint64_t get64(std::span<const std::byte> b,std::size_t o)noexcept{std::uint64_t x=0;for(unsigned j=0;j<8;++j)x|=static_cast<std::uint64_t>(std::to_integer<std::uint8_t>(b[o+j]))<<(j*8);return x;}
inline bool dense_base(const MeshAsset& a)noexcept{
 return a.version==mesh_asset_format_version_v5 && valid(a.stable_id)&&a.vertices.size()>=3&&a.vertices.size()<=max_vertices&&
  a.indices.size()>=3&&a.indices.size()<=max_indices&&a.indices.size()%3==0&&a.virtual_geometry_proxies.proxies.empty();
}
}
[[nodiscard]] inline bool validate(const MeshAsset& base,const Stream& s,std::string& why){
 const auto fail=[&](const char* x){why=x;return false;};
 if(!detail::dense_base(base))return fail("Authored tangent stream requires the exact validated dense V5 base; streamed/proxy/animated paths are unadmitted.");
 if(s.mesh_id!=base.stable_id||s.mesh_fingerprint!=base.source_fingerprint||s.vertex_count!=base.vertices.size()||s.index_count!=base.indices.size()||s.tangents.size()!=base.vertices.size())
  return fail("Authored tangent stream identity, fingerprint, counts or length differs from the exact base mesh.");
 for(std::size_t i=0;i<s.tangents.size();++i){
  const auto t=s.tangents[i];const auto& n=base.vertices[i].normal;
  const double len=std::hypot(t.x,t.y,t.z),nl=std::hypot(n[0],n[1],n[2]);
  const double dot=static_cast<double>(t.x)*n[0]+static_cast<double>(t.y)*n[1]+static_cast<double>(t.z)*n[2];
  if(!std::isfinite(len)||!std::isfinite(nl)||!std::isfinite(dot)||std::abs(len-1.)>1e-4||nl<=1e-8||std::abs(dot/nl)>1e-4||
     (t.w!=1.f&&t.w!=-1.f))return fail("Authored tangent must be finite, unit, normal-orthogonal and exact +/-1.");
 }
 for(std::size_t i=0;i<base.indices.size();i+=3){
  const auto a=base.indices[i],b=base.indices[i+1],c=base.indices[i+2];
  if(a>=s.tangents.size()||b>=s.tangents.size()||c>=s.tangents.size()||a==b||a==c||b==c)return fail("Base mesh indices are invalid.");
  if(s.tangents[a].w!=s.tangents[b].w||s.tangents[b].w!=s.tangents[c].w)
   return fail("Mixed authored tangent handedness on an indexed triangle; repair source seams, not the renderer.");
 }
 why.clear();return true;
}
[[nodiscard]] inline std::vector<std::byte> encode(const MeshAsset& base,const Stream& s,std::string& why){
 if(!validate(base,s,why))return {};
 std::vector<std::byte> payload;payload.reserve(s.tangents.size()*16U);
 for(auto t:s.tangents)for(float f:{t.x,t.y,t.z,t.w})detail::put32(payload,std::bit_cast<std::uint32_t>(f));
 std::vector<std::byte> out;out.reserve(header_bytes+payload.size());out.insert(out.end(),magic.begin(),magic.end());
 detail::put32(out,format_version);for(auto x:s.mesh_id)out.push_back(static_cast<std::byte>(x));detail::put64(out,s.mesh_fingerprint);
 detail::put32(out,s.vertex_count);detail::put32(out,s.index_count);detail::put64(out,detail::fingerprint(payload));
 out.insert(out.end(),payload.begin(),payload.end());return out;
}
[[nodiscard]] inline Result decode(const MeshAsset& base,std::span<const std::byte> bytes){
 Result r;const auto fail=[&](const char* x){r.diagnostics=x;return r;};
 if(!detail::dense_base(base))return fail("Exact validated dense V5 base required.");
 if(bytes.size()<header_bytes||!std::equal(magic.begin(),magic.end(),bytes.begin())||detail::get32(bytes,8)!=format_version)
  return fail("Authored tangent stream magic/version/header is invalid.");
 Stream s;for(std::size_t i=0;i<s.mesh_id.size();++i)s.mesh_id[i]=std::to_integer<std::uint8_t>(bytes[12+i]);
 s.mesh_fingerprint=detail::get64(bytes,28);s.vertex_count=detail::get32(bytes,36);s.index_count=detail::get32(bytes,40);
 if(s.mesh_id!=base.stable_id||s.mesh_fingerprint!=base.source_fingerprint||s.vertex_count!=base.vertices.size()||s.index_count!=base.indices.size()||
    s.vertex_count>max_vertices||s.index_count>max_indices||bytes.size()!=header_bytes+std::size_t(s.vertex_count)*16U)
  return fail("Authored tangent stream identity or extent differs from exact base mesh.");
 if(detail::get64(bytes,44)!=detail::fingerprint(bytes.subspan(header_bytes)))return fail("Authored tangent stream payload fingerprint mismatch.");
 s.tangents.reserve(s.vertex_count);
 for(std::size_t i=0;i<s.vertex_count;++i){const auto off=header_bytes+i*16U;
  s.tangents.push_back({std::bit_cast<float>(detail::get32(bytes,off)),std::bit_cast<float>(detail::get32(bytes,off+4)),
                       std::bit_cast<float>(detail::get32(bytes,off+8)),std::bit_cast<float>(detail::get32(bytes,off+12))});
 }
 if(!validate(base,s,r.diagnostics))return r;
 r.stream=std::move(s);return r;
}
} // namespace vice::render::authored_tangent
