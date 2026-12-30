#include <vice/runtime/module_api.hpp>
#include <algorithm>
#include <iterator>
namespace {
using namespace vice::runtime::module;
EntityId id(unsigned n){EntityId x{};x.bytes[0]=0xaf;x.bytes[15]=static_cast<std::uint8_t>(n);return x;}
PuppetProfile profile(){
    PuppetProfile p;p.rig=id(10);p.count=2;p.rig_nodes=3;p.support_mask=1;p.return_clip=0;
    p.support_radius=.1F;p.fall_radius=.6F;p.upright_min_dot=.93F;p.fall_min_dot=.3F;
    p.prediction_seconds=.05F;p.brace_strength=.4F;p.no_support_grace_ticks=2;p.recovery_ticks=16;
    p.quiet_ticks=18;p.settle_linear=.3F;p.settle_angular=.4F;p.max_return_planar=1.5F;p.max_return_vertical=1.5F;p.ground_probe=1.1F;p.slop=.015F;
    for(unsigned i=0;i<2;++i){auto& x=p.parts[i];x.node=i;x.shape=PuppetShape::box;x.dimensions={.18F,.2F,.18F};}
    auto& l=p.links[0];l.parent=0;l.child=1;l.frames[0]={{0,.22F,0},{0,0,1},{1,0,0}};l.frames[1]={{0,-.22F,0},{0,0,1},{1,0,0}};
    l.swing=.6F;l.twist_min=-.65F;l.twist_max=.65F;l.frequency_hz=5;l.damping_ratio=.9F;l.swing_torque=80;l.twist_torque=80;
    p.parts[0].dimensions={.34F,.2F,.30F};p.parts[1].dimensions={.15F,.2F,.16F};
    return p;
}

class Check final:public Game {
    bool good_=true,begun_=false,aligned_=false,saw_fall_=false,saw_motion_=false,done_=false,rejected_=false,stale_=false;
public:
    bool on_start(Context& c)override{
        PuppetReturnCatalog a;a.count=2;a.clips[0]=0;a.clips[1]=1;a.max_steps=360;a.confirmation_steps=10;a.max_target_radians_per_step=.032F;a.torque_fraction=.8F;
        auto p=profile();PuppetPhysicalSprings drive;drive.link_mask=1;drive.links[0]={800,16};
        good_ &= c.bind_puppet_return_catalog(id(1),a)==Result::not_found&&c.bind_puppet(id(1),p,drive)==Result::success;
#ifdef VICE_CHECK_CLIPPED_SUPPORT
        good_ &= c.use_clipped_puppet_support(id(99))==Result::not_found;
        good_ &= c.use_clipped_puppet_support(id(1))==Result::success;
        good_ &= c.use_clipped_puppet_support(id(1))==Result::blocked;
#else
        good_ &= c.use_clipped_puppet_support(id(1))==Result::unavailable;
#endif
#ifdef VICE_CHECK_CLIP_CONTACT
        ClipContactProfile contact;contact.rig=id(10);contact.from_node=0;contact.to_node=1;
        std::copy_n("neutral",8,contact.clip_name);contact.duration=1;contact.end_tick=120;
        contact.fraction=.5F;contact.half_extent=.01F;contact.surface_clearance=.04F;contact.max_step=.2F;
        auto invalid=contact;invalid.size--;
        good_ &= c.bind_clip_contact(id(7),0,invalid)==Result::invalid_argument;
        invalid=contact;std::fill(std::begin(invalid.clip_name),std::end(invalid.clip_name),'x');
        good_ &= c.bind_clip_contact(id(7),0,invalid)==Result::invalid_argument;
        invalid=contact;invalid.surface_clearance=.001F;good_ &=c.bind_clip_contact(id(7),0,invalid)==Result::invalid_argument;
        good_ &= c.bind_clip_contact(id(7),0,contact)==Result::success;
        good_ &= c.bind_clip_contact(id(7),0,contact)==Result::duplicate_id;
        good_ &= c.request_clip_contact(id(7),0,id(1))==Result::wrong_phase;
#else
        good_ &= c.bind_clip_contact(id(7),0,{})==Result::unavailable;
#endif
        auto bad=a;bad.clips[1]=bad.clips[0];good_ &= c.bind_puppet_return_catalog(id(1),bad)==Result::duplicate_id;
        bad=a;bad.clips[2]=1;good_ &= c.bind_puppet_return_catalog(id(1),bad)==Result::invalid_argument;
        bad=a;bad.clips[1]=999;good_ &= c.bind_puppet_return_catalog(id(1),bad)==Result::invalid_argument;
        bad=a;bad.torque_fraction=4;good_ &= c.bind_puppet_return_catalog(id(1),bad)==Result::invalid_argument;
        bad=a;bad.size--;good_ &= c.bind_puppet_return_catalog(id(1),bad)==Result::invalid_argument;
        good_ &= c.bind_puppet_return_catalog(id(1),a)==Result::success&&c.bind_puppet_return_catalog(id(1),a)==Result::blocked;
        good_ &= c.align_puppet(id(1),{},1)==Result::wrong_phase;return good_;
    }
    void on_event(Context& c,const Event&)override{good_ &= c.align_puppet(id(1),{},1)==Result::wrong_phase;}
    void on_update(Context& c,double dt)override{
        if(dt<=0){good_ &= c.align_puppet(id(1),{},1)==Result::wrong_phase;return;}
        PuppetObservation o;if(done_){stale_=c.observe_puppet(id(1),o)==Result::not_found;return;}
        good_ &= c.bind_puppet_return_catalog(id(1),{})==Result::wrong_phase;
#ifdef VICE_CHECK_CLIPPED_SUPPORT
        good_ &= c.use_clipped_puppet_support(id(1))==Result::wrong_phase;
#endif
        if(!begun_){good_ &= c.begin_puppet(id(1))==Result::success;begun_=true;}
        good_ &= c.observe_puppet(id(1),o)==Result::success&&o.activation;
#ifdef VICE_CHECK_CLIP_CONTACT
        good_ &= c.bind_clip_contact(id(7),0,{})==Result::wrong_phase;
        const auto contact=c.request_clip_contact(id(7),0,id(1));
        good_ &= contact==Result::success||contact==Result::blocked;
#endif
        saw_fall_ |= o.phase==PuppetState::fallen;
        PuppetReturn r;r.x=1e12;r.activation=o.activation;PuppetAlignmentObservation seen;
        if(!aligned_&&saw_fall_&&o.phase==PuppetState::return_ready){
            auto old=r;old.activation++;good_ &= c.align_puppet(id(1),old,1)==Result::history_mismatch;
            good_ &= c.align_puppet(id(1),r,42)==Result::invalid_argument;
            auto outcome=c.align_puppet(id(1),r,1);
            if(outcome==Result::invalid_argument){rejected_=true;return;}
            good_ &= outcome==Result::success;aligned_=outcome==Result::success;
            good_ &= c.align_puppet(id(1),r,0)==Result::blocked;
            return;
        }
        if(!aligned_)return;
        if(o.phase!=PuppetState::verifying){
            good_ &= c.observe_puppet_alignment(id(1),o.activation+1,seen)==Result::history_mismatch;
            good_ &= c.observe_puppet_alignment(id(1),o.activation,seen)==Result::success&&seen.activation==o.activation;
            saw_motion_ |= seen.state==PuppetAlignmentState::approaching&&seen.max_rotation_error>.27F;
        }
        if(o.phase==PuppetState::return_ready||o.phase==PuppetState::verifying){
            auto drift=r;drift.z+=.25;good_ &= c.recover_puppet(id(1),drift)==Result::history_mismatch;
            auto rc=c.recover_puppet(id(1),r);done_=rc==Result::success;good_ &= done_||rc==Result::unavailable;
            if(done_)good_ &= saw_motion_;
        }
    }
    void on_frame(Context& c,Frame& f)override{
        good_ &= c.align_puppet(id(1),{},0)==Result::wrong_phase;
#ifdef VICE_CHECK_CLIP_CONTACT
        good_ &=c.cancel_clip_contact(id(7))==Result::wrong_phase;
#endif
        f.clear_color={good_?1.F:0.F,done_?1.F:0.F,rejected_?1.F:0.F,stale_?1.F:0.F};
    }
};
}
extern "C" VICE_GAME_MODULE_EXPORT void vice_enable_active_articulation_v1() noexcept {}
extern "C" VICE_GAME_MODULE_EXPORT void vice_enable_articulation_physical_springs_v1() noexcept {}
extern "C" VICE_GAME_MODULE_EXPORT void vice_enable_grounded_articulation_alignment_v1() noexcept {}
#ifdef VICE_CHECK_CLIPPED_SUPPORT
extern "C" VICE_GAME_MODULE_EXPORT void vice_enable_clipped_puppet_support_v1() noexcept {}
#endif
#ifdef VICE_CHECK_CLIP_CONTACT
extern "C" VICE_GAME_MODULE_EXPORT void vice_enable_module_clip_contact_v1()noexcept{}
#endif
extern "C" VICE_GAME_MODULE_EXPORT bool vice_game_module_load(std::uint32_t v,const HostApi* host,ModuleApi* out) noexcept{
#if defined(VICE_CHECK_CLIP_CONTACT)
    constexpr auto extent=host_api_v1_clip_contact_extent;
    if(!host||host->size!=extent||!host->clip_contact||!host->use_clipped_puppet_support)return false;
#elif defined(VICE_CHECK_CLIPPED_SUPPORT)
    constexpr auto extent=host_api_v1_puppet_support_extent;
    if(!host||host->size!=extent||!host->use_clipped_puppet_support)return false;
#else
    constexpr auto extent=host_api_v1_puppet_alignment_extent;
#endif
    if(!host||host->size!=extent||!host->puppet||!host->bind_physical_puppet||!host->puppet_alignment||
       host->submit_stereo||host->scaled_pose||host->motor_take||host->read_gamepad)return false;
    return detail::load<Check>(v,host,out);
}
