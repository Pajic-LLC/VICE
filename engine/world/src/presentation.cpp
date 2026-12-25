#include <algorithm>
#include <atomic>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <vice/world/world.hpp>
namespace vice::world {
namespace {
bool uniform(const std::optional<AuthoredTransform> &t) {
    return !t || (t->scale.x == t->scale.y && t->scale.x == t->scale.z);
}
} // namespace
bool World::advance_presentation_revision() noexcept {
    static std::atomic<std::uint64_t> next{1};
    auto v = next.load(std::memory_order_relaxed);
    for (;;) {
        if (v == std::numeric_limits<std::uint64_t>::max())
            return false;
        if (next.compare_exchange_weak(v, v + 1, std::memory_order_relaxed)) {
            presentation_revision_ = v;
            // Topology/service revision changes invalidate every previously
            // submitted transient visual batch; never resurrect it after a
            // rig or physical-binding change in the same update.
            clear_visual_rotations();
            return true;
        }
    }
}
void World::begin_visual_rotation_epoch() noexcept {
    if (visual_epoch_==std::numeric_limits<std::uint64_t>::max()) {visual_rotations_.clear();visual_epoch_=1;}
    else ++visual_epoch_;
    for(auto i=visual_rotations_.begin();i!=visual_rotations_.end();){
        // Retain at most previous-epoch entries so unchanged batches reuse
        // their revision, but a missing current batch samples base pose.
        if(visual_epoch_-i->second.epoch>1)i=visual_rotations_.erase(i);else ++i;
    }
}
void World::clear_visual_rotations() noexcept {visual_rotations_.clear();}
const World::EphemeralVisualRotations* World::current_visual_rotations(EntityId root) const noexcept {
    if(visual_rotations_.empty()||!visual_epoch_||!alive(root))return nullptr;
    const auto id=persistent_id(root);const auto player=animation(root);const auto spatial=spatial_state(root);
    if(!id||!player||!spatial)return nullptr;
    const auto current=region(spatial->region);
    if(!current||current->fidelity!=RegionFidelity::full)return nullptr;
    const auto it=visual_rotations_.find(*id);
    if(it==visual_rotations_.end())return nullptr;
    const auto& value=it->second;
    return value.epoch==visual_epoch_&&value.root==root&&value.rig==player->rig&&value.region==spatial->region?
        &value:nullptr;
}
std::span<const LocalVisualRotationOffset> World::visual_rotations(EntityId root) const noexcept {
    const auto* v=current_visual_rotations(root);return v?std::span<const LocalVisualRotationOffset>{v->offsets}:std::span<const LocalVisualRotationOffset>{};
}
std::uint64_t World::visual_rotation_revision(EntityId root) const noexcept {
    const auto* v=current_visual_rotations(root);return v?v->revision:0;
}
bool World::store_visual_rotations(EntityId root,std::span<const LocalVisualRotationOffset> offsets) {
    if(!visual_epoch_||!alive(root)||offsets.size()>max_visual_rotation_offsets)return false;
    const auto id=persistent_id(root);const auto player=animation(root);const auto spatial=spatial_state(root);
    if(!id||!player||!spatial)return false;
    const auto current=region(spatial->region);
    if(!current||current->fidelity!=RegionFidelity::full)return false;
    if(offsets.empty()){visual_rotations_.erase(*id);return true;}
    std::array<bool,128> seen{};
    for(const auto& v:offsets){const auto q=v.delta;
        const double n=double(q.x)*q.x+double(q.y)*q.y+double(q.z)*q.z+double(q.w)*q.w;
        if(v.node>=seen.size()||seen[v.node]||!std::isfinite(n)||std::abs(n-1)>.001||std::abs(q.w)<.707F)return false;
        seen[v.node]=true;
    }
    const auto old=visual_rotations_.find(*id);
    const auto equal=[](const LocalVisualRotationOffset& a,const LocalVisualRotationOffset& b){
        return a.node==b.node&&a.delta.x==b.delta.x&&a.delta.y==b.delta.y&&a.delta.z==b.delta.z&&a.delta.w==b.delta.w;
    };
    if(old!=visual_rotations_.end()&&old->second.root==root&&old->second.rig==player->rig&&old->second.region==spatial->region&&
       old->second.offsets.size()==offsets.size()&&std::equal(offsets.begin(),offsets.end(),old->second.offsets.begin(),equal)){
        old->second.epoch=visual_epoch_;return true;
    }
    if((old==visual_rotations_.end()&&visual_rotations_.size()>=64)||visual_serial_==std::numeric_limits<std::uint64_t>::max())return false;
    EphemeralVisualRotations next{root,player->rig,spatial->region,visual_epoch_,visual_serial_+1,
        std::vector<LocalVisualRotationOffset>(offsets.begin(),offsets.end())};
    visual_rotations_.insert_or_assign(*id,std::move(next));++visual_serial_;return true;
}
bool validate_presentation(const WorldSnapshot &s, std::string *d) {
    if (std::none_of(s.entities.begin(), s.entities.end(),
                     [](const auto &e) { return e.animation || e.rig_part || e.audio_emitter; }))
        return true;
    const auto fail = [&](const char *v) {
        if (d)
            *d = v;
        return false;
    };
    std::unordered_map<PersistentId, const SnapshotEntity *, PersistentIdHash> roots;
    for (const auto &e : s.entities)
        if (e.animation) {
            if (!valid(*e.animation) || !e.spatial_state || e.rig_part ||
                !uniform(e.authored_transform) ||
                std::find(s.resources.begin(), s.resources.end(), e.animation->rig) ==
                    s.resources.end())
                return fail("Invalid animation root/resource or nonuniform root scale.");
            roots.emplace(e.persistent_id, &e);
        }
    std::unordered_map<PersistentId, std::unordered_set<std::uint32_t>, PersistentIdHash> nodes;
    for (const auto &e : s.entities) {
        if (e.rig_part &&
            (!valid(*e.rig_part) || !e.spatial_state || e.rigid_box || e.character || e.animation ||
             e.rig_part->root == e.persistent_id || !roots.contains(e.rig_part->root) ||
             !nodes[e.rig_part->root].insert(e.rig_part->node).second))
            return fail("Invalid or duplicate rig-part binding; parts must be nonphysical spatial "
                        "entities.");
        if (e.audio_emitter && (!valid(*e.audio_emitter) || !e.spatial_state ||
                                std::find(s.resources.begin(), s.resources.end(),
                                          e.audio_emitter->sound) == s.resources.end()))
            return fail("Invalid audio emitter or sound resource.");
    }
    return true;
}
bool World::has_rig_parts(EntityId e) const noexcept {
    if (!alive(e))
        return false;
    if (has_physical_rig_bindings(*persistent_id(e)))
        return true;
    for (const auto &s : slots_)
        if (s.alive && s.rig_part && s.rig_part->root == slots_[e.index].persistent_id)
            return true;
    return false;
}
bool World::set_animation(EntityId e, const AnimationPlayer &p) {
    if (!alive(e) || !valid(p) || !find_resource(p.rig) || !slots_[e.index].spatial_state ||
        slots_[e.index].rig_part || !uniform(slots_[e.index].authored_transform))
        return false;
    auto &old = slots_[e.index].animation;
    if (old == p)
        return true;
    if ((!old || old->rig != p.rig) && !advance_presentation_revision())
        return false;
    old = p;
    return true;
}
bool World::clear_animation(EntityId e) {
    if (!alive(e) || has_rig_parts(e))
        return false;
    auto &p = slots_[e.index].animation;
    if (p) {
        if (!advance_presentation_revision())
            return false;
        p.reset();
    }
    return true;
}
std::optional<AnimationPlayer> World::animation(EntityId e) const noexcept {
    return alive(e) ? slots_[e.index].animation : std::nullopt;
}
bool World::set_rig_part(EntityId e, const RigPart &p) {
    if (!alive(e) || !valid(p) || !slots_[e.index].spatial_state || slots_[e.index].rigid_box ||
        slots_[e.index].character || slots_[e.index].animation)
        return false;
    const auto root = find(p.root);
    if (!root || *root == e || !animation(*root))
        return false;
    for (const auto &s : slots_)
        if (s.alive && s.persistent_id != slots_[e.index].persistent_id && s.rig_part == p)
            return false;
    auto &old = slots_[e.index].rig_part;
    if (old == p)
        return true;
    if (!advance_presentation_revision())
        return false;
    old = p;
    return true;
}
bool World::clear_rig_part(EntityId e) {
    if (!alive(e))
        return false;
    auto &p = slots_[e.index].rig_part;
    if (p) {
        if (!advance_presentation_revision())
            return false;
        p.reset();
    }
    return true;
}
std::optional<RigPart> World::rig_part(EntityId e) const noexcept {
    return alive(e) ? slots_[e.index].rig_part : std::nullopt;
}
bool World::set_audio_emitter(EntityId e, const AudioEmitter &p) {
    if (!alive(e) || !valid(p) || !find_resource(p.sound) || !slots_[e.index].spatial_state)
        return false;
    auto &old = slots_[e.index].audio_emitter;
    if (old == p)
        return true;
    if ((!old || old->sound != p.sound) && !advance_presentation_revision())
        return false;
    old = p;
    return true;
}
bool World::clear_audio_emitter(EntityId e) {
    if (!alive(e))
        return false;
    auto &p = slots_[e.index].audio_emitter;
    if (p) {
        if (!advance_presentation_revision())
            return false;
        p.reset();
    }
    return true;
}
std::optional<AudioEmitter> World::audio_emitter(EntityId e) const noexcept {
    return alive(e) ? slots_[e.index].audio_emitter : std::nullopt;
}
std::string serialize_animation(const std::optional<AnimationPlayer> &p) {
    if (!p)
        return "null";
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << std::setprecision(17) << "{\"rig\":\"" << p->rig.value.to_string()
      << "\",\"clip\":" << p->clip << ",\"time\":" << p->time << ",\"rate\":" << p->rate
      << ",\"playing\":" << (p->playing ? "true" : "false")
      << ",\"looping\":" << (p->looping ? "true" : "false")
      << ",\"blend_clip\":" << p->blend_clip << ",\"blend_time\":" << p->blend_time
      << ",\"blend_weight\":" << p->blend_weight << '}';
    return o.str();
}
std::string serialize_rig_part(const std::optional<RigPart> &p) {
    if (!p)
        return "null";
    return "{\"root\":\"" + p->root.to_string() + "\",\"node\":" + std::to_string(p->node) + '}';
}
std::string serialize_audio_emitter(const std::optional<AudioEmitter> &p) {
    if (!p)
        return "null";
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << std::setprecision(17) << "{\"sound\":\"" << p->sound.value.to_string()
      << "\",\"time\":" << p->time << ",\"gain\":" << p->gain << ",\"pitch\":" << p->pitch
      << ",\"reference_distance\":" << p->reference_distance
      << ",\"max_distance\":" << p->max_distance
      << ",\"playing\":" << (p->playing ? "true" : "false")
      << ",\"looping\":" << (p->looping ? "true" : "false") << '}';
    return o.str();
}
} // namespace vice::world
