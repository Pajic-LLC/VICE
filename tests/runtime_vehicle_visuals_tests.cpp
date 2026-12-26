#include <vice/runtime/vehicle_visuals.hpp>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <vector>
namespace vf=vice::runtime::module::gameplay::vehicle_visuals;
namespace sdk=vf::sdk;
using Id=vf::Id;using Result=sdk::Result;
void require(bool v,const char* reason){if(!v){std::cerr<<reason<<'\n';std::exit(1);}}
Id id(unsigned n){Id r{};r.bytes[14]=static_cast<std::uint8_t>(n>>8);r.bytes[15]=static_cast<std::uint8_t>(n);return r;}
struct Mock {
    std::vector<vf::ChildSpec> children;
    std::vector<sdk::EntitySnapshot> entities;
    std::vector<sdk::ComponentData> payloads;
    vf::Spec spec; sdk::EntitySnapshot carrier{};
    sdk::VehicleSnapshot motion{}; sdk::HostApi api{};
    unsigned revision=1,pages=0,writes=0;
    int fail=-1;bool corrupt_second=false,change_revision=false,extra_owner=false;
    explicit Mock(unsigned count) {
        spec.carrier=id(999);spec.wheel_radius=.32;spec.max_steer=.5;spec.suspension_travel=.5;
        spec.reviewed_original_catalog=true;spec.direction=sdk::RelationDirection::outgoing;
        carrier.id=spec.carrier;carrier.flags=3;carrier.fidelity=2;carrier.region=4;carrier.motion=sdk::Motion::dynamic_body;
        carrier.position[0]=1;carrier.position[1]=2;carrier.position[2]=3;
        const auto q=vf::axis_rotation({0,1,0},vf::pi/2);carrier.rotation[1]=q.y;carrier.rotation[3]=q.w;
        for(unsigned i=0;i<count;++i){
            vf::ChildSpec c{};c.entity=id(i+1);
            c.expected_kind=i<4?vf::Kind::wheel:i<8?vf::Kind::caliper:i==8?vf::Kind::steering:vf::Kind::fixed;
            if(i<8){c.expected_slot=i%4;c.expected_rest=.3;}
            children.push_back(c);
            sdk::EntitySnapshot e{};e.id=c.entity;e.flags=1;e.fidelity=2;e.region=4;e.position[0]=100+i;entities.push_back(e);
            sdk::ComponentData p{};p.type=c.expected_kind==vf::Kind::steering?vf::column_type:vf::render_type;p.version=1;p.field_count=c.expected_kind==vf::Kind::steering?8:6;
            for(unsigned j=0;j<p.field_count;++j){p.fields[j].id=j+1;p.fields[j].kind=c.expected_kind==vf::Kind::steering?vf::column_fields[j].kind:vf::render_fields[j].kind;}
            p.fields[0].real=.2;p.fields[1].real=.1;p.fields[2].real=.3;
            if(c.expected_kind==vf::Kind::steering){p.fields[3].real=0;p.fields[4].real=0;p.fields[5].real=1;p.fields[6].real=-14;p.fields[7].real=7;}
            else {p.fields[3].integer=c.expected_slot;p.fields[4].real=c.expected_rest;p.fields[5].boolean=c.expected_kind==vf::Kind::wheel;}
            payloads.push_back(p);
        }
        spec.children=children;
        for(auto& w:motion.wheels){w.grounded=1;w.suspension_length=.2;}
        motion.forward_speed=3.2;motion.steering=.5;motion.distance=30;
        api.context=this;
        api.read_entity=[](void* v,Id t,sdk::EntitySnapshot* out)noexcept{auto& m=*static_cast<Mock*>(v);if(vf::same(t,m.spec.carrier)){*out=m.carrier;return Result::success;}int j=m.index(t);if(j<0)return Result::not_found;*out=m.entities[j];return Result::success;};
        api.read_vehicle=[](void*v,Id t,sdk::VehicleSnapshot*out)noexcept{auto&m=*static_cast<Mock*>(v);if(!vf::same(t,m.spec.carrier))return Result::not_found;*out=m.motion;return Result::success;};
        api.read_component_schema=[](void*,Id t,sdk::ComponentSchema*out)noexcept{bool column=vf::same(t,vf::column_type);if(!column&&!vf::same(t,vf::render_type))return Result::not_found;*out={};out->type=t;out->version=1;out->field_count=column?8:6;std::strcpy(out->name,column?"Steering column":"Vehicle render part");for(unsigned i=0;i<out->field_count;++i){const auto f=column?vf::column_fields[i]:vf::render_fields[i];out->fields[i].id=i+1;out->fields[i].kind=f.kind;std::strcpy(out->fields[i].name,f.name);}return Result::success;};
        api.read_relations=[](void*v,Id root,sdk::RelationDirection dir,Id kind,sdk::RelationPage*out)noexcept{auto&m=*static_cast<Mock*>(v);if(!vf::same(kind,vf::relation_kind))return Result::invalid_argument;
          if(dir==sdk::RelationDirection::incoming){const int j=m.index(root);if(j<0)return Result::not_found;*out={};out->revision=m.revision;out->count=(m.extra_owner&&j==70)?2:1;out->entries[0]={m.spec.carrier,kind,root};if(out->count==2)out->entries[1]={id(980),kind,root};return Result::success;}
          ++m.pages;if(!vf::same(root,m.spec.carrier)||dir!=sdk::RelationDirection::outgoing)return Result::invalid_argument;
          unsigned start=0;if(out->cursor_valid){const int j=m.index(out->after.object);if(j<0||out->revision!=m.revision)return Result::reset_required;start=static_cast<unsigned>(j)+1;}
          *out={};out->revision=m.revision+(start&&m.change_revision?1:0);out->count=std::min<unsigned>(sdk::relation_page_capacity,static_cast<unsigned>(m.children.size())-start);
          for(unsigned j=0;j<out->count;++j){const unsigned k=(start&&j==0&&m.corrupt_second)?0:start+j;out->entries[j]={root,kind,m.children[k].entity};}
          out->has_more=start+out->count<m.children.size();out->cursor_valid=out->has_more;if(out->has_more)out->after=out->entries[out->count-1];return Result::success;};
        api.read_relation=[](void*v,sdk::RelationKey k,sdk::RelationInfo*out)noexcept{auto&m=*static_cast<Mock*>(v);if(m.index(k.object)<0||!vf::same(k.subject,m.spec.carrier)||!vf::same(k.kind,vf::relation_kind))return Result::not_found;*out={};out->key=k;out->revision=m.revision;out->component_count=1;return Result::success;};
        api.read_relation_component=[](void*v,sdk::RelationKey k,Id t,sdk::ComponentData*out)noexcept{auto&m=*static_cast<Mock*>(v);int i=m.index(k.object);if(i<0||!vf::same(t,m.payloads[i].type))return Result::no_component;*out=m.payloads[i];return Result::success;};
        api.set_render_mesh_pose=[](void*v,Id t,const sdk::RenderMeshPose*out)noexcept{auto&m=*static_cast<Mock*>(v);int i=m.index(t);if(i<0||m.entities[i].flags!=1)return Result::invalid_argument;++m.writes;if(m.fail==i){m.fail=-1;return Result::blocked;}std::copy_n(out->position,3,m.entities[i].position);std::copy_n(out->rotation,4,m.entities[i].rotation);return Result::success;};
    }
    int index(Id x)const noexcept{for(unsigned i=0;i<children.size();++i)if(vf::same(x,children[i].entity))return static_cast<int>(i);return -1;}
};
bool near(double a,double b){return std::abs(a-b)<1e-5;}
vf::Q rotation(const sdk::EntitySnapshot& e){return {e.rotation[0],e.rotation[1],e.rotation[2],e.rotation[3]};}
int main(){
    constexpr double dt=1./120;
    for(unsigned count: {14U,88U,102U,256U}){
        Mock m(count);sdk::Context ctx(&m.api);vf::Follower f;
        require(f.bind(ctx,m.spec),"all pages admitted");require(m.pages==(count+63)/64,"bounded exact pages");
        require(f.update(ctx,dt)&&m.writes==count,"all children and steering updated once");
        require(m.pages==2*((count+63)/64),"updates read full pagination");
        const auto base=vf::axis_rotation({0,1,0},vf::pi/2);
        require(vf::same_rotation(rotation(m.entities[0]),vf::compose(vf::compose(base,vf::axis_rotation({0,1,0},.25)),vf::axis_rotation({1,0,0},.08333333333))),"front wheel actual signed roll");
        require(vf::same_rotation(rotation(m.entities[4]),vf::compose(base,vf::axis_rotation({0,1,0},.25))),"front caliper steer only");
        require(vf::same_rotation(rotation(m.entities[8]),vf::compose(base,vf::axis_rotation({0,0,1},-3.5))),"signed authored cabin steering");
        require(near(m.entities.back().position[0],1.3)&&near(m.entities.back().position[1],2.1)&&near(m.entities.back().position[2],2.8),"fixed parts follow carrier");
        // A relation revision changed after the first update; a mutation must
        // fail closed before writing any child.
        unsigned w=m.writes;++m.revision;m.payloads.back().fields[0].real+=1;
        require(!f.update(ctx,dt)&&m.writes==w,"changed role payload blocks all projection");
    }
    {Mock m(102);sdk::Context ctx(&m.api);vf::Follower f;m.corrupt_second=true;require(!f.bind(ctx,m.spec)&&m.writes==0,"duplicated page child denied");}
    {Mock m(102);sdk::Context ctx(&m.api);vf::Follower f;m.change_revision=true;require(!f.bind(ctx,m.spec)&&m.writes==0,"stale page revision denied");}
    {Mock m(102);sdk::Context ctx(&m.api);vf::Follower f;require(f.bind(ctx,m.spec),"valid large graph");m.motion={};require(!f.update(ctx,dt)&&m.writes==0,"unsolved wheels skip");}
    {Mock m(102);sdk::Context ctx(&m.api);vf::Follower f;require(f.bind(ctx,m.spec),"large graph rollback bind");m.fail=70;require(!f.update(ctx,dt)&&!f.ready(),"mid-page setter failure disables");for(unsigned j=0;j<m.entities.size();++j)require(near(m.entities[j].position[0],100+j),"all original poses retained after best effort rollback");}
    {Mock m(102);sdk::Context ctx(&m.api);vf::Follower f;m.entities[70].flags=3;require(!f.bind(ctx,m.spec)&&m.writes==0,"physics-bearing child never admitted");}
    {Mock m(102);sdk::Context ctx(&m.api);vf::Follower f;m.extra_owner=true;require(!f.bind(ctx,m.spec)&&m.writes==0,"child with multiple owners refused");}
    {Mock m(257);sdk::Context ctx(&m.api);vf::Follower f;require(!f.bind(ctx,m.spec)&&m.writes==0,"bound exceeded fails closed");}
    std::cout<<"PASS neutral typed multi-page vehicle visual follower (14/88/102/256), authored steering, multi-page mutation, stale/duplicate denial and rollback\n";
}
