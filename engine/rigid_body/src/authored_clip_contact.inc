// A transient collision projection exists for exactly one solver update.
// No persistent World body, no motor writes, and no damage/knockdown signal.
namespace {
bool usable_clip_profile(const ClipContactProfile& p) noexcept {
    return !p.rig.value.is_nil()&&p.from_node!=p.to_node&&p.from_node<128&&p.to_node<128&&
        !p.clip_name.empty()&&p.clip_name.size()<=128&&p.clip<64&&
        std::isfinite(p.duration)&&p.duration>0&&p.duration<=30&&p.first_tick<p.end_tick&&
        double(p.end_tick)/120.<=p.duration+1.e-6&&
        std::isfinite(p.fraction)&&p.fraction>=0&&p.fraction<=1&&
        ragdoll::detail::bounded(p.half_extent,.001F,.2F)&&ragdoll::detail::bounded(p.surface_clearance,.001F,.4F)&&
        double(p.half_extent)*std::sqrt(3.)<=p.surface_clearance&&
        ragdoll::detail::bounded(p.max_step,.001F,.45F);
}
}
bool AuthoredSimulation::bind_clip_contact(world::PersistentId actor,unsigned index,const ClipContactProfile& p,const presentation::System& ps){
    auto& s=*state_;
    if(!s.world||s.unpublished_step||!ps.bound_to(*s.world)||actor.is_nil()||index>=8||s.clip_slots.size()>=32||
       !usable_clip_profile(p)||std::any_of(s.clip_slots.begin(),s.clip_slots.end(),[&](const auto& x){return x.owner==actor&&x.index==index;}))return false;
    const auto gen=s.world->find(actor);const auto ci=s.character_lookup.find(actor);
    if(!gen||ci==s.character_lookup.end()||s.characters[ci->second].entity!=*gen||!s.matches(s.characters[ci->second]))return false;
    auto a=s.world->animation(*gen);if(!a||a->rig!=p.rig)return false;
    a->clip=p.clip;a->time=0;a->rate=1;a->blend_weight=0;
    std::vector<presentation::Pose> nodes;
    if(!ps.sample_animation_intent(actor,*a,nodes)||std::max(p.from_node,p.to_node)>=nodes.size())return false;
    State::ClipSlot slot;slot.owner=actor;slot.generation=*gen;slot.index=index;slot.profile=p;
    s.clip_slots.push_back(std::move(slot));return true;
}
bool AuthoredSimulation::unbind_clip_contact(world::PersistentId actor,unsigned index,world::EntityId bound_generation)noexcept{
    auto& slots=state_->clip_slots;
    auto slot=std::find_if(slots.begin(),slots.end(),[&](const auto& x){return x.owner==actor&&x.index==index&&x.generation==bound_generation;});
    if(slot==slots.end()||slot->domain)return false;
    slots.erase(slot);return true;
}
void AuthoredSimulation::cancel_clip_contact(world::PersistentId actor)noexcept{
    for(auto& sl:state_->clip_slots)if(sl.owner==actor){sl.pending.reset();sl.receipt.reset();sl.consumed.reset();sl.seedable=false;}
}
bool AuthoredSimulation::request_clip_contact(world::PersistentId actor,unsigned index,world::PersistentId target,const presentation::System& ps){
    auto& s=*state_;for(auto& sl:s.clip_slots)if(sl.owner==actor){sl.pending.reset();sl.receipt.reset();}
    auto si=std::find_if(s.clip_slots.begin(),s.clip_slots.end(),[&](const auto& v){return v.owner==actor&&v.index==index;});
    if(si==s.clip_slots.end()||!s.world||s.unpublished_step||actor==target||!ps.bound_to(*s.world)||s.world->find(actor)!=si->generation)return false;
    auto& sl=*si;const auto& p=sl.profile;
    auto* t=s.active_articulation(target);const auto ci=s.character_lookup.find(actor);
    if(!t||!t->session||t->session->alignment_state()!=ragdoll::AlignState::idle||ci==s.character_lookup.end()||s.articulation_leases->phase(t->token)!=articulated_host::Phase::physical)return false;
    const auto& c=s.characters[ci->second];const auto ch=s.observed_character(c);
    if(!ch||!s.matches(c)||c.attachment||s.world->character_attachment(c.entity)||s.world->articulated_owned(c.entity)||
       !s.world->visual_rotations(c.entity).empty()||s.world->has_physical_rig_bindings(actor)||
       ch->state.ground_state!=CharacterGroundState::grounded||ch->state.pending_jump_speed||
       std::hypot(ch->state.horizontal_velocity.x,ch->state.horizontal_velocity.z)>.30F)return false;
    const auto reg=s.world->region(c.expected_spatial.region);const auto g=s.world->local_position(c.entity);
    const auto a=s.world->animation(c.entity);const auto at=s.world->authored_transform(c.entity).value_or(world::AuthoredTransform{});
    if(!reg||!g||reg->id!=t->token.id.region||reg->fidelity!=world::RegionFidelity::full||!a||a->rig!=p.rig||
      a->clip!=p.clip||!a->playing||a->looping||a->blend_weight!=0||a->rate!=1||
      at.scale.x!=1||at.scale.y!=1||at.scale.z!=1)return false;
    const double tick=std::round(a->time*120.);
    if(!std::isfinite(tick)||std::abs(a->time*120.-tick)>.001||tick<p.first_tick||tick>=p.end_tick)return false;
    // A run must open at its authored first sample, then renew on adjacent
    // solver AND presentation ticks. No skipped, stalled or rewound animation
    // can revive the previous contact after a cancellation or a missed step.
    const bool start=tick==p.first_tick&&sl.seedable;
    const bool continuation=sl.consumed&&sl.consumed->first==s.coordinator.step_index()&&
        std::round(sl.consumed->second*120.)+1.==tick;
    if(!start&&!continuation)return false;
    const auto observed=ps.animation(actor);
    if(!observed||observed->clip_name!=p.clip_name||std::abs(observed->duration-p.duration)>.00001)return false;
    const ragdoll::Pose root{{g->x,g->y,g->z},{at.rotation.x,at.rotation.y,at.rotation.z,at.rotation.w}};
    if(!ragdoll::detail::valid(root))return false;
    auto point=[&](const world::AnimationPlayer& phase,math::Vec3& pos){
        std::vector<presentation::Pose> nodes;if(!ps.sample_animation_intent(actor,phase,nodes)||
           std::max(p.from_node,p.to_node)>=nodes.size())return false;
        const auto& a0=nodes[p.from_node];const auto& a1=nodes[p.to_node];
        if(std::abs(a0.scale-1)>.001F||std::abs(a1.scale-1)>.001F)return false;
        const auto d=a1.translation-a0.translation;auto center=ragdoll::detail::add(a0.translation,{d.x*p.fraction,d.y*p.fraction,d.z*p.fraction});
        if(!ragdoll::detail::finite(center)||ragdoll::detail::norm(center)>3.F)return false;
        pos=ragdoll::detail::compose(root,{center,{}}).position;return ragdoll::detail::finite(pos);
    };
    world::AnimationPlayer next=*a;next.time=std::min((tick+1.)/120.,p.duration);
    State::ClipRequest req;req.target=target;req.activation=t->token.activation;req.playback=*a;req.spatial=c.expected_spatial;req.transform=at;
    if(!point(*a,req.from)||!point(next,req.to)||ragdoll::detail::norm(req.to-req.from)>p.max_step)return false;
    sl.pending=req;return true;
}
bool AuthoredSimulation::State::prepare_clip_contacts(){
    for(auto& sl:clip_slots){
        sl.receipt.reset();
        const auto playback=world->animation(sl.generation);
        if(!playback||playback->clip!=sl.profile.clip||!playback->playing||
           std::round(playback->time*120.)!=sl.profile.first_tick)sl.seedable=true;
        if(!sl.pending)continue;
        const auto& r=*sl.pending;auto* t=active_articulation(r.target);
        const auto ci=character_lookup.find(sl.owner);
        if(!t||!t->session||t->session->alignment_state()!=ragdoll::AlignState::idle||ci==character_lookup.end()||t->token.activation!=r.activation||
          articulation_leases->phase(t->token)!=articulated_host::Phase::physical||world->find(sl.owner)!=sl.generation||
          world->animation(sl.generation)!=r.playback||world->spatial_state(sl.generation)!=r.spatial||
          world->authored_transform(sl.generation).value_or(world::AuthoredTransform{})!=r.transform||
          world->character_attachment(sl.generation)||world->articulated_owned(sl.generation)||
          !world->visual_rotations(sl.generation).empty()||world->has_physical_rig_bindings(sl.owner)) {sl.pending.reset();continue;}
        const auto& cs=characters[ci->second];auto ch=observed_character(cs);
        auto it=domain_lookup.find(r.spatial.region);
        if(!ch||cs.attachment||ch->state.ground_state!=CharacterGroundState::grounded||ch->state.pending_jump_speed||
           std::hypot(ch->state.horizontal_velocity.x,ch->state.horizontal_velocity.z)>.30F||
           it==domain_lookup.end()||it->second->fidelity()!=simulation::Fidelity::full||t->token.id.region!=r.spatial.region||
           next_articulated_id==std::numeric_limits<std::uint64_t>::max()){sl.pending.reset();continue;}
        std::array<simulation::ParticipantId,ragdoll::max_parts> permitted{};
        for(unsigned i=0;i<t->profile.count;++i)permitted[i]=t->profile.parts[i].body;
        BoxBodyDesc desc;desc.participant={next_articulated_id++};desc.motion=MotionType::kinematic_body;
        const float h=sl.profile.half_extent;desc.half_extents={h,h,h};desc.position=r.from;
        const auto delta=r.to-r.from;desc.linear_velocity={delta.x*120.F,delta.y*120.F,delta.z*120.F};desc.restitution=0;
        if(!it->second->create_scoped_contact_box(desc,{permitted.data(),t->profile.count})){sl.pending.reset();continue;}
        sl.domain=it->second;sl.projection=desc.participant;sl.seedable=false;
    }
    return true;
}
bool AuthoredSimulation::State::retire_clip_contacts(bool publish)noexcept{
    bool ok=true;for(auto& sl:clip_slots){if(!sl.domain){sl.pending.reset();continue;}
        const auto& req=*sl.pending;
        ClipContactReceipt r{sl.owner,req.target,req.activation,coordinator.step_index(),false};
        if(publish){for(const auto& e:sl.domain->contact_events()){
            if(e.kind!=ContactKind::collision||e.phase==ContactPhase::ended)continue;
            const auto peer=e.first==sl.projection?e.second:e.second==sl.projection?e.first:simulation::ParticipantId{};
            if(peer&&articulated_part_owner(req.spatial.region,peer)==req.target){r.solver_contact=true;break;}
        }}
        if(!sl.domain->destroy_body(sl.projection)){ok=false;continue;}
        sl.domain=nullptr;sl.projection={};
        if(publish){sl.receipt=r;sl.consumed={{coordinator.step_index(),req.playback.time}};}
        sl.pending.reset();
    }
    return ok;
}
std::optional<ClipContactReceipt> AuthoredSimulation::clip_contact(world::PersistentId actor)const noexcept{
    for(const auto& sl:state_->clip_slots)if(sl.owner==actor&&sl.receipt&&!state_->unpublished_step)return sl.receipt;
    return std::nullopt;
}
