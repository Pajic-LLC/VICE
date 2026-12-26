#pragma once
// Opt-in authored ground-actor ambient scheduling using the typed game module SDK.
// No actor spawning, destruction, teleport, asset replacement or renderer mutation.
#include <vice/runtime/module_api.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <numbers>
#include <optional>
#include <span>
#include <string_view>
namespace vice::runtime::module::ambient_population {
namespace sdk=vice::runtime::module;
inline constexpr int max_roles=128,max_nodes=64,max_facilities=16,max_edges=96;
inline constexpr float decision_step=.1F;
struct Point {float x{},z{};};
enum class Kind:std::uint8_t{route_walker,station_attendant,local_roamer};
struct Node {std::string_view name;Point point;};
struct Edge {int a,b;float width;int facility;};
struct Facility {std::string_view name;int terminal,entry,edge,capacity,dwell;std::array<Point,3> slots;};
struct Socket {std::string_view name,uuid;Kind kind;Point home;float y;int edge,target,facility;Point roam;bool roam_enabled;};
struct Plan {std::span<const Node> nodes;std::span<const Edge> edges;std::span<const Facility> facilities;std::span<const Socket> sockets;};
struct Budget {int near_cap{},middle_cap{};};
// Schedule by supplied world minute, not wall clock. Active near actors decide
// every 0.1 s; middle actors every 0.4 s, staggered; parked actors do not travel.
struct Policy {
 float near_radius=42,mid_radius=90,local_roam_limit=2,route_speed=1.05F,route_speed_variation=.055F,queue_speed=.76F,station_speed=.63F,station_return_speed=.6F,roam_speed=.65F;
 unsigned quiet_end=8*60,peak_start=10*60,peak_end=16*60,quiet_start=18*60;
 Budget quiet{18,8},normal{28,12},peak{36,16};
};
inline bool valid_policy(const Policy&p) noexcept {
 auto budget=[](Budget b){return b.near_cap>=0&&b.middle_cap>=0&&b.near_cap<=max_roles&&b.middle_cap<=max_roles&&b.near_cap+b.middle_cap<=max_roles;};
 auto speed=[](float v){return std::isfinite(v)&&v>0&&v<=3;};
 return std::isfinite(p.near_radius)&&std::isfinite(p.mid_radius)&&p.near_radius>0&&p.mid_radius>=p.near_radius&&p.mid_radius<=10000&&std::isfinite(p.local_roam_limit)&&p.local_roam_limit>=.8F&&p.local_roam_limit<=20&&
 speed(p.route_speed)&&std::isfinite(p.route_speed_variation)&&p.route_speed_variation>=0&&p.route_speed+6*p.route_speed_variation<=3&&speed(p.queue_speed)&&speed(p.station_speed)&&speed(p.station_return_speed)&&speed(p.roam_speed)&&
 p.quiet_end<=p.peak_start&&p.peak_start<=p.peak_end&&p.peak_end<=p.quiet_start&&p.quiet_start<=1440&&budget(p.quiet)&&budget(p.normal)&&budget(p.peak);
}
inline bool finite(Point p) noexcept {return std::isfinite(p.x)&&std::isfinite(p.z)&&std::abs(p.x)<=1000000.F&&std::abs(p.z)<=1000000.F;}
inline Point operator+(Point a,Point b) noexcept{return {a.x+b.x,a.z+b.z};}
inline Point operator-(Point a,Point b) noexcept{return {a.x-b.x,a.z-b.z};}
inline Point operator*(Point a,float b) noexcept{return {a.x*b,a.z*b};}
inline float dot(Point a,Point b) noexcept{return a.x*b.x+a.z*b.z;}
inline float norm(Point a) noexcept{return std::hypot(a.x,a.z);}
inline float distance(Point a,Point b) noexcept{return norm(a-b);}
inline Point normalized(Point a) noexcept{float n=norm(a);return n>.0001F?a*(1/n):Point{};}
inline float segment_distance(Point p,Point a,Point b) noexcept{Point v=b-a;float q=dot(v,v);return q>.0001F?distance(p,a+v*std::clamp(dot(p-a,v)/q,0.F,1.F)):distance(p,a);}
inline bool same(sdk::EntityId a,sdk::EntityId b) noexcept{return std::memcmp(a.bytes,b.bytes,16)==0;}
inline bool present(sdk::EntityId a) noexcept {for(auto b:a.bytes)if(b)return true;return false;}
inline std::optional<sdk::EntityId> id(std::string_view s) noexcept{
 if(s.size()!=36||s[8]!='-'||s[13]!='-'||s[18]!='-'||s[23]!='-')return {};
 sdk::EntityId v{};unsigned i=0;int hi=-1;
 for(std::size_t k=0;k<s.size();++k){if(k==8||k==13||k==18||k==23)continue;char c=s[k];int n=c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;if(n<0)return {};if(hi<0)hi=n;else{v.bytes[i++]=static_cast<std::uint8_t>(hi*16+n);hi=-1;}}
 return i==16&&present(v)?std::optional{v}:std::nullopt;
}
inline bool digest(std::string_view s) noexcept{if(s.size()!=64)return false;bool nonzero=false;for(char c:s){if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')))return false;nonzero|=c!='0';}return nonzero;}
struct Clip {std::uint32_t index{};std::string_view name{};float rate=1;};
struct VisualBinding {
 std::string_view socket_uuid{},actor_uuid{},rig_asset_sha256{},mesh_material_inventory_sha256{},independent_actor_visual_sha256{};
 std::uint32_t rig_nodes{},rig_parts{},witness_node{};float capsule_height{},capsule_radius{},forward_yaw_offset{};
 Clip idle{},walk{};
};
enum class AdmissionKind:std::uint8_t{none,reviewed_visual,native_qualification};
// Game code must check actual asset/scene provenance and issue this evidence.
// The host SDK cannot hash its content; these are structural provenance guards,
// not a cryptographic authorization boundary. Default scope is deliberately off.
struct AdmissionScope {
 bool enabled=false;std::string_view project_uuid{},layout_sha256{};
 // Mutually exclusive: authorize an isolated candidate run, not a release.
 // Engine cannot authenticate game-owned receipts; the caller must keep this
 // test-only scope out of any distributable reviewed release.
 bool native_qualification_only=false;
};
struct Admission {
 AdmissionKind kind=AdmissionKind::none;
 std::string_view project_uuid{},layout_sha256{},assembled_scene_sha256{},native_visual_receipt_sha256{},native_typed_asset_inventory_sha256{};
 std::span<const VisualBinding> bindings{};
 std::string_view independently_checked_static_source_sha256{};
};
inline constexpr Admission inactive_admission{};
struct Frame {
 float delta{};Point authoritative_viewer{};unsigned game_minute{};
 // Every externally controlled/reacting actor and player/camera/etc must be supplied
 // by owner. Preemption immediate on writable callback; never zero another owner.
 std::span<const sdk::EntityId> reserved{};
 bool ownership_snapshot_valid=false;
};
enum class Tier:std::uint8_t{parked,near,middle};
enum class Activity:std::uint8_t{inactive,stroll,look,queue_walk,queue_wait,station_idle,station_roam,local_roam,local_idle,yield,off_route,external};
struct ActorStatus {sdk::EntityId id{};Tier tier=Tier::parked;Activity activity=Activity::inactive;int edge=-1,target=-1,queue=-1;Point latest{},desired{};};
struct Receipt {std::uint32_t admitted{},near_count{},middle_count{},parked{},external{},actor_reads{},motion_writes{},animation_writes{},facing_writes{},stops{},ray_queries{},queue_waiters{},failures{};bool inactive=true;};
inline bool valid_plan(const Plan&p,const Policy& policy={}) noexcept {
 if(!valid_policy(policy))return false;
 const bool local_only=p.nodes.empty()&&p.edges.empty();
 if(p.nodes.empty()!=p.edges.empty()||p.nodes.size()>max_nodes||p.edges.size()>max_edges||p.facilities.size()>max_facilities||p.sockets.size()>max_roles)return false;
 // A verified local roam segment does not need an invented public route graph.
 // Directed walkers and facility queues still require actual authored geometry.
 if(local_only&&(p.sockets.empty()||!p.facilities.empty()||
    std::ranges::any_of(p.sockets,[](const Socket& s){return s.kind==Kind::route_walker;})))return false;
 auto node=[&](int n){return n>=0&&static_cast<std::size_t>(n)<p.nodes.size();};auto edge=[&](int n){return n>=0&&static_cast<std::size_t>(n)<p.edges.size();};
 for(std::size_t i=0;i<p.nodes.size();++i){const auto&n=p.nodes[static_cast<std::size_t>(i)];if(n.name.empty()||!finite(n.point))return false;for(std::size_t j=0;j<i;++j)if(n.name==p.nodes[static_cast<std::size_t>(j)].name)return false;}
 for(std::size_t i=0;i<p.edges.size();++i){
  const auto&e=p.edges[i];
  if(!node(e.a)||!node(e.b)||e.a==e.b||!std::isfinite(e.width)||e.width<2.7F||e.width>100.F||distance(p.nodes[static_cast<std::size_t>(e.a)].point,p.nodes[static_cast<std::size_t>(e.b)].point)<1||e.facility<-1||e.facility>=static_cast<int>(p.facilities.size()))return false;
  for(std::size_t j=0;j<i;++j){const auto&o=p.edges[j];if((e.a==o.a&&e.b==o.b)||(e.b==o.a&&e.a==o.b))return false;}
 }
 for(std::size_t i=0;i<p.facilities.size();++i){
  const auto&f=p.facilities[i];
  if(f.name.empty()||!node(f.terminal)||!node(f.entry)||f.terminal==f.entry||!edge(f.edge)||f.capacity<1||f.capacity>3||f.dwell<1||f.dwell>36000)return false;
  for(std::size_t j=0;j<i;++j)if(f.name==p.facilities[j].name)return false;
  const auto&queue_edge=p.edges[static_cast<std::size_t>(f.edge)];
  if(queue_edge.b!=f.terminal||queue_edge.facility!=static_cast<int>(i))return false;
  // Facility-specific directed branch must be one continuous entry-to-terminal
  // chain attached to the public graph, not disconnected legs or side exits.
  int branch_count=0;bool public_entry=false;
  for(const auto&e:p.edges){if(e.facility==static_cast<int>(i))++branch_count;else if(e.facility==-1&&(e.a==f.entry||e.b==f.entry))public_entry=true;}
  if(!public_entry||branch_count==0)return false;
  int current=f.entry,last=-1,walked=0;std::array<bool,max_nodes> visited{};
  while(current!=f.terminal){
   if(visited[static_cast<std::size_t>(current)]||walked>=branch_count)return false;
   visited[static_cast<std::size_t>(current)]=true;int next=-1;
   for(std::size_t j=0;j<p.edges.size();++j){const auto&e=p.edges[j];if(e.facility==static_cast<int>(i)&&e.a==current){if(next>=0)return false;next=static_cast<int>(j);}}
   if(next<0)return false;
   if(current!=f.entry)for(const auto&e:p.edges)if(e.facility!=static_cast<int>(i)&&(e.a==current||e.b==current))return false;
   last=next;current=p.edges[static_cast<std::size_t>(next)].b;++walked;
  }
  if(last!=f.edge||walked!=branch_count)return false;
  for(const auto&e:p.edges)if(e.facility!=static_cast<int>(i)&&(e.a==f.terminal||e.b==f.terminal))return false;
  const Point start=p.nodes[static_cast<std::size_t>(queue_edge.a)].point,end=p.nodes[static_cast<std::size_t>(queue_edge.b)].point;
  const auto along_edge=normalized(start-end);const auto edge_length=distance(start,end);float previous=-1;
  for(int j=0;j<f.capacity;++j){const Point slot=f.slots[static_cast<std::size_t>(j)];const float dist=dot(slot-end,along_edge);
   if(!finite(slot)||!std::isfinite(dist)||dist<0||dist>edge_length||segment_distance(slot,start,end)>queue_edge.width*.5F||(j>0&&dist<previous+.5F))return false;
   for(int k=0;k<j;++k)if(distance(slot,f.slots[static_cast<std::size_t>(k)])<.75F)return false;
   previous=dist;
  }
 }
 for(std::size_t i=0;i<p.sockets.size();++i){auto&s=p.sockets[static_cast<std::size_t>(i)];if(s.name.empty()||(s.kind!=Kind::route_walker&&s.kind!=Kind::station_attendant&&s.kind!=Kind::local_roamer)||!id(s.uuid)||!finite(s.home)||!finite(s.roam)||!std::isfinite(s.y)||std::abs(s.y)>1000000.F||s.facility<-1||s.facility>=static_cast<int>(p.facilities.size()))return false;for(std::size_t j=0;j<i;++j)if(s.uuid==p.sockets[static_cast<std::size_t>(j)].uuid||s.name==p.sockets[static_cast<std::size_t>(j)].name)return false;
  if(s.kind==Kind::route_walker&&(!edge(s.edge)||!node(s.target)||(p.edges[static_cast<std::size_t>(s.edge)].a!=s.target&&p.edges[static_cast<std::size_t>(s.edge)].b!=s.target)||p.edges[static_cast<std::size_t>(s.edge)].facility!=s.facility||segment_distance(s.home,p.nodes[static_cast<std::size_t>(p.edges[static_cast<std::size_t>(s.edge)].a)].point,p.nodes[static_cast<std::size_t>(p.edges[static_cast<std::size_t>(s.edge)].b)].point)>p.edges[static_cast<std::size_t>(s.edge)].width*.5F+.12F))return false;
  if(s.kind!=Kind::route_walker&&(s.edge!=-1||s.target!=-1))return false;
  if(s.kind==Kind::local_roamer&&s.facility!=-1)return false;
  if(s.roam_enabled&&(s.kind==Kind::route_walker||distance(s.home,s.roam)>.01F+policy.local_roam_limit||distance(s.home,s.roam)<.8F))return false;
 }
 return true;
}
inline bool valid_clip(const Clip& c) noexcept{return !c.name.empty()&&c.name.size()<129&&std::isfinite(c.rate)&&c.rate>=.25F&&c.rate<=2.F;}
inline bool matches_clip(const sdk::AnimationSnapshot&a,const Clip& c)noexcept{
 const char* end=std::find(a.clip_name,a.clip_name+sizeof(a.clip_name),'\0');return a.clip==c.index&&end!=a.clip_name+sizeof(a.clip_name)&&std::string_view(a.clip_name,static_cast<std::size_t>(end-a.clip_name))==c.name;
}
inline bool valid_review(const VisualBinding& b,AdmissionKind kind=AdmissionKind::reviewed_visual) noexcept{
 const bool visual=kind==AdmissionKind::reviewed_visual?digest(b.independent_actor_visual_sha256):kind==AdmissionKind::native_qualification&&b.independent_actor_visual_sha256.empty();
 return id(b.socket_uuid).has_value()&&id(b.actor_uuid).has_value()&&digest(b.rig_asset_sha256)&&digest(b.mesh_material_inventory_sha256)&&visual&&b.rig_nodes>0&&b.rig_parts>0&&b.rig_nodes<=4096&&b.rig_parts<=512&&b.witness_node<b.rig_nodes&&std::isfinite(b.capsule_radius)&&b.capsule_radius>=.12F&&b.capsule_radius<=.65F&&std::isfinite(b.capsule_height)&&b.capsule_height>b.capsule_radius*2&&b.capsule_height<=3.2F&&std::isfinite(b.forward_yaw_offset)&&std::abs(b.forward_yaw_offset)<=std::numbers::pi_v<float> && valid_clip(b.idle)&&valid_clip(b.walk)&&b.idle.index!=b.walk.index&&b.idle.name!=b.walk.name;
}
inline bool authorized(const Admission&a,const AdmissionScope& scope={})noexcept{
 if(a.kind==AdmissionKind::none)return a.bindings.empty();
 const bool exact_source=scope.enabled&&id(scope.project_uuid).has_value()&&digest(scope.layout_sha256)&&a.project_uuid==scope.project_uuid&&a.layout_sha256==scope.layout_sha256&&digest(a.assembled_scene_sha256)&&digest(a.native_typed_asset_inventory_sha256)&&!a.bindings.empty();
 if(!exact_source)return false;
 if(a.kind==AdmissionKind::reviewed_visual)return !scope.native_qualification_only&&digest(a.native_visual_receipt_sha256);
 if(a.kind==AdmissionKind::native_qualification)return scope.native_qualification_only&&a.native_visual_receipt_sha256.empty()&&digest(a.independently_checked_static_source_sha256);
 return false;
}
class Population {
 struct Observation {sdk::EntitySnapshot entity{};sdk::CharacterSnapshot character{};sdk::AnimationSnapshot animation{};bool valid=false,neutralizable=false;};
 struct Agent {
  VisualBinding binding{};sdk::EntityId actor{},anchor{};int socket=-1;int edge=-1,target=-1,queue=-1,last_junction=-1;
  Point latest{},desired{};std::uint64_t region=0,last_decision=0;int decision_ticks=1;
  std::uint64_t visits=0;int idle=0,dwell=0,blocked=0;bool queue_outbound=false,roam_out=false,reserved=false,readable=false,holding=false,ever_commanded=false,stop_pending=false,animation_known=true;
  Tier tier=Tier::parked;Activity activity=Activity::inactive;
 };
 struct Queue {std::array<int,3> ids{-1,-1,-1};int count=0;};
 Plan plan_{};Policy policy_{};std::array<Agent,max_roles> agents_{};std::array<Queue,max_facilities> queues_{};std::array<int,max_nodes> claims_{};int n_=0;float elapsed_=0;std::uint64_t tick_=0;bool ready_=false;
 const Socket& socket(const Agent&a)const noexcept{return plan_.sockets[static_cast<std::size_t>(a.socket)];}
 const Edge& edge(int i)const noexcept{return plan_.edges[static_cast<std::size_t>(i)];}
 const Node& node(int i)const noexcept{return plan_.nodes[static_cast<std::size_t>(i)];}
 const Facility& facility(int i)const noexcept{return plan_.facilities[static_cast<std::size_t>(i)];}
 bool excluded(sdk::EntityId actor,std::span<const sdk::EntityId> list)const noexcept{for(auto i:list)if(same(i,actor))return true;return false;}
 static Point position(const sdk::EntitySnapshot&e)noexcept{return {static_cast<float>(e.position[0]),static_cast<float>(e.position[2])};}
 static bool read_spatial(sdk::Context&c,sdk::EntityId a,sdk::EntitySnapshot& e)noexcept{
  if(c.read_entity(a,e)!=sdk::Result::success||e.size<sizeof(e)||!same(a,e.id)||!(e.flags&1)||e.fidelity!=2||!e.region||!std::isfinite(e.position[0])||!std::isfinite(e.position[1])||!std::isfinite(e.position[2]))return false;
  return finite(position(e));
 }
 bool observe(sdk::Context&c,Agent&a,Observation& o,Receipt&r,bool require_idle=false,bool rig_witness=false)noexcept{
  ++r.actor_reads;
  if(!read_spatial(c,a.actor,o.entity)||o.entity.region!=a.region||!(o.entity.flags&4)||(o.entity.flags&2)||c.read_character(a.actor,o.character)!=sdk::Result::success||o.character.size<sizeof(o.character)||std::abs(o.character.height-a.binding.capsule_height)>.0002F||std::abs(o.character.radius-a.binding.capsule_radius)>.0002F||!std::isfinite(o.character.height)||!std::isfinite(o.character.radius)||!std::isfinite(o.character.position[0])||!std::isfinite(o.character.position[1])||!std::isfinite(o.character.position[2])||std::hypot(o.character.position[0]-o.entity.position[0],o.character.position[1]-o.entity.position[1],o.character.position[2]-o.entity.position[2])>.25)return false;
  sdk::CharacterAttachmentSnapshot attachment{};
  if(c.read_character_attachment(a.actor,attachment)!=sdk::Result::success||attachment.size<sizeof(attachment)||attachment.attached)return false;
  o.neutralizable=true;
  if(c.read_animation(a.actor,o.animation)!=sdk::Result::success||o.animation.size<sizeof(o.animation)||o.animation.node_count!=a.binding.rig_nodes||o.animation.part_count!=a.binding.rig_parts)return false;
  const bool idle=matches_clip(o.animation,a.binding.idle),walk=matches_clip(o.animation,a.binding.walk);
  if((require_idle&&!idle)||(!idle&&!walk)){a.animation_known=false;o.neutralizable=false;return false;}
  if(rig_witness){sdk::RigNodeSnapshot rig{};if(c.read_rig_node(a.actor,a.binding.witness_node,rig,false)!=sdk::Result::success||rig.size<sizeof(rig)||rig.node!=a.binding.witness_node||!std::isfinite(rig.scale)||rig.scale<=0)return false;for(double v:rig.position)if(!std::isfinite(v))return false;for(float v:rig.rotation)if(!std::isfinite(v))return false;}
  a.animation_known=true;a.latest=position(o.entity);o.valid=true;a.readable=true;return true;
 }
 int qi(int actor,int q)const noexcept{if(q<0)return -1;auto&v=queues_[static_cast<std::size_t>(q)];for(int i=0;i<v.count;++i)if(v.ids[static_cast<std::size_t>(i)]==actor)return i;return -1;}
 void leave_queue(int i)noexcept{auto&a=agents_[static_cast<std::size_t>(i)];if(a.queue>=0){auto&q=queues_[static_cast<std::size_t>(a.queue)];int k=qi(i,a.queue);if(k>=0){for(int n=k;n+1<q.count;++n)q.ids[static_cast<std::size_t>(n)]=q.ids[static_cast<std::size_t>(n+1)];q.ids[static_cast<std::size_t>(--q.count)]=-1;}a.queue=-1;}a.dwell=0;}
 bool join_queue(int i,int f)noexcept{auto&a=agents_[static_cast<std::size_t>(i)];if(a.queue==f)return true;if(a.queue>=0||f<0)return false;auto&q=queues_[static_cast<std::size_t>(f)];if(q.count>=facility(f).capacity)return false;q.ids[static_cast<std::size_t>(q.count++)]=i;a.queue=f;a.dwell=0;a.queue_outbound=false;return true;}
 int other(int e,int n)const noexcept{return edge(e).a==n?edge(e).b:edge(e).a;}
 bool on_edge(const Agent&a,int e)const noexcept{return e>=0&&e<static_cast<int>(plan_.edges.size())&&segment_distance(a.latest,node(edge(e).a).point,node(edge(e).b).point)<=edge(e).width*.5F+.12F;}
 bool reacquire_route(Agent&a)noexcept{
  if(socket(a).kind!=Kind::route_walker)return true;
  if(on_edge(a,a.edge))return true;
  int best=-1;float d=std::numeric_limits<float>::max();for(int i=0;i<static_cast<int>(plan_.edges.size());++i){if(!on_edge(a,i))continue;float v=segment_distance(a.latest,node(edge(i).a).point,node(edge(i).b).point);if(v<d){d=v;best=i;}}
  if(best<0)return false;
  a.edge=best;const auto&e=edge(best);a.target=distance(a.latest,node(e.a).point)<=distance(a.latest,node(e.b).point)?e.a:e.b;if(e.facility>=0){a.target=e.a;a.queue_outbound=true;}return true;
 }
 void preempt(int i)noexcept{auto&a=agents_[static_cast<std::size_t>(i)];leave_queue(i);a.reserved=true;a.readable=false;a.tier=Tier::parked;a.activity=Activity::external;a.desired={};a.holding=false;a.ever_commanded=false;a.stop_pending=false;a.idle=0;a.last_junction=-1;a.last_decision=0;}
 static bool matching_animation(const Observation&o,const Clip&c)noexcept{return matches_clip(o.animation,c)&&o.animation.looping&&o.animation.playing&&std::abs(o.animation.rate-c.rate)<.0001F;}
 void idle_animation(sdk::Context& c,Agent&a,const Observation&o,Receipt&r)noexcept{
  if(!matching_animation(o,a.binding.idle)){++r.animation_writes;if(c.control_animation(a.actor,a.binding.idle.index,a.binding.idle.rate,true,true,!matches_clip(o.animation,a.binding.idle))!=sdk::Result::success)++r.failures;}
 }
 void stop(sdk::Context& c,Agent&a,const Observation&o,Receipt&r,bool force=false)noexcept{
  if(!o.valid||a.reserved)return;
  if(force||a.holding||a.stop_pending||!a.ever_commanded){++r.motion_writes;++r.stops;auto v=c.control_character(a.actor,{},0);if(v!=sdk::Result::success){++r.failures;a.stop_pending=true;}else{a.holding=false;a.stop_pending=false;a.ever_commanded=true;}}
  a.desired={};idle_animation(c,a,o,r);
 }
 // Fail closed for lost animation reads on a still verified, owned physical
 // actor. Unknown/external clips set neutralizable=false. Never route animation
 // without actual readback; zero only motion previously owned by this layer.
 bool neutralize_owned(sdk::Context&c,Agent&a,const Observation&o,Receipt&r)noexcept{
  if(!o.neutralizable||a.reserved||(!a.holding&&!a.stop_pending))return false;
  ++r.motion_writes;++r.stops;auto v=c.control_character(a.actor,{},0);
  if(v!=sdk::Result::success){++r.failures;a.stop_pending=true;return false;}
  a.holding=false;a.stop_pending=false;a.ever_commanded=true;a.desired={};return true;
 }
 bool blocked(sdk::Context&c,const Agent&a,const Observation&o,Point dir,float raydist,Receipt&r)noexcept{
  sdk::SolidRayQuery q{};q.region=a.region;q.origin[0]=o.entity.position[0];q.origin[1]=o.entity.position[1]+std::min(.7F,a.binding.capsule_height*.45F);q.origin[2]=o.entity.position[2];q.direction={dir.x,0,dir.z};q.max_distance=raydist;q.excluded=a.actor;
  sdk::SolidRaySnapshot hit{};++r.ray_queries;
  if(c.raycast_solid(q,hit)!=sdk::Result::success||hit.size<sizeof(hit)||hit.hit>1||!std::isfinite(hit.distance)||hit.distance<0||(hit.hit&&hit.distance>raydist+.01F)){++r.failures;return true;}
  return hit.hit!=0;
 }
 bool peer_yield(int i,Point dir)const noexcept{
  auto&a=agents_[static_cast<std::size_t>(i)];for(int j=0;j<n_;++j){if(j==i||!agents_[static_cast<std::size_t>(j)].readable)continue;auto&b=agents_[static_cast<std::size_t>(j)];Point sep=b.latest-a.latest;const float d=norm(sep);if(d<.02F)return i>j;const float clearance=std::max(.85F,a.binding.capsule_radius+b.binding.capsule_radius+.22F);if(d>clearance||dot(dir,sep)<=.08F)continue;
   // A standing/external character is always respected. For two moving walkers,
   // stable role order resolves the tie, physics/solid query is still authority.
   const bool standing=b.activity==Activity::station_idle||b.activity==Activity::look||b.activity==Activity::queue_wait||b.activity==Activity::local_idle||b.activity==Activity::off_route||b.activity==Activity::external;
   if(b.reserved||b.tier==Tier::parked||standing||i>j)return true;
  }return false;
 }
 void move(sdk::Context&c,int i,Observation&o,Point goal,float speed,Receipt&r)noexcept{
  Agent&a=agents_[static_cast<std::size_t>(i)];if(!o.valid||a.reserved)return;Point dir=normalized(goal-a.latest);float remaining=distance(goal,a.latest);
  if(remaining<.17F||norm(dir)<.1F||o.character.ground_state!=sdk::CharacterGroundState::grounded||peer_yield(i,dir)||blocked(c,a,o,dir,std::clamp(a.binding.capsule_radius+.48F,.55F,1.1F),r)){a.activity=Activity::yield;stop(c,a,o,r);++a.blocked;return;}
  // Bound command to distance remaining so lower cadence cannot overshoot goal.
  float cadence=a.tier==Tier::middle? .4F: .1F;float v=std::min(speed,remaining/std::max(.1F,cadence));Point desired=dir*v;
  ++r.motion_writes;auto result=c.control_character(a.actor,{desired.x,0,desired.z},0);if(result!=sdk::Result::success){++r.failures;a.stop_pending=true;stop(c,a,o,r,true);return;}
  a.desired=desired;a.holding=true;a.ever_commanded=true;a.stop_pending=false;a.blocked=0;
  float yaw=std::atan2(dir.x,dir.z)+a.binding.forward_yaw_offset;float sh=std::sin(yaw*.5F),ch=std::cos(yaw*.5F);++r.facing_writes;if(c.set_character_facing(a.actor,{0,sh,0,ch})!=sdk::Result::success){++r.failures;stop(c,a,o,r,true);return;}
  if(!matching_animation(o,a.binding.walk)){++r.animation_writes;if(c.control_animation(a.actor,a.binding.walk.index,a.binding.walk.rate,true,true,!matches_clip(o.animation,a.binding.walk))!=sdk::Result::success){++r.failures;stop(c,a,o,r,true);}}
 }
 // Decide the next adjacent edge at an exact authored waypoint; no diagonal cuts
 // across obstacles or off-path corridors. All supplied paths must be authored and validated.
 bool next_edge(int i,int n)noexcept{
  auto&a=agents_[static_cast<std::size_t>(i)];auto&prev=edge(a.edge);int branch=prev.facility;bool outbound=a.queue_outbound;std::array<int,max_edges> options{};int total=0;
  for(int e=0;e<static_cast<int>(plan_.edges.size());++e){const auto&p=edge(e);if(p.a!=n&&p.b!=n)continue;if(e==a.edge)continue;
   if(branch>=0&&n!=facility(branch).entry&&p.facility!=branch)continue;
   if(branch>=0&&n!=facility(branch).entry&&p.facility==branch){if(outbound&&p.b!=n)continue;if(!outbound&&p.a!=n)continue;}
   if(p.facility>=0&&p.facility!=branch){if(a.queue>=0||p.a!=n||n!=facility(p.facility).entry||((a.visits+static_cast<unsigned>(i))%3!=0)||queues_[static_cast<std::size_t>(p.facility)].count>=facility(p.facility).capacity)continue;}
   options[static_cast<std::size_t>(total++)]=e;
  }
  if(branch>=0&&n==facility(branch).entry){leave_queue(i);a.queue_outbound=false;}
  int chosen=total?options[static_cast<std::size_t>((static_cast<unsigned>(i)+a.visits*3U)%static_cast<unsigned>(total))]:a.edge;
  const auto&new_edge=edge(chosen);if(new_edge.facility>=0&&new_edge.facility!=branch&&!join_queue(i,new_edge.facility))return false;
  // At a terminal or no path forward, reverse on existing branch rather than
  // inventing a shortcut. If leaving facility at entry, public remains possible.
  if(chosen==a.edge&&branch>=0){leave_queue(i);a.queue_outbound=true;}
  a.last_junction=n;a.edge=chosen;a.target=other(chosen,n);++a.visits;return true;
 }
 Point lane_goal(const Agent&a)const noexcept {
  const auto&e=edge(a.edge);Point end=node(a.target).point,start=node(other(a.edge,a.target)).point;Point d=normalized(end-start);float L=distance(start,end);float t=std::clamp(dot(a.latest-start,d),0.F,L);float look=std::min(L,t+2.F);float taper=std::min(1.F,std::min(look/(1.6F),(L-look)/(1.6F)));Point side{-d.z,d.x};return start+d*look+side*(std::min(.45F,std::max(0.F,e.width*.5F-a.binding.capsule_radius-.4F))*taper);
 }
 void route_walker(sdk::Context&c,int i,Observation&o,Receipt&r)noexcept {
  auto&a=agents_[static_cast<std::size_t>(i)];if(!reacquire_route(a)){leave_queue(i);a.activity=Activity::off_route;stop(c,a,o,r);return;}
  const auto& e=edge(a.edge);int f=e.facility;
  if(f>=0&&!a.queue_outbound&&a.queue<0){if(!join_queue(i,f)){a.queue_outbound=true;a.target=e.a;}}
  if(a.idle>0){a.idle=std::max(0,a.idle-a.decision_ticks);if(a.idle>0){a.activity=Activity::look;stop(c,a,o,r);return;}}
  if(a.queue>=0&&a.edge==facility(a.queue).edge&&!a.queue_outbound){int q=qi(i,a.queue);if(q<0){leave_queue(i);a.queue_outbound=true;a.target=e.a;return;}Point goal=facility(a.queue).slots[static_cast<std::size_t>(q)];
   if(distance(a.latest,goal)<.28F){a.activity=Activity::queue_wait;++r.queue_waiters;stop(c,a,o,r);if(q==0&&(a.dwell+=a.decision_ticks)>=facility(a.queue).dwell){leave_queue(i);a.queue_outbound=true;a.target=e.a;}return;}
   a.dwell=0;a.activity=Activity::queue_walk;move(c,i,o,goal,policy_.queue_speed,r);return;
  }
  if(distance(a.latest,node(a.target).point)<2.35F){int claim=claims_[static_cast<std::size_t>(a.target)];if(claim>=0&&claim!=i){a.activity=Activity::yield;stop(c,a,o,r);return;}}
  if(distance(a.latest,node(a.target).point)<.36F){int reached=a.target;if(!next_edge(i,reached)){stop(c,a,o,r);return;}if((a.visits+static_cast<unsigned>(i))%4==0&&a.queue<0){a.idle=8+(i%11);a.activity=Activity::look;stop(c,a,o,r);return;}}
  a.activity=Activity::stroll;move(c,i,o,lane_goal(a),policy_.route_speed+policy_.route_speed_variation*static_cast<float>(i%7),r);
 }
 void station_attendant(sdk::Context&c,int i,Observation&o,Receipt&r,unsigned game_minute)noexcept{
  auto&a=agents_[static_cast<std::size_t>(i)];const auto&s=socket(a);bool serving=s.facility>=0&&queues_[static_cast<std::size_t>(s.facility)].count>0;
  bool quiet=game_minute<policy_.quiet_end||game_minute>=policy_.quiet_start;
  if(!s.roam_enabled||segment_distance(a.latest,s.home,s.roam)>.55F){a.activity=Activity::station_idle;stop(c,a,o,r);return;}
  if(serving){if(distance(a.latest,s.home)<.2F){a.activity=Activity::station_idle;stop(c,a,o,r);return;}a.roam_out=true;a.activity=Activity::station_roam;move(c,i,o,s.home,policy_.station_return_speed,r);return;}
  if(a.idle>0){a.idle=std::max(0,a.idle-a.decision_ticks);if(a.idle>0){a.activity=Activity::station_idle;stop(c,a,o,r);return;}}
  Point goal=a.roam_out?s.home:s.roam;if(distance(a.latest,goal)<.24F){a.roam_out=!a.roam_out;a.idle=(quiet?35:18)+i%15;a.activity=Activity::station_idle;stop(c,a,o,r);return;}
  a.activity=Activity::station_roam;move(c,i,o,goal,policy_.station_speed,r);
 }
 void local_roamer(sdk::Context&c,int i,Observation&o,Receipt&r)noexcept{
  auto&a=agents_[static_cast<std::size_t>(i)];const auto&s=socket(a);if(!s.roam_enabled||segment_distance(a.latest,s.home,s.roam)>.65F){a.activity=Activity::local_idle;stop(c,a,o,r);return;}
  if(a.idle>0){a.idle=std::max(0,a.idle-a.decision_ticks);if(a.idle>0){a.activity=Activity::local_idle;stop(c,a,o,r);return;}}
  Point goal=a.roam_out?s.home:s.roam;if(distance(a.latest,goal)<.28F){a.roam_out=!a.roam_out;a.idle=12+i%21;a.activity=Activity::local_idle;stop(c,a,o,r);return;}
  a.activity=Activity::local_roam;move(c,i,o,goal,policy_.roam_speed,r);
 }
 void rebuild_claims()noexcept{
  claims_.fill(-1);std::array<float,max_nodes>best{};best.fill(std::numeric_limits<float>::max());
  for(int i=0;i<n_;++i){auto&a=agents_[static_cast<std::size_t>(i)];if(a.reserved||!a.readable||a.tier==Tier::parked||socket(a).kind!=Kind::route_walker)continue;
   int candidates[static_cast<std::size_t>(2)]={a.target,a.last_junction};for(int n:candidates){if(n<0)continue;float d=distance(a.latest,node(n).point);if(d>2.35F){if(n==a.last_junction)a.last_junction=-1;continue;}if(d<best[static_cast<std::size_t>(n)]-.001F||(std::abs(d-best[static_cast<std::size_t>(n)])<.001F&&(claims_[static_cast<std::size_t>(n)]<0||i<claims_[static_cast<std::size_t>(n)]))){best[static_cast<std::size_t>(n)]=d;claims_[static_cast<std::size_t>(n)]=i;}}
  }
 }
public:
 Population()=default;
 Population(const Population&)=delete;Population& operator=(const Population&)=delete;
 // One controller owns actors in a single currently active host region.
 // Caller-owned plan arrays and all referenced strings must outlive this controller.
 bool start(sdk::Context&c,Plan plan,const Admission& admission,std::span<const sdk::EntityId> forbidden,Receipt&r,const AdmissionScope& scope={},const Policy& policy={})noexcept{
  if(ready_||!valid_plan(plan,policy)||!authorized(admission,scope)||admission.bindings.size()>plan.sockets.size())return false;
  plan_=plan;policy_=policy;if(admission.bindings.empty()){ready_=true;return true;} // no reads, writes or generated actors
  int count=0;std::uint64_t region=0;
  for(const auto&b:admission.bindings){if(!valid_review(b,admission.kind))return false;int k=-1;for(int j=0;j<static_cast<int>(plan.sockets.size());++j)if(plan.sockets[static_cast<std::size_t>(j)].uuid==b.socket_uuid){k=j;break;}if(k<0)return false;
   sdk::EntityId actor=*id(b.actor_uuid);if(excluded(actor,forbidden))return false;for(const auto&s:plan.sockets)if(same(actor,*id(s.uuid)))return false;
   for(int j=0;j<count;++j)if(agents_[static_cast<std::size_t>(j)].socket==k||same(agents_[static_cast<std::size_t>(j)].actor,actor))return false;
   auto&a=agents_[static_cast<std::size_t>(count)];a={};a.binding=b;a.actor=actor;a.anchor=*id(b.socket_uuid);a.socket=k;a.edge=plan.sockets[static_cast<std::size_t>(k)].edge;a.target=plan.sockets[static_cast<std::size_t>(k)].target;a.idle=4+k%13;
   if(a.edge>=0&&edge(a.edge).facility>=0&&a.target==edge(a.edge).a)a.queue_outbound=true;
   sdk::EntitySnapshot anchor{};if(!read_spatial(c,a.anchor,anchor)||anchor.flags!=1||distance(position(anchor),plan.sockets[static_cast<std::size_t>(k)].home)>.002F||std::abs(anchor.position[1]-plan.sockets[static_cast<std::size_t>(k)].y)>.002)return false;if(region&&anchor.region!=region)return false;region=anchor.region;a.region=anchor.region;
   Observation o{};if(!observe(c,a,o,r,true,true)||distance(a.latest,plan.sockets[static_cast<std::size_t>(k)].home)>.45F||std::abs(o.entity.position[1]-anchor.position[1])>.3)return false;
   ++count;
  }
  // Stable authored socket order, not caller order.
  std::sort(agents_.begin(),agents_.begin()+count,[](const Agent&a,const Agent&b){return a.socket<b.socket;});
  n_=count;ready_=true;r.admitted=static_cast<std::uint32_t>(n_);r.inactive=false;return true;
 }
 int count()const noexcept{return ready_?n_:0;}
 ActorStatus status(int i)const noexcept{if(!ready_||i<0||i>=n_)return {};const auto&a=agents_[static_cast<std::size_t>(i)];return {a.actor,a.tier,a.activity,a.edge,a.target,a.queue,a.latest,a.desired};}
 Receipt update(sdk::Context&c,const Frame&f)noexcept{
  Receipt r{};if(!ready_||!n_)return r;r.inactive=false;r.admitted=static_cast<std::uint32_t>(n_);
  // Missing authority is fail-closed. Caller must ensure the other control owner
  // clears motion; never write any entity without a current ownership snapshot.
  if(!f.ownership_snapshot_valid){for(int i=0;i<n_;++i)preempt(i);r.external=static_cast<std::uint32_t>(n_);return r;}
  for(int i=0;i<n_;++i){auto&a=agents_[static_cast<std::size_t>(i)];if(excluded(a.actor,f.reserved)){if(!a.reserved)preempt(i);++r.external;}else if(a.reserved){a.reserved=false;a.readable=false;a.stop_pending=true;a.activity=Activity::inactive;}}
  if(!finite(f.authoritative_viewer)||f.game_minute>=1440||!std::isfinite(f.delta)||f.delta<0||f.delta>.25F){for(int i=0;i<n_;++i){auto&a=agents_[static_cast<std::size_t>(i)];if(a.reserved)continue;Observation o{};if(observe(c,a,o,r))stop(c,a,o,r,true);else{++r.failures;if(!neutralize_owned(c,a,o,r)&&(a.holding||a.stop_pending))a.stop_pending=true;}leave_queue(i);a.tier=Tier::parked;a.activity=Activity::inactive;}return r;}
  elapsed_+=f.delta;if(elapsed_+1e-6F<decision_step)return r;elapsed_=std::max(0.F,elapsed_-decision_step);if(elapsed_>=decision_step)elapsed_=0; ++tick_;
  std::array<Observation,max_roles> obs{};std::array<int,max_roles> ordered{};int m=0;
  // Re-read spatial state to avoid stale distance near a rapidly moving player.
  // Full rig/character/raycast work occurs only on the capped active set, except
  // verified one-time stop on retirement. Spatial snapshots are cheap/bounded.
  for(int i=0;i<n_;++i){auto&a=agents_[static_cast<std::size_t>(i)];if(a.reserved)continue;sdk::EntitySnapshot e{};++r.actor_reads;
   if(!read_spatial(c,a.actor,e)||e.region!=a.region||!(e.flags&4)||(e.flags&2)){leave_queue(i);a.readable=false;a.holding=false;a.stop_pending=true;a.tier=Tier::parked;a.activity=Activity::inactive;continue;}
   a.latest=position(e);a.readable=true;ordered[static_cast<std::size_t>(m++)]=i;
  }
  const auto score=[&](int i){const auto&a=agents_[static_cast<std::size_t>(i)];return distance(a.latest,f.authoritative_viewer)-(a.tier!=Tier::parked?3.F:0.F);};
  std::sort(ordered.begin(),ordered.begin()+m,[&](int a,int b){float da=score(a),db=score(b);return da==db?a<b:da<db;});
  const bool peak=f.game_minute>=policy_.peak_start&&f.game_minute<policy_.peak_end;const bool quiet=f.game_minute>=policy_.quiet_start||f.game_minute<policy_.quiet_end;const auto budget=peak?policy_.peak:quiet?policy_.quiet:policy_.normal;const int near_cap=budget.near_cap,mid_cap=budget.middle_cap;
  std::array<Tier,max_roles> chosen{};chosen.fill(Tier::parked);int near=0,mid=0;
  for(int j=0;j<m;++j){int i=ordered[static_cast<std::size_t>(j)];float d=distance(agents_[static_cast<std::size_t>(i)].latest,f.authoritative_viewer);if(d<=policy_.near_radius&&near<near_cap){chosen[static_cast<std::size_t>(i)]=Tier::near;++near;}else if(d<=policy_.mid_radius&&mid<mid_cap){chosen[static_cast<std::size_t>(i)]=Tier::middle;++mid;}}
  for(int i=0;i<n_;++i){auto&a=agents_[static_cast<std::size_t>(i)];if(a.reserved)continue;Tier old=a.tier;a.tier=chosen[static_cast<std::size_t>(i)];if(a.tier==Tier::parked){a.last_decision=0;++r.parked;leave_queue(i);if(old!=Tier::parked||a.stop_pending||a.holding){Observation&o=obs[static_cast<std::size_t>(i)];if(observe(c,a,o,r)){stop(c,a,o,r,true);a.activity=Activity::inactive;}else{++r.failures;if(!neutralize_owned(c,a,o,r)){a.stop_pending=true;a.holding=false;}}}continue;}
   if(a.tier==Tier::near)++r.near_count;else ++r.middle_count;
   bool due=old!=a.tier||a.stop_pending||(a.tier==Tier::near)||((tick_+static_cast<unsigned>(i))%4==0);
   if(due){a.decision_ticks=a.last_decision?static_cast<int>(std::clamp<std::uint64_t>(tick_-a.last_decision,1,4)):1;a.last_decision=tick_;if(!observe(c,a,obs[static_cast<std::size_t>(i)],r)){leave_queue(i);++r.failures;if(!neutralize_owned(c,a,obs[static_cast<std::size_t>(i)],r)){a.holding=false;a.stop_pending=true;}a.activity=Activity::external;}}
  }
  // Pre-existing authored walkers who start inside a branch receive queue
  // positions nearest the terminal first, avoiding an initial queue inversion.
  for(int f0=0;f0<static_cast<int>(plan_.facilities.size());++f0){
   std::array<int,max_roles> candidates{};int count=0;
   for(int i=0;i<n_;++i){auto&a=agents_[static_cast<std::size_t>(i)];if(!obs[static_cast<std::size_t>(i)].valid||a.reserved||a.queue>=0||a.queue_outbound||a.tier==Tier::parked||socket(a).kind!=Kind::route_walker||a.edge<0||edge(a.edge).facility!=f0)continue;
    candidates[static_cast<std::size_t>(count++)]=i;
   }
   std::sort(candidates.begin(),candidates.begin()+count,[&](int a,int b){float da=distance(agents_[static_cast<std::size_t>(a)].latest,node(facility(f0).terminal).point),db=distance(agents_[static_cast<std::size_t>(b)].latest,node(facility(f0).terminal).point);return da==db?a<b:da<db;});
   for(int k=0;k<count;++k){int i=candidates[static_cast<std::size_t>(k)];auto&a=agents_[static_cast<std::size_t>(i)];if(!join_queue(i,f0)){a.queue_outbound=true;a.target=edge(a.edge).a;}}
  }
  rebuild_claims();
  for(int i=0;i<n_;++i){auto&a=agents_[static_cast<std::size_t>(i)];auto&o=obs[static_cast<std::size_t>(i)];if(a.reserved||a.tier==Tier::parked||!o.valid)continue;
   if(a.stop_pending){stop(c,a,o,r,true);if(a.stop_pending)continue;a.activity=Activity::look;continue;}
   switch(socket(a).kind){case Kind::route_walker:route_walker(c,i,o,r);break;case Kind::station_attendant:station_attendant(c,i,o,r,f.game_minute);break;case Kind::local_roamer:local_roamer(c,i,o,r);break;}
  }
  return r;
 }
 // Explicit writable handoff; normal module stop callback must not invoke it if
 // read-only. Owner must release actual motion before abandoning the controller.
 void stop_writable(sdk::Context&c,std::span<const sdk::EntityId> reserved,Receipt&r,bool ownership_snapshot_valid)noexcept{
  if(!ownership_snapshot_valid){for(int i=0;i<n_;++i)preempt(i);return;}
  for(int i=0;i<n_;++i){auto&a=agents_[static_cast<std::size_t>(i)];if(excluded(a.actor,reserved)||a.reserved)continue;Observation o{};if(observe(c,a,o,r))stop(c,a,o,r,true);else{++r.failures;if(!neutralize_owned(c,a,o,r)&&(a.holding||a.stop_pending))a.stop_pending=true;}leave_queue(i);}
 }
};
} // namespace vice::runtime::module::ambient_population
