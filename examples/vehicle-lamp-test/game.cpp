#include <vice/runtime/module_api.hpp>
#include <cmath>

namespace {
using namespace vice::runtime::module;
constexpr EntityId id(unsigned n) {
    EntityId id{};
    id.bytes[0]=0xca; id.bytes[6]=0x40; id.bytes[8]=0x80; id.bytes[15]=static_cast<std::uint8_t>(n);
    return id;
}
class LampBench final : public Game {
    bool lights_=false, reverse_=false, throttle_=false, left_=false, right_=false, brake_=false, focused_=true;
    unsigned view_=0;
public:
    bool on_start(Context& c) override {
        // The source starts off/forward. Preserve the persisted switches on a resumed bench.
        return c.read_vehicle_lamp_mode(id(2), lights_, reverse_, brake_)==Result::success;
    }
    void on_event(Context& c, const Event& e) override {
        if(e.kind==EventKind::window_focus_changed) {
            focused_=(e.flags&1U)!=0;
            if(!focused_) {
                throttle_=left_=right_=false;
                if(c.set_vehicle_lamp_mode(id(2),lights_,reverse_,false)==Result::success) brake_=false;
            }
            return;
        }
        if(!focused_ || e.kind!=EventKind::key) return;
        const auto k=static_cast<Key>(e.code); const bool down=(e.flags&1U)!=0;
        if(k==Key::up) throttle_=down;
        if(k==Key::left) left_=down;
        if(k==Key::right) right_=down;
        if(k==Key::space && c.set_vehicle_lamp_mode(id(2),lights_,reverse_,down)==Result::success) brake_=down;
        if(!down || (e.flags&2U)) return;
        if(k==Key::c) view_=(view_+1U)%3U;
        if(k==Key::l && c.set_vehicle_lamp_mode(id(2),!lights_,reverse_,brake_)==Result::success) lights_=!lights_;
        if(k==Key::r && c.set_vehicle_lamp_mode(id(2),lights_,!reverse_,brake_)==Result::success) reverse_=!reverse_;
    }
    void on_update(Context& c,double) override {
        (void)c.control_vehicle(id(2),throttle_?(reverse_?-1.F:1.F):0.F,
                                static_cast<float>(right_)-static_cast<float>(left_),(brake_ || !focused_)?1.F:0.F);
        EntitySnapshot car; if(c.read_entity(id(2),car)!=Result::success) return;
        const auto& q=car.rotation;
        const float heading=std::atan2(2.F*(q[3]*q[1]+q[0]*q[2]),1.F-2.F*(q[1]*q[1]+q[0]*q[0]));
        // Rear-quarter makes the ground illumination and rear brake bars visible together.
        constexpr float angles[]{2.75F,.45F,1.55F}, distances[]{7.F,5.F,9.F};
        const float yaw=heading+angles[view_], d=distances[view_];
        const float sy=std::sin(yaw*.5F), cy=std::cos(yaw*.5F), sp=std::sin(-.13F), cp=std::cos(-.13F);
        CameraPose cam;
        cam.position[0]=car.position[0]+d*std::sin(yaw);
        cam.position[1]=car.position[1]+.25F+d*std::tan(.26F);
        cam.position[2]=car.position[2]+d*std::cos(yaw);
        cam.rotation[0]=cy*sp; cam.rotation[1]=sy*cp; cam.rotation[2]=-sy*sp; cam.rotation[3]=cy*cp;
        (void)c.set_camera_pose(id(3),cam);
    }
    void on_frame(Context&,Frame& f) override { f.clear_color={.009F,.013F,.023F,1.F}; }
};
}
VICE_GAME_MODULE(LampBench)
