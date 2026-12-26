#include "ragdoll_session_fixture.hpp"
using namespace fixture;
#define CHECK(x) check((x),#x)
struct Sink final : simulation::InteractionEmitter {
    bool emit(std::optional<simulation::DomainId>,std::string,std::vector<std::byte>) override{return true;}
};
int main(){
    auto d=Domain::create({901},"authored.articulated.preview",DomainConfig{.worker_threads=1});
    CHECK(static_cast<bool>(d));
    BoxBodyDesc floor{};floor.participant={55};floor.motion=MotionType::static_body;
    floor.position={0,-.30F,0};floor.half_extents={4,.30F,4};
    CHECK(d->create_box(floor));const auto c=capsule();CHECK(d->create_character(c));
    CHECK(d->set_character_position(c.id,c.position));
    auto p=profile();p.quiet_ticks=24;
    rd::DomainSession session(*d);
    CHECK(session.begin(p,c,poses(),1,initial_clear,true)==rd::Result::applied);
    CHECK(d->body_count()==3&&d->constraint_count()==1&&d->character_count()==0&&d->shape_count()==3);
    CHECK(session.snapshot().has_value());
    const float initial_y=session.snapshot()->joints[0].domain_pose.position.y;
    Sink sink;bool moved=false,settled=false;
    for(std::uint64_t i=1;i<=720;++i){
        d->step({i,1./120.,{}},sink);
        CHECK(session.post_step(i)==rd::Result::applied);
        const auto state=session.snapshot();CHECK(state.has_value()&&state->count==2);
        CHECK(d->constraint_state(p.links[0].id).has_value());
        moved=moved||std::abs(state->joints[0].domain_pose.position.y-initial_y)>.12F;
        if(state->quiet_ticks>=p.quiet_ticks){settled=true;break;}
    }
    CHECK(moved&&settled);
    const auto root=d->body_state(p.parts[0].body);CHECK(root.has_value());
    CHECK(session.recover({root->position.x,0,root->position.z},nobody,true)==rd::Result::applied);
    CHECK(d->body_count()==1&&d->constraint_count()==0&&d->character_count()==1&&d->shape_count()==0);
    CHECK(d->character_state(c.id).has_value()&&d->body_state(floor.participant).has_value());
    std::cout<<"Jolt actual two-link solver motion and capsule return PASS (neutral synthetic fixture)\n";
}
