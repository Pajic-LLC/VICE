#include <vice/runtime/runtime.hpp>
#include <vice/runtime/module_loader.hpp>
#include <vice/runtime/screen_overlay.hpp>
#include <cassert>
using namespace vice;
using namespace vice::runtime;
int main(){
    static_assert(module::host_api_v1_legacy_extent==712);
    static_assert(module::host_api_v1_local_first_person_extent==720);
    static_assert(sizeof(module::HostApi)==728);
    static_assert(module::frame_v1_pre_overlay_extent==32);
    static_assert(module::frame_v1_overlay_extent==1192);
    project::Manifest manifest;
    world::World world;
    const char* paths[]{VICE_OVERLAY_MODE_0,VICE_OVERLAY_MODE_1,VICE_OVERLAY_MODE_2,VICE_OVERLAY_MODE_3,
        VICE_OVERLAY_MODE_4,VICE_OVERLAY_MODE_5,VICE_OVERLAY_MODE_6,VICE_OVERLAY_MODE_7};
    for(unsigned mode=0;mode<8;++mode)for(bool local:{false,true}){
        auto loaded=load_game_module(paths[mode]);
        assert(loaded&&loaded.module->wants_screen_overlay()==bool(mode&4U)&&
            loaded.module->wants_local_gamepad()==bool(mode&2U));
        ScreenOverlay copied;
        module::GamepadSnapshot sample;
        sample.connected=sample.focused=sample.armed=1;sample.sequence=7;
        sample.buttons=sample.pressed=module::gamepad_mask(module::GamepadButton::face_south);
        GameContext context{manifest,world};
        context.local_gamepad=local?&sample:nullptr;
        context.screen_overlay=local?&copied:nullptr;
        GameModuleLifecycle life{*loaded.module,context};
        assert(life.start());
        life.update(1./120.);
        render::Color c{};
        life.frame(c);
        const bool available=local&&(mode&4U),pad=local&&(mode&2U);
        assert(c.red==1.F&&c.green==float(available)&&c.blue==float(pad)&&copied.count==(available?1U:0U));
        if(copied.count)assert(copied.rects[0].left==.1F&&copied.rects[0].color.alpha==.5F);
        life.frame(c);assert(c.red==1.F&&copied.count==0);
        life.frame(c);assert(c.red==1.F&&copied.count==0);
        life.stop();
    }
}
