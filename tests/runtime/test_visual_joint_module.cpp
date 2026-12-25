#include <vice/runtime/module_api.hpp>
namespace {
using namespace vice::runtime::module;
constexpr bool wants_camera=(VICE_VISUAL_JOINT_FIXTURE_MODE&1)!=0;
constexpr bool wants_pad=(VICE_VISUAL_JOINT_FIXTURE_MODE&2)!=0;
constexpr bool wants_visual=(VICE_VISUAL_JOINT_FIXTURE_MODE&4)!=0;
EntityId root(){EntityId v{};v.bytes[0]=0xab;v.bytes[6]=0x40;v.bytes[8]=0x80;v.bytes[15]=1;return v;}
Result submit(Context& c){
    VisualJointOffset v;v.node=1;v.delta={0,0,.5F,.8660254F};
    return c.set_visual_joint_offsets(root(),&v,1);
}
class Fixture final:public Game{
    bool good_=true,focused_=true,applied_=false;
public:
    bool on_start(Context& c) override{
        RigNodeSnapshot v;
        return submit(c)==(wants_visual?Result::wrong_phase:Result::unavailable)&&
            c.read_visual_rig_node(root(),2,v)==(wants_visual?Result::success:Result::unavailable);
    }
    void on_event(Context& c,const Event& e) override{
        if(e.kind==EventKind::window_focus_changed)focused_=(e.flags&1U)!=0;
        good_ &= submit(c)==(wants_visual?Result::wrong_phase:Result::unavailable);
        if(!focused_)applied_=false;
    }
    void on_update(Context& c,double dt) override{
        const auto r=submit(c);applied_=wants_visual&&focused_&&dt>0;
        good_&=r==(wants_visual?(applied_?Result::success:Result::wrong_phase):Result::unavailable);
        RigNodeSnapshot base{},v{};
        good_&=c.read_rig_node(root(),2,base,true)==Result::success;
        if(wants_visual){
            good_&=c.read_visual_rig_node(root(),2,v)==Result::success&&v.physical==0&&
                  v.rotation[2]==(applied_?.5F:0.F)&&base.rotation[2]==0.F;
            v.size=1;good_&=c.read_visual_rig_node(root(),2,v)==Result::invalid_argument;
            VisualJointOffset bad{};bad.size=1;bad.node=1;
            if(applied_)good_&=c.set_visual_joint_offsets(root(),&bad,1)==Result::invalid_argument;
        }
    }
    void on_frame(Context& c,Frame& f) override{
        good_&=submit(c)==(wants_visual?Result::wrong_phase:Result::unavailable);
        f.clear_color={good_?1.F:0.F,applied_?1.F:0.F,0.F,1.F};
    }
};
}
#if (VICE_VISUAL_JOINT_FIXTURE_MODE&1)
extern "C" VICE_GAME_MODULE_EXPORT void vice_enable_local_first_person_v1() noexcept {}
#endif
#if (VICE_VISUAL_JOINT_FIXTURE_MODE&2)
extern "C" VICE_GAME_MODULE_EXPORT void vice_enable_gamepad_v1() noexcept {}
#endif
#if (VICE_VISUAL_JOINT_FIXTURE_MODE&4)
extern "C" VICE_GAME_MODULE_EXPORT void vice_enable_visual_joint_offsets_v1() noexcept {}
#endif
extern "C" VICE_GAME_MODULE_EXPORT bool vice_game_module_load(std::uint32_t version,const HostApi* host,ModuleApi* out) noexcept{
    constexpr auto extent=wants_visual?host_api_v1_visual_joint_extent:wants_pad?host_api_v1_gamepad_extent:wants_camera?
        host_api_v1_local_first_person_extent:host_api_v1_legacy_extent;
    if(!host||host->size!=extent)return false;
    if constexpr(wants_visual||wants_pad||wants_camera)if(bool(host->request_local_first_person)!=wants_camera)return false;
    if constexpr(wants_visual||wants_pad)if(bool(host->read_gamepad)!=wants_pad)return false;
    if constexpr(wants_visual)if(!host->set_visual_joint_offsets||!host->read_visual_rig_node)return false;
    return detail::load<Fixture>(version,host,out);
}
