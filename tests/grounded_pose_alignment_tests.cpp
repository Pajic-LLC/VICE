#include "active_balance_fixture.hpp"
#include <algorithm>
#include <iostream>
using namespace fixture;
#define CK(x) check((x),#x)
struct Sink final:simulation::InteractionEmitter {bool emit(std::optional<simulation::DomainId>,std::string,std::vector<std::byte>)override{return true;}};
void trial(unsigned mode){
    auto d=Domain::create({960},"neutral.grounded-align",DomainConfig{.worker_threads=1});CK(bool(d));
    BoxBodyDesc floor{};floor.participant={71};floor.motion=MotionType::static_body;floor.position={0,-.3F,0};floor.half_extents={4,.3F,4};CK(d->create_box(floor));
    auto p=profile();p.links[0].twist_min=-.65F;p.links[0].twist_max=.65F;p.quiet_ticks=18;p.parts[0].authored_shape=BoxShapeDesc{{.34F,.2F,.30F}};p.active_balance=control();
    auto& motor=p.active_balance->links[0];motor.physical_spring=AngularDriveSpring{800.F,16.F};motor.neutral={};motor.brace={};motor.forward_response={};motor.side_response={};
    const auto c=capsule();CK(d->create_character(c));CK(d->set_character_position(c.id,c.position));rd::DomainSession sess{*d};
    std::array<rd::Pose,2> rest{{{{0,.201F,0},{}},{{0,.641F,0},{}}}};CK(sess.begin(p,c,rest,88,initial_clear,true)==rd::Result::applied);
    Sink sink;std::uint64_t begun=0;float max_impulse=0,first_error=0,min_error=10;rd::AlignPolicy policy;policy.max_ticks=280;policy.confirmation_ticks=10;policy.torque_fraction=.8F;policy.max_target_radians_per_tick=.032F;
    for(unsigned i=1;i<=900;++i){
        if(i==35)CK(d->destroy_body(floor.participant));
        if(i==70){floor.position.y=-1.3F;CK(d->create_box(floor));}
        if(mode==2 && begun && i==begun+9)CK(d->destroy_body(floor.participant));
        d->step({i,1./120.,{}},sink);CK(sess.post_step(i)==rd::Result::applied);
        const auto snap=sess.snapshot();CK(snap && d->body_count()>=2 && !d->character_state(c.id));
        if(!begun && i>80 && sess.balance_phase()==rd::BalancePhase::return_ready){
            std::array<rd::JointPose,2> target{snap->joints[0],snap->joints[1]};auto base=d->body_state(p.parts[0].body);auto tip=d->body_state(p.parts[1].body);CK(base&&tip);
            const auto& l=p.links[0];auto pin=rd::detail::compose({base->position,base->orientation},{l.local_frames[0].anchor,{}}).position;
            const float theta=mode==1?0:.36F;math::Quat turn{0,0,std::sin(theta/2),std::cos(theta/2)};
            auto& n=target[1].domain_pose;n.position=rd::detail::add(pin,rd::detail::rotate(turn,n.position-pin));n.orientation=rd::detail::multiply(turn,n.orientation);
            if(mode==1)for(auto& x:target)x.domain_pose.position.x+=.40F; // unreachable common displacement, never a root mover
            auto invalid=target;invalid[1].node=99;CK(sess.start_alignment(invalid,policy,88,true)==rd::Result::invalid);
            CK(sess.start_alignment(target,policy,87,true)==rd::Result::invalid);
            CK(sess.start_alignment(target,policy,88,false)==rd::Result::invalid);
            auto accepted=sess.start_alignment(target,policy,88,true);std::cout<<"start mode="<<mode<<" tick="<<i<<" outcome="<<(int)accepted<<std::endl;CK(accepted==rd::Result::applied);begun=i;
            CK(sess.recover({0,-1,0},nobody,true)==rd::Result::not_settled);
            continue;
        }
        if(!begun)continue;
        auto motor_state=d->constraint_state(p.links[0].id);CK(bool(motor_state));
        max_impulse=std::max(max_impulse,rd::detail::norm(motor_state->motor_impulses));auto err=sess.alignment_error();
        if(i==begun+1)first_error=err.orientation;min_error=std::min(min_error,err.orientation);
        if(sess.alignment_state()==rd::AlignState::matched&&sess.balance_phase()==rd::BalancePhase::return_ready){
            std::cout<<"matched mode="<<mode<<" dt="<<i-begun<<" initial_rad="<<first_error<<" final_rad="<<err.orientation<<" final_m="<<err.position<<" impulse="<<max_impulse<<std::endl;
            CK(mode==0 && first_error>.33F && err.orientation<.262F && err.position<.075F && max_impulse>1e-6);
            return;
        }
        if(sess.alignment_state()==rd::AlignState::expired || sess.alignment_state()==rd::AlignState::refused){
            std::cout<<"stopped mode="<<mode<<" dt="<<i-begun<<" state="<<(int)sess.alignment_state()<<" min_angle="<<min_error<<" position="<<err.position<<" max_impulse="<<max_impulse<<std::endl;
            CK(mode!=0);CK(sess.recover({0,-1,0},nobody,true)==rd::Result::not_settled);CK(sess.alignment_state()==(mode==1?rd::AlignState::expired:rd::AlignState::refused));
            CK(motor_state->motor_mode==ConstraintMotorMode::off && !d->character_state(c.id));return;
        }
    }
    CK(false);
}
int main(){
    // Swing and twist, single-sided and combined, including antipodal representations.
    rd::Link l;l.swing_half_angle=.15708F;l.twist_min=-.40F;l.twist_max=.90757F;
    auto pose=[](float swing,float twist){return rd::detail::multiply({0,std::sin(.5F*swing),0,std::cos(.5F*swing)},{std::sin(.5F*twist),0,0,std::cos(.5F*twist)});};
    for(float sign:{-1.F,1.F}){
        auto q=pose(.165266F,.914474F);q={q.x*sign,q.y*sign,q.z*sign,q.w*sign};
        CK(!rd::alignment_detail::within(q,l));
        auto seed=rd::alignment_detail::legal_seed(q,l,.025F);CK(seed&&rd::alignment_detail::within(*seed,l)&&rd::alignment_detail::angle(q,*seed)<.02F);
        CK(!rd::alignment_detail::legal_seed(q,l,.001F));
    }
    CK(!rd::alignment_detail::legal_seed(pose(.25F,.92F),l,.05F));
    // The goal itself is never clipped, even for a small real-world solver tolerance.
    CK(!rd::alignment_detail::within(pose(.165266F,0),l));
    // A held pelvis and two lateral links can fix heading, not bad poses.
    {using namespace rd::alignment_detail;std::array<rd::JointPose,4> g{};
     g[0].domain_pose.position={2,0,3};g[1].domain_pose.position={1.8F,.2F,3};
     g[2].domain_pose.position={2.2F,.2F,3};g[3].domain_pose.position={2,.4F,4};
     const auto from=g[0].domain_pose.position;const float t=-.11F;
     PlanarRegistration expected{from,{from.x+.12F,0,from.z-.03F},{0,std::sin(.5F*t),0,std::cos(.5F*t)}};
     std::array<rd::Pose,4> measured{};for(unsigned i=0;i<4;i++)measured[i]=expected.apply(g[i].domain_pose);
     auto result=measured_registration(g,measured,{0,1,2});CK(result.has_value());
     for(unsigned i=0;i<4;i++){const auto p=result->apply(g[i].domain_pose);CK(rd::detail::norm(p.position-measured[i].position)<.00001F&&angle(p.orientation,measured[i].orientation)<.00001F);}
     CK(!measured_registration(g,measured,{0,1,1}));CK(!measured_registration(g,measured,{0,1,4}));
     auto wrong=measured;wrong[3].position.y+=.076F;CK(!measured_registration(g,wrong,{0,1,2}));
     wrong=measured;wrong[3].orientation={0,0,.3F,std::sqrt(.91F)};CK(!measured_registration(g,wrong,{0,1,2}));
     wrong=measured;for(auto& p:wrong)p.position.x+=1;CK(!measured_registration(g,wrong,{0,1,2}));
     wrong=measured;wrong[2].position=wrong[1].position;CK(!measured_registration(g,wrong,{0,1,2}));
     wrong=measured;std::swap(wrong[1],wrong[2]);CK(!measured_registration(g,wrong,{0,1,2}));
    }
    trial(0);trial(1);trial(2);
}
