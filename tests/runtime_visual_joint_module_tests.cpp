#include <vice/runtime/module_loader.hpp>
#include <vice/runtime/runtime.hpp>
#include <vice/presentation/system.hpp>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
using namespace vice;
#define CHECK(c) do{if(!(c))throw std::runtime_error(std::string(__func__)+":"+std::to_string(__LINE__)+" " #c);}while(false)
world::PersistentId id(unsigned n){world::PersistentId::Bytes b{};b[0]=0xab;b[6]=0x40;b[8]=0x80;b[15]=static_cast<std::uint8_t>(n);return world::PersistentId{b};}
int main(){try{
    static_assert(runtime::module::host_api_v1_legacy_extent==712U);
    static_assert(runtime::module::host_api_v1_local_first_person_extent==720U);
    static_assert(runtime::module::host_api_v1_gamepad_extent==728U);
    static_assert(runtime::module::host_api_v1_visual_joint_extent==744U);
    static_assert(runtime::module::host_api_v1_presentation_proxy_extent==768U);
    const auto folder=std::filesystem::temp_directory_path()/("vice-visual-joint-test-"+world::PersistentId::random().to_string());
    CHECK(std::filesystem::create_directory(folder));
    struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code ec;std::filesystem::remove_all(p,ec);}}cleanup{folder};
    presentation::Rig rig;rig.id={id(10)};rig.nodes={{"root",-1,{}},{"flex",0,{{0,1,0},{},1}},{"tip",1,{{0,1,0},{},1}}};rig.clips={{"rest",1,{}}};
    CHECK(presentation::valid(rig));{std::ofstream out(folder/"neutral.vrigc");out<<presentation::serialize_rig(rig);CHECK(out.good());}
    const char* modules[]={VICE_RUNTIME_VISUAL_JOINT_MODULE_0,VICE_RUNTIME_VISUAL_JOINT_MODULE_1,VICE_RUNTIME_VISUAL_JOINT_MODULE_2,VICE_RUNTIME_VISUAL_JOINT_MODULE_3,
        VICE_RUNTIME_VISUAL_JOINT_MODULE_4,VICE_RUNTIME_VISUAL_JOINT_MODULE_5,VICE_RUNTIME_VISUAL_JOINT_MODULE_6,VICE_RUNTIME_VISUAL_JOINT_MODULE_7};
    for(unsigned mode=0;mode<8;++mode){
        project::Manifest manifest;world::World w;world::RegionDesc region;region.id={1};region.simulation_island={1};
        CHECK(w.register_region(region)&&w.create_resource({id(10)}));auto e=w.create_entity(id(1));CHECK(e&&w.set_spatial_state(*e,{{0,0,0},{1}}));
        world::AnimationPlayer player;player.rig={id(10)};player.playing=false;CHECK(w.set_animation(*e,player));
        presentation::System service;CHECK(service.reset(w,folder));
        auto loaded=runtime::load_game_module(modules[mode]);CHECK(loaded);
        CHECK(loaded.module->wants_local_gamepad()==bool(mode&2U)&&loaded.module->wants_visual_joint_offsets()==bool(mode&4U));
        runtime::GameContext c{manifest,w};c.presentation=&service;
        runtime::GameModuleLifecycle life{*loaded.module,c};CHECK(life.start()&&!w.visual_rotation_revision(*e));
        life.update(1./120.);render::Color color{};life.frame(color);CHECK(color.red==1.F&&color.green==((mode&4U)?1.F:0.F));
        CHECK(bool(w.visual_rotation_revision(*e))==bool(mode&4U));
        life.event(platform::Event{platform::WindowFocusChanged{.window=1U,.focused=false}});
        CHECK(!w.visual_rotation_revision(*e));life.update(1./120.);life.frame(color);CHECK(color.red==1.F&&color.green==0.F);
        life.event(platform::Event{platform::WindowFocusChanged{.window=1U,.focused=true}});
        life.update(0);life.frame(color);CHECK(color.red==1.F&&color.green==0.F&&!w.visual_rotation_revision(*e));
        life.update(1./120.);life.frame(color);CHECK(color.red==1.F&&color.green==((mode&4U)?1.F:0.F));
        life.stop();CHECK(!w.visual_rotation_revision(*e));
    }
    std::cout<<"Eight real dynamic module marker combinations, phase/focus/old readback passed.\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
