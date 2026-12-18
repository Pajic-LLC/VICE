#include <vice/runtime/module_api.hpp>

namespace {

class TestGame final : public vice::runtime::module::Game {
    bool focus_request_{false};
public:
    void on_event(vice::runtime::module::Context&, const vice::runtime::module::Event& event) override {
        if (event.kind == vice::runtime::module::EventKind::key)
            focus_request_ = (event.flags & 1U) != 0U;
    }
    bool on_start(vice::runtime::module::Context& context) override {
        return context.entity_count() == 1U && context.resource_count() == 0U;
    }

    void on_frame(
        vice::runtime::module::Context&,
        vice::runtime::module::Frame& frame
    ) override {
        frame.clear_color = {0.75F, 0.25F, 0.125F, 1.0F};
        // This same binary can safely run against the original ABI 1 frame.
        if (frame.size >= offsetof(vice::runtime::module::Frame, background_blur_pixels) + sizeof(float)
            && frame.offline_focus_available == 1U) {
            frame.offline_focus_held = focus_request_ ? 1U : 0U;
            frame.background_blur_pixels = 3.0F;
        }
    }
};

} // namespace

VICE_GAME_MODULE(TestGame)
