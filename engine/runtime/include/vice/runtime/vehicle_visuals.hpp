#pragma once
// Explicit opt-in development adapter for existing authored VICE vehicle
// render-child relations. Read-only physics, pose setter for render-only
// children. No asset import, guesses, transforms of colliders, or control.
// A module tick can occur before physics, so presentation may lag one tick.
// Exact post-physics alignment belongs in the shared render-snapshot path.
#include <vice/runtime/module_api.hpp>
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>

namespace vice::runtime::module::gameplay::vehicle_visuals {
namespace sdk=vice::runtime::module;
constexpr std::size_t max_parts=256;
constexpr double pi=3.14159265358979323846264338327950288;
using Id=sdk::EntityId;
struct V3 {double x=0,y=0,z=0;};
struct Q {double x=0,y=0,z=0,w=1;};
constexpr Id relation_kind{{0x4a,0x42,0x21,0x62,0x09,0xab,0x48,0xe9,0xa7,0xbd,0x40,0x01,0x00,0x00,0x00,0x01}};
constexpr Id column_type{{0x4a,0x42,0x21,0x62,0x09,0xab,0x48,0xe9,0xa7,0xbd,0x40,0x01,0x00,0x00,0x00,0x03}};
constexpr Id render_type{{0x4a,0x42,0x21,0x62,0x09,0xab,0x48,0xe9,0xa7,0xbd,0x40,0x01,0x00,0x00,0x00,0x02}};
inline bool same(Id a,Id b) noexcept {return std::equal(std::begin(a.bytes),std::end(a.bytes),std::begin(b.bytes));}
inline bool nonnil(Id a) noexcept {return std::any_of(std::begin(a.bytes),std::end(a.bytes),[](auto x){return x!=0;});}
inline V3 operator+(V3 a,V3 b) noexcept {return {a.x+b.x,a.y+b.y,a.z+b.z};}
inline V3 operator*(V3 a,double k) noexcept {return {a.x*k,a.y*k,a.z*k};}
inline V3 cross(V3 a,V3 b) noexcept {return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline bool finite(V3 a) noexcept {return std::isfinite(a.x)&&std::isfinite(a.y)&&std::isfinite(a.z);}
inline double norm(V3 a) noexcept {return std::hypot(a.x,a.y,a.z);}
inline std::optional<Q> unit(Q a) noexcept {
    const auto n=std::sqrt(a.x*a.x+a.y*a.y+a.z*a.z+a.w*a.w);
    if(!std::isfinite(n)||n<0.999||n>1.001)return std::nullopt;
    return Q{a.x/n,a.y/n,a.z/n,a.w/n};
}
inline Q compose(Q a,Q b) noexcept {
    return {a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,
            a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w,a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z};
}
inline Q axis_rotation(V3 a,double angle) noexcept {
    double h=angle*.5,s=std::sin(h);return {a.x*s,a.y*s,a.z*s,std::cos(h)};
}
inline V3 rotate(Q q,V3 v) noexcept {V3 u{q.x,q.y,q.z};auto uv=cross(u,v);return v+(uv*q.w+cross(u,uv))*2.;}
inline bool same_rotation(Q a,Q b) noexcept {
    auto n=unit(a),m=unit(b);if(!n||!m)return false;
    const double d=n->x*m->x+n->y*m->y+n->z*m->z+n->w*m->w;
    return std::abs(std::abs(d)-1)<1e-5;
}
enum class Kind : std::uint8_t { fixed,wheel,caliper,steering };
struct Part {
    Id entity{};
    Kind kind=Kind::fixed;
    V3 pivot{};
    int slot=-1;
    double rest=0;
    V3 steering_axis{};
    double steering_ratio=0,steering_lock=0;
};
struct ChildSpec {
    Id entity{};
    Q base_local_rotation{}; // explicit actual authoring basis; identity for chassis-baked meshes
    Kind expected_kind=Kind::fixed;
    int expected_slot=-1;
    double expected_rest=0;
};
struct Spec {
    Id carrier{};
    std::span<const ChildSpec> children{};
    sdk::RelationDirection direction=sdk::RelationDirection::outgoing;
    double wheel_radius=0,max_steer=0,suspension_travel=0;
    bool reviewed_original_catalog=false;
    bool require_unit_scale=true;
};
inline bool valid_spec(const Spec& s) noexcept {
    if(!s.reviewed_original_catalog||!nonnil(s.carrier)||s.children.empty()||s.children.size()>max_parts||
       s.direction!=sdk::RelationDirection::outgoing||
       !std::isfinite(s.wheel_radius)||s.wheel_radius<.01||s.wheel_radius>10||
       !std::isfinite(s.max_steer)||s.max_steer<0||s.max_steer>1.2||
       !std::isfinite(s.suspension_travel)||s.suspension_travel<.01||s.suspension_travel>10)return false;
    for(std::size_t i=0;i<s.children.size();++i){
        const auto& x=s.children[i];
        if(!nonnil(x.entity)||same(s.carrier,x.entity)||!unit(x.base_local_rotation))return false;
        for(std::size_t j=0;j<i;++j)if(same(x.entity,s.children[j].entity))return false;
    }
    return true;
}
inline bool valid_part(const Part& p,const Spec& s) noexcept {
    if(!nonnil(p.entity)||!finite(p.pivot)||norm(p.pivot)>20)return false;
    if(p.kind==Kind::fixed)return p.slot==-1&&p.rest==0;
    if(p.kind==Kind::steering)return p.slot==-1&&p.rest==0&&finite(p.steering_axis)&&std::abs(norm(p.steering_axis)-1.)<=.001&&std::isfinite(p.steering_ratio)&&std::abs(p.steering_ratio)<=100&&std::abs(p.steering_ratio)>=.01&&std::isfinite(p.steering_lock)&&p.steering_lock>0&&p.steering_lock<=20;
    if(p.kind==Kind::wheel||p.kind==Kind::caliper)
        return p.slot>=0&&p.slot<4&&std::isfinite(p.rest)&&p.rest>=0&&p.rest<=s.suspension_travel;
    return false;
}
using CK=sdk::ComponentKind;
struct FieldDef {const char* name;CK kind;};
inline constexpr std::array render_fields{FieldDef{"pivot_x",CK::real},FieldDef{"pivot_y",CK::real},FieldDef{"pivot_z",CK::real},
    FieldDef{"wheel_slot",CK::integer},FieldDef{"rest_suspension",CK::real},FieldDef{"roll",CK::boolean}};
inline constexpr std::array column_fields{FieldDef{"pivot_x",CK::real},FieldDef{"pivot_y",CK::real},FieldDef{"pivot_z",CK::real},
    FieldDef{"axis_x",CK::real},FieldDef{"axis_y",CK::real},FieldDef{"axis_z",CK::real},FieldDef{"ratio",CK::real},FieldDef{"lock",CK::real}};
template<std::size_t N> inline bool text_same(const char (&a)[N],std::string_view b) noexcept {
    const auto* e=std::find(a,a+N,'\0');return e!=a+N&&std::string_view(a,static_cast<std::size_t>(e-a))==b;
}
template<std::size_t N> inline bool schema_matches(sdk::Context& ctx,Id type,const char* name,const std::array<FieldDef,N>& fields) noexcept {
    sdk::ComponentSchema schema{};
    if(ctx.read_component_schema(type,schema)!=sdk::Result::success||schema.size<sizeof(schema)||schema.version!=1||schema.field_count!=N||!same(schema.type,type)||!text_same(schema.name,name))return false;
    for(std::size_t i=0;i<N;++i){
        const auto& f=schema.fields[i];
        if(f.id!=i+1||f.kind!=fields[i].kind||!text_same(f.name,fields[i].name))return false;
    }
    return true;
}
template<std::size_t N> inline auto fields_by_id(const sdk::ComponentData& data,Id type,const std::array<FieldDef,N>& fields) noexcept
    -> std::optional<std::array<const sdk::ComponentValue*,N>> {
    if(data.size<sizeof(data)||data.version!=1||data.field_count!=N||!same(data.type,type))return std::nullopt;
    std::array<const sdk::ComponentValue*,N> v{};
    for(std::size_t i=0;i<N;++i){
        const auto& f=data.fields[i];
        if(f.id==0||f.id>N||v[f.id-1]!=nullptr||f.kind!=fields[f.id-1].kind)return std::nullopt;
        v[f.id-1]=&f;
        if(f.kind==CK::real&&!std::isfinite(f.real))return std::nullopt;
    }
    return v;
}
inline std::optional<Part> parse_part(Id entity,const sdk::ComponentData& d,const Spec& s) noexcept {
    Part p{};p.entity=entity;
    if(same(d.type,render_type)){
        const auto fields=fields_by_id(d,render_type,render_fields);if(!fields)return std::nullopt;const auto& v=*fields;
        if(v[3]->integer < -1||v[3]->integer>3||v[5]->boolean>1)return std::nullopt;
        p.pivot={v[0]->real,v[1]->real,v[2]->real};p.slot=static_cast<int>(v[3]->integer);p.rest=v[4]->real;
        if(p.slot<0&&v[5]->boolean)return std::nullopt;
        p.kind=p.slot<0?Kind::fixed:(v[5]->boolean?Kind::wheel:Kind::caliper);
    }else if(same(d.type,column_type)){
        const auto fields=fields_by_id(d,column_type,column_fields);if(!fields)return std::nullopt;const auto& v=*fields;
        p.kind=Kind::steering;p.pivot={v[0]->real,v[1]->real,v[2]->real};
        p.steering_axis={v[3]->real,v[4]->real,v[5]->real};p.steering_ratio=v[6]->real;p.steering_lock=v[7]->real;
    }else return std::nullopt;
    return valid_part(p,s)?std::optional<Part>{p}:std::nullopt;
}
inline bool expected_part(const Part& p,const ChildSpec& c) noexcept {
    return same(p.entity,c.entity)&&p.kind==c.expected_kind&&p.slot==c.expected_slot&&
        std::abs(p.rest-c.expected_rest)<=1e-5; // old source observed rest value; live pivot is preserved
}
inline bool same_part(const Part& a,const Part& b) noexcept {
    return same(a.entity,b.entity)&&a.kind==b.kind&&a.pivot.x==b.pivot.x&&a.pivot.y==b.pivot.y&&a.pivot.z==b.pivot.z&&
           a.slot==b.slot&&a.rest==b.rest&&a.steering_axis.x==b.steering_axis.x&&a.steering_axis.y==b.steering_axis.y&&a.steering_axis.z==b.steering_axis.z&&a.steering_ratio==b.steering_ratio&&a.steering_lock==b.steering_lock;
}
inline std::optional<Part> read_part(sdk::Context& ctx,sdk::RelationKey key,Id child,const Spec& spec) noexcept {
    sdk::RelationInfo info{};
    if(ctx.read_relation(key,info)!=sdk::Result::success||info.size<sizeof(info)||info.component_count!=1||
       !same(info.key.subject,key.subject)||!same(info.key.kind,key.kind)||!same(info.key.object,key.object))return std::nullopt;
    sdk::ComponentData render{};
    const auto render_result=ctx.read_relation_component(key,render_type,render);
    if(render_result==sdk::Result::success)return parse_part(child,render,spec);
    if(render_result!=sdk::Result::no_component&&render_result!=sdk::Result::not_found)return std::nullopt;
    sdk::ComponentData column{};
    return ctx.read_relation_component(key,column_type,column)==sdk::Result::success?parse_part(child,column,spec):std::nullopt;
}
inline bool entity(sdk::Context& ctx,Id id,sdk::EntitySnapshot& v) noexcept {
    if(ctx.read_entity(id,v)!=sdk::Result::success||v.size<sizeof(v)||!same(v.id,id)||!(v.flags&1U)||v.fidelity!=2||
       !finite({v.position[0],v.position[1],v.position[2]})||
       !unit({v.rotation[0],v.rotation[1],v.rotation[2],v.rotation[3]}))return false;
    return std::all_of(std::begin(v.scale),std::end(v.scale),[](float a){return std::isfinite(a)&&std::abs(a)>1e-8F;});
}
inline bool original_scale(const Spec& spec,const sdk::EntitySnapshot& e) noexcept {
    return !spec.require_unit_scale||std::all_of(std::begin(e.scale),std::end(e.scale),[](float a){return std::abs(a-1.F)<=1e-5F;});
}
// AuthoredSimulation publishes zero-initialized wheel snapshots before its
// first physics solve. Do not project from that unsolved state. A genuinely
// airborne solved wheel reports its exact full suspension travel.
inline bool initial_unsolved_wheels(const sdk::VehicleSnapshot& v) noexcept {
    return v.size>=sizeof(v)&&std::all_of(std::begin(v.wheels),std::end(v.wheels),[](const auto& w){
        return w.grounded==0&&w.suspension_length==0.;
    });
}
inline bool telemetry(const sdk::VehicleSnapshot& v,const Spec& s) noexcept {
    if(v.size<sizeof(v)||!std::isfinite(v.distance)||v.distance<0||!std::isfinite(v.steering)||std::abs(v.steering)>1||
       !std::isfinite(v.forward_speed))return false;
    for(const auto& w:v.wheels)if(w.grounded>1||!std::isfinite(w.suspension_length)||w.suspension_length<0||
        w.suspension_length>s.suspension_travel+1e-4||
        (!w.grounded&&std::abs(w.suspension_length-s.suspension_travel)>1e-4))return false;
    return true;
}
// V27's grounded, signed roll accumulator. This SDK exposes chassis signed
// forward speed, not individual wheel contact velocities/visual phase: the
// latter cannot be exactly reproduced during slip or turning. The opt-in
// adapter uses observed chassis speed only, never changes simulation.
inline double roll_phase(double previous,bool grounded,double signed_ground_speed,double radius,double dt) noexcept {
    if(!grounded||!std::isfinite(previous)||!std::isfinite(signed_ground_speed)||
       !std::isfinite(radius)||radius<=0||!std::isfinite(dt)||dt<=0)return previous;
    const double advance=signed_ground_speed/radius*dt;
    if(!std::isfinite(advance)||!std::isfinite(previous+advance))return previous;
    return std::remainder(previous+advance,2*pi);
}
// Follower validates the immutable spec once at bind and live telemetry
// once per update. Do not repeat the quadratic identity census per child.
namespace detail {
inline std::optional<sdk::RenderMeshPose> projected_pose_prevalidated(const Spec& s,const Part& p,const ChildSpec& child,
        const sdk::EntitySnapshot& carrier,const sdk::VehicleSnapshot& vehicle,const std::array<double,4>& phase) noexcept {
    if(!valid_part(p,s)||!same(child.entity,p.entity))return std::nullopt;
    auto cq=unit({carrier.rotation[0],carrier.rotation[1],carrier.rotation[2],carrier.rotation[3]});
    auto base=unit(child.base_local_rotation);
    if(!cq||!base||!finite({carrier.position[0],carrier.position[1],carrier.position[2]}))return std::nullopt;
    V3 pivot=p.pivot;Q local=*base;
    const double front_steer=vehicle.steering*s.max_steer;
    if(p.kind==Kind::wheel||p.kind==Kind::caliper){
        const auto& w=vehicle.wheels[static_cast<unsigned>(p.slot)];
        pivot.y+=p.rest-w.suspension_length;
        Q steer=axis_rotation({0,1,0},p.slot<2?front_steer:0.);
        if(!std::isfinite(phase[static_cast<unsigned>(p.slot)]))return std::nullopt;
        Q roll=axis_rotation({1,0,0},p.kind==Kind::wheel?phase[static_cast<unsigned>(p.slot)]:0.);
        local=compose(compose(steer,roll),*base);

    }
    if(p.kind==Kind::steering){
        const double angle=std::clamp(front_steer*p.steering_ratio,-p.steering_lock,p.steering_lock);
        const auto axis=p.steering_axis*(1./norm(p.steering_axis));
        local=compose(axis_rotation(axis,angle),*base);
    }
    auto orientation=unit(compose(*cq,local));if(!orientation)return std::nullopt;
    const auto pos=V3{carrier.position[0],carrier.position[1],carrier.position[2]}+rotate(*cq,pivot);
    if(!finite(pos))return std::nullopt;
    sdk::RenderMeshPose pose{};pose.position[0]=pos.x;pose.position[1]=pos.y;pose.position[2]=pos.z;
    pose.rotation[0]=static_cast<float>(orientation->x);pose.rotation[1]=static_cast<float>(orientation->y);pose.rotation[2]=static_cast<float>(orientation->z);pose.rotation[3]=static_cast<float>(orientation->w);
    return pose;
}
} // namespace detail

// Standalone public projection checks the supplied spec and telemetry. The
// bound follower can safely use the single-part helper after those checks.
inline std::optional<sdk::RenderMeshPose> projected_pose(const Spec& s,const Part& p,const ChildSpec& child,
        const sdk::EntitySnapshot& carrier,const sdk::VehicleSnapshot& vehicle,const std::array<double,4>& phase) noexcept {
    if(!valid_spec(s)||!telemetry(vehicle,s))return std::nullopt;
    return detail::projected_pose_prevalidated(s,p,child,carrier,vehicle,phase);
}
class Follower {
    Spec spec_{};
    std::array<ChildSpec,max_parts> children_{};
    std::array<Part,max_parts> parts_{};
    std::array<sdk::RelationKey,max_parts> keys_{};
    std::uint64_t revision_=0;
    std::array<double,4> phase_{};
    std::size_t count_=0;
    bool ready_=false,reported_=false,projected_reported_=false;
    bool read_graph(sdk::Context& ctx,bool initialize) noexcept {
        sdk::RelationPage page{};
        std::array<bool,max_parts> seen{};
        std::size_t total=0;
        std::uint64_t current_revision=0;
        for(std::size_t pages=0;pages<(max_parts+sdk::relation_page_capacity-1)/sdk::relation_page_capacity;++pages){
            if(ctx.read_relations(spec_.carrier,spec_.direction,relation_kind,page)!=sdk::Result::success||
               page.size<sizeof(page)||page.count>sdk::relation_page_capacity||page.has_more>1||page.cursor_valid>1||
               (page.has_more&&(!page.cursor_valid||page.count==0))||total+page.count>count_)return false;
            if(pages==0){if(!page.revision)return false;current_revision=page.revision;}
            else if(current_revision!=page.revision)return false;
            for(std::size_t j=0;j<page.count;++j){
                const auto key=page.entries[j];
                if(!same(key.kind,relation_kind))return false;
                const auto owner=key.subject;const auto child=key.object;
                if(!same(owner,spec_.carrier))return false;
                std::size_t i=0;while(i<count_&&!same(children_[i].entity,child))++i;
                if(i==count_||seen[i])return false;
                seen[i]=true;
                if(initialize||revision_!=current_revision){
                    // A render child is exclusive to its one canonical vehicle.
                    sdk::RelationPage owners{};
                    if(ctx.read_relations(child,sdk::RelationDirection::incoming,relation_kind,owners)!=sdk::Result::success||
                       owners.size<sizeof(owners)||owners.count!=1||owners.has_more||owners.revision!=current_revision||
                       !same(owners.entries[0].subject,owner)||!same(owners.entries[0].object,child)||!same(owners.entries[0].kind,relation_kind))return false;
                    auto value=read_part(ctx,key,child,spec_);if(!value||!expected_part(*value,children_[i]))return false;
                    if(initialize){parts_[i]=*value;keys_[i]=key;}
                    else if(!same_part(parts_[i],*value)||!same(keys_[i].subject,key.subject)||!same(keys_[i].object,key.object))return false;
                }
            }
            total+=page.count;
            if(!page.has_more){
                if(total!=count_)return false;
                revision_=current_revision;return true;
            }
            if(!same(page.after.subject,page.entries[page.count-1].subject)||!same(page.after.kind,page.entries[page.count-1].kind)||!same(page.after.object,page.entries[page.count-1].object))return false;
        }
        return false;
    }
    void warn(sdk::Context& ctx) noexcept {
        if(!reported_){ctx.log(sdk::LogLevel::warning,"VICE: optional authored vehicle visual-follow unavailable; unchanged physics.");reported_=true;}
    }
public:
    Follower()=default;
    Follower(const Follower&)=delete; Follower& operator=(const Follower&)=delete;
    Follower(Follower&&)=delete; Follower& operator=(Follower&&)=delete;
    bool ready()const noexcept{return ready_;}
    void reset() noexcept {ready_=false;reported_=false;projected_reported_=false;count_=0;revision_=0;phase_={};spec_={};}
    bool bind(sdk::Context& ctx,const Spec& spec) noexcept {
        reset();
        if(!valid_spec(spec)){warn(ctx);return false;}
        std::copy(spec.children.begin(),spec.children.end(),children_.begin());
        count_=spec.children.size();spec_=spec;spec_.children={children_.data(),count_};
        sdk::EntitySnapshot carrier{};
        if(!entity(ctx,spec_.carrier,carrier)||!(carrier.flags&2U)||carrier.motion!=sdk::Motion::dynamic_body||
           !schema_matches(ctx,render_type,"Vehicle render part",render_fields)||
           (std::any_of(spec_.children.begin(),spec_.children.end(),[](const auto& c){return c.expected_kind==Kind::steering;})&&!schema_matches(ctx,column_type,"Steering column",column_fields))||!read_graph(ctx,true)){
            warn(ctx);return false;
        }
        std::array<unsigned,4> wheels{},calipers{};
        for(std::size_t i=0;i<count_;++i){
            const auto& p=parts_[i];sdk::EntitySnapshot child{};
            if(!entity(ctx,p.entity,child)||child.flags!=1U||child.region!=carrier.region||!original_scale(spec_,child)){warn(ctx);return false;}
            if(p.kind==Kind::wheel)++wheels[p.slot];else if(p.kind==Kind::caliper)++calipers[p.slot];
        }
        if(std::any_of(wheels.begin(),wheels.end(),[](auto n){return n==0;})||
           std::any_of(calipers.begin(),calipers.end(),[](auto n){return n==0;})){
            warn(ctx);return false;
        }
        ready_=true;
        ctx.log(sdk::LogLevel::info,"VICE: authored vehicle visual roles bound; waiting for solved wheel telemetry.");
        return true;
    }
    bool update(sdk::Context& ctx,double delta) noexcept {
        if(!ready_)return false;
        if(!std::isfinite(delta)||std::abs(delta-1./120.)>1e-6){warn(ctx);return false;}
        sdk::EntitySnapshot carrier{};sdk::VehicleSnapshot v{};
        if(!entity(ctx,spec_.carrier,carrier)||!(carrier.flags&2U)||carrier.motion!=sdk::Motion::dynamic_body||
           ctx.read_vehicle(spec_.carrier,v)!=sdk::Result::success){warn(ctx);return false;}
        if(initial_unsolved_wheels(v))return false;
        if(!telemetry(v,spec_)||!read_graph(ctx,false)){warn(ctx);return false;}
        auto next_phase=phase_;
        for(std::size_t i=0;i<next_phase.size();++i)
            next_phase[i]=roll_phase(next_phase[i],v.wheels[i].grounded!=0,v.forward_speed,spec_.wheel_radius,delta);
        std::array<sdk::RenderMeshPose,max_parts> proposed{},previous{};
        for(std::size_t i=0;i<count_;++i){
            sdk::EntitySnapshot child{};
            if(!entity(ctx,children_[i].entity,child)||child.flags!=1U||child.region!=carrier.region||!original_scale(spec_,child)){warn(ctx);return false;}
            auto pose=detail::projected_pose_prevalidated(spec_,parts_[i],children_[i],carrier,v,next_phase);if(!pose){warn(ctx);return false;}
            proposed[i]=*pose;
            std::copy(std::begin(child.position),std::end(child.position),std::begin(previous[i].position));
            std::copy(std::begin(child.rotation),std::end(child.rotation),std::begin(previous[i].rotation));
        }
        // Host setter itself denies collision geometry and physics-bearing
        // entities. Stage all proposed values first, then apply. Attempt
        // restoring prior visual poses, including the rejected setter's
        // attempted index, if a later setter unexpectedly fails. Host does
        // not expose a multi-entity transaction: rollback is best effort.
        for(std::size_t i=0;i<count_;++i){
            if(ctx.set_render_mesh_pose(children_[i].entity,proposed[i])!=sdk::Result::success){
                bool restored=true;
                for(std::size_t j=i+1;j>0;--j)
                    if(ctx.set_render_mesh_pose(children_[j-1].entity,previous[j-1])!=sdk::Result::success)restored=false;
                if(!restored)ctx.log(sdk::LogLevel::error,"VICE: visual-follow rollback incomplete; disabled; physics unchanged.");
                ready_=false;warn(ctx);return false;
            }
        }
        phase_=next_phase;
        if(!projected_reported_){
            ctx.log(sdk::LogLevel::info,"VICE: solved vehicle visual-follow projection active; wheel roll uses observed signed chassis speed.");
            projected_reported_=true;
        }
        return true;
    }
};
} // namespace vice::runtime::module::gameplay::vehicle_visuals
