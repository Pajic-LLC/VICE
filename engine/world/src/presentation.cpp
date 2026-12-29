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
            render_returns_.clear();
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
    if(!visual_epoch_||!alive(root)||articulated_owned(root)||offsets.size()>max_visual_rotation_offsets)return false;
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
World::EphemeralArticulatedPose* World::find_articulated(EntityId root) noexcept {
    if(articulated_poses_.empty())return nullptr;
    const auto id=persistent_id(root);if(!id)return nullptr;
    auto i=articulated_poses_.find(*id);
    return i==articulated_poses_.end()||i->second.root!=root?nullptr:&i->second;
}
const World::EphemeralArticulatedPose* World::find_articulated(EntityId root)const noexcept {
    if(articulated_poses_.empty())return nullptr;
    const auto id=persistent_id(root);if(!id)return nullptr;
    auto i=articulated_poses_.find(*id);
    return i==articulated_poses_.end()||i->second.root!=root?nullptr:&i->second;
}
bool World::articulated_owned(EntityId root)const noexcept{return find_articulated(root)!=nullptr;}
bool World::articulated_rig_part_owned(EntityId e)const noexcept{
    if(articulated_poses_.empty())return false;
    const auto p=rig_part(e);const auto root=p?find(p->root):std::nullopt;
    return root&&articulated_owned(*root);
}
bool World::articulated_region_owned(RegionId region)const noexcept{
    return std::any_of(articulated_poses_.begin(),articulated_poses_.end(),[&](const auto& x){return x.second.region==region;});
}
std::optional<ArticulatedPoseView> World::articulated_pose(EntityId root)const noexcept{
    const auto* e=find_articulated(root);if(!e)return std::nullopt;
    const auto p=animation(root);const auto spatial=spatial_state(root);
    const auto r=spatial?region(spatial->region):std::nullopt;
    const bool current=p&&p->rig==e->rig&&spatial&&spatial->region==e->region&&r&&r->fidelity==RegionFidelity::full&&character(root)&&!character_attachment(root);
    const auto phase=current?e->phase:ArticulatedPosePhase::quarantined;
    return ArticulatedPoseView{e->rig,e->activation,e->solver_tick,e->revision,phase,
        phase==ArticulatedPosePhase::live?std::span<const ArticulatedNodePose>{e->nodes}:std::span<const ArticulatedNodePose>{},e->return_prepared,e->return_presentation_ready};
}
std::optional<ArticulatedRenderHold> World::articulated_render_hold(EntityId root) const noexcept {
    const auto view = articulated_pose(root);
    const auto* e = find_articulated(root);
    if (!view || view->phase != ArticulatedPosePhase::return_verification ||
        !e || !e->published_base || !e->activation || !e->solver_tick || e->nodes.empty())
        return std::nullopt;
    return ArticulatedRenderHold{*e->published_base, e->published_root, e->activation, e->solver_tick, e->nodes,e->published_rotation};
}
void World::discard_render_return(EntityId root) noexcept {
    std::erase_if(render_returns_,[&](const auto& x){return x.root==root;});
}
void World::check_render_return_position(EntityId root, SpatialState position) noexcept {
    for (const auto& x:render_returns_) if(x.root==root) {
        const auto a=x.accepted_root.global_position, b=position.global_position;
        // A new actor trajectory must not pull the old grounded pose through the world.
        if(x.accepted_root.region!=position.region || std::hypot(a.x-b.x,a.y-b.y,a.z-b.z)>0.10)
            discard_render_return(root);
        return;
    }
}
bool World::arm_articulated_render_return(EntityId root, std::uint64_t activation) {
    auto* e=find_articulated(root);
    const auto v=articulated_pose(root);
    if(!v||v->activation!=activation||v->phase!=ArticulatedPosePhase::live||!e||
       e->nodes.empty()||!e->published_base) return false;
    if(e->blend_on_return) return true;
    const auto armed=std::count_if(articulated_poses_.begin(),articulated_poses_.end(),
                                    [](const auto& x){return x.second.blend_on_return;});
    if(render_returns_.size()+static_cast<std::size_t>(armed)>=8) return false;
    render_returns_.reserve(8);
    e->blend_on_return=true;
    return true;
}
std::optional<ArticulatedRenderReturn> World::articulated_render_return(EntityId root) const noexcept {
    if(render_returns_.empty()) return std::nullopt;
    const auto i=std::find_if(render_returns_.begin(),render_returns_.end(),[&](const auto& x){return x.root==root;});
    if(i==render_returns_.end()||!alive(root)||articulated_owned(root)) return std::nullopt;
    const auto p=animation(root);
    const auto s=spatial_state(root);
    const auto r=s?region(s->region):std::nullopt;
    if(!p||!s||!r||r->fidelity!=RegionFidelity::full||s->region!=i->accepted_root.region||
       !character(root)||character_attachment(root)||has_physical_rig_bindings(*persistent_id(root))||
       authored_transform(root).value_or(AuthoredTransform{})!=i->transform) return std::nullopt;
    auto target=i->target;
    target.time=p->time;
    const double t=(p->time-i->target.time)/(render_return_duration*i->target.rate);
    if(target!=*p||!std::isfinite(t)||t<0||t>=1) return std::nullopt;
    return ArticulatedRenderReturn{{i->source,i->captured_root,i->activation,i->solver_tick,i->nodes,i->captured_rotation},
                                   i->accepted_root,t};
}
std::uint64_t World::articulated_pose_revision(EntityId root)const noexcept{
    const auto* e=find_articulated(root);return e?e->revision:0;
}
bool World::can_reserve_articulated_pose(EntityId root,std::span<const std::uint32_t> nodes) const noexcept{
    const auto id=persistent_id(root);const auto p=animation(root);const auto spatial=spatial_state(root);
    const auto r=spatial?region(spatial->region):std::nullopt;
    const auto t=authored_transform(root).value_or(AuthoredTransform{});
    if(!id||!p||!spatial||!r||r->fidelity!=RegionFidelity::full||!character(root)||character(root)->pending_jump_speed||character_attachment(root)||
       has_physical_rig_bindings(*id)||resource_reference(root,ResourceRole::render_mesh)||articulated_owned(root)||nodes.size()<2||nodes.size()>max_articulated_nodes||
       t.scale.x!=1||t.scale.y!=1||t.scale.z!=1||articulated_poses_.size()>=8||
       articulated_serial_==std::numeric_limits<std::uint64_t>::max()||
       articulated_ownership_serial_>std::numeric_limits<std::uint64_t>::max()-articulated_poses_.size()-2U)return false;
    std::array<bool,128> seen{};
    for(auto n:nodes){if(n>=seen.size()||seen[n])return false;seen[n]=true;}
    return true;
}
bool World::reserve_articulated_pose(EntityId root,std::uint64_t activation,std::span<const std::uint32_t> nodes){
    if(!activation||activation<=last_articulated_activation_||!can_reserve_articulated_pose(root,nodes))return false;
    const auto id=persistent_id(root);const auto p=animation(root);const auto spatial=spatial_state(root);
    if(!id||!p||!spatial)return false;
    EphemeralArticulatedPose e{};e.root=root;e.rig=p->rig;e.region=spatial->region;e.activation=activation;
    e.revision=articulated_serial_+1;e.expected_nodes.assign(nodes.begin(),nodes.end());e.nodes.reserve(nodes.size());
    if(!articulated_poses_.emplace(*id,std::move(e)).second)return false;
    discard_render_return(root);
    ++articulated_serial_;++articulated_ownership_serial_;last_articulated_activation_=activation;visual_rotations_.erase(*id);return true;
}
bool World::publish_articulated_pose(EntityId root,std::uint64_t activation,std::uint64_t tick,std::span<const ArticulatedNodePose> nodes){
    auto* e=find_articulated(root);const auto view=articulated_pose(root);
    if(!e||!view||e->activation!=activation||!tick||tick<=e->solver_tick||(e->solver_tick&&tick-e->solver_tick!=1)||
       (view->phase!=ArticulatedPosePhase::reserved&&view->phase!=ArticulatedPosePhase::live)||
       nodes.size()!=e->expected_nodes.size()||articulated_serial_==std::numeric_limits<std::uint64_t>::max())return false;
    const auto r=region(e->region);const auto root_position=local_position(root);
    if(!r||!root_position)return false;
    for(std::size_t i=0;i<nodes.size();++i){
        const auto& n=nodes[i];const auto q=n.domain_rotation;const auto p=n.domain_position;
        const double length=double(q.x)*q.x+double(q.y)*q.y+double(q.z)*q.z+double(q.w)*q.w;
        const auto global=to_global_position({p.x,p.y,p.z},r->origin);
        if(n.node!=e->expected_nodes[i]||!finite(LocalPosition{p.x,p.y,p.z})||!std::isfinite(length)||std::abs(length-1)>.001||
           !global||(r->bounds&&!contains(*r,*global))||
           std::hypot(p.x-root_position->x,p.y-root_position->y,p.z-root_position->z)>10.F)return false;
    }
    e->published_base=animation(root);
    const auto capture_root=spatial_state(root);
    if(!capture_root||!e->published_base)return false;
    e->published_root=*capture_root;
    e->published_rotation=authored_transform(root).value_or(AuthoredTransform{}).rotation;
    e->nodes.assign(nodes.begin(),nodes.end());e->solver_tick=tick;e->phase=ArticulatedPosePhase::live;e->revision=++articulated_serial_;return true;
}
bool World::transition_articulated_pose(EntityId root,std::uint64_t activation,ArticulatedPosePhase phase){
    auto* e=find_articulated(root);
    if(!e||e->activation!=activation||articulated_serial_==std::numeric_limits<std::uint64_t>::max()||
       (phase!=ArticulatedPosePhase::return_verification&&phase!=ArticulatedPosePhase::quarantined)||
       (e->phase==ArticulatedPosePhase::quarantined&&phase!=ArticulatedPosePhase::quarantined))return false;
    if(e->phase==phase)return true;
    // Only return_verification after a genuine publication may retain evidence for drawing.
    // articulated_pose() always hides these nodes outside the live phase.
    if (phase != ArticulatedPosePhase::return_verification || e->phase != ArticulatedPosePhase::live) {
        e->published_base.reset();
        e->nodes.clear();
    }
    e->phase=phase;e->return_prepared=false;e->return_presentation_ready=false;e->revision=++articulated_serial_;return true;
}
bool World::stage_articulated_return(EntityId root,std::uint64_t activation,SpatialState s,const Character& c,const AnimationPlayer& p,std::optional<AuthoredRotation> facing){
    auto* e=find_articulated(root);const auto view=articulated_pose(root);
    if(!e||!view||view->phase!=ArticulatedPosePhase::return_verification||e->activation!=activation||
       s.region!=e->region||!finite(s.global_position)||!valid(c)||!valid(p)||p.rig!=e->rig||
       character_attachment(root)||!character(root)||c.pending_jump_speed||
       c.horizontal_velocity.x!=0||c.horizontal_velocity.y!=0||c.horizontal_velocity.z!=0)return false;
    auto& slot=slots_[root.index];
    auto descriptor=*slot.character;descriptor.velocity=c.velocity;descriptor.horizontal_velocity=c.horizontal_velocity;descriptor.pending_jump_speed=c.pending_jump_speed;
    if(descriptor!=c)return false; // preserve the exact authored capsule parameters
    const auto r=region(e->region);
    if(!r||!to_local_position(s.global_position,r->origin)||(r->bounds&&!contains(*r,s.global_position)))return false;
    const auto old=slot.authored_transform.value_or(AuthoredTransform{});
    auto updated=old;
    if(facing){
        if((e->return_prepared&&old.rotation!=*facing)||!valid(*facing)||std::abs(facing->x)>.00001F||std::abs(facing->z)>.00001F||
           std::abs(old.rotation.x)>.00001F||std::abs(old.rotation.z)>.00001F||
           std::abs(facing->w*e->published_rotation.w+facing->y*e->published_rotation.y)<.9848F)return false;
        updated.rotation=*facing;
    }
    const bool changed=!e->return_prepared||slot.character!=c||slot.spatial_state!=s||slot.animation!=p||updated!=old;
    if(changed && articulated_serial_==std::numeric_limits<std::uint64_t>::max())return false;
    if(changed)e->revision=++articulated_serial_;
    if(*slot.character!=c){slot.character=c;++character_revision_;}
    if(updated!=old)slot.authored_transform=updated;
    slot.spatial_state=s;slot.animation=p;e->return_prepared=true;
    if(changed)e->return_presentation_ready=!has_rig_parts(root);
    return true;
}
bool World::publish_articulated_return_parts(EntityId root,std::uint64_t activation,std::span<const ArticulatedReturnPart> parts){
    auto* e=find_articulated(root);const auto id=persistent_id(root);
    if(!id||!e||e->activation!=activation||e->phase!=ArticulatedPosePhase::return_verification||!e->return_prepared)return false;
    const auto region_now=region(e->region);if(!region_now)return false;
    std::size_t expected=0;
    for(const auto& s:slots_)if(s.alive&&s.rig_part&&s.rig_part->root==*id)++expected;
    if(parts.size()!=expected)return false;
    for(std::size_t i=0;i<parts.size();++i){
        const auto& part=parts[i];const auto bind=rig_part(part.entity);
        if(!bind||bind->root!=*id||part.spatial.region!=e->region||!finite(part.spatial.global_position)||!valid(part.transform)||
           !to_local_position(part.spatial.global_position,region_now->origin)||(region_now->bounds&&!contains(*region_now,part.spatial.global_position)))return false;
        for(std::size_t j=0;j<i;++j)if(parts[j].entity==part.entity)return false;
    }
    for(const auto& part:parts){auto& s=slots_[part.entity.index];s.spatial_state=part.spatial;s.authored_transform=part.transform;}
    e->return_presentation_ready=true;return true;
}
bool World::release_articulated_pose(EntityId root,std::uint64_t activation){
    auto* e=find_articulated(root);
    if(!e||e->activation!=activation||e->phase!=ArticulatedPosePhase::return_verification||!e->return_prepared||!e->return_presentation_ready||
       articulated_ownership_serial_==std::numeric_limits<std::uint64_t>::max())return false;
    if(e->blend_on_return && render_returns_.size()<render_returns_.capacity()) {
        const auto hold=articulated_render_hold(root);
        const auto target=animation(root);
        const auto spatial=spatial_state(root);
        if(hold && spatial && target && target->playing && !target->looping &&
           target->rate>0 && target->blend_weight==0) {
            render_returns_.push_back({root,hold->base,*target,hold->captured_root,*spatial,hold->captured_rotation,
                authored_transform(root).value_or(AuthoredTransform{}),activation,hold->solver_tick,std::move(e->nodes)});
        }
    }
    articulated_poses_.erase(*persistent_id(root));++articulated_ownership_serial_;return true;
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
    if(articulated_owned(e))return false;
    if ((!old || old->rig != p.rig) && !advance_presentation_revision())
        return false;
    std::erase_if(render_returns_,[&](const auto& x) {
        if(x.root!=e) return false;
        auto target=x.target; target.time=p.time;
        return target!=p || !old || p.time<old->time ||
               p.time-x.target.time>=render_return_duration*x.target.rate;
    });
    old = p;
    return true;
}
bool World::clear_animation(EntityId e) {
    if (!alive(e) || has_rig_parts(e) || articulated_owned(e))
        return false;
    auto &p = slots_[e.index].animation;
    if (p) {
        if (!advance_presentation_revision())
            return false;
        discard_render_return(e);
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
    if (!root || *root == e || !animation(*root) || articulated_owned(*root) || articulated_rig_part_owned(e))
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
    if (!alive(e) || articulated_rig_part_owned(e))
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
