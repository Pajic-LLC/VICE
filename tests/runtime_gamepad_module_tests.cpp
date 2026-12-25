#include <vice/runtime/module_loader.hpp>
#include <vice/runtime/runtime.hpp>
#include <cstdlib>
#include <iostream>
#include <string_view>

namespace {
void require(bool condition,std::string_view message) {
    if (!condition) {
        std::cerr<<"gamepad module test failed: "<<message<<'\n';
        std::exit(1);
    }
}
}
int main() {
    using namespace vice;
    project::Manifest manifest;
    world::World world;
    // Four real dynamically loaded binaries negotiate the frozen old/FP
    // extents and optional gamepad tail. Simulate only host-owned input; no
    // physical controller, window or platform connection is required here.
    const char* pad_modules[]{VICE_RUNTIME_PAD_MODULE_0,VICE_RUNTIME_PAD_MODULE_1,
        VICE_RUNTIME_PAD_MODULE_2,VICE_RUNTIME_PAD_MODULE_3};
    using runtime::module::GamepadButton;
    constexpr auto south=runtime::module::gamepad_mask(GamepadButton::face_south);
    for (unsigned mode=0;mode<4;++mode) {
        auto pad_module=runtime::load_game_module(pad_modules[mode]);
        require(static_cast<bool>(pad_module),"gamepad module opt-in extent");
        require(pad_module.module->wants_local_gamepad()==bool(mode&2U),"marker controls local provider");
        {
            runtime::GameContext context{manifest,world};
            runtime::GameModuleLifecycle life{*pad_module.module,context};
            require(life.start(),"headless optional device unavailable");
            life.update(1./120.);
            render::Color color{};
            life.frame(color);
            require(color.red==1.F && color.blue==0.F,"headless has no controller action");
            life.stop();
        }
        // A fresh module avoids carrying fixture state from its headless run.
        pad_module=runtime::load_game_module(pad_modules[mode]);
        require(static_cast<bool>(pad_module),"native sample module reload");
        runtime::module::GamepadSnapshot sample;
        sample.connected=sample.focused=sample.armed=1;
        sample.sequence=7;
        sample.buttons=sample.pressed=south;
        sample.left_x=.5F;sample.right_trigger=.75F;
        runtime::GameContext context{manifest,world};
        context.local_gamepad=&sample;
        runtime::GameModuleLifecycle life{*pad_module.module,context};
        require(life.start(),"startup does not consume pad edges");
        life.event(platform::Event{platform::KeyEvent{.window=7U,.key=platform::Key::space,.pressed=true}});
        life.update(1./120.);
        render::Color color{};
        life.frame(color);
        require(color.red==1.F && color.green==1.F && color.blue==((mode&2U)?1.F:0.F),
            "exact shared pad snapshot on update and held-only frame/event; keyboard still works");
        sample.sequence=8;sample.buttons=sample.pressed=0;sample.released=south;
        life.update(1./120.);
        life.frame(color);
        require(color.red==1.F,"release edge exact on update and hidden in frame");
        life.stop();
    }

    std::cout<<"Four real dynamic module marker combinations and update-only edges passed.\n";
}
