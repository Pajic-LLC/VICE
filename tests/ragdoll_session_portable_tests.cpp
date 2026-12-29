#include "active_balance_fixture.hpp"
#include <unordered_map>
#include <unordered_set>
#include <string_view>
using namespace fixture;
#define CHECK(x) check((x),#x)
struct Backend {
    simulation::Fidelity level=simulation::Fidelity::full;
    std::unordered_set<std::uint64_t> shapes;
    std::unordered_map<std::uint64_t,BodyState> bodies;
    std::unordered_map<std::uint64_t,ConstraintState> joints;
    std::optional<CharacterState> character=CharacterState{};
    std::string_view fail{};unsigned writes=0,skip_fail=0;
    bool obstacle=false,stand_obstacle=false,support=true,peer_called=false;
    bool consume(std::string_view op){++writes;if(fail==op){if(skip_fail){--skip_fail;return false;}fail={};return true;}return false;}
    auto fidelity()const{return level;}
    auto character_state(CharacterId id)const{return id.value==1?character:std::optional<CharacterState>{};}
    std::optional<BodyState> body_state(simulation::ParticipantId id)const{
        auto i=bodies.find(id.value);return i==bodies.end()?std::nullopt:std::optional{i->second};
    }
    std::optional<ConstraintState> constraint_state(ConstraintId id)const{
        auto i=joints.find(id.value);return i==joints.end()?std::nullopt:std::optional{i->second};
    }
    bool register_shape(ShapeId id,const ShapeDesc&){return !consume("shape")&&shapes.insert(id.value).second;}
    bool unregister_shape(ShapeId id){return !consume("unshape")&&shapes.erase(id.value)==1;}
    bool create_body(const BodyDesc& d){
        if(consume("body")||!shapes.contains(d.shape.value))return false;
        BodyState state{};state.position=d.position;state.orientation=d.orientation;state.linear_velocity=d.linear_velocity;
        state.motion_quality=d.motion_quality;
        return bodies.emplace(d.participant.value,state).second;
    }
    bool destroy_body(simulation::ParticipantId id){return !consume("unbody")&&bodies.erase(id.value)==1;}
    bool create_constraint(const SwingTwistConstraintDesc& d){
        CHECK(d.motor.swing_mode==ConstraintMotorMode::off&&d.motor.twist_mode==ConstraintMotorMode::off&&!d.collide_connected);
        if(consume("joint")||!bodies.contains(d.first.value)||!bodies.contains(d.second.value))return false;
        ConstraintState s{};s.type=ConstraintType::swing_twist;s.first=d.first;s.second=d.second;s.enabled=true;
        return joints.emplace(d.id.value,s).second;
    }
    bool destroy_constraint(ConstraintId id){return !consume("unjoint")&&joints.erase(id.value)==1;}
    bool destroy_character(CharacterId id){if(consume("unchar")||id.value!=1||!character)return false;character.reset();return true;}
    bool create_character(const CharacterDesc& c){if(consume("char")||character||c.id.value!=1)return false;character=CharacterState{};character->position=c.position;return true;}
    bool set_character_position(CharacterId id,math::Vec3 p){if(consume("refresh")||id.value!=1||!character)return false;character->position=p;return true;}
    std::vector<QueryHit> overlap_shape(const ShapePose& p,const QueryFilter& f){
        CHECK(shapes.contains(p.shape.value)&&!f.include_triggers);
        if(p.shape.value==203){
            CHECK(f.excluded_participants.size()==2);
            if(stand_obstacle){QueryHit h{};h.participant={999};h.penetration_depth=.2F;return {h};}
        }else if(obstacle){QueryHit h{};h.participant={999};h.penetration_depth=.2F;return {h};}
        return {};
    }
    std::optional<QueryHit> raycast(const RaycastDesc&,const QueryFilter& f){
        CHECK(f.excluded_participants.size()==2&&!f.include_triggers);
        if(!support)return std::nullopt;
        QueryHit h{};h.participant={55};h.normal={0,1,0};return h;
    }
    void still(){for(auto& [k,b]:bodies){(void)k;b.linear_velocity={};b.angular_velocity={};}}
};
void lifecycle(){
    Backend d;auto p=profile();auto c=capsule();auto b=poses();d.character->velocity={.3F,0,0};
    rd::Session s(d);CHECK(s.begin(p,c,b,1,initial_clear,true)==rd::Result::applied);
    CHECK(!d.character&&s.capsule_suspended()&&d.shapes.size()==3&&d.bodies.size()==2&&d.joints.size()==1);
    CHECK(d.bodies.at(101).linear_velocity.x==.3F&&d.bodies.at(102).motion_quality==MotionQuality::continuous);
    CHECK(s.begin(p,c,b,2,initial_clear,true)==rd::Result::busy);
    auto snap=s.snapshot();CHECK(snap&&snap->count==2&&snap->activation==1&&snap->joints[0].node==0&&snap->joints[1].node==1);
    CHECK(std::abs(snap->joints[0].domain_pose.position.x+.05F)<.001F);
    CHECK(s.recover({0,0,0},nobody,true)==rd::Result::not_settled);
    d.still();for(unsigned i=1;i<=12;++i)CHECK(s.post_step(i)==rd::Result::applied);
    CHECK(s.post_step(12)==rd::Result::invalid&&s.snapshot()->quiet_ticks==12);
    CHECK(s.recover({9,0,0},nobody,true)==rd::Result::invalid);
    d.support=false;CHECK(s.recover({0,0,0},nobody,true)==rd::Result::no_support);d.support=true;
    d.stand_obstacle=true;CHECK(s.recover({0,0,0},nobody,true)==rd::Result::collision);d.stand_obstacle=false;
    CHECK(s.recover({0,0,0},[](math::Vec3,float,float){return false;},true)==rd::Result::peer_blocked);
    d.fail="char";CHECK(s.recover({0,0,0},nobody,true)==rd::Result::backend_rejected&&s.capsule_suspended());
    CHECK(s.recover({0,0,0},nobody,true)==rd::Result::applied);
    CHECK(d.character&&d.bodies.empty()&&d.shapes.empty()&&d.joints.empty()&&s.mode()==rd::Mode::idle&&!s.capsule_suspended());
    CHECK(s.begin(p,c,b,1,initial_clear,true)==rd::Result::invalid); // replayed activation
    CHECK(s.begin(p,c,b,2,initial_clear,true)==rd::Result::applied);
    CHECK(s.discard_for_domain_unload()==rd::Result::applied&&d.shapes.empty()&&d.bodies.empty()&&d.joints.empty()&&!d.character);
}
void rollback(){
    for(auto stage:{"shape","body","joint","unchar"}){
        Backend d;d.fail=stage;d.shapes.insert(500);d.bodies.emplace(501,BodyState{});
        rd::Session s(d);
        CHECK(s.begin(profile(),capsule(),poses(),1,initial_clear,true)==rd::Result::backend_rejected);
        CHECK(d.character&&d.shapes.size()==1&&d.shapes.contains(500)&&d.bodies.size()==1&&d.bodies.contains(501)&&d.joints.empty()&&s.mode()==rd::Mode::idle);
    }
    for(auto second:{"shape","body"}){
        for(unsigned skip=1;skip<=(std::string_view(second)=="shape"?2U:1U);++skip){
            Backend d;d.fail=second;d.skip_fail=skip;rd::Session s(d);
            CHECK(s.begin(profile(),capsule(),poses(),1,initial_clear,true)==rd::Result::backend_rejected);
            CHECK(d.character&&d.shapes.empty()&&d.bodies.empty()&&d.joints.empty()&&s.mode()==rd::Mode::idle);
        }
    }
    Backend d;d.obstacle=true;rd::Session s(d);CHECK(s.begin(profile(),capsule(),poses(),1,initial_clear,true)==rd::Result::collision);
    CHECK(d.character&&d.shapes.empty()&&d.bodies.empty()&&d.joints.empty());
}
void malformed(){
    Backend d;rd::Session s(d);auto p=profile();auto b=poses();auto c=capsule();
    CHECK(s.begin(p,c,b,1,initial_clear,false)==rd::Result::invalid&&d.writes==0);
    auto bad=p;bad.parts[1].node=0;CHECK(s.begin(bad,c,b,1,initial_clear,true)==rd::Result::invalid);
    bad=p;bad.parts[1].authored_shape={};CHECK(s.begin(bad,c,b,1,initial_clear,true)==rd::Result::invalid);
    bad=p;bad.parts[1].shape=bad.parts[0].shape;CHECK(s.begin(bad,c,b,1,initial_clear,true)==rd::Result::invalid);
    bad=p;bad.parts[1].body=bad.parts[0].body;CHECK(s.begin(bad,c,b,1,initial_clear,true)==rd::Result::invalid);
    bad=p;bad.links[0].parent=1;CHECK(s.begin(bad,c,b,1,initial_clear,true)==rd::Result::invalid);
    bad=p;bad.parts[0].body_to_node.orientation={0,0,0,0};CHECK(s.begin(bad,c,b,1,initial_clear,true)==rd::Result::invalid);
    bad=p;bad.links[0].local_frames[0].axis={1,1,0};CHECK(s.begin(bad,c,b,1,initial_clear,true)==rd::Result::invalid);
    auto moved=b;moved[1].position.x+=1;CHECK(s.begin(p,c,moved,1,initial_clear,true)==rd::Result::invalid);
    CHECK(d.writes==0&&d.character);
    CHECK(s.begin(p,c,b,1,[](auto,auto){return false;},true)==rd::Result::peer_blocked&&d.writes==0);
}
void uncertain_and_recovery_fault(){
    Backend d;rd::Session s(d);CHECK(s.begin(profile(),capsule(),poses(),1,initial_clear,true)==rd::Result::applied);
    d.still();for(unsigned i=1;i<=12;++i)CHECK(s.post_step(i)==rd::Result::applied);
    CHECK(s.post_step(14)==rd::Result::unavailable&&s.snapshot()->quiet_ticks==0);
    d.level=simulation::Fidelity::reduced;CHECK(s.post_step(15)==rd::Result::unavailable);
    CHECK(s.recover({0,0,0},nobody,true)==rd::Result::unavailable);d.level=simulation::Fidelity::full;
    CHECK(s.post_step(16)==rd::Result::unavailable);
    for(unsigned i=17;i<=28;++i)CHECK(s.post_step(i)==rd::Result::applied);
    CHECK(s.snapshot()->quiet_ticks==12);
    auto prior=d.bodies.at(101).orientation;d.bodies.at(101).orientation={0,0,0,0};
    CHECK(!s.snapshot());d.bodies.at(101).orientation=prior;
    // Solver stillness cannot be reused if a body has subsequently moved.
    d.bodies.at(101).linear_velocity={2,0,0};CHECK(s.recover({0,0,0},nobody,true)==rd::Result::not_settled);
    d.still();for(unsigned i=29;i<=40;++i)CHECK(s.post_step(i)==rd::Result::applied);
    d.fail="unjoint";CHECK(s.recover({0,0,0},nobody,true)==rd::Result::quarantined);
    CHECK(!d.character&&s.mode()==rd::Mode::quarantined&&s.capsule_suspended()&&!s.snapshot());
    CHECK(s.discard_for_domain_unload()==rd::Result::applied&&d.shapes.empty()&&d.bodies.empty()&&d.joints.empty());
}
void refresh_failure(){
    Backend d;rd::Session s(d);CHECK(s.begin(profile(),capsule(),poses(),1,initial_clear,true)==rd::Result::applied);
    d.still();for(unsigned i=1;i<=12;++i)CHECK(s.post_step(i)==rd::Result::applied);
    d.fail="refresh";CHECK(s.recover({0,0,0},nobody,true)==rd::Result::unavailable);
    CHECK(d.character&&d.shapes.empty()&&d.bodies.empty()&&d.joints.empty()&&!s.capsule_suspended()&&s.mode()==rd::Mode::idle);
}
struct MotorFaultBackend : Backend {
    bool set_swing_twist_motor(ConstraintId id,const SwingTwistMotorDesc& m){
        if(consume("motor"))return false;
        auto it=joints.find(id.value);if(it==joints.end())return false;
        it->second.motor_mode=m.swing_mode;it->second.twist_motor_mode=m.twist_mode;return true;
    }
    std::vector<QueryHit> body_contacts(simulation::ParticipantId,float,const QueryFilter& f) const {
        CHECK(!f.include_dynamic&&!f.include_triggers);if(!support)return {};
        QueryHit h{};h.participant={55};h.normal={0,1,0};return {h};
    }
};
void active_faults(){
    auto p=profile();p.active_balance=control();
    {Backend d;rd::Session s(d);CHECK(s.begin(p,capsule(),poses(),1,initial_clear,true)==rd::Result::unavailable);
     CHECK(!d.writes&&d.character&&d.shapes.empty());}
    {MotorFaultBackend d;rd::Session s(d);auto unsupported=p;unsupported.active_balance->clipped_support=true;
     CHECK(s.begin(unsupported,capsule(),poses(),1,initial_clear,true)==rd::Result::unavailable);
     CHECK(!d.writes&&d.character&&d.shapes.empty());}
    for(unsigned fault=0;fault<4;++fault){
        MotorFaultBackend d;rd::Session s(d);CHECK(s.begin(p,capsule(),poses(),1,initial_clear,true)==rd::Result::applied);
        for(auto& [id,body]:d.bodies){(void)id;body.mass=1;}
        if(fault==0){d.fail="motor";CHECK(s.post_step(1)==rd::Result::quarantined);}
        else {
            CHECK(s.post_step(1)==rd::Result::applied);
            if(fault==1){CHECK(s.post_step(3)==rd::Result::quarantined);} // missing completed tick
            if(fault==2){d.level=simulation::Fidelity::reduced;CHECK(s.post_step(2)==rd::Result::quarantined);}
            if(fault==3){d.joints.at(301).motor_mode=ConstraintMotorMode::off;CHECK(s.post_step(2)==rd::Result::quarantined);}
        }
        CHECK(!s.snapshot()&&!d.character&&s.capsule_suspended()&&s.mode()==rd::Mode::quarantined);
        CHECK(s.recover({0,0,0},nobody,true)!=rd::Result::applied);
        CHECK(s.discard_for_domain_unload()==rd::Result::applied&&d.bodies.empty()&&d.shapes.empty());
    }
}
int main(){active_faults();lifecycle();rollback();malformed();uncertain_and_recovery_fault();refresh_failure();
    std::cout<<"5 deterministic domain lifecycle/rollback groups PASS (portable backend only)\n";
}
