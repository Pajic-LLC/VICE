#include "content_budget.hpp"
#include "audio_output.hpp"
#include "powertrain.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <vice/presentation/system.hpp>
#include <vice/presentation/visual_offsets.hpp>
namespace vice::presentation {
namespace {
bool fail(std::string *d, const char *s) {
    if (d)
        *d = s;
    return false;
}
bool active(const world::World &w, world::EntityId e) {
    const auto p = w.spatial_state(e);
    const auto region = p ? w.region(p->region) : std::nullopt;
    return region && region->fidelity != world::RegionFidelity::inactive;
}
Pose root_pose(const world::World &w, world::EntityId e) {
    const auto t = w.authored_transform(e).value_or(world::AuthoredTransform{});
    return {{}, {t.rotation.x, t.rotation.y, t.rotation.z, t.rotation.w}, t.scale.x};
}
} // namespace
struct System::Impl {
    world::World *world = nullptr;
    std::uint64_t revision = 0;
    bool has_components = false;
    std::unordered_map<world::ResourceId, Rig, world::ResourceIdHash> rigs;
    std::unordered_map<world::ResourceId, Sound, world::ResourceIdHash> sounds;
    struct Root {
        world::PersistentId id;
        world::EntityId entity;
    };
    struct Part {
        world::PersistentId id;
        world::EntityId entity;
        world::RigPart binding;
    };
    std::vector<Root> roots, emitters;
    std::vector<Part> parts;
    struct Program {
        struct Cue { const Sound *sound; std::uint64_t end; };
        std::vector<Cue> cues;
        bool listener_relative = false;

        [[nodiscard]] std::uint64_t cycle() const noexcept { return cues.back().end; }
        [[nodiscard]] std::uint64_t frame(double seconds) const noexcept {
            // Frame counts are bounded by the authored cue capacity. Checkpoints
            // store seconds; rounding recovers the exact original sample index.
            return static_cast<std::uint64_t>(std::llround(seconds * 48000.0)) % cycle();
        }
        [[nodiscard]] std::size_t cue_at(std::uint64_t offset) const noexcept {
            return static_cast<std::size_t>(std::upper_bound(cues.begin(), cues.end(), offset,
                [](std::uint64_t value, const Cue &cue) { return value < cue.end; }) - cues.begin());
        }
        [[nodiscard]] std::uint64_t cue_start(std::size_t i) const noexcept {
            return i == 0 ? 0 : cues[i - 1].end;
        }
    };
    std::unordered_map<world::PersistentId, Program, world::PersistentIdHash> programs;
    std::unordered_map<world::PersistentId, detail::Powertrain, world::PersistentIdHash> motors;
    std::vector<float> stereo_bus;
    AudioOutput output;
    double remainder = 0;
    std::uint64_t audio_frame_clock = 0;
    bool current() const { return world && world->presentation_revision() == revision; }
    AudioObservation observed_audio(const world::AudioEmitter &p, world::EntityId e, world::PersistentId id) const {
        AudioObservation o;
        o.output_active = output.active();
        o.delivered_frames = output.delivered();
        o.underrun_frames = output.underruns();
        const auto sound = sounds.find(p.sound);
        if (sound == sounds.end())
            return o;
        o.duration = static_cast<double>(sound->second.samples.size()) / 48000;
        if (!p.playing)
            return o;
        const auto program = programs.find(id);
        if (program != programs.end() && program->second.listener_relative) {
            const auto centered_gain = p.gain * std::sqrt(0.5F);
            o.left_gain = centered_gain;
            o.right_gain = centered_gain;
            return o;
        }
        if (!active(*world, e))
            return o;
        const auto source = world->spatial_state(e);
        const auto listener = world->primary_camera();
        const auto camera = listener ? world->spatial_state(*listener) : std::nullopt;
        if (!source || !camera)
            return o;
        const double x = source->global_position.x - camera->global_position.x,
                     y = source->global_position.y - camera->global_position.y,
                     z = source->global_position.z - camera->global_position.z;
        const double distance = std::hypot(x, y, z);
        o.distance = static_cast<float>(
            std::min(distance, static_cast<double>(std::numeric_limits<float>::max())));
        if (!std::isfinite(distance) || distance >= p.max_distance)
            return o;
        const auto q =
            world->authored_transform(*listener).value_or(world::AuthoredTransform{}).rotation;
        const auto m = math::rotation({q.x, q.y, q.z, q.w});
        const double pan =
            distance > 1e-6
                ? std::clamp((x * m(0, 0) + y * m(1, 0) + z * m(2, 0)) / distance, -1.0, 1.0)
                : 0;
        const double gain =
            p.gain *
            std::min(1.0, static_cast<double>(p.reference_distance) /
                              std::max(distance, static_cast<double>(p.reference_distance))) *
            (1 - distance / p.max_distance);
        o.left_gain = static_cast<float>(gain * std::sqrt(0.5 * (1 - pan)));
        o.right_gain = static_cast<float>(gain * std::sqrt(0.5 * (1 + pan)));
        return o;
    }
};
System::System() : impl_(std::make_unique<Impl>()) {}
System::~System() = default;
bool System::enabled() const noexcept { return impl_->has_components; }
bool System::reset(world::World &w, const std::filesystem::path &root, std::string *d) {
    if(!w.articulated_solver_clear())return fail(d,"Cannot reset presentation during articulated ownership.");
    auto next = std::make_unique<Impl>();
    next->world = &w;
    next->revision = w.presentation_revision();
    const auto snapshot = w.snapshot();
    for (const auto &e : snapshot.entities) {
        const auto owner = *w.find(e.persistent_id);
        if (e.animation)
            next->roots.push_back({e.persistent_id, owner});
        if (e.audio_emitter)
            next->emitters.push_back({e.persistent_id, owner});
        if (e.rig_part)
            next->parts.push_back({e.persistent_id, owner, *e.rig_part});
    }
    if (next->roots.size() > 256 || next->parts.size() > 4096 || next->emitters.size() > 128)
        return fail(d,
                    "Presentation scene capacity exceeded (256 roots, 4096 parts, 128 emitters).");
    next->has_components = !next->roots.empty() || !next->emitters.empty() || !next->parts.empty();
    if (next->has_components) {
        std::error_code error;
        if (root.empty() || !std::filesystem::is_directory(root, error))
            return fail(d, "Presentation assets require a cooked content directory.");
        std::filesystem::recursive_directory_iterator it(
            root, std::filesystem::directory_options::skip_permission_denied, error),
            end;
        ContentBudget budget;
        for (; !error && it != end; it.increment(error)) {
            if (!it->is_regular_file() || it->is_symlink())
                continue;
            const auto ext = it->path().extension();
            if (ext == ".vrigc" || ext == ".vpcmc") {
                const auto bytes = it->file_size(error);
                if (error || !budget.admit(ext == ".vrigc", bytes))
                    return fail(d,
                                "Cooked presentation asset budget exceeded (64 MiB rigs, 96 MiB PCM, 512 files total).");
            }
            if (ext == ".vrigc") {
                auto rig = read_rig(it->path(), d);
                if (!rig || !next->rigs.emplace(rig->id, std::move(*rig)).second)
                    return fail(d, "Invalid/duplicate cooked rig.");
            } else if (ext == ".vpcmc") {
                auto sound = read_pcm(it->path(), d);
                if (!sound || !next->sounds.emplace(sound->id, std::move(*sound)).second)
                    return fail(d, "Invalid/duplicate cooked sound.");
            }
        }
        if (error)
            return fail(d, "Could not enumerate presentation assets.");
        for (const auto &r : next->roots) {
            const auto p = *w.animation(r.entity);
            const auto rig = next->rigs.find(p.rig);
            if (rig == next->rigs.end() || (p.clip >= rig->second.clips.size() || (p.blend_weight > 0 && p.blend_clip >= rig->second.clips.size())))
                return fail(d, "Animation references a missing rig or clip.");
            std::vector<Pose> checked;
            if (!sample_world_pose(w, r.entity, rig->second, p.clip, p.time, checked))
                return fail(d, "Invalid physical/animated rig pose.");
        }
        for (const auto &record : snapshot.physical_rig_bindings) {
            const auto root = w.find(record.binding.root);
            const auto animation = root ? w.animation(*root) : std::nullopt;
            const auto rig = animation ? next->rigs.find(animation->rig) : next->rigs.end();
            if (rig == next->rigs.end() || record.binding.node >= rig->second.nodes.size())
                return fail(d, "Physical rig node is out of range.");
        }
        for (const auto &e : next->emitters)
            if (!next->sounds.contains(w.audio_emitter(e.entity)->sound))
                return fail(d, "Emitter references a missing sound.");
        for (const auto &p : next->parts) {
            const auto r = w.find(p.binding.root);
            const auto a = r ? w.animation(*r) : std::nullopt;
            const auto rig = a ? next->rigs.find(a->rig) : next->rigs.end();
            if (rig == next->rigs.end() || p.binding.node >= rig->second.nodes.size())
                return fail(d, "Rig part node is out of range.");
            const auto mesh = rig->second.nodes[p.binding.node].mesh;
            const auto bound = w.resource_reference(p.entity, world::ResourceRole::render_mesh);
            if (mesh.valid() ? bound != mesh : bound.has_value())
                return fail(d, "Rig part mesh binding disagrees with imported rig.");
        }
    }
    impl_ = std::move(next);
    return advance(0, d);
}
bool System::submit_stereo(std::span<const float> samples) {
    if (!impl_->current() || !enabled() || samples.empty() || samples.size()>24000U || samples.size()%2U)
        return false;
    for(float v:samples) if(!std::isfinite(v) || std::abs(v)>1.F) return false;
    impl_->stereo_bus.assign(samples.begin(),samples.end());
    return true;
}
std::vector<float> System::render_audio(std::size_t frames) const {
    return mix_audio(frames, false);
}
std::vector<float> System::mix_audio(std::size_t frames, bool stage) const {
    if (frames > 12000 || !impl_->current())
        return {};
    std::vector<float> stereo(frames * 2, 0);
    for (const auto &e : impl_->emitters) {
        const auto p = impl_->world->audio_emitter(e.entity);
        if (!p)
            continue;
        const auto sound = impl_->sounds.find(p->sound);
        if (sound == impl_->sounds.end())
            continue;
        if (const auto motor = impl_->motors.find(e.id); motor != impl_->motors.end()) {
            auto spatial = *p;
            spatial.gain = 1; // The voice ramps master gain along with RPM.
            const auto pan = impl_->observed_audio(spatial, e.entity, e.id);
            auto& voice = motor->second;
            if (voice.spatial || pan.left_gain != 0 || pan.right_gain != 0) {
                const auto next = voice.mix(stereo, p->time, pan.left_gain, pan.right_gain,
                                            p->playing && active(*impl_->world, e.entity));
                if (stage) voice.pending = next;
            }
            continue;
        }
        const auto o = impl_->observed_audio(*p, e.entity, e.id);
        if (o.left_gain == 0 && o.right_gain == 0)
            continue;
        if (const auto program = impl_->programs.find(e.id); program != impl_->programs.end()) {
            const auto &sequence = program->second;
            const auto start = sequence.frame(p->time);
            auto cue = sequence.cue_at(start);
            auto offset = start - sequence.cue_start(cue);
            std::size_t written = 0;
            while (written < frames) {
                const auto &samples = sequence.cues[cue].sound->samples;
                const auto count = std::min(frames - written, samples.size() - static_cast<std::size_t>(offset));
                for (std::size_t i = 0; i < count; ++i) {
                    const float value = samples[static_cast<std::size_t>(offset) + i];
                    stereo[(written + i) * 2] += value * o.left_gain;
                    stereo[(written + i) * 2 + 1] += value * o.right_gain;
                }
                written += count;
                cue = (cue + 1U) % sequence.cues.size();
                offset = 0;
            }
            continue;
        }
        const auto &samples = sound->second.samples;
        for (std::size_t i = 0; i < frames; ++i) {
            double position = p->time * 48000 + static_cast<double>(i) * p->pitch;
            if (p->looping)
                position = std::fmod(position, static_cast<double>(samples.size()));
            if (position >= static_cast<double>(samples.size()))
                break;
            const auto first = static_cast<std::size_t>(position);
            const auto second = first + 1 < samples.size() ? first + 1 : (p->looping ? 0 : first);
            const auto fraction = static_cast<float>(position - static_cast<double>(first));
            const float value = samples[first] * (1 - fraction) + samples[second] * fraction;
            stereo[i * 2] += value * o.left_gain;
            stereo[i * 2 + 1] += value * o.right_gain;
        }
    }
    // Keep previews idempotent. Soft knee only on the opt-in bus, before
    // the final hardware clamp. Leave quiet program material uncompressed.
    for(std::size_t i=0;i<std::min(stereo.size(),impl_->stereo_bus.size());++i) {
        const float x=stereo[i]+impl_->stereo_bus[i];
        stereo[i]=std::abs(x)<.82F?x:std::copysign(.82F+.18F*std::tanh((std::abs(x)-.82F)/.18F),x);
    }
    for (auto &v : stereo)
        v = std::clamp(v, -1.0F, 1.0F);
    return stereo;
}
bool System::advance(double seconds, std::string *d) {
    return advance_timed(seconds, seconds, d);
}
bool System::advance_timed(double seconds, double audio_seconds, std::string *d) {
    if (!impl_->current()) {
        stop_audio();
        return fail(d, "Presentation structure changed; reset the presentation service.");
    }
    if (!std::isfinite(seconds) || seconds < 0 || seconds > 0.25 ||
        !std::isfinite(audio_seconds) || audio_seconds < 0 || audio_seconds > 0.25)
        return fail(d, "Presentation delta must be finite in [0,0.25].");
    if (!enabled())
        return true;
    struct Change {
        world::EntityId entity;
        world::SpatialState spatial;
        world::AuthoredTransform transform;
    };
    std::vector<Change> changes;
    std::vector<std::pair<world::EntityId, world::AnimationPlayer>> players;
    std::vector<std::pair<world::EntityId, world::AudioEmitter>> emitters;
    for (const auto &root : impl_->roots) {
        // Freeze base motion and persistent rig-part transforms while the
        // actual solver owns this root. Renderer/readback use current overlay;
        // unrelated roots and audio continue normally.
        if(const auto physical=impl_->world->articulated_pose(root.entity)){
            // Recovering ownership stays reserved while the actual
            // presentation service validates and publishes every rig part
            // from the reviewed staged return animation. No base frame
            // sneaks into rendering or checkpoints mid-transition.
            if(physical->phase==world::ArticulatedPosePhase::return_verification&&physical->return_prepared&&!physical->return_presentation_ready){
                const auto player=impl_->world->animation(root.entity);const auto spatial=impl_->world->spatial_state(root.entity);
                if(!player||!spatial||player->rig!=physical->rig)return fail(d,"Articulated return root unavailable.");
                const auto r=impl_->rigs.find(player->rig);
                if(r==impl_->rigs.end())return fail(d,"Articulated return rig unavailable.");
                const auto& rig=r->second;
                std::vector<Pose> pose;
                const bool sampled=player->blend_weight>0?sample_blended_pose(rig,player->clip,player->time,player->blend_clip,player->blend_time,player->blend_weight,pose):
                    sample_pose(rig,player->clip,player->time,pose);
                if(!sampled)return fail(d,"Articulated return animation unavailable.");
                const auto transform=root_pose(*impl_->world,root.entity);
                std::vector<world::ArticulatedReturnPart> parts;
                for(const auto& part:impl_->parts)if(part.binding.root==root.id){
                    if(impl_->world->find(part.id)!=part.entity||impl_->world->rig_part(part.entity)!=part.binding||
                       part.binding.node>=rig.nodes.size())return fail(d,"Articulated return part identity changed.");
                    const auto mesh=rig.nodes[part.binding.node].mesh;
                    const auto bound=impl_->world->resource_reference(part.entity,world::ResourceRole::render_mesh);
                    if(mesh.valid()?bound!=mesh:bound.has_value())return fail(d,"Articulated return part mesh changed.");
                    const auto result=find_skin(rig,part.binding.node)?transform:compose(transform,pose[part.binding.node]);
                    const auto point=spatial->global_position;
                    parts.push_back({part.entity,{{point.x+result.translation.x,point.y+result.translation.y,point.z+result.translation.z},spatial->region},
                        {{result.rotation.x,result.rotation.y,result.rotation.z,result.rotation.w},{result.scale,result.scale,result.scale}}});
                }
                if(!impl_->world->publish_articulated_return_parts(root.entity,physical->activation,parts))
                    return fail(d,"Could not publish complete articulated return parts.");
            }
            continue;
        }
        auto p = impl_->world->animation(root.entity);
        if (!p)
            return fail(d, "Animation root is missing.");
        const auto rig = impl_->rigs.find(p->rig);
        if (rig == impl_->rigs.end() || p->clip >= rig->second.clips.size())
            return fail(d, "Animation clip is invalid.");
        if (!active(*impl_->world, root.entity))
            continue;
        const auto &clip = rig->second.clips[p->clip];
        if (p->playing) {
            p->time += seconds * p->rate;
            if (p->looping)
                p->time = std::fmod(p->time, clip.duration);
            else if (p->time >= clip.duration) {
                p->time = clip.duration;
                p->playing = false;
            }
        }
        if (p->blend_weight > 0) {
            if (p->blend_clip >= rig->second.clips.size()) return fail(d, "Invalid blend clip.");
            const auto duration = rig->second.clips[p->blend_clip].duration;
            if (p->playing) p->blend_time += seconds * p->rate;
            p->blend_time = p->looping ? std::fmod(p->blend_time, duration)
                                     : std::min(p->blend_time, duration);
        }
        std::vector<Pose> pose;
        if (!sample_world_pose(*impl_->world, root.entity, rig->second, *p, pose))
            return fail(d, "Invalid evaluated rig pose.");
        const auto spatial = impl_->world->spatial_state(root.entity);
        const auto transform = root_pose(*impl_->world, root.entity);
        if (!spatial)
            return fail(d, "Animation root is not spatial.");
        for (const auto &part : impl_->parts)
            if (part.binding.root == root.id) {
                if (impl_->world->find(part.id) != part.entity ||
                    impl_->world->rig_part(part.entity) != part.binding)
                    return fail(d, "Rig-part identity changed.");
                const auto mesh = rig->second.nodes[part.binding.node].mesh;
                const auto bound =
                    impl_->world->resource_reference(part.entity, world::ResourceRole::render_mesh);
                if (mesh.valid() ? bound != mesh : bound.has_value())
                    return fail(d, "Rig-part mesh changed.");
                const auto global = find_skin(rig->second, part.binding.node)
                                        ? transform
                                        : compose(transform, pose[part.binding.node]);
                world::SpatialState location{{spatial->global_position.x + global.translation.x,
                                              spatial->global_position.y + global.translation.y,
                                              spatial->global_position.z + global.translation.z},
                                             spatial->region};
                world::AuthoredTransform authored{
                    {global.rotation.x, global.rotation.y, global.rotation.z, global.rotation.w},
                    {global.scale, global.scale, global.scale}};
                if (!world::finite(location.global_position) || !world::valid(authored))
                    return fail(d, "Evaluated rig pose exceeds World bounds.");
                changes.push_back({part.entity, location, authored});
            }
        players.emplace_back(root.entity, *p);
    }
    const double wanted = audio_seconds * 48000 + impl_->remainder;
    const auto frames = static_cast<std::size_t>(wanted);
    if (frames > std::numeric_limits<std::uint64_t>::max() - impl_->audio_frame_clock)
        return fail(d, "Audio sample clock exhausted.");
    for (const auto &e : impl_->emitters) {
        auto p = impl_->world->audio_emitter(e.entity);
        if (!p)
            return fail(d, "Audio emitter is missing.");
        const auto sound = impl_->sounds.find(p->sound);
        if (sound == impl_->sounds.end())
            return fail(d, "Sound asset is missing.");
        if (const auto program = impl_->programs.find(e.id); program != impl_->programs.end()) {
            // Mute, distance, inactive regions and offline slowdown cannot park a broadcast.
            const auto &sequence = program->second;
            const auto frame = (sequence.frame(p->time) + frames) % sequence.cycle();
            p->time = static_cast<double>(frame) / 48000.0;
        } else if (audio_seconds > 0 && p->playing && active(*impl_->world, e.entity)) {
            // reset() runs a zero-time presentation evaluation before the game
            // can rebind programs. Preserve the saved timeline phase until then.
            const double duration = static_cast<double>(sound->second.samples.size()) / 48000;
            if (const auto motor = impl_->motors.find(e.id); motor != impl_->motors.end()) {
                p->time += motor->second.advance(frames);
                emitters.emplace_back(e.entity, *p);
                continue;
            }
            p->time += audio_seconds * p->pitch;
            if (p->looping)
                p->time = std::fmod(p->time, duration);
            else if (p->time >= duration) {
                p->time = duration;
                p->playing = false;
            }
        }
        emitters.emplace_back(e.entity, *p);
    }
    const auto mixed = mix_audio(frames, true);
    for (const auto &c : changes)
        if (!impl_->world->set_spatial_state(c.entity, c.spatial) ||
            !impl_->world->set_authored_transform(c.entity, c.transform))
            return fail(d, "Could not publish rig part pose.");
    for (const auto &[e, p] : players)
        if (!impl_->world->set_animation(e, p))
            return fail(d, "Could not publish animation clock.");
    for (const auto &[e, p] : emitters)
        if (!impl_->world->set_audio_emitter(e, p))
            return fail(d, "Could not publish sound clock.");
    impl_->remainder = wanted - static_cast<double>(frames);
    impl_->audio_frame_clock += frames;
    if(frames) impl_->stereo_bus.clear();
    if (frames)
        for (auto& [id, voice] : impl_->motors) {
            voice.from = voice.to;
            voice.path = voice.target;
            if (voice.spatial) voice.history = voice.pending;
            if (voice.room) voice.room->commit();
        }
    impl_->output.push(mixed);
    return true;
}
bool System::control_animation(world::PersistentId id, std::uint32_t clip, float rate, bool playing,
                               bool looping, bool restart) {
    if (!impl_->current())
        return false;
    const auto entity = impl_->world->find(id);
    if(entity&&impl_->world->articulated_owned(*entity))return false;
    auto p = entity ? impl_->world->animation(*entity) : std::nullopt;
    if (!p)
        return false;
    const auto rig = impl_->rigs.find(p->rig);
    if (rig == impl_->rigs.end() || clip >= rig->second.clips.size())
        return false;
    if (p->clip != clip || restart)
        p->time = 0;
    p->clip = clip;
    p->blend_weight = 0;
    p->rate = rate;
    p->playing = playing;
    p->looping = looping;
    return impl_->world->set_animation(*entity, *p);
}
std::optional<Pose> System::node_pose(world::PersistentId id, std::uint32_t node, bool physical) const {
    if (!impl_->current()) return std::nullopt;
    const auto entity = impl_->world->find(id);
    const auto p = entity ? impl_->world->animation(*entity) : std::nullopt;
    if (!p) return std::nullopt;
    const auto rig = impl_->rigs.find(p->rig);
    if (rig == impl_->rigs.end() || node >= rig->second.nodes.size()) return std::nullopt;
    std::vector<Pose> pose;
    const bool ok = physical
        ? sample_world_pose(*impl_->world, *entity, rig->second, p->clip, p->time, pose)
        : p->blend_weight > 0
            ? sample_blended_pose(rig->second,p->clip,p->time,p->blend_clip,p->blend_time,p->blend_weight,pose)
            : sample_pose(rig->second,p->clip,p->time,pose);
    return ok ? std::optional<Pose>{pose[node]} : std::nullopt;
}
bool System::bound_to(const world::World& world) const noexcept {return impl_->world==&world&&impl_->current();}
std::optional<Pose> System::visual_node_pose(world::PersistentId id,std::uint32_t node) const {
    if(!impl_->current())return std::nullopt;
    const auto entity=impl_->world->find(id);
    const auto p=entity?impl_->world->animation(*entity):std::nullopt;
    if(!p)return std::nullopt;
    const auto rig=impl_->rigs.find(p->rig);
    if(rig==impl_->rigs.end()||node>=rig->second.nodes.size())return std::nullopt;
    std::vector<Pose> pose;
    if(!sample_world_visual_pose(*impl_->world,*entity,rig->second,*p,pose))return std::nullopt;
    return pose[node];
}
bool System::can_sample_animation(world::PersistentId id,const world::AnimationPlayer& intent) const {
    std::vector<Pose> poses;
    return sample_animation_intent(id,intent,poses);
}
bool System::sample_animation_intent(world::PersistentId id,const world::AnimationPlayer& intent,std::vector<Pose>& poses) const {
    poses.clear();
    if(!impl_->current()||!world::valid(intent))return false;
    const auto entity=impl_->world->find(id);
    const auto live=entity?impl_->world->animation(*entity):std::nullopt;
    if(!live||live->rig!=intent.rig)return false;
    const auto rig=impl_->rigs.find(intent.rig);
    if(rig==impl_->rigs.end()||intent.clip>=rig->second.clips.size()||
       (intent.blend_weight>0&&intent.blend_clip>=rig->second.clips.size()))return false;
    return intent.blend_weight>0
        ? sample_blended_pose(rig->second,intent.clip,intent.time,intent.blend_clip,intent.blend_time,intent.blend_weight,poses)
        : sample_pose(rig->second,intent.clip,intent.time,poses);
}
bool System::set_visual_rotations(world::PersistentId id,std::span<const world::LocalVisualRotationOffset> offsets) {
    if(!impl_->current()||offsets.size()>world::max_visual_rotation_offsets)return false;
    const auto entity=impl_->world->find(id);
    const auto p=entity?impl_->world->animation(*entity):std::nullopt;
    if(!p||impl_->world->articulated_owned(*entity)||!active(*impl_->world,*entity))return false;
    const auto rig=impl_->rigs.find(p->rig);
    if(rig==impl_->rigs.end())return false;
    if(offsets.empty())return impl_->world->store_visual_rotations(*entity,offsets);
    const auto physical=impl_->world->physical_rig_bindings(id);
    std::vector<std::uint32_t> protected_nodes;protected_nodes.reserve(physical.size());
    for(const auto& r:physical)protected_nodes.push_back(r.binding.node);
    std::vector<Pose> base,checked;
    if(!sample_world_pose(*impl_->world,*entity,rig->second,*p,base)||
       !apply_local_visual_rotation_offsets(rig->second,base,offsets,protected_nodes,checked))return false;
    return impl_->world->store_visual_rotations(*entity,offsets);
}
bool System::control_animation_mix(world::PersistentId id, std::uint32_t clip,
                                   std::uint32_t other, float weight, float rate) {
    if (!impl_->current() || !std::isfinite(weight) || weight < 0 || weight > 1 ||
        !std::isfinite(rate) || rate < 0 || rate > 8) return false;
    const auto entity = impl_->world->find(id);
    if(entity&&impl_->world->articulated_owned(*entity))return false;
    auto p = entity ? impl_->world->animation(*entity) : std::nullopt;
    if (!p) return false;
    const auto rig = impl_->rigs.find(p->rig);
    if (rig == impl_->rigs.end() || clip >= rig->second.clips.size() ||
        other >= rig->second.clips.size()) return false;
    const bool promotes_blended_clip = p->blend_weight > 0 && p->blend_clip == clip;
    const bool keeps_previous_base = p->clip == other;
    const double base_time = p->time;
    if (p->clip != clip)
        p->time = promotes_blended_clip ? p->blend_time : 0;
    if (p->blend_clip != other) {
        if (keeps_previous_base) {
            p->blend_time = base_time;
        } else if (promotes_blended_clip) {
            // When a shared gait becomes primary, start the incoming gait
            // at its corresponding contact phase instead of at heel strike.
            const auto phase = p->time / rig->second.clips[clip].duration;
            p->blend_time = phase * rig->second.clips[other].duration;
        } else {
            p->blend_time = 0;
        }
    }
    p->clip = clip; p->blend_clip = other; p->blend_weight = weight;
    p->rate = rate; p->playing = true; p->looping = true;
    return impl_->world->set_animation(*entity, *p);
}
bool System::control_audio(world::PersistentId id, float gain, float pitch, bool playing,
                           bool restart) {
    if (!impl_->current())
        return false;
    const auto entity = impl_->world->find(id);
    auto p = entity ? impl_->world->audio_emitter(*entity) : std::nullopt;
    if (!p)
        return false;
    if (impl_->motors.contains(id)) return false;
    if (impl_->programs.contains(id) && (!playing || restart || pitch != 1.0F))
        return false; // Bound programs accept gain changes, not transport changes.
    p->gain = gain;
    p->pitch = pitch;
    p->playing = playing;
    if (restart)
        p->time = 0;
    return impl_->world->set_audio_emitter(*entity, *p);
}
std::optional<AnimationObservation> System::animation(world::PersistentId id) const {
    if (!impl_->current())
        return std::nullopt;
    const auto e = impl_->world->find(id);
    const auto p = e ? impl_->world->animation(*e) : std::nullopt;
    if (!p)
        return std::nullopt;
    const auto r = impl_->rigs.find(p->rig);
    if (r == impl_->rigs.end() || p->clip >= r->second.clips.size())
        return std::nullopt;
    const auto count = std::count_if(impl_->parts.begin(), impl_->parts.end(),
                                     [&](const auto &part) { return part.binding.root == id; });
    AnimationObservation observation{r->second.clips[p->clip].name,
                                     r->second.clips[p->clip].duration, r->second.nodes.size(),
                                     static_cast<std::size_t>(count)};
    observation.skin_count = r->second.skins.size();
    for (const auto &skin : r->second.skins) {
        observation.joint_count += skin.joints.size();
        observation.weighted_vertices += skin.vertices.size();
    }
    return observation;
}
bool System::bind_motor(world::PersistentId output, std::span<const MotorLayer> layers, float rpm) {
    if (!impl_->current() || layers.empty() || layers.size() > max_motor_layers ||
        !std::isfinite(rpm) || rpm < 100 || rpm > 30000 || impl_->programs.contains(output)) return false;
    const auto entity = impl_->world->find(output);
    auto p = entity ? impl_->world->audio_emitter(*entity) : std::nullopt;
    if (!p) return false;
    detail::Powertrain voice;
    for (const auto& layer : layers) {
        const auto sound = impl_->sounds.find(layer.sound);
        if (sound == impl_->sounds.end() || !voice.add(sound->second, layer)) return false;
    }
    if (voice.banks[0].empty() || voice.banks[1].empty()) return false;
    p->playing = p->looping = true;
    p->pitch = 1;
    voice.from = voice.to = {rpm, 0, 0, p->gain};
    auto [it, added] = impl_->motors.try_emplace(output);
    if (!impl_->world->set_audio_emitter(*entity, *p)) {
        if (added) impl_->motors.erase(it);
        return false;
    }
    it->second = std::move(voice);
    return true;
}
bool System::control_motor(world::PersistentId output, float rpm, float load, float boost, float gain) {
    const auto unit = [](float v) { return v >= 0 && v <= 1; };
    if (!impl_->current() || !std::isfinite(rpm) || rpm < 100 || rpm > 30000 ||
        !unit(load) || !unit(boost) || !unit(gain)) return false;
    const auto voice = impl_->motors.find(output);
    const auto entity = impl_->world->find(output);
    auto p = entity ? impl_->world->audio_emitter(*entity) : std::nullopt;
    if (!p || voice == impl_->motors.end()) return false;
    p->gain = gain;
    if (!impl_->world->set_audio_emitter(*entity, *p)) return false;
    voice->second.to = {rpm, load, boost, gain};
    return true;
}
bool System::motor_room(world::PersistentId output,float send,float decay) {
    if(!impl_->current() || !(send>=0 && send<=1 && decay>=0 && decay<=.88F))return false;
    const auto it=impl_->motors.find(output);
    if(it==impl_->motors.end() || !it->second.spatial)return false;
    auto& voice=it->second;
    if(!voice.room && send>0)voice.room=std::make_unique<detail::MotorRoom>();
    if(voice.room){voice.room->send=send;voice.room->decay=decay;}
    return true;
}
bool System::motor_path(world::PersistentId output, float radial, float cabin, float cutoff) {
    if (!impl_->current() || !(radial >= -150 && radial <= 150 && cabin >= 0 && cabin <= 1 &&
                               cutoff >= 50 && cutoff <= 24000)) return false;
    const auto it = impl_->motors.find(output);
    if (it == impl_->motors.end()) return false;
    auto& voice = it->second;
    voice.target = {343.F / (343.F + radial), cabin,
                    cutoff == 24000 ? 1.F : -std::expm1(-6.2831853F * cutoff / 48000.F)};
    voice.spatial = true;
    return true;
}
bool System::motor_take(world::PersistentId output, world::ResourceId sound, float seconds, float blend) {
    if (!impl_->current() || !(blend >= 0 && blend <= 1)) return false;
    const auto it = impl_->motors.find(output);
    const auto pcm = impl_->sounds.find(sound);
    const double frame = static_cast<double>(seconds) * 48000;
    if (it == impl_->motors.end() || pcm == impl_->sounds.end() ||
        !(frame >= 4800 && frame + 4800 <= static_cast<double>(pcm->second.samples.size()))) return false;
    it->second.take = {&pcm->second, frame, blend};
    it->second.spatial = true;
    return true;
}
bool System::motor_cue(world::PersistentId output, world::ResourceId sound, float gain) {
    if (!impl_->current() || !(gain >= 0 && gain <= 1)) return false;
    const auto it = impl_->motors.find(output);
    const auto pcm = impl_->sounds.find(sound);
    if (it == impl_->motors.end() || pcm == impl_->sounds.end() || pcm->second.samples.empty()) return false;
    auto& voice = it->second;
    voice.spatial = true;
    voice.history.cue = gain > 0 ? &pcm->second : nullptr;
    voice.history.position = 0;
    voice.history.level = gain;
    return true;
}
bool System::bind_audio_program(world::PersistentId output,
                                std::span<const world::PersistentId> cues,
                                std::uint64_t initial_phase_frames) {
    if (!impl_->current() || impl_->motors.contains(output) || cues.empty() || cues.size() > max_audio_program_cues)
        return false;
    const auto entity = impl_->world->find(output);
    auto emitter = entity ? impl_->world->audio_emitter(*entity) : std::nullopt;
    if (!emitter)
        return false;
    Impl::Program sequence;
    sequence.cues.reserve(cues.size());
    std::uint64_t end = 0;
    for (const auto id : cues) {
        const auto cue = impl_->world->find(id);
        const auto field = cue ? impl_->world->audio_emitter(*cue) : std::nullopt;
        const auto sound = field ? impl_->sounds.find(field->sound) : impl_->sounds.end();
        if (sound == impl_->sounds.end() || sound->second.samples.empty())
            return false;
        end += sound->second.samples.size();
        sequence.cues.push_back({&sound->second, end});
    }
    const auto phase = emitter->playing
        ? sequence.frame(emitter->time)
        : (initial_phase_frames % sequence.cycle() + impl_->audio_frame_clock % sequence.cycle()) %
            sequence.cycle();
    emitter->time = static_cast<double>(phase) / 48000.0;
    emitter->playing = true;
    emitter->looping = true;
    emitter->pitch = 1.0F;
    auto [entry, inserted] = impl_->programs.try_emplace(output);
    if (!impl_->world->set_audio_emitter(*entity, *emitter)) {
        if (inserted) impl_->programs.erase(entry);
        return false;
    }
    entry->second = std::move(sequence);
    return true;
}
bool System::set_audio_program_listener_relative(world::PersistentId output, bool enabled) {
    if (!impl_->current()) return false;
    const auto program = impl_->programs.find(output);
    if (program == impl_->programs.end()) return false;
    program->second.listener_relative = enabled;
    return true;
}
std::optional<AudioProgramObservation> System::audio_program(world::PersistentId output) const {
    if (!impl_->current())
        return std::nullopt;
    const auto it = impl_->programs.find(output);
    const auto entity = impl_->world->find(output);
    const auto emitter = entity ? impl_->world->audio_emitter(*entity) : std::nullopt;
    if (it == impl_->programs.end() || !emitter)
        return std::nullopt;
    const auto &sequence = it->second;
    const auto frame = sequence.frame(emitter->time);
    const auto index = sequence.cue_at(frame);
    return AudioProgramObservation{
        .cue_index = static_cast<std::uint32_t>(index),
        .cue_count = static_cast<std::uint32_t>(sequence.cues.size()),
        .program_frame = frame,
        .cue_frame = frame - sequence.cue_start(index),
        .cycle_frames = sequence.cycle(),
    };
}
std::optional<AudioObservation> System::audio(world::PersistentId id) const {
    if (!impl_->current())
        return std::nullopt;
    const auto e = impl_->world->find(id);
    const auto p = e ? impl_->world->audio_emitter(*e) : std::nullopt;
    if (!p)
        return std::nullopt;
    auto observation = impl_->observed_audio(*p, *e, id);
    if (const auto program = impl_->programs.find(id); program != impl_->programs.end())
        observation.duration = static_cast<double>(program->second.cycle()) / 48000.0;
    return observation;
}
bool System::start_audio() { return start_audio(false); }
bool System::start_audio(bool synchronized) {
    return !impl_->emitters.empty() && impl_->output.start(synchronized);
}
void System::stop_audio() { impl_->output.stop(); }
} // namespace vice::presentation
