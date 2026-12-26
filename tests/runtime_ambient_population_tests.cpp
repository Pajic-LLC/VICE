// Source-neutral synthetic typed module host; no map, media or real actor assets.
#include <vice/runtime/ambient_population.hpp>
#include <array>
#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
using namespace vice::runtime::module::ambient_population;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string(__func__)+":"+std::to_string(__LINE__)+": " #x);}while(false)
static constexpr std::string_view hash1="1111111111111111111111111111111111111111111111111111111111111111",hash2="2222222222222222222222222222222222222222222222222222222222222222",hash3="3333333333333333333333333333333333333333333333333333333333333333";
// Deliberately fictional geometric test fixture, unrelated to any game world.
static constexpr std::string_view project_uuid="11111111-2222-4333-8444-555555555555",source_layout_sha256=hash1;
static constexpr AdmissionScope scope{true,project_uuid,source_layout_sha256};
static constexpr std::array<Node,5> nodes{{{"p0",{0,0}},{"p1",{0,20}},{"p2",{0,90}},{"p3",{50,20}},{"service",{-12,20}}}};
static constexpr std::array<Edge,5> edges{{{0,1,5,-1},{1,2,5,-1},{1,3,5,-1},{1,4,3.2F,0},{2,3,5,-1}}};
static constexpr std::array<Facility,1> facilities{{{"service",4,1,3,3,20,{{{-10.9F,20},{-9.6F,20},{-8.3F,20}}}}}};
struct Fixture {
 std::array<std::string,88> names,ids;
 std::array<Socket,88> sockets{};
 Fixture(){
  for(unsigned i=0;i<sockets.size();++i){char buf[37];std::snprintf(buf,sizeof(buf),"aaaa1111-2222-4333-8444-%012x",i+1);ids[static_cast<std::size_t>(i)]=buf;names[i]="actor-slot-"+std::to_string(i);}
  auto fill=[&](unsigned i,Kind kind,Point home,int edge,int target,int facility,Point roam,bool enabled){sockets[static_cast<std::size_t>(i)]={names[i],ids[static_cast<std::size_t>(i)],kind,home,.05F,edge,target,facility,roam,enabled};};
  fill(0,Kind::route_walker,{-.4F,2},0,1,-1,{-.4F,2},false);
  fill(1,Kind::route_walker,{.4F,8},0,1,-1,{.4F,8},false);
  fill(2,Kind::route_walker,{-.4F,16},0,1,-1,{-.4F,16},false);
  fill(3,Kind::route_walker,{-2,20},3,4,0,{-2,20},false);
  fill(4,Kind::route_walker,{-4,20},3,4,0,{-4,20},false);
  fill(5,Kind::route_walker,{-6,20},3,4,0,{-6,20},false);
  fill(6,Kind::station_attendant,{-12,16},-1,-1,0,{-10.6F,16},true);
  fill(7,Kind::local_roamer,{8,5},-1,-1,-1,{9.5F,5},true);
  fill(8,Kind::route_walker,{2,20.4F},2,3,-1,{2,20.4F},false);
  for(unsigned i=9;i<sockets.size();++i){auto e=static_cast<int>(i%3==0?1:i%3==1?2:4);Point a=nodes[static_cast<std::size_t>(edges[static_cast<std::size_t>(e)].a)].point,b=nodes[static_cast<std::size_t>(edges[static_cast<std::size_t>(e)].b)].point;float t=.05F+.9F*static_cast<float>(i-9)/static_cast<float>(sockets.size()-10);Point home=a+(b-a)*t;fill(i,Kind::route_walker,home,e,edges[static_cast<std::size_t>(e)].b,-1,home,false);}
 }
};
static const Fixture fixture_data;static const auto& sockets=fixture_data.sockets;static const Plan plan{nodes,edges,facilities,sockets};
struct FakeActor {sdk::EntityId actor{},anchor{};Point at{},home{};float y=.05F,cap_height=1.75F,cap_radius=.28F;Point velocity{};int socket=-1;std::uint64_t region=1;bool attached=false,available=true,animation_available=true,wrong_rig=false;std::uint32_t clip=1,playing=1,looping=1;bool custom_clip=false;int motions=0,animations=0,facing=0,positive=0,zeros=0;};
struct Host {
 sdk::HostApi api{};std::vector<FakeActor> actors;std::vector<std::string> actor_names;std::vector<VisualBinding> bindings;int reads=0,writes=0,rays=0,positive=0,invalid=0;bool wall=false,ray_available=true,fail_facing=false,fail_motion=false;
 FakeActor* actor(sdk::EntityId who)noexcept{for(auto&a:actors)if(same(a.actor,who))return &a;return nullptr;}
 FakeActor* anchor(sdk::EntityId who)noexcept{for(auto&a:actors)if(same(a.anchor,who))return &a;return nullptr;}
 static Host& h(void*p)noexcept{return *static_cast<Host*>(p);}
 static sdk::Result entity(void*p,sdk::EntityId who,sdk::EntitySnapshot*out)noexcept{
  auto&v=h(p);++v.reads;auto*a=v.actor(who);auto*b=v.anchor(who);if(!out||(!a&&!b)||(a&&!a->available))return sdk::Result::unavailable;*out={};out->flags=a?5:1;out->id=who;out->region=a?a->region:b->region;out->fidelity=2;auto q=a?a->at:b->home;out->position[0]=q.x;out->position[1]=a?a->y:b->y;out->position[2]=q.z;return sdk::Result::success;
 }
 static sdk::Result character(void*p,sdk::EntityId who,sdk::CharacterSnapshot*out)noexcept{auto&v=h(p);++v.reads;auto*a=v.actor(who);if(!out||!a||!a->available)return sdk::Result::no_character;*out={};out->ground_state=sdk::CharacterGroundState::grounded;out->position[0]=a->at.x;out->position[1]=a->y;out->position[2]=a->at.z;out->height=a->cap_height;out->radius=a->cap_radius;out->velocity={a->velocity.x,0,a->velocity.z};return sdk::Result::success;}
 static sdk::Result attachment(void*p,sdk::EntityId who,sdk::CharacterAttachmentSnapshot*out)noexcept{auto&v=h(p);++v.reads;auto*a=v.actor(who);if(!a||!out)return sdk::Result::unavailable;*out={};out->attached=a->attached?1:0;return sdk::Result::success;}
 static sdk::Result animation(void*p,sdk::EntityId who,sdk::AnimationSnapshot*out)noexcept{auto&v=h(p);++v.reads;auto*a=v.actor(who);if(!a||!out||!a->animation_available)return sdk::Result::no_animation;*out={};out->clip=a->clip;out->node_count=a->wrong_rig?0:12;out->part_count=2;out->playing=a->playing;out->looping=a->looping;out->rate=1;out->duration=1.2;const char*name=a->custom_clip?"external":a->clip==1?"synthetic_idle":"synthetic_walk";std::strncpy(out->clip_name,name,sizeof(out->clip_name)-1);return sdk::Result::success;}
 static sdk::Result rig(void*p,sdk::EntityId who,std::uint32_t node,std::uint32_t physical,sdk::RigNodeSnapshot*out)noexcept{auto&v=h(p);++v.reads;auto*a=v.actor(who);if(!out||!a||physical||node!=2)return sdk::Result::unavailable;*out={};out->node=node;out->position[0]=a->at.x;out->position[2]=a->at.z;return sdk::Result::success;}
 static sdk::Result motion(void*p,sdk::EntityId who,sdk::Vector3 vec,float jump)noexcept{auto&v=h(p);++v.writes;auto*a=v.actor(who);if(!a||jump!=0||vec.y!=0||!std::isfinite(vec.x)||!std::isfinite(vec.z)){++v.invalid;return sdk::Result::unavailable;}++a->motions;if(v.fail_motion)return sdk::Result::unavailable;a->velocity={vec.x,vec.z};if(norm(a->velocity)>.001F){++v.positive;++a->positive;}else ++a->zeros;return sdk::Result::success;}
 static sdk::Result facing(void*p,sdk::EntityId who,sdk::Quaternion q)noexcept{auto&v=h(p);++v.writes;auto*a=v.actor(who);if(!a||std::abs(q.y*q.y+q.w*q.w-1)>.001F){++v.invalid;return sdk::Result::unavailable;}++a->facing;return v.fail_facing?sdk::Result::unavailable:sdk::Result::success;}
 static sdk::Result animate(void*p,sdk::EntityId who,std::uint32_t clip,float rate,std::uint32_t playing,std::uint32_t looping,std::uint32_t restart)noexcept{auto&v=h(p);++v.writes;auto*a=v.actor(who);if(!a||rate!=1||clip<1||clip>2||playing!=1||looping!=1||restart>1){++v.invalid;return sdk::Result::unavailable;}++a->animations;a->clip=clip;a->playing=playing;a->looping=looping;return sdk::Result::success;}
 static sdk::Result ray(void*p,const sdk::SolidRayQuery*q,sdk::SolidRaySnapshot*out)noexcept{auto&v=h(p);++v.rays;if(!v.ray_available)return sdk::Result::unavailable;if(!q||!out||q->region!=1||!v.actor(q->excluded)||q->max_distance<=0||q->direction.y!=0){++v.invalid;return sdk::Result::unavailable;}*out={};if(v.wall){out->hit=1;out->distance=.2F;}return sdk::Result::success;}
 Host(){api.context=this;api.read_entity=&entity;api.read_character=&character;api.read_character_attachment=&attachment;api.read_animation=&animation;api.read_rig_node=&rig;api.control_character=&motion;api.set_character_facing=&facing;api.control_animation=&animate;api.raycast_solid=&ray;actors.reserve(128);actor_names.reserve(128);bindings.reserve(128);}
 void add(int i){CHECK(i>=0&&i<static_cast<int>(sockets.size()));auto&s=sockets[static_cast<std::size_t>(i)];char name[37];std::snprintf(name,sizeof(name),"ffffffff-eeee-4ddd-8ccc-%012x",i+1);actor_names.emplace_back(name);auto a=*id(actor_names.back());actors.push_back({a,*id(s.uuid),s.home,s.home,s.y,1.75F,.28F,{},i});bindings.push_back({s.uuid,actor_names.back(),hash1,hash2,hash3,12,2,2,1.75F,.28F,0,{1,"synthetic_idle",1},{2,"synthetic_walk",1}});}
 Admission admit()const{return {AdmissionKind::reviewed_visual,project_uuid,source_layout_sha256,hash1,hash2,hash3,bindings};}
 void advance(float dt=.1F){for(auto&a:actors)a.at=a.at+a.velocity*dt;}
 void clear_writes(){writes=0;positive=0;rays=0;for(auto&a:actors){a.motions=a.animations=a.facing=a.positive=a.zeros=0;}}
};
int actor_status(Population&p,sdk::EntityId a){for(int i=0;i<p.count();++i)if(same(p.status(i).id,a))return i;throw std::runtime_error("actor missing");}
Receipt step(Population&p,Host&h,Point view,unsigned minute=720,std::span<const sdk::EntityId>reserved={},float dt=.1F,bool ownership=true){sdk::Context c(&h.api);auto r=p.update(c,{dt,view,minute,reserved,ownership});h.advance(dt);return r;}
void start(Population&p,Host&h){sdk::Context c(&h.api);Receipt r{};CHECK(p.start(c,plan,h.admit(),{},r,scope));CHECK(p.count()==static_cast<int>(h.bindings.size()));CHECK(h.writes==0&&r.admitted==h.bindings.size());}
void inactive_fixture(){Host h;sdk::Context c(&h.api);Population p;Receipt r{};CHECK(valid_plan(plan));CHECK(p.start(c,plan,inactive_admission,{},r));CHECK(p.count()==0&&h.reads==0&&h.writes==0);auto q=step(p,h,{0,0});CHECK(q.inactive&&q.admitted==0&&h.reads==0&&h.writes==0);}
void invalid_visual_and_actor_roles(){
 const int i=0;
 for(int n=0;n<9;++n){Host h;h.add(i);auto a=h.admit();auto actor=h.actors[static_cast<std::size_t>(0)].actor;std::array<sdk::EntityId,1> forbidden{actor};std::span<const sdk::EntityId> mask{};if(n==0)a.layout_sha256=hash2;if(n==1)h.bindings[static_cast<std::size_t>(0)].rig_asset_sha256="fake";if(n==2)h.bindings[static_cast<std::size_t>(0)].actor_uuid=h.bindings[static_cast<std::size_t>(0)].socket_uuid;if(n==3)mask=forbidden;if(n==4)h.actors[static_cast<std::size_t>(0)].at.x+=3;if(n==5)h.actors[static_cast<std::size_t>(0)].wrong_rig=true;if(n==6)h.actors[static_cast<std::size_t>(0)].attached=true;if(n==7)h.actors[static_cast<std::size_t>(0)].cap_radius=.31F;if(n==8)h.actors[static_cast<std::size_t>(0)].custom_clip=true;sdk::Context c(&h.api);Receipt r{};Population p;CHECK(!p.start(c,plan,a,mask,r,scope));CHECK(p.count()==0&&h.writes==0);}
}
void route_walk_real_callbacks(){Host h;h.add(0);Population p;start(p,h);Point home=h.actors[static_cast<std::size_t>(0)].home;float maxwalk=0;int watched=0;
 for(int k=0;k<4000;++k){step(p,h,h.actors[static_cast<std::size_t>(0)].at);auto s=p.status(0);if(norm(s.desired)>.001F){auto e=edges[static_cast<std::size_t>(s.edge)];CHECK(segment_distance(h.actors[static_cast<std::size_t>(0)].at,nodes[static_cast<std::size_t>(e.a)].point,nodes[static_cast<std::size_t>(e.b)].point)<=e.width*.5F+.18F);++watched;}maxwalk=std::max(maxwalk,distance(home,h.actors[static_cast<std::size_t>(0)].at));}
 CHECK(watched>150&&maxwalk>12&&h.actors[static_cast<std::size_t>(0)].facing>0&&h.actors[static_cast<std::size_t>(0)].animations>1&&h.rays>0&&h.invalid==0);}
void queue_capacity_progress_and_return(){Host h;for(int n:{3,4,5})h.add(n);Population p;start(p,h);int wait=0,released=0,maxqueue=0;bool had_queue=false;
 for(int k=0;k<1000;++k){auto r=step(p,h,{-6,20});int queued=0;for(int i=0;i<p.count();++i){auto st=p.status(i);if(st.queue==0)++queued;else if(had_queue)++released;}if(queued>0)had_queue=true;maxqueue=std::max(maxqueue,queued);CHECK(queued<=facilities[static_cast<std::size_t>(0)].capacity);wait+=static_cast<int>(r.queue_waiters);}
 CHECK(had_queue&&maxqueue==3&&wait>15&&released>0&&h.invalid==0);
}
void station_and_local_roam_stay_bounded(){Host h;h.add(6);h.add(7);Population p;start(p,h);int moved=0,idle=0,staffmoving=0,staffidle=0;auto home=h.actors[static_cast<std::size_t>(1)].home;auto roam=sockets[static_cast<std::size_t>(h.actors[static_cast<std::size_t>(1)].socket)].roam;
 for(int k=0;k<220;++k){step(p,h,{0,10});auto st=p.status(actor_status(p,h.actors[static_cast<std::size_t>(1)].actor));if(st.activity==Activity::local_roam)++moved;if(st.activity==Activity::local_idle)++idle;auto staff=p.status(actor_status(p,h.actors[static_cast<std::size_t>(0)].actor));if(staff.activity==Activity::station_roam)++staffmoving;if(staff.activity==Activity::station_idle)++staffidle;const auto& ss=sockets[static_cast<std::size_t>(h.actors[static_cast<std::size_t>(0)].socket)];CHECK(segment_distance(h.actors[static_cast<std::size_t>(1)].at,home,roam)<.26F);CHECK(segment_distance(h.actors[static_cast<std::size_t>(0)].at,ss.home,ss.roam)<.26F);}
 CHECK(staffmoving>0&&staffidle>0&&moved>0&&idle>0&&h.invalid==0);}
void real_ownership_preemption(){Host h;h.add(0);Population p;start(p,h);for(int i=0;i<55;++i)step(p,h,h.actors[static_cast<std::size_t>(0)].at);CHECK(h.actors[static_cast<std::size_t>(0)].positive>0);h.clear_writes();std::array<sdk::EntityId,1> external{h.actors[static_cast<std::size_t>(0)].actor};h.actors[static_cast<std::size_t>(0)].velocity={}; // handoff owner takes over, not ambient.
 auto r=step(p,h,h.actors[static_cast<std::size_t>(0)].at,720,external,.01F);CHECK(r.external==1&&h.writes==0&&p.status(0).activity==Activity::external);for(int i=0;i<10;++i)step(p,h,h.actors[static_cast<std::size_t>(0)].at,720,external);CHECK(h.writes==0);h.actors[static_cast<std::size_t>(0)].at={-150,-130};step(p,h,h.actors[static_cast<std::size_t>(0)].at);step(p,h,h.actors[static_cast<std::size_t>(0)].at);CHECK(h.actors[static_cast<std::size_t>(0)].positive==0&&distance(h.actors[static_cast<std::size_t>(0)].at,{-150,-130})<.001F);h.clear_writes();step(p,h,h.actors[static_cast<std::size_t>(0)].at,720,{},.1F,false);CHECK(h.writes==0);
}
void solid_ray_block_and_failure(){Host h;h.add(0);Population p;start(p,h);h.wall=true;for(int i=0;i<50;++i)step(p,h,h.actors[static_cast<std::size_t>(0)].at);CHECK(h.rays>0&&h.positive==0&&distance(h.actors[static_cast<std::size_t>(0)].at,h.actors[static_cast<std::size_t>(0)].home)<.001F);h.wall=false;h.ray_available=false;for(int i=0;i<8;++i)step(p,h,h.actors[static_cast<std::size_t>(0)].at);CHECK(h.positive==0);h.ray_available=true;for(int i=0;i<25;++i)step(p,h,h.actors[static_cast<std::size_t>(0)].at);CHECK(h.positive>0);h.actors[static_cast<std::size_t>(0)].animation_available=false;int prior=h.actors[static_cast<std::size_t>(0)].zeros;step(p,h,h.actors[static_cast<std::size_t>(0)].at);CHECK(h.actors[static_cast<std::size_t>(0)].zeros>prior&&norm(h.actors[static_cast<std::size_t>(0)].velocity)<.001F);}
void motion_budget_and_park_no_teleport(){Host h;for(int i=0;i<static_cast<int>(sockets.size());++i)h.add(i);Population p;start(p,h);int near=0,mid=0;for(int k=0;k<18;++k){auto r=step(p,h,{10,20});near=std::max(near,static_cast<int>(r.near_count));mid=std::max(mid,static_cast<int>(r.middle_count));CHECK(r.near_count<=36&&r.middle_count<=16&&r.actor_reads<=206);}CHECK(near>=10&&mid>=10);for(int k=0;k<10;++k){auto r=step(p,h,{10,20},60);CHECK(r.near_count<=18&&r.middle_count<=8);}auto r=step(p,h,{900,900});CHECK(r.near_count==0&&r.middle_count==0&&r.parked==sockets.size());for(const auto&a:h.actors)CHECK(norm(a.velocity)<.001F);h.clear_writes();for(int k=0;k<10;++k)step(p,h,{900,900});CHECK(h.writes==0&&h.invalid==0);}
void deterministic_actor_order(){Host a,b;auto i=0,j=1;a.add(i);a.add(j);b.add(j);b.add(i);Population pa,pb;start(pa,a);start(pb,b);for(int k=0;k<90;++k){step(pa,a,{0,5});step(pb,b,{0,5});for(int n=0;n<pa.count();++n){auto x=pa.status(n),y=pb.status(n);CHECK(same(x.id,y.id)&&x.activity==y.activity&&x.edge==y.edge&&distance(x.latest,y.latest)<.0001F);}}}
void junction_yield_and_writable_stop(){Host h;int a=2,b=8;h.add(a);h.add(b);Population p;
 // Test-only direction reversal models a visitor returning on the exact
 // synthetic branch. No external scene is changed.
 auto fixture=sockets;fixture[static_cast<std::size_t>(b)].target=edges[static_cast<std::size_t>(fixture[static_cast<std::size_t>(b)].edge)].a;Plan fixtureplan{nodes,edges,facilities,fixture};sdk::Context c(&h.api);Receipt initial{};CHECK(p.start(c,fixtureplan,h.admit(),{},initial,scope));
 h.actors[static_cast<std::size_t>(0)].at={.10F,18.9F};h.actors[static_cast<std::size_t>(1)].at={1.2F,20.06F};int yield=0;for(int k=0;k<55;++k){step(p,h,{0,20});if(p.status(0).activity==Activity::yield||p.status(1).activity==Activity::yield)++yield;}
 CHECK(yield>0&&h.invalid==0);Receipt r{};p.stop_writable(c,{},r,true);CHECK(norm(h.actors[static_cast<std::size_t>(0)].velocity)<.001F&&norm(h.actors[static_cast<std::size_t>(1)].velocity)<.001F&&r.stops==2);
}
void retire_invalid_and_stop_with_missing_animation(){
 for(int case_id=0;case_id<4;++case_id){Host h;h.add(0);Population p;start(p,h);for(int i=0;i<50;++i)step(p,h,h.actors[static_cast<std::size_t>(0)].at);CHECK(norm(h.actors[static_cast<std::size_t>(0)].velocity)>.1F);int prior=h.actors[static_cast<std::size_t>(0)].zeros;
  if(case_id==3){h.actors[static_cast<std::size_t>(0)].custom_clip=true;h.clear_writes();step(p,h,{900,900});CHECK(h.writes==0);continue;}
  h.actors[static_cast<std::size_t>(0)].animation_available=false;Receipt r{};if(case_id==0)r=step(p,h,{900,900});else if(case_id==1)r=step(p,h,h.actors[static_cast<std::size_t>(0)].at,1500);else {sdk::Context c(&h.api);p.stop_writable(c,{},r,true);}
  CHECK(h.actors[static_cast<std::size_t>(0)].zeros>prior&&norm(h.actors[static_cast<std::size_t>(0)].velocity)<.001F&&r.stops==1&&r.animation_writes==0&&r.failures>=1);
 }
}
void reserved_actor_no_stale_phantom(){Host h;h.add(0);h.add(1);Population p;start(p,h);
 // Synthetic existing actors near each other, one marked external and moved
 // out of the ambient controller's old cache before the next decision.
 h.actors[static_cast<std::size_t>(1)].at={-.4F,2.65F};h.actors[static_cast<std::size_t>(0)].at={-.4F,2.F};for(int i=0;i<10;++i)step(p,h,{0,2});
 std::array<sdk::EntityId,1> reserved{h.actors[static_cast<std::size_t>(1)].actor};h.actors[static_cast<std::size_t>(1)].velocity={};h.clear_writes();step(p,h,{0,2},720,reserved,.01F);h.actors[static_cast<std::size_t>(1)].at={100,100};int prior=h.actors[static_cast<std::size_t>(0)].positive;
 for(int i=0;i<40;++i)step(p,h,{0,2},720,reserved);
 CHECK(h.actors[static_cast<std::size_t>(0)].positive>prior&&h.actors[static_cast<std::size_t>(1)].motions==0&&h.actors[static_cast<std::size_t>(1)].animations==0&&h.actors[static_cast<std::size_t>(1)].facing==0);
}

void explicit_scope_and_policy(){
 Host h;h.add(0);sdk::Context c(&h.api);Receipt r{};Population p;auto a=h.admit();CHECK(!authorized(a));CHECK(!p.start(c,plan,a,{},r));CHECK(h.reads==0&&h.writes==0);CHECK(authorized(a,scope));
 Policy custom{};custom.near_radius=6;custom.mid_radius=100;custom.normal={1,1};custom.peak={2,1};custom.quiet={0,0};CHECK(valid_policy(custom));
 auto bad=custom;bad.peak={128,1};CHECK(!valid_policy(bad));bad=custom;bad.quiet_end=1000;CHECK(!valid_policy(bad));bad=custom;bad.route_speed_variation=20;CHECK(!valid_policy(bad));
 bad=custom;bad.near_radius=std::numeric_limits<float>::infinity();CHECK(!valid_policy(bad));CHECK(!p.start(c,plan,a,{},r,scope,bad));
 CHECK(p.start(c,plan,a,{},r,scope,custom));CHECK(step(p,h,{0,2},60).parked==1);CHECK(step(p,h,{0,2},720).near_count==1);
}
void invalid_graph_is_rejected(){
 auto bad_sockets=sockets;bad_sockets[0].kind=static_cast<Kind>(255);CHECK(!valid_plan({nodes,edges,facilities,bad_sockets}));
 bad_sockets=sockets;bad_sockets[0].uuid=bad_sockets[1].uuid;CHECK(!valid_plan({nodes,edges,facilities,bad_sockets}));
 bad_sockets=sockets;bad_sockets[7].roam={100,100};CHECK(!valid_plan({nodes,edges,facilities,bad_sockets}));
 auto bad_edges=edges;bad_edges[0].width=0;CHECK(!valid_plan({nodes,bad_edges,facilities,sockets}));
 auto bad_facilities=facilities;bad_facilities[0].edge=0;CHECK(!valid_plan({nodes,edges,bad_facilities,sockets}));
 bad_facilities=facilities;bad_facilities[0].slots[static_cast<std::size_t>(0)]={100,100};CHECK(!valid_plan({nodes,edges,bad_facilities,sockets}));
 bad_facilities=facilities;std::swap(bad_facilities[0].slots[0],bad_facilities[0].slots[2]);CHECK(!valid_plan({nodes,edges,bad_facilities,sockets}));
 bad_edges=edges;bad_edges[3].a=2;CHECK(!valid_plan({nodes,bad_edges,facilities,sockets}));
 bad_edges=edges;bad_edges[4]=bad_edges[0];CHECK(!valid_plan({nodes,bad_edges,facilities,sockets}));

}
void facility_branch_topology(){
 std::array<Node,7> local_nodes{};std::copy(nodes.begin(),nodes.end(),local_nodes.begin());local_nodes[5]={"approach",{-6,20}};local_nodes[6]={"side",{-6,30}};
 std::array<Edge,6> chain{};std::copy(edges.begin(),edges.end(),chain.begin());chain[3]={1,5,3.2F,0};chain[5]={5,4,3.2F,0};auto station=facilities;station[0].edge=5;auto branch_sockets=sockets;for(std::size_t i=3;i<=5;++i)branch_sockets[i].target=5;
 CHECK(valid_plan({local_nodes,chain,station,branch_sockets}));
 std::array<Edge,7> malformed{};std::copy(chain.begin(),chain.end(),malformed.begin());malformed[6]={5,6,3.2F,0};CHECK(!valid_plan({local_nodes,malformed,station,branch_sockets}));
 malformed[6]={4,1,3.2F,0};CHECK(!valid_plan({local_nodes,malformed,station,branch_sockets}));
 malformed[6]={6,2,3.2F,0};CHECK(!valid_plan({local_nodes,malformed,station,branch_sockets}));
}
void single_region_and_route_guards(){Host h;h.add(0);h.add(1);h.actors[static_cast<std::size_t>(1)].region=2;Population p;sdk::Context c(&h.api);Receipt r{};CHECK(!p.start(c,plan,h.admit(),{},r,scope));CHECK(h.writes==0&&p.count()==0);auto bad=sockets;bad[0].facility=0;CHECK(!valid_plan({nodes,edges,facilities,bad}));bad=sockets;bad[0].home={100,100};CHECK(!valid_plan({nodes,edges,facilities,bad}));}
void middle_decisions_preserve_idle_time(){Host near,mid;near.add(6);mid.add(6);Population p,q;start(p,near);start(q,mid);int first_near=-1,first_mid=-1;
 for(int n=0;n<25;++n){step(p,near,{-12,16});step(q,mid,{60,16});if(near.actors[0].positive&&first_near<0)first_near=n;if(mid.actors[0].positive&&first_mid<0)first_mid=n;}
 CHECK(first_near>=0&&first_mid>=0&&std::abs(first_near-first_mid)<=4&&q.status(0).tier==Tier::middle);
}
void outbound_branch_actor_does_not_join_queue(){Host h;h.add(3);auto local=sockets;local[3].target=edges[3].a;const Plan authored_route{nodes,edges,facilities,local};sdk::Context c(&h.api);Receipt r{};Population p;CHECK(p.start(c,authored_route,h.admit(),{},r,scope));
 for(int n=0;n<10;++n){step(p,h,{-2,20});CHECK(p.status(0).queue==-1);}
 CHECK(h.actors[0].positive>0&&h.actors[0].at.x>-2);
}
void stop_requires_current_ownership(){Host h;h.add(0);Population p;start(p,h);for(int i=0;i<50;++i)step(p,h,h.actors[static_cast<std::size_t>(0)].at);h.clear_writes();sdk::Context c(&h.api);Receipt r{};p.stop_writable(c,{},r,false);CHECK(h.writes==0&&p.status(0).activity==Activity::external);}
void local_only_authored_plan(){
 Host h;h.add(7);const std::array<Socket,1> local{sockets[7]};
 Plan actual_local{{},{},{},local};CHECK(valid_plan(actual_local));
 auto invalid=local;invalid[0].kind=Kind::route_walker;
 CHECK(!valid_plan({{},{},{},invalid}));
 CHECK(!valid_plan({{},{},facilities,local}));
 CHECK(!valid_plan({nodes,{},{},local}));
 CHECK(!valid_plan({{},{},{},{}}));
 sdk::Context c(&h.api);Population ambient;Receipt initial{};
 CHECK(ambient.start(c,actual_local,h.admit(),{},initial,scope));
 CHECK(ambient.count()==1&&h.writes==0);
 for(int n=0;n<150;++n)step(ambient,h,local[0].home);
 CHECK(h.positive>0&&h.invalid==0&&segment_distance(h.actors[0].at,local[0].home,local[0].roam)<.26F);
}
void explicit_native_qualification_mode(){
 Host h;h.add(7);const std::array<Socket,1> local{sockets[7]};
 const Plan exact{{},{},{},local};
 auto admission=h.admit();auto test_scope=scope;test_scope.native_qualification_only=true;
 sdk::Context c(&h.api);Receipt r{};
 // Release scope cannot qualify an unreviewed actor, nor vice versa.
 {Population p;CHECK(!p.start(c,exact,admission,{},r,test_scope));}
 admission.kind=AdmissionKind::native_qualification;
 admission.native_visual_receipt_sha256={};
 admission.independently_checked_static_source_sha256=hash1;
 h.bindings[0].independent_actor_visual_sha256={};
 {Population p;CHECK(!p.start(c,exact,admission,{},r,scope));}
 {Population p;auto wrong=admission;wrong.independently_checked_static_source_sha256={};CHECK(!p.start(c,exact,wrong,{},r,test_scope));}
 {Population p;auto wrong=admission;wrong.native_visual_receipt_sha256=hash3;CHECK(!p.start(c,exact,wrong,{},r,test_scope));}
 h.bindings[0].independent_actor_visual_sha256=hash2;
 {Population p;CHECK(!p.start(c,exact,admission,{},r,test_scope));}
 h.bindings[0].independent_actor_visual_sha256={};
 {Population p;auto wrong=admission;wrong.kind=AdmissionKind::reviewed_visual;wrong.native_visual_receipt_sha256=hash1;CHECK(!p.start(c,exact,wrong,{},r,scope));}
 Population p;CHECK(p.start(c,exact,admission,{},r,test_scope));
 CHECK(p.count()==1&&h.writes==0);
 for(int n=0;n<150;++n)step(p,h,local[0].home);
 CHECK(h.positive>0&&h.invalid==0);
}
int main(){try{explicit_native_qualification_mode();local_only_authored_plan();inactive_fixture();invalid_visual_and_actor_roles();route_walk_real_callbacks();queue_capacity_progress_and_return();station_and_local_roam_stay_bounded();real_ownership_preemption();solid_ray_block_and_failure();motion_budget_and_park_no_teleport();deterministic_actor_order();junction_yield_and_writable_stop();retire_invalid_and_stop_with_missing_animation();reserved_actor_no_stale_phantom();explicit_scope_and_policy();invalid_graph_is_rejected();facility_branch_topology();single_region_and_route_guards();middle_decisions_preserve_idle_time();outbound_branch_actor_does_not_join_queue();stop_requires_current_ownership();}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}std::cout<<"21 typed VICE SDK synthetic ambient population scenarios PASS; no native actors, art, physics or gameplay claim\n";}
