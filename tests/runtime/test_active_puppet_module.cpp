#include <vice/runtime/module_api.hpp>
namespace {
using namespace vice::runtime::module;
EntityId id(unsigned n){EntityId x{};x.bytes[0]=0xaf;x.bytes[15]=static_cast<std::uint8_t>(n);return x;}
PuppetProfile profile(){
    PuppetProfile p;p.rig=id(10);p.count=2;p.rig_nodes=3;p.support_mask=1;p.return_clip=1;
    p.support_radius=.1F;p.fall_radius=.6F;p.upright_min_dot=.93F;p.fall_min_dot=.3F;
    p.prediction_seconds=.05F;p.brace_strength=.4F;p.no_support_grace_ticks=36;p.recovery_ticks=16;
    p.quiet_ticks=18;p.settle_linear=.3F;p.settle_angular=.4F;p.max_return_planar=1.5F;p.max_return_vertical=1.5F;p.ground_probe=1.1F;p.slop=.015F;
    for(unsigned i=0;i<2;++i){auto& x=p.parts[i];x.node=i;x.shape=PuppetShape::box;x.dimensions={.18F,.2F,.18F};}
    auto& l=p.links[0];l.parent=0;l.child=1;l.frames[0]={{0,.20F,0},{0,0,1},{1,0,0}};l.frames[1]={{0,-.20F,0},{0,0,1},{1,0,0}};
    l.swing=.6F;l.twist_min=-.3F;l.twist_max=.3F;l.frequency_hz=5;l.damping_ratio=.9F;l.swing_torque=60;l.twist_torque=60;
    return p;
}
class Check final:public Game {
    bool good_=true,begun_=false,done_=false,refused_=false,stale_=false;
public:
    bool on_start(Context& c) override{
        auto p=profile();good_ &= c.begin_puppet(id(1))==Result::wrong_phase;
        auto bad=p;bad.rig=id(99);good_ &= c.bind_puppet(id(1),bad)==Result::invalid_argument;
        bad=p;bad.links[0].parent=9;good_ &= c.bind_puppet(id(1),bad)==Result::invalid_argument;
        bad=p;bad.return_clip=999;good_ &= c.bind_puppet(id(1),bad)==Result::invalid_argument;
        bad=p;bad.size=1;good_ &= c.bind_puppet(id(1),bad)==Result::invalid_argument;
        PuppetPhysicalSprings springs;springs.link_mask=1U;springs.links[0]={600.0F,33.0F};
#if defined(VICE_CHECK_PHYSICAL_SPRING_PROFILE)
        auto wrong=springs;wrong.size=0;good_ &= c.bind_puppet(id(1),p,wrong)==Result::invalid_argument;
        wrong=springs;wrong.link_mask=4;good_ &= c.bind_puppet(id(1),p,wrong)==Result::invalid_argument;
        wrong=springs;wrong.links[5].stiffness_nm_per_rad=20;good_ &= c.bind_puppet(id(1),p,wrong)==Result::invalid_argument;
        wrong=springs;wrong.links[0].damping_nm_s_per_rad=-1;good_ &= c.bind_puppet(id(1),p,wrong)==Result::invalid_argument;
        good_ &= c.bind_puppet(id(1),p,springs)==Result::success && c.bind_puppet(id(1),p)==Result::duplicate_id;
#else
        good_ &= c.bind_puppet(id(1),p,springs)==Result::unavailable;
        good_ &= c.bind_puppet(id(1),p)==Result::success&&c.bind_puppet(id(1),p)==Result::duplicate_id;
#endif
        return good_;
    }
    void on_event(Context& c,const Event&) override{good_ &= c.begin_puppet(id(1))==Result::wrong_phase;}
    void on_update(Context& c,double dt) override{
        if(dt==0){good_ &= c.begin_puppet(id(1))==Result::wrong_phase;return;}
        PuppetObservation o;
        if(done_){stale_=c.observe_puppet(id(1),o)==Result::not_found;return;}
        good_ &= c.bind_puppet(id(1),profile())==Result::wrong_phase&&c.begin_puppet(id(3))==Result::not_found;
        if(!begun_){good_ &= c.begin_puppet(id(1))==Result::success;begun_=true;}
        good_ &= c.begin_puppet(id(1))==Result::blocked&&c.observe_puppet(id(1),o)==Result::success&&o.activation;
        PuppetReturn r;r.x=1e12;r.activation=o.activation+1;
        good_ &= c.recover_puppet(id(1),r)==Result::history_mismatch;
        r.activation=o.activation;
        if(o.phase==PuppetState::return_ready||o.phase==PuppetState::verifying){
            if(o.phase==PuppetState::return_ready){auto far=r;far.x+=1;good_ &= c.recover_puppet(id(1),far)==Result::blocked;}
            auto outcome=c.recover_puppet(id(1),r);
            refused_=outcome==Result::blocked;done_=outcome==Result::success;
            good_ &= done_||refused_||outcome==Result::not_grounded||outcome==Result::unavailable;
        }
    }
    void on_frame(Context& c,Frame& f) override{
        good_ &= c.begin_puppet(id(1))==Result::wrong_phase;
        f.clear_color={good_?1.F:0.F,done_?1.F:0.F,refused_?1.F:0.F,stale_?1.F:0.F};
    }
    void on_stop(Context& c) override{good_ &= c.begin_puppet(id(1))==Result::wrong_phase;}
};
}
#if defined(VICE_CHECK_PHYSICAL_SPRING_PROFILE)
extern "C" VICE_GAME_MODULE_EXPORT void vice_enable_articulation_physical_springs_v1() noexcept {}
#endif
extern "C" VICE_GAME_MODULE_EXPORT void vice_enable_active_articulation_v1() noexcept {}
extern "C" VICE_GAME_MODULE_EXPORT bool vice_game_module_load(std::uint32_t version,const HostApi* host,ModuleApi* out) noexcept{
#if defined(VICE_CHECK_PHYSICAL_SPRING_PROFILE)
    if(!host||host->size!=host_api_v1_puppet_springs_extent||!host->bind_physical_puppet)return false;
#else
    if(!host||host->size!=host_api_v1_puppet_extent)return false;
#endif
    if(!host->puppet||host->read_gamepad||host->motor_take||host->submit_stereo||host->scaled_pose)return false;
    return detail::load<Check>(version,host,out);
}
