#include "presentation_fixture.hpp"
#include <vice/runtime/combustion_voice.hpp>
#include <algorithm>
#include <array>
#include <limits>
#include <regex>
#include <vice/tools/mesh_cooker.hpp>
#include <vice/tools/world_edit.hpp>
namespace {
void motor_test() {
    using namespace fixture;
    namespace sdk = vice::runtime::module;
    sdk::HostApi host;
    host.size = sdk::host_api_v1_presentation_proxy_extent;
    require(sdk::Context(&host).control_motor({}, 800, 0, 0, 0) == sdk::Result::unavailable,
            "prior ABI cannot access motor callbacks");
    sdk::MotorDrive drive;
    sdk::MotorTune tune;
    sdk::VehicleSnapshot v;
    v.wheels[0].grounded = 1;
    require(drive.update(tune,v,.1F) && drive.rpm == tune.idle, "idle");
    v.throttle = 1;
    drive.update(tune,v,.5F,true);
    require(drive.gear == 0 && drive.rpm > 5000 && drive.boost > .35F, "free rev");
    v.forward_speed = 19;
    drive.update(tune,v,.1F);
    require(drive.gear == 2 && drive.shift_left > 0 && drive.boost < .1F, "shift unloads");
    drive.update(tune,v,.65F);
    const float rpm = drive.rpm;
    v.throttle = 0;
    drive.update(tune,v,.15F);
    require(drive.rpm > 2000 && drive.rpm < rpm && drive.boost < .04F, "lift under way");
    v.forward_speed = -2;
    v.throttle = -1;
    drive.update(tune,v,.4F);
    require(drive.gear == -1 && drive.load > .9F, "reverse");
    tune.gears = 11;
    require(!drive.update(tune,v,.1F), "invalid tune");

    Data f;
    auto& w = f.world;
    for (const auto& e : w.snapshot().entities) if (e.audio_emitter) {
        auto p = *e.audio_emitter;
        p.playing = false;
        require(w.set_audio_emitter(*w.find(e.persistent_id),p), "mute fixture");
    }
    const auto id = world::PersistentId::random();
    const auto entity = *w.create_entity(id);
    std::array<presentation::MotorLayer,3> layers{};
    for (unsigned i=0; i<3; ++i) {
        const auto asset = world::ResourceId{world::PersistentId::random()};
        require(w.create_resource(asset).has_value(), "motor resource");
        layers[i] = {asset, 1, i, 1};
        require(presentation::write_pcm(f.workspace.cooked_root / ("motor"+std::to_string(i)+".vpcmc"),
            {asset,std::vector<float>(1600,.1F * static_cast<float>(i+1)),48000}), "motor fixture");
    }
    const auto take = world::ResourceId{world::PersistentId::random()};
    std::vector<float> recording(48000, .25F);
    std::fill(recording.begin() + 24000, recording.end(), -.25F);
    require(w.create_resource(take).has_value() &&
            presentation::write_pcm(f.workspace.cooked_root / "take.vpcmc", {take, recording, 48000}), "take asset");
    require(w.set_spatial_state(entity,*w.spatial_state(*w.find(camera))) &&
            w.set_audio_emitter(entity,{.sound=layers[0].sound,.gain=1}), "motor emitter");
    presentation::System mixer;
    require(mixer.reset(w,f.workspace.cooked_root) && mixer.bind_motor(id,layers,1800), "admit motor");
    require(!mixer.control_audio(id,1,1,true,false) && !mixer.bind_audio_program(id,std::array{id},0),
            "exclusive transport");
    layers[0].turns = 0;
    require(!mixer.bind_motor(id,layers,1800) && !mixer.control_motor(id,NAN,0,0,1) &&
            mixer.control_motor(id,3600,1,1,1), "reject bad state atomically");
    const auto pcm = mixer.render_audio(480);
    require(pcm == mixer.render_audio(480) && std::abs(pcm.front()-.07071F)<.001F &&
            std::abs(pcm.back()-.35355F)<.002F, "deterministic coast to loaded induction ramp");
    require(mixer.advance_timed(0,.01) && std::abs(w.audio_emitter(entity)->time-.0075)<1e-8,
            "integrate crank ramp using device time");
    require(mixer.control_motor(id,3600,0,0,0) && mixer.advance(.01) &&
            mixer.render_audio(16).front()==0 && std::abs(w.audio_emitter(entity)->time-.0175)<1e-8,
            "silent motor keeps phase");
    host.size = sdk::host_api_v1_developer_vehicle_hud_extent;
    require(sdk::Context(&host).motor_path({},0,1,500) == sdk::Result::unavailable &&
            sdk::Context(&host).motor_cue({}, {}, 1) == sdk::Result::unavailable, "old host extent");
    require(!mixer.motor_path(id,NAN,1,500) && !mixer.motor_path(id,0,-1,500) &&
            !mixer.motor_path(id,0,1,0) && !mixer.motor_cue(id,layers[0].sound,2), "path bounds");
    require(mixer.motor_path(id,0,1,24000) && mixer.motor_cue(id,layers[0].sound,.5F), "cue");
    const auto cue = mixer.render_audio(1800);
    require(cue == mixer.render_audio(1800) && std::abs(cue[3198]-.035355F)<.0001F &&
            cue[3200]==0 && mixer.advance(.04) && mixer.render_audio(5).front()==0, "one-shot duration");
    const double before = w.audio_emitter(entity)->time;
    require(mixer.motor_path(id,68.6F,0,500) && mixer.advance(.01) && mixer.advance(.01) &&
            std::abs(w.audio_emitter(entity)->time-before-.0175)<1e-7, "received pitch ramp");
    require(mixer.motor_cue(id,layers[1].sound,1) && mixer.render_audio(20).front()<.02F &&
            mixer.advance(.01) && mixer.render_audio(20).front()>.12F, "path history across blocks");

    host.size = sdk::host_api_v1_motor_acoustics_extent;
    require(sdk::Context(&host).motor_take({}, {}, .3F, 1) == sdk::Result::unavailable, "pre-take ABI");
    require(!mixer.motor_take(id, take, NAN, 1) && !mixer.motor_take(id, take, .95F, 1) &&
            !mixer.motor_take(id, take, .3F, 2) && !mixer.motor_take(id, layers[0].sound, .1F, 1),
            "take position, guard and blend bounds");
    require(mixer.motor_cue(id,layers[0].sound,0) && mixer.motor_path(id,0,1,24000) &&
            mixer.control_motor(id,1800,0,0,1) && mixer.motor_take(id,take,.4F,1) && mixer.advance(.01),
            "take start");
    const auto hold = mixer.render_audio(9600);
    require(hold.size() == 19200 && hold == mixer.render_audio(9600) && hold.back() > .17F && mixer.advance(.2), "take hold and preview");
    require(mixer.motor_take(id,take,.75F,1), "take seek");
    const auto jump = mixer.render_audio(960);
    require(jump.front() > .17F && jump.back() < -.17F && mixer.advance(.02), "overlap on seek");
    for (std::size_t i=2; i<jump.size(); ++i)
        require(std::abs(jump[i]-jump[i-2]) < .002F, "continuous seek");
    require(mixer.motor_take(id,take,.4F,1) && mixer.advance(.02) && mixer.render_audio(20).front() > .17F &&
            mixer.motor_take(id,take,.25F,0) && mixer.advance(.01) &&
            std::abs(mixer.render_audio(20).front()-.07071F)<.001F, "seek back and return to crank bank");

    // Both induction routes are bound. Only the independent one should
    // survive a full take. The emitter is centered so each ear gets sqrt(.5).
    layers[0].turns = 1;
    auto routes = std::array{layers[0], layers[1], layers[2], layers[2]};
    routes.back().bank = 3;
    routes.back().gain = .5F;
    require(mixer.bind_motor(id,routes,1800) && mixer.motor_path(id,0,1,24000) &&
            mixer.motor_take(id,take,.25F,1) && mixer.control_motor(id,1800,1,1,1) &&
            mixer.advance(.02) && std::abs(mixer.render_audio(40).front()-.28284F)<.001F,
            "dry induction with full sweep");
    require(mixer.control_motor(id,1800,1,0,1) && mixer.advance(.01) &&
            std::abs(mixer.render_audio(40).front()-.17678F)<.001F, "lift during sweep");
    require(sdk::Context(&host).motor_room({},1,.5F)==sdk::Result::unavailable,"pre-drive ABI");
    require(!mixer.motor_room(id,NAN,.5F)&&!mixer.motor_room(id,1,1),"room limits");
    const std::array<float,4> bus{.2F,-.3F,1.F,0};
    require(sdk::Context(&host).submit_stereo(bus.data(),2)==sdk::Result::unavailable,"old host stereo");
    const auto base=mixer.render_audio(3);
    require(mixer.submit_stereo(bus)&&!mixer.submit_stereo(std::array{NAN,0.F})&&
            !mixer.submit_stereo(std::array{.1F}),"reject invalid blocks atomically");
    const auto preview=mixer.render_audio(3);
    require(preview==mixer.render_audio(3)&&std::abs(preview[0]-base[0]-.2F)<.0001F&&
            std::abs(preview[1]-base[1]+.3F)<.0001F&&preview[2]<1.F&&preview[4]==base[4],
            "stereo separation, headroom and padding");
    require(mixer.advance(.01)&&std::abs(mixer.render_audio(1)[0]-base[0])<.0001F,"consume bus once");
    const auto dry=mixer.render_audio(4800);
    require(mixer.motor_room(id,.75F,.67F),"enter enclosure");
    const auto wet=mixer.render_audio(4800);
    require(wet==mixer.render_audio(4800) && wet.front()==dry.front() && wet.back()>dry.back()+.02F,
            "delayed non-consuming preview");
    require(mixer.advance(.1) && mixer.motor_room(id,0,.67F) &&
            mixer.render_audio(1).front()>dry.front()+.01F,"preserve reflection tail");
    const auto late=mixer.render_audio(12000);
    float spread=0;
    for(std::size_t i=12000;i<late.size();i+=2){
        require(std::isfinite(late[i]) && std::isfinite(late[i+1]),"finite decay");
        spread+=std::abs(late[i]-late[i+1]);
    }
    require(spread>.01F && late==mixer.render_audio(12000),"diffuse stereo tail across wraps");
    routes.back().bank = 4;
    require(!mixer.bind_motor(id,routes,1800), "invalid bank");

    // Separate drive recordings with equal RMS and zero correlation.
    // Use a constant and a zero-mean square wave so the midpoint power is known exactly.
    static_assert(sdk::MotorLayer::equal_power == presentation::MotorLayer::equal_power);
    const auto upper = world::ResourceId{world::PersistentId::random()};
    std::vector<float> square(1600);
    for (std::size_t i = 0; i < square.size(); ++i) square[i] = i < 800 ? .2F : -.2F;
    require(w.create_resource(upper).has_value() &&
            presentation::write_pcm(f.workspace.cooked_root / "upper.vpcmc", {upper,square,48000}) &&
            mixer.reset(w,f.workspace.cooked_root), "independent drive recording");
    auto pair = std::array{layers[0],layers[1],presentation::MotorLayer{upper,2,1,1}};
    auto rms = [&](float speed) {
        require(mixer.bind_motor(id,pair,speed) && mixer.motor_path(id,0,1,24000) &&
                mixer.control_motor(id,speed,1,0,1) && mixer.advance(.01), "bind drive pair");
        const std::size_t frames = speed == 2700.F ? 6400 : 9600;
        const auto block = mixer.render_audio(frames);
        require(block.size() == 2 * frames && block == mixer.render_audio(frames), "repeatable drive preview");
        double energy = 0;
        for (float sample : block) energy += sample * sample;
        return std::sqrt(energy / static_cast<double>(block.size()));
    };
    require(std::abs(rms(2700)-.1)<.001, "default linear drive blend");
    pair.back().bank |= presentation::MotorLayer::equal_power;
    for (float speed : {1800.F,2400.F,2700.F,3000.F,3600.F})
        require(std::abs(rms(speed)-.141421)<.001, "maintain power through drive blend");
    pair[1].bank |= presentation::MotorLayer::equal_power;
    require(!mixer.bind_motor(id,pair,1800), "blend needs a lower layer");
    pair[1].bank = 1;
    pair.back().bank |= 512U;
    require(!mixer.bind_motor(id,pair,1800), "unknown blend flags");

    namespace cars = sdk::gameplay::vehicles;
    cars::CombustionVoice voice;
    require(voice.configure({}, {1500,120,2,3,.6F}), "voice profile");
    cars::LinkedDrive linked{};
    linked.valid = true;
    linked.rpm = 800;
    linked.estimated_gear = 3;
    cars::ignition::Output ign{};
    ign.mode = cars::ignition::Mode::starting;
    ign.began_start = true;
    ign.combustion_voice_gain = 1;
    require(voice.step(ign,linked).start_cue, "recorded start");
    ign.mode = cars::ignition::Mode::ready;
    ign.began_start = false;
    const auto caught = voice.step(ign,linked);
    require(caught.rpm == 1500 && caught.gain > 0 && caught.gain < 1, "fast idle blend");
    for (int i=0;i<120;++i) (void)voice.step(ign,linked);
    linked.estimated_gear = 2;
    linked.shift_cut = true;
    const auto down = voice.step(ign,linked);
    require(down.load == .6F && down.rpm == 800 && down.gain == 1, "downshift transient");
    ign = {};
    ign.stopped = true;
    require(voice.step(ign,linked).stop_cue, "stop edge");
    ign.stopped = false;
    require(voice.step(ign,linked).gain > 0 && voice.step(ign,linked).gain == 0, "run down");

}
void audio_program_test() {
    using namespace fixture;
    Data f;
    auto &w = f.world;
    for (const auto &e : w.snapshot().entities) {
        if (!e.audio_emitter) continue;
        auto muted = *e.audio_emitter;
        muted.playing = false;
        muted.gain = 0;
        require(w.set_audio_emitter(*w.find(e.persistent_id), muted), "silence unrelated fixture sounds");
    }
    const auto install = [&](const char *filename, std::vector<float> samples) {
        const auto cue = world::PersistentId::random();
        const auto asset = world::ResourceId{world::PersistentId::random()};
        require(w.create_resource(asset).has_value(), "register sample fixture resource");
        const auto entity = w.create_entity(cue);
        require(entity.has_value(), "create sample fixture emitter");
        const auto near_camera = w.spatial_state(*w.find(camera));
        require(near_camera && w.set_spatial_state(*entity, *near_camera), "center audio test emitter");
        require(w.set_audio_emitter(*entity, {.sound=asset,.gain=0,.playing=false,.looping=false}),
                "register authored fixture cue");
        require(presentation::write_pcm(f.workspace.cooked_root / filename, {asset,std::move(samples),48000}),
                "write exact test waveform");
        return cue;
    };
    const auto a0 = install("program-a0.vpcmc", {.10F,.20F,.30F});
    const auto a1 = install("program-a1.vpcmc", {.40F,.50F});
    const auto b0 = install("program-b0.vpcmc", {.60F,.70F,.80F,.90F});
    const auto c0 = install("program-c0.vpcmc", {.31F,.41F,.51F,.61F,.71F});
    const std::array c{c0};
    const std::array a{a0,a1};
    const std::array b{b0};
    presentation::System system;
    std::string d;
    require(system.reset(w, f.workspace.cooked_root, &d), "load fixtures with two audio programs");
    const std::array bad{a0, world::PersistentId{}};
    require(!system.bind_audio_program(a0,bad,2) && !system.audio_program(a0),
            "invalid cue does not partially register a program");
    require(system.bind_audio_program(a0,a,2) && system.bind_audio_program(b0,b,0),
            "bind both preloaded programs");
    const auto phase = [&](world::PersistentId output) {
        const auto observation = system.audio_program(output);
        require(observation.has_value(), "program timeline is readable");
        return *observation;
    };
    require(phase(a0).cue_count==2 && phase(a0).cycle_frames==5 && phase(a0).cue_frame==2,
            "phase is an exact dot on the first cue");
    const auto expect = [&](const presentation::System &mixer, std::initializer_list<float> data) {
        const auto samples = mixer.render_audio(data.size());
        require(samples.size()==data.size()*2, "full stereo output block");
        std::size_t i=0;
        for (const auto value : data) {
            const auto expected=value*std::sqrt(.5F);
            require(std::abs(samples[i++]-expected)<1e-6F && std::abs(samples[i++]-expected)<1e-6F,
                    "sample-exact cue chaining and offset in both stereo channels");
        }
    };
    expect(system,{0,0,0});
    require(system.control_audio(a0,1,1,true,false), "tune A");
    require(!system.control_audio(a0,1,1,true,true) && !system.control_audio(a0,1,.5F,true,false)
            && !system.control_audio(a0,1,1,false,false), "transport cannot reset broadcast");
    expect(system,{.30F,.40F,.50F,.10F,.20F,.30F,.40F});
    require(system.advance_timed(0,7./48000,&d), "separate normal audio clock advances while simulation is held");
    require(phase(a0).cue_index==1 && phase(a0).cue_frame==1 && phase(b0).program_frame==3,
            "selected and muted clocks advance through cue and loop boundaries");
    require(system.bind_audio_program(c0,c,1) && phase(c0).program_frame==3,
            "a new program starts from the shared session clock, not registration time");
    require(system.control_audio(a0,0,1,true,false) && system.control_audio(b0,1,1,true,false),
            "switch gain from A to B without changing either phase");
    expect(system,{.90F,.60F,.70F,.80F});
    require(system.advance_timed(0,4./48000,&d), "advance while away from A");
    require(system.control_audio(b0,0,1,true,false) && system.control_audio(a0,1,1,true,false),
            "retune A");
    expect(system,{.40F,.50F,.10F});
    require(system.control_audio(a0,0,1,true,false) && system.advance_timed(0,6./48000,&d),
            "both programs continue while both receivers are silent");
    expect(system,{0,0,0});
    require(phase(a0).program_frame==4 && phase(b0).program_frame==1, "Off saves both live phases");

    world::World saved;
    require(saved.restore(w.snapshot()), "checkpoint retains program emitter times");
    presentation::System resumed;
    require(resumed.reset(saved,f.workspace.cooked_root,&d)
            && resumed.bind_audio_program(a0,a,2) && resumed.bind_audio_program(b0,b,0),
            "rebind authored mixer programs after loading");
    require(resumed.audio_program(a0)->program_frame==4 && resumed.audio_program(b0)->program_frame==1,
            "rebind keeps both checkpointed phases, not cold seeds");
    require(resumed.control_audio(b0,1,1,true,false), "tune the restored program B");
    expect(resumed,{.70F,.80F,.90F,.60F});
    const auto camera_entity=*saved.find(camera);
    const auto original_pose=*saved.spatial_state(camera_entity);
    const auto original_rotation=saved.authored_transform(camera_entity).value_or(world::AuthoredTransform{});
    const auto same_phase=resumed.audio_program(b0)->program_frame;
    auto far_pose=original_pose;
    far_pose.global_position.x+=200;
    require(saved.set_spatial_state(camera_entity,far_pose), "move the listener beyond the world speaker range");
    require(saved.set_authored_transform(camera_entity, {.rotation={0,1,0,0}, .scale=original_rotation.scale}),
            "turn the listener away from the origin");
    expect(resumed,{0,0,0,0});
    require(resumed.set_audio_program_listener_relative(b0,true),
            "explicitly enable centered cabin routing on the selected program");
    require(!resumed.set_audio_program_listener_relative(a1,true),
            "cannot change a non-program world emitter's routing");
    const auto cabin=resumed.audio(b0);
    require(cabin && cabin->distance==0 && cabin->left_gain==cabin->right_gain,
            "listener-relative audio remains centered without world distance");
    expect(resumed,{.70F,.80F,.90F,.60F});
    require(resumed.audio_program(b0)->program_frame==same_phase,
            "changing the listener's pose and routing never changes the program playhead");
    require(resumed.control_audio(b0,0,1,true,false) && resumed.control_audio(a0,1,1,true,false),
            "retune to a second program without changing its world placement");
    expect(resumed,{0,0,0,0});
    require(resumed.set_audio_program_listener_relative(a0,true), "route the second program to the cabin");
    expect(resumed,{.50F,.10F,.20F,.30F});
    require(resumed.set_audio_program_listener_relative(a0,false),
            "remove cabin routing when stepping away");
    expect(resumed,{0,0,0,0});
    require(resumed.advance_timed(0,8./48000,&d) && resumed.audio_program(b0)->program_frame==same_phase,
            "both muted programs continue independently through an exact loop cycle");
}
}
int main() {
    motor_test();
    audio_program_test();
    using namespace fixture;
    Data f;
    auto &w = f.world;
    const auto root = *w.find(actor), vehicle = *w.find(car);
    const auto source = tools::world_cooker::serialize_source_manifest(w.snapshot());
    const auto parsed = tools::world_cooker::parse_source_manifest(source);
    require(parsed.snapshot &&
                tools::world_cooker::serialize_source_manifest(*parsed.snapshot) == source,
            "canonical presentation source round trip");
    require(!w.clear_animation(root) && !w.destroy_entity(root) &&
                !w.destroy_resource(*w.find_resource({rig})),
            "live rig/parts and direct resource references are protected");
    auto bad = w.snapshot();
    for (auto &e : bad.entities)
        if (e.rig_part) {
            e.rig_part->root = beacon;
            break;
        }
    require(!w.restore(bad) && w.animation(root).has_value(), "bad binding restore is atomic");
    world::AuthoredTransform scale;
    scale.scale = {1, 2, 1};
    require(!w.set_authored_transform(root, scale),
            "nonuniform animated-root scale rejected before shear");
    auto part = std::find_if(parsed.snapshot->entities.begin(), parsed.snapshot->entities.end(),
                             [](const auto &e) { return e.rig_part && e.rig_part->node == 7; });
    require(part != parsed.snapshot->entities.end() &&
                !w.set_rigid_box(*w.find(part->persistent_id), {}) &&
                !w.set_character(*w.find(part->persistent_id), {}),
            "animated visual parts cannot independently become physical");
    tools::world_authoring::Transaction tx;
    tx.operations = {tools::world_authoring::SetAnimation{
        actor, world::AnimationPlayer{{rig}, 2, 0.125, 0.5F, true, true}}};
    require(static_cast<bool>(tools::world_authoring::apply(w.snapshot(), tx)),
            "typed animation edit");
    const auto request = tools::world_authoring::parse_edit_request(
        "vice-world-edit 1\nrevision sha256:" + std::string(64, 'a') + "\nset_audio_emitter " +
        car.to_string() + " a4000000-0000-4000-8000-000000000301 0 0.2 1 2 40 1 1\n");
    require(request.request &&
                tools::world_authoring::apply(w.snapshot(), request.request->transaction),
            "typed audio file edit");
    auto asset = presentation::read_rig(f.workspace.cooked_root / "character/character.vrigc");
    require(asset && asset->nodes.size() == 13 && asset->clips.size() == 3,
            "actual imported rig and three clips");
    std::vector<presentation::Pose> pose;
    require(presentation::sample_pose(*asset, 1, 0.125, pose) &&
                std::abs(pose[7].rotation.x - std::sin(-0.125F)) < 0.002F,
            "quaternion interpolation samples between imported walk keys");
    auto short_arc = *asset;
    auto &keys = short_arc.clips[0].tracks[1].keys;
    keys[0].value = {0, 0, 0, 1};
    keys[1].value = {0, 0, 0, -1};
    keys[2].value = {0, 0, 0, 1};
    require(presentation::sample_pose(short_arc, 0, 0.25, pose) &&
                std::abs(pose[3].rotation.w) > 0.99F,
            "quaternion antipodes follow the short arc without collapsing");
    auto truncated_rig = presentation::serialize_rig(*asset);
    truncated_rig.resize(truncated_rig.rfind(' '));
    {
        std::ofstream out(f.path / "truncated.vrig");
        out << truncated_rig;
    }
    require(!presentation::read_rig(f.path / "truncated.vrig"),
            "truncated last track must not silently become a partial clip");
    auto invalid = *asset;
    invalid.nodes[1].parent = 1;
    require(!presentation::valid(invalid), "rig parent cycle rejected");
    invalid = *asset;
    invalid.clips[1].tracks[0].keys[1].time = 0;
    require(!presentation::valid(invalid), "nonmonotonic animation keys rejected");
    {
        auto dense = *asset;
        const auto mesh_node = static_cast<std::uint32_t>(std::find_if(dense.nodes.begin(), dense.nodes.end(),
            [](const auto &node) { return node.mesh.valid(); }) - dense.nodes.begin());
        presentation::Skin skin; skin.node = mesh_node; skin.joints = {{mesh_node, math::identity()}};
        presentation::SkinWeights weight; weight.weights[0] = 1;
        skin.vertices.assign(100001, weight); dense.skins = {skin};
        require(presentation::valid(dense), "dense weighted surface above former aggregate limit");
        const auto encoded = presentation::serialize_rig(dense);
        { std::ofstream out(f.path / "dense-skin.vrig"); out << encoded; }
        const auto decoded = presentation::read_rig(f.path / "dense-skin.vrig");
        require(decoded && decoded->skins[0].vertices.size() == 100001,
                "dense skin source/cooked encoding round trip");
        dense.skins[0].vertices.resize(presentation::max_skin_vertices + 1, weight);
        require(!presentation::valid(dense), "aggregate skin capacity remains bounded");
    }
    const auto imported = f.path / "imported";
    std::string d;
    require(tools::import_rig(std::filesystem::path{VICE_PRESENTATION_EXAMPLE} /
                                  "sources/humanoid.gltf",
                              imported, {rig}, actor, &d),
            "real glTF import");
    require(text(imported / "character.vrig") ==
                text(f.workspace.asset_root / "character/character.vrig"),
            "import is deterministic against committed rig output");
    {
        const auto neutral_source = std::regex_replace(
            text(std::filesystem::path{VICE_PRESENTATION_EXAMPLE} / "sources/humanoid.gltf"),
            std::regex{R"(,"material":[0-9]+)"}, "");
        { std::ofstream out(f.path / "neutral.gltf"); out << neutral_source; }
        require(tools::import_rig(f.path / "neutral.gltf", f.path / "neutral", {rig}, actor, &d),
                "material-free glTF import");
        const auto mesh = tools::mesh_cooker::parse_source_manifest(text(f.path / "neutral/node_0.vmesh"));
        require(mesh.source && !mesh.source->build_virtual_geometry_proxies,
                "rig import selects exact dense geometry");
        for (const auto &v : mesh.source->vertices)
            require(v.color[0] == 1 && v.color[1] == 1 && v.color[2] == 1,
                    "absent glTF material must not add a blue debug tint");
    }
    {
        auto padded = text(std::filesystem::path{VICE_PRESENTATION_EXAMPLE} / "sources/humanoid.gltf");
        padded.resize(17ULL * 1024 * 1024, ' ');
        { std::ofstream out(f.path / "dense-capacity.gltf"); out << padded; }
        require(tools::import_rig(f.path / "dense-capacity.gltf", f.path / "dense-capacity", {rig}, actor, &d),
                "valid authoring input above the former 16 MiB limit");
        require(text(f.path / "dense-capacity/character.vrig") == text(imported / "character.vrig"),
                "expanded input budget preserves deterministic import");
        { std::ofstream out(f.path / "over-capacity.gltf", std::ios::binary);
          out.seekp(static_cast<std::streamoff>(tools::rig_import_source_bytes)); out.put(' '); }
        require(!tools::import_rig(f.path / "over-capacity.gltf", f.path / "over-capacity", {rig}, actor, &d) &&
                    !std::filesystem::exists(f.path / "over-capacity"),
                "oversized authoring input rejected before publication");
    }
    require(!tools::import_rig(std::filesystem::path{VICE_PRESENTATION_EXAMPLE} /
                                   "sources/humanoid.gltf",
                               imported, {rig}, actor, &d),
            "import does not overwrite an existing destination");
    auto input = text(std::filesystem::path{VICE_PRESENTATION_EXAMPLE} / "sources/humanoid.gltf");
    input.insert(1, "\"skins\":[{}],");
    {
        std::ofstream out(f.path / "unsupported.gltf");
        out << input;
    }
    require(
        !tools::import_rig(f.path / "unsupported.gltf", f.path / "bad-import", {rig}, actor, &d) &&
            !std::filesystem::exists(f.path / "bad-import"),
        "malformed unused skins fail without partial publication");
    input = text(std::filesystem::path{VICE_PRESENTATION_EXAMPLE} / "sources/humanoid.gltf");
    const auto uri = input.find("data:application/octet-stream;base64,");
    require(uri != std::string::npos, "embedded fixture buffer");
    input.replace(uri, input.find('"', uri) - uri, "../outside.bin");
    {
        std::ofstream out(f.path / "external.gltf");
        out << input;
    }
    require(
        !tools::import_rig(f.path / "external.gltf", f.path / "external-import", {rig}, actor, &d),
        "external buffer paths rejected before loading");
    presentation::System system;
    require(system.reset(w, f.workspace.cooked_root, &d), "shared presentation bootstrap");
    const auto original_part = w.authored_transform(*w.find(part->persistent_id));
    require(system.control_animation(actor, 2, 0.5F, true, true, true) && system.advance(0.25, &d),
            "play imported riding clip");
    require(w.animation(root)->time == 0.125 &&
                w.authored_transform(*w.find(part->persistent_id)) != original_part,
            "animation clock and posed visual parts publish to World");
    const auto save = world::encode_world_snapshot(w.snapshot());
    const auto decoded = world::decode_world_snapshot(save.bytes);
    world::World resumed;
    require(decoded.snapshot && resumed.restore(*decoded.snapshot),
            "save animation and audio state");
    presentation::System continuation;
    require(continuation.reset(resumed, f.workspace.cooked_root, &d) &&
                resumed.animation(*resumed.find(actor)) == w.animation(root),
            "resume exact clip/time/rate without resetting animation");
    require(system.advance(.125) && continuation.advance(.125) &&
                resumed.authored_transform(*resumed.find(part->persistent_id)) ==
                    w.authored_transform(*w.find(part->persistent_id)),
            "resumed animation agrees with uninterrupted evaluation");
    // Pure mixer consumes World/cooked assets even with native output disabled.
    require(system.control_audio(beacon, 0, 1, false, false) &&
                system.control_audio(car, 0.5F, 1, true, true),
            "configure deterministic audio fixture");
    require(w.set_spatial_state(*w.find(camera), {{0, 0, 0}, {1}}) &&
                w.set_authored_transform(*w.find(camera), {}) &&
                w.set_spatial_state(vehicle, {{10, 0, 0}, {1}}),
            "listener and source placement");
    auto pcm = system.render_audio(4800);
    double left = 0, right = 0;
    for (std::size_t i = 0; i < pcm.size(); i += 2) {
        left += pcm[i] * pcm[i];
        right += pcm[i + 1] * pcm[i + 1];
    }
    require(right > 0.01 && left < 1e-9, "actual stereo PCM pans a right-side source");
    require(w.set_spatial_state(vehicle, {{-10, 0, 0}, {1}}), "move source left");
    pcm = system.render_audio(4800);
    left = right = 0;
    for (std::size_t i = 0; i < pcm.size(); i += 2) {
        left += pcm[i] * pcm[i];
        right += pcm[i + 1] * pcm[i + 1];
    }
    require(left > 0.01 && right < 1e-9,
            "actual stereo PCM reverses pan with authoritative position");
    const float near_gain = system.audio(car)->left_gain;
    require(w.set_spatial_state(vehicle, {{-20, 0, 0}, {1}}) &&
                system.audio(car)->left_gain < near_gain,
            "distance attenuation uses World coordinates");
    require(w.set_spatial_state(vehicle, {{-100, 0, 0}, {1}}), "out-of-range source");
    pcm = system.render_audio(4800);
    require(std::all_of(pcm.begin(), pcm.end(), [](float x) { return x == 0; }),
            "out-of-range source mixes silence");
    require(w.set_spatial_state(vehicle, {{1e200, 0, 0}, {1}}) &&
                std::isfinite(system.audio(car)->distance),
            "huge global source distance remains finite in observations");
    const double before = w.audio_emitter(vehicle)->time;
    require(system.control_audio(car, .5F, 2, true, true) && system.advance(.125) &&
                std::abs(w.audio_emitter(vehicle)->time - .25) < 1e-9,
            "pitch advances saved playback clock");
    (void)before;
    require(system.control_audio(car, .5F, 1, true, true), "restart music");
    const auto held_animation_time = w.animation(root)->time;
    require(system.advance_timed(0, .125, &d) &&
            w.animation(root)->time == held_animation_time &&
            std::abs(w.audio_emitter(vehicle)->time - .125) < 1.e-9,
            "withheld simulation tick holds animation while radio advances on real time");
    require(!system.advance_timed(.25, -1, &d) && !system.advance_timed(-1, .25, &d),
            "reject invalid time in either independent clock");
    auto wav = text(f.workspace.asset_root / "audio/engine.wav");
    wav[40] = static_cast<char>(255);
    wav[41] = static_cast<char>(255);
    wav[42] = static_cast<char>(255);
    wav[43] = static_cast<char>(127);
    {
        std::ofstream out(f.path / "bad.wav", std::ios::binary);
        out << wav;
    }
    require(!tools::import_wav(f.path / "bad.wav", {rig}, &d), "malformed WAV length rejected");
    const auto empty = world::World{};
    auto old = world::encode_world_snapshot(empty.snapshot()).bytes;
    old.resize(old.size() - 66);
    old[8] = std::byte{14};
    rehash(old);
    require(world::decode_world_snapshot(old).snapshot.has_value(),
            "v14 remains readable without presentation records");
    auto truncated = save.bytes;
    truncated.pop_back();
    rehash(truncated);
    require(!world::decode_world_snapshot(truncated), "truncated presentation record rejected");
    require(w.set_region_fidelity({1}, world::RegionFidelity::inactive), "dormant region");
    const auto animation_time = w.animation(root)->time,
               audio_time = w.audio_emitter(vehicle)->time;
    require(system.advance(.125) && w.animation(root)->time == animation_time &&
                w.audio_emitter(vehicle)->time == audio_time,
            "inactive presentation freezes clocks");
    const auto step_snapshot = w.snapshot();
    require(w.restore(step_snapshot) && !system.advance(.01),
            "World replacement invalidates cached presentation even at equal counts");
    std::cout << "Imported rig, saved animation and deterministic spatial PCM passed\n";
}
