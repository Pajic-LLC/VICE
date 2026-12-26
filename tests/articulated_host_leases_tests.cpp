#include <vice/rigid_body/articulated_host_leases.hpp>
#include "ragdoll_session_fixture.hpp"
#include <cstdlib>
using namespace fixture;
namespace host=vice::rigid_body::articulated_host;
#define CK(x) check(static_cast<bool>(x),#x)
constexpr std::uint64_t epoch=77;
world::PersistentId id(unsigned x){
    world::PersistentId::Bytes v{};v[15]=static_cast<std::uint8_t>(x);return world::PersistentId{v};
}
host::Identity who(unsigned actor=1,unsigned region=1,unsigned native=1){
    return {id(actor),{actor,1},{id(actor+100)},{region},{region+30},{native}};
}
rd::Profile graph(unsigned offset=0){
    auto p=profile();
    p.standing_probe.value+=offset;
    for(unsigned i=0;i<p.count;++i){p.parts[i].shape.value+=offset;p.parts[i].body.value+=offset;if(i)p.links[i-1].id.value+=offset;}
    return p;
}
host::Admission admit(host::Identity whom=who(),std::uint64_t tick=10){
    return {whom,epoch,tick,simulation::Fidelity::full,true,true,true,true,true,
        host::Capsule::present,host::Graph::absent};
}
bool available(host::Identity,const rd::Profile&){return true;}
bool taken(host::Identity,const rd::Profile&){return false;}
host::NativeOutcome native(rd::Result r,rd::Mode m,host::Capsule c,host::Graph g,std::uint64_t t=10){return {r,m,c,g,t};}
constexpr auto motion=rd::Mode::physical, idle=rd::Mode::idle, quarantined=rd::Mode::quarantined;
constexpr auto yes=rd::Result::applied, unavailable=rd::Result::unavailable;
constexpr auto present=host::Capsule::present, absent=host::Capsule::absent;
constexpr auto intact=host::Graph::intact, no_graph=host::Graph::absent, partial=host::Graph::partial;
host::ReturnWitness returned(host::Identity whom=who(),std::uint64_t tick=10){
    return {whom,epoch,tick,simulation::Fidelity::full,present,no_graph,true,true,true,true,true,true,true,true,true};
}
rd::Snapshot observation(const host::Lease& token,std::uint64_t tick){
    const auto p=graph();const auto pose=poses();rd::Snapshot result{};
    result.state=motion;result.character=token.id.capsule;result.activation=token.activation;result.solver_tick=tick;
    result.count=p.count;for(unsigned i=0;i<p.count;++i)result.joints[i]={p.parts[i].node,pose[i]};
    return result;
}
void admission_and_exclusive_budget(){
    host::LeaseTable h(epoch,{4,2,4});
    auto w=admit();auto p=graph();
    CK(h.may_checkpoint_or_live_reset()&&h.may_allocate_capsule({1},{31},{1}));
    for(unsigned i=0;i<8;++i){
        auto x=w;
        switch(i){
            case 0:x.world_epoch=76;break;
            case 1:x.fidelity=simulation::Fidelity::reduced;break;
            case 2:x.unattached=false;break;
            case 3:x.exclusive_motion_handoff=false;break;
            case 4:x.no_pending_jump=false;break;
            case 5:x.full_pose_and_authored_profile=false;break;
            case 6:x.capsule=absent;break;
            case 7:x.temporary_graph=intact;break;
        }
        CK(!h.reserve(x,p,available));
    }
    CK(!h.reserve(w,p,taken));CK(h.active_count()==0);
    auto one=h.reserve(w,p,available);CK(one);CK(h.phase(*one)==host::Phase::provisional);
    CK(!h.may_move_or_attach(w.id.actor)&&!h.may_allocate_capsule(w.id.region,w.id.domain,w.id.capsule)&&
       !h.may_change_region(w.id.region)&&!h.may_checkpoint_or_live_reset());
    // Different actor but same native capsule; different region but same
    // native domain; stale generation with same actor; all must fail.
    CK(!h.reserve(admit(who(2,1,1)),graph(500),available));
    auto alias=admit(who(2,2,2));alias.id.domain=w.id.domain;
    CK(!h.reserve(alias,graph(500),available));
    auto changed=admit(who());changed.id.generation.generation=2;
    CK(!h.reserve(changed,graph(500),available));
    CK(!h.reserve(admit(who(2,1,2)),p,available)); // same temporary IDs
    auto two=h.reserve(admit(who(2,1,2)),graph(500),available);CK(two);
    CK(!h.reserve(admit(who(3,1,3)),graph(1000),available));
    auto three=h.reserve(admit(who(3,2,1)),graph(1000),available);CK(three);
    CK(!h.may_change_region({2})&&!h.may_allocate_capsule({1},{31},{2})&&h.may_allocate_capsule({1},{31},{3}));
    auto four=h.reserve(admit(who(4,2,2)),graph(1500),available);CK(four);
    CK(!h.reserve(admit(who(5,3,1)),graph(2000),available)&&h.active_count()==4);
    CK(!h.terminal_world_discarded(76,true)&&!h.terminal_world_discarded(epoch,false));
    CK(h.terminal_world_discarded(epoch,true)&&h.active_count()==0);
    CK(!h.may_checkpoint_or_live_reset()&&!h.may_move_or_attach(w.id.actor)&&!h.reserve(w,p,available));
    std::cout<<"admission/exact ID/region/budget gates PASS\n";
}
void rollback_must_reacquire_normal_owner(){
    host::LeaseTable h(epoch);auto l=h.reserve(admit(),graph(),available);CK(l);
    CK(h.observe_begin(*l,native(rd::Result::collision,idle,present,no_graph))==host::Phase::return_verification);
    CK(!h.may_move_or_attach(who().actor)&&!h.may_checkpoint_or_live_reset());
    auto r=returned();r.fresh_contact_refresh=false;
    CK(!h.finish_return(*l,r));r=returned();r.recovery_animation_complete=false;CK(!h.finish_return(*l,r));
    r=returned();r.id.generation.generation++;CK(!h.finish_return(*l,r));
    r=returned();r.observed_tick=9;CK(!h.finish_return(*l,r));
    CK(h.finish_return(*l,returned())&&h.may_move_or_attach(who().actor)&&h.may_checkpoint_or_live_reset());
    auto new_lease=h.reserve(admit(),graph(500),available);CK(new_lease);
    CK(new_lease->activation>l->activation&&!h.finish_return(*l,returned()));
    CK(!h.may_move_or_attach(who().actor));
    std::cout<<"rollback reacquisition and stale activation rejection PASS\n";
}
void final_recovery_can_repair_unavailable_but_not_fake(){
    host::LeaseTable h(epoch);
    auto l=h.reserve(admit(),graph(),available);CK(l);
    CK(h.observe_begin(*l,native(yes,motion,absent,intact))==host::Phase::physical);
    CK(h.observe_begin(*l,native(rd::Result::collision,idle,present,no_graph))==host::Phase::physical); // duplicate cannot clear
    CK(h.record_physical_tick(*l,11,observation(*l,11)));
    CK(!h.record_physical_tick(*l,11,observation(*l,11))&&h.phase(*l)==host::Phase::physical);
    CK(h.observe_recovery(*l,native(rd::Result::not_settled,motion,absent,intact,11))==host::Phase::physical);
    CK(h.observe_recovery(*l,native(unavailable,idle,present,no_graph,11))==host::Phase::return_verification);
    CK(!h.may_move_or_attach(who().actor)&&!h.may_allocate_capsule({1},{31},{1}));
    auto r=returned(who(),11);r.grounded_supported=false;CK(!h.finish_return(*l,r));
    r=returned(who(),11);r.physical_overlay_cleared=false;CK(!h.finish_return(*l,r));
    r=returned(who(),11);r.normal_motion_owner_prepared=false;CK(!h.finish_return(*l,r));
    r=returned(who(),11);r.controller_stationary_no_pending_jump=false;CK(!h.finish_return(*l,r));
    r=returned(who(),11);r.temporary_graph=partial;CK(!h.finish_return(*l,r));
    CK(!h.finish_return(*l,returned(who(),10)));
    CK(h.finish_return(*l,returned(who(),12))&&h.active_count()==0&&h.may_move_or_attach(who().actor));
    std::cout<<"actual support/graph/overlay/animation handoff gates PASS\n";
}
void ambiguous_capsule_teardown_and_tick_loss_quarantine(){
    host::LeaseTable h(epoch);
    auto l=h.reserve(admit(),graph(),available);CK(l);
    CK(h.observe_begin(*l,native(yes,motion,absent,intact))==host::Phase::physical);
    CK(h.record_physical_tick(*l,11,observation(*l,11)));
    CK(h.observe_recovery(*l,native(rd::Result::quarantined,quarantined,present,partial,11))==host::Phase::quarantined);
    CK(!h.finish_return(*l,returned(who(),12))&&!h.may_allocate_capsule({1},{31},{1})&&
       !h.may_change_region({1})&&!h.may_checkpoint_or_live_reset());
    // A different valid region may continue, but its malformed or skipped
    // actual solver tick is also quarantine, not invisibly back to idle.
    auto n=h.reserve(admit(who(2,2,1)),graph(500),available);CK(n);
    CK(h.observe_begin(*n,native(yes,motion,absent,intact))==host::Phase::physical);
    CK(!h.record_physical_tick(*n,12,observation(*n,12))&&h.phase(*n)==host::Phase::quarantined);
    CK(!h.may_move_or_attach(who(2,2,1).actor));
    CK(h.terminal_world_discarded(epoch,true));
    std::cout<<"failed capsule rollback and lost solver tick quarantined PASS\n";
}
void corrupted_solver_palette_quarantines_without_release(){
    for(unsigned kind=0;kind<6;++kind){
        host::LeaseTable h(epoch);auto l=h.reserve(admit(),graph(),available);CK(l);
        CK(h.observe_begin(*l,native(yes,motion,absent,intact))==host::Phase::physical);
        auto s=observation(*l,11);
        if(kind==0)s.activation++;
        if(kind==1)s.character.value++;
        if(kind==2)s.solver_tick=10;
        if(kind==3)s.count--;
        if(kind==4)s.joints[1].node=s.joints[0].node;
        if(kind==5)s.joints[0].domain_pose.orientation.w=2;
        CK(!h.record_physical_tick(*l,11,s)&&h.phase(*l)==host::Phase::quarantined);
        CK(!h.may_checkpoint_or_live_reset()&&!h.finish_return(*l,returned(who(),11)));
    }
    std::cout<<"wrong/partial/nonfinite solver palette fail closed PASS\n";
}
void untransferred_reservation_releases_only_exact_untouched_witness(){
    host::LeaseTable h(epoch);auto l=h.reserve(admit(),graph(),available);CK(l);
    const auto untouched=native(rd::Result::unavailable,idle,present,no_graph);
    CK(!h.release_untransferred(*l,untouched,false,true));
    CK(!h.release_untransferred(*l,untouched,true,false));
    CK(!h.release_untransferred(*l,native(rd::Result::unavailable,idle,present,no_graph,11),true,true));
    CK(!h.release_untransferred(*l,native(rd::Result::unavailable,idle,present,partial),true,true));
    CK(!h.release_untransferred(*l,native(rd::Result::applied,idle,present,no_graph),true,true));
    CK(!h.release_untransferred(*l,native(rd::Result::quarantined,idle,present,no_graph),true,true));
    CK(!h.release_untransferred(*l,native(rd::Result::unavailable,idle,absent,no_graph),true,true));
    CK(!h.may_move_or_attach(who().actor));
    CK(h.release_untransferred(*l,untouched,true,true)&&h.may_checkpoint_or_live_reset());
    auto n=h.reserve(admit(),graph(),available);CK(n&&n->activation>l->activation);
    CK(!h.release_untransferred(*l,untouched,true,true));
    CK(h.observe_begin(*n,native(yes,motion,absent,intact))==host::Phase::physical);
    CK(!h.release_untransferred(*n,untouched,true,true)&&!h.may_move_or_attach(who().actor));
    std::cout<<"untransferred provisional release requires exact untouched capsule/graph and both unreserved witnesses PASS\n";
}
int main(){
    untransferred_reservation_releases_only_exact_untouched_witness();
    admission_and_exclusive_budget();rollback_must_reacquire_normal_owner();
    final_recovery_can_repair_unavailable_but_not_fake();ambiguous_capsule_teardown_and_tick_loss_quarantine();
    corrupted_solver_palette_quarantines_without_release();
    std::cout<<"6 host lease policy groups PASS (source-only; no World/Domain host wiring)\n";
}
