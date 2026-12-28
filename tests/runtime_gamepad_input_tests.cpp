#include <vice/runtime/gamepad_input.hpp>
#include <vice/runtime/gameplay_input.hpp>
#include <vice/runtime/gameplay_clock.hpp>
#include <stdexcept>
#include <string>

// Hosted Release builds define NDEBUG; these regression checks must run.
#define CHECK(c) do{if(!(c))throw std::runtime_error(std::string(__func__)+":"+std::to_string(__LINE__)+" " #c);}while(false)
#include <chrono>
#include <limits>
#include <vector>

using namespace vice;
using namespace vice::runtime;
using namespace std::chrono_literals;
namespace {
constexpr auto A=platform::gamepad_mask(platform::GamepadButton::face_south);
constexpr auto B=platform::gamepad_mask(platform::GamepadButton::face_east);
constexpr auto X=platform::gamepad_mask(platform::GamepadButton::face_west);
constexpr auto L=platform::gamepad_mask(platform::GamepadButton::dpad_left);
core::TimePoint t(std::chrono::milliseconds n){return core::TimePoint{}+n;}
platform::RawGamepad raw(std::uint32_t buttons=0,float lx=0,float ly=0,float rt=0){
    return {.connected=true,.buttons=buttons,.left_x=lx,.left_y=ly,.right_trigger=rt};
}
module::Result mocked_read(void*,module::GamepadSnapshot* result) noexcept {
    result->connected=1;return module::Result::success;
}
}
int main(){
    if constexpr(sizeof(void*)==8) {
        static_assert(module::host_api_v1_legacy_extent==712U);
        static_assert(module::host_api_v1_local_first_person_extent==720U);
        static_assert(module::host_api_v1_gamepad_extent==728U);
    }
    static_assert(sizeof(module::GamepadSnapshot)==64U);
    module::HostApi api;api.read_gamepad=&mocked_read;
    module::GamepadSnapshot snap;
    for(const auto extent:{module::host_api_v1_size,module::host_api_v1_legacy_extent,
                          module::host_api_v1_local_first_person_extent, module::host_api_v1_gamepad_extent-1}) {
        api.size=static_cast<std::uint32_t>(extent);
        snap={};CHECK(module::Context(&api).read_gamepad(snap)==module::Result::unavailable&&!snap.connected);
    }
    for(const auto extent:{module::host_api_v1_gamepad_extent,module::host_api_v1_visual_joint_extent,module::host_api_v1_presentation_proxy_extent}){
        api.size=static_cast<std::uint32_t>(extent);snap={};
        CHECK(module::Context(&api).read_gamepad(snap)==module::Result::success&&snap.connected);
    }
    api.read_gamepad=nullptr;CHECK(module::Context(&api).read_gamepad(snap)==module::Result::unavailable);

    GamepadInput input;
    CHECK(!input.focused()&&!input.push(t(0ms),raw(A)));
    CHECK(!input.take_for_update().buttons);
    input.set_focus(true);
    CHECK(input.push(t(4ms),raw(A,.8F,0,.8F)));
    input.deliver_through(t(4ms));
    snap=input.take_for_update();
    CHECK(snap.connected&&snap.focused&&!snap.armed&&!snap.buttons&&!snap.pressed&&snap.left_x==0);
    CHECK(input.push(t(12ms),raw(0,.08F,.08F,.03F)));
    input.deliver_through(t(11ms));CHECK(!input.held_only().armed);
    input.deliver_through(t(12ms));snap=input.take_for_update();
    CHECK(snap.connected&&snap.armed&&!snap.pressed&&snap.left_x==0&&snap.right_trigger==0);
    const auto seq=snap.sequence;
    // In a slow render, the future input does not leak into earlier catch-up ticks.
    CHECK(input.push(t(24ms),raw(A,.7F,-.4F,.75F)));
    input.deliver_through(t(18ms));snap=input.take_for_update();
    CHECK(!snap.buttons&&!snap.pressed&&snap.sequence==seq+1);
    input.deliver_through(t(24ms));snap=input.take_for_update();
    CHECK(snap.buttons==A&&snap.pressed==A&&!snap.released&&snap.left_x==.7F&&snap.left_y==-.4F&&snap.right_trigger==.75F);
    CHECK(input.held_only().buttons==A&&!input.held_only().pressed);
    const auto edge_sequence=snap.sequence;
    snap=input.take_for_update();CHECK(snap.buttons==A&&!snap.pressed&&!snap.released&&snap.sequence==edge_sequence+1);

    // Wall ticks may be skipped by offline slowdown; transitions survive until
    // the next accepted update rather than appearing on UI/render frames.
    CHECK(input.push(t(30ms),raw(0)));
    CHECK(input.push(t(31ms),raw(B)));
    CHECK(input.push(t(32ms),raw(0)));
    input.deliver_through(t(32ms));
    CHECK(!input.held_only().pressed&&!input.held_only().released);
    snap=input.take_for_update();CHECK(snap.buttons==0&&snap.pressed==B&&snap.released==(A|B));
    snap=input.take_for_update();CHECK(!snap.pressed&&!snap.released);
    // An observed disconnection cancels a gesture: no release edge and a
    // replacement held pad cannot create an action until all controls neutral.
    CHECK(input.push(t(40ms),raw(L)));
    input.deliver_through(t(40ms));CHECK(input.take_for_update().pressed==L);
    CHECK(input.push(t(41ms),{}));
    CHECK(input.push(t(42ms),raw(X)));
    input.deliver_through(t(42ms));snap=input.take_for_update();
    CHECK(snap.connected&&!snap.armed&&!snap.buttons&&!snap.pressed&&!snap.released);
    CHECK(input.push(t(43ms),raw(0,.4F)));
    input.deliver_through(t(43ms));CHECK(!input.held_only().armed);
    CHECK(input.push(t(44ms),raw()));input.deliver_through(t(44ms));CHECK(input.held_only().armed);
    CHECK(input.push(t(45ms),raw(X)));input.deliver_through(t(45ms));
    CHECK(input.take_for_update().pressed==X);
    input.set_focus(false);snap=input.take_for_update();
    CHECK(!snap.focused&&!snap.connected&&!snap.armed&&!snap.buttons&&!snap.pressed&&!snap.released);
    CHECK(!input.push(t(46ms),raw()));
    input.set_focus(true);CHECK(input.push(t(47ms),raw(A)));input.deliver_through(t(47ms));
    CHECK(!input.take_for_update().armed);
    CHECK(input.push(t(48ms),raw()));input.deliver_through(t(48ms));CHECK(input.held_only().armed);
    auto invalid=raw(A);invalid.right_x=std::numeric_limits<float>::quiet_NaN();
    CHECK(input.push(t(49ms),invalid));input.deliver_through(t(49ms));CHECK(!input.take_for_update().connected);
    CHECK(input.push(t(50ms),raw()));input.deliver_through(t(50ms));
    CHECK(input.push(t(51ms),raw(A|0x80000000U,2.F,-3.F,2.F)));input.deliver_through(t(51ms));snap=input.take_for_update();
    CHECK(snap.buttons==A&&snap.left_x==1.F&&snap.left_y==-1.F&&snap.right_trigger==1.F);
    CHECK(!input.push(t(50ms),raw()));CHECK(!input.held_only().connected&&!input.held_only().armed);

    // Device-ready time must exclude the cold frame without discarding
    // input, muting a real stall later, or changing the no-device path.
    for (bool sync : {false, true}) for (bool started : {false, true}) {
        core::FrameClock wall{t(0ms)};
        GameplayClock fixed;
        GameplayInput pending;
        pending.push(platform::Event{platform::KeyEvent{.window=1,.key=platform::Key::w,.pressed=true},t(20ms)});
        align_playback_clock(wall, sync, started, t(650ms));
        wall.tick(t(660ms));
        CHECK(fixed.consume(std::chrono::duration_cast<std::chrono::nanoseconds>(wall.delta())) ==
              (sync && started ? 1U : 30U));
        unsigned delivered = 0;
        pending.deliver_through(t(660ms)-fixed.tick_age(0),[&](const auto&){ ++delivered; });
        CHECK(delivered == 1);
        wall.tick(t(760ms));
        CHECK(fixed.consume(std::chrono::duration_cast<std::chrono::nanoseconds>(wall.delta())) == 12);
    }

    // Existing keyboard ordering coexists with the new sample timeline and
    // receives exactly one key event on its authored boundary.
    GameplayInput keys;
    GameplayClock clock;
    GamepadInput shared;
    shared.set_focus(true);
    CHECK(shared.push(t(0ms),raw()));shared.deliver_through(t(0ms));(void)shared.take_for_update();
    keys.push(platform::Event{platform::KeyEvent{.window=1,.key=platform::Key::w,.pressed=true},t(10ms)});
    keys.push(platform::Event{platform::KeyEvent{.window=1,.key=platform::Key::w,.pressed=false},t(18ms)});
    CHECK(shared.push(t(12ms),raw(A)));
    std::vector<bool> seen_keys;
    CHECK(clock.consume(25ms)==3);
    const auto poll=t(25ms);
    for(unsigned i=0;i<3;++i) {
        const auto boundary=poll-clock.tick_age(2-i);
        keys.deliver_through(boundary,[&](const platform::Event& e){seen_keys.push_back(std::get<platform::KeyEvent>(e.payload).pressed);});
        shared.deliver_through(boundary);const auto pad=shared.take_for_update();
        if(i==0) CHECK(seen_keys.empty()&&!pad.pressed);
        if(i==1) CHECK(seen_keys.size()==1&&seen_keys[0]&&pad.pressed==A);
        if(i==2) CHECK(seen_keys.size()==2&&!seen_keys[1]&&!pad.pressed&&pad.buttons==A);
    }
    // A full reconnect with neutral and a new button during several skipped
    // wall ticks must still make the old consumer observe an unarmed update.
    GamepadInput missed;missed.set_focus(true);
    CHECK(missed.push(t(0ms),raw()));missed.deliver_through(t(0ms));
    CHECK(missed.take_for_update().armed);
    CHECK(missed.push(t(1ms),raw(L)));missed.deliver_through(t(1ms));
    CHECK(missed.take_for_update().pressed==L);
    CHECK(missed.push(t(2ms),{}));
    CHECK(missed.push(t(3ms),raw()));
    CHECK(missed.push(t(4ms),raw(A)));
    missed.deliver_through(t(4ms));
    snap=missed.take_for_update();
    CHECK(snap.connected&&!snap.armed&&!snap.buttons&&!snap.pressed&&!snap.released);
    CHECK(missed.push(t(5ms),raw(A)));missed.deliver_through(t(5ms));
    CHECK(!missed.take_for_update().armed);
    CHECK(missed.push(t(6ms),raw()));missed.deliver_through(t(6ms));
    CHECK(missed.take_for_update().armed);
    CHECK(missed.push(t(7ms),raw(A)));missed.deliver_through(t(7ms));
    CHECK(missed.take_for_update().pressed==A);
    GamepadInput overflow;overflow.set_focus(true);
    for(std::size_t i=0;i<GamepadInput::capacity;++i)
        CHECK(overflow.push(t(1ms),raw(A)));
    CHECK(!overflow.push(t(2ms),raw(A)));overflow.deliver_through(t(10ms));
    CHECK(!overflow.take_for_update().armed&&!overflow.held_only().buttons);
}
