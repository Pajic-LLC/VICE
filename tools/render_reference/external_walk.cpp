#include <vice/runtime/module_api.hpp>

namespace {
using namespace vice::runtime::module;

constexpr EntityId camera{{0x91, 0xbf, 0x34, 0x8e, 0xcd, 0x9c, 0x50, 0x73,
                           0xa2, 0xe8, 0xaa, 0xed, 0x19, 0xd4, 0x14, 0xdd}};

class ReferenceWalk final : public Game {
public:
    bool on_start(Context& context) override {
        return context.read_camera_pose(camera, pose_) == Result::success;
    }

    void on_event(Context&, const Event& event) override {
        if (event.kind != EventKind::key) return;
        const bool pressed = (event.flags & 1u) != 0;
        const auto key = static_cast<Key>(event.code);
        if (key == Key::a) left_ = pressed;
        if (key == Key::d) right_ = pressed;
    }

    void on_update(Context& context, double seconds) override {
        const int direction = static_cast<int>(right_) - static_cast<int>(left_);
        if (direction == 0) return;
        pose_.position[0] += direction * seconds * 0.5;
        (void)context.set_camera_pose(camera, pose_);
    }

private:
    CameraPose pose_{};
    bool left_ = false;
    bool right_ = false;
};
}

VICE_GAME_MODULE(ReferenceWalk)
