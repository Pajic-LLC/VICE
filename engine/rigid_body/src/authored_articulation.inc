// Included after AuthoredSimulation::State definition in the same engine TU.
// Explicit neutral-capable host ownership path, no public SDK/game activation.
namespace {
std::uint64_t next_world_articulation_epoch()noexcept{
    static std::atomic<std::uint64_t> next{1};
    auto value=next.load(std::memory_order_relaxed);
    while(value!=std::numeric_limits<std::uint64_t>::max())
        if(next.compare_exchange_weak(value,value+1,std::memory_order_relaxed))return value;
    return 0;
}
articulated_host::Capsule capsule_witness(const Domain& domain,CharacterId id)noexcept{
    return domain.character_state(id)?articulated_host::Capsule::present:articulated_host::Capsule::absent;
}
articulated_host::Graph graph_witness(const Domain& domain,const ragdoll::Profile& p)noexcept{
    unsigned present=domain.has_shape(p.standing_probe)?1U:0U;
    unsigned total=1;
    for(unsigned i=0;i<p.count;++i){
        present+=domain.has_shape(p.parts[i].shape)?1U:0U;
        present+=domain.body_state(p.parts[i].body)?1U:0U;total+=2;
        if(i){present+=domain.constraint_state(p.links[i-1].id)?1U:0U;++total;}
    }
    return !present?articulated_host::Graph::absent:present==total?articulated_host::Graph::intact:articulated_host::Graph::partial;
}
bool stationary(const CharacterState& c)noexcept{
    return !c.pending_jump_speed&&c.ground_state==CharacterGroundState::grounded&&c.horizontal_velocity.x==0&&
        c.horizontal_velocity.y==0&&c.horizontal_velocity.z==0&&std::hypot(c.velocity.x,c.velocity.z)<.05F&&
        // CharacterVirtual records one 120-Hz gravity step even on a
        // grounded support. Grounded readback, not exactly-zero Y velocity,
        // is the authoritative standing witness.
        std::abs(c.velocity.y)<.12F;
}
}
AuthoredSimulation::State::ArticulatedRecord* AuthoredSimulation::State::active_articulation(world::PersistentId owner)noexcept{
    auto i=std::find_if(articulations.begin(),articulations.end(),[&](const auto& a){return a.token.id.actor==owner;});
    return i==articulations.end()?nullptr:&*i;
}
const AuthoredSimulation::State::ArticulatedRecord* AuthoredSimulation::State::active_articulation(world::PersistentId owner)const noexcept{
    auto i=std::find_if(articulations.begin(),articulations.end(),[&](const auto& a){return a.token.id.actor==owner;});
    return i==articulations.end()?nullptr:&*i;
}
std::optional<world::PersistentId> AuthoredSimulation::State::articulated_part_owner(world::RegionId region,simulation::ParticipantId part)const noexcept{
    for(const auto& a:articulations)if(a.token.id.region==region&&articulation_leases->phase(a.token)==articulated_host::Phase::physical)
        for(unsigned i=0;i<a.profile.count;++i)if(a.profile.parts[i].body==part)return a.token.id.actor;
    return std::nullopt;
}
void AuthoredSimulation::State::quarantine(ArticulatedRecord& record)noexcept{
    (void)articulation_leases->hold_quarantine(record.token);
    (void)world->transition_articulated_pose(record.token.id.generation,record.token.activation,world::ArticulatedPosePhase::quarantined);
    unpublished_step=true;
}
bool AuthoredSimulation::State::peer_clear(world::PersistentId owner,world::RegionId region,math::Vec3 candidate,
    float radius,float height)const noexcept{
    const auto* d=domain(region);if(!d)return false;
    for(const auto& peer:characters){
        if(peer.owner==owner||peer.attachment||peer.expected_spatial.region!=region)continue;
        if(const auto* a=active_articulation(peer.owner)){
            // Other valid physical graphs are included in rigid overlap
            // queries. A quarantine or unexpectedly present capsule blocks.
            if(articulation_leases->phase(a->token)!=articulated_host::Phase::physical||d->character_state(a->token.id.capsule))return false;
            continue;
        }
        const auto observation=observed_character(peer);
        if(!observation)return false;
        const auto b=observation->state.position;
        if(!ragdoll::detail::finite(b))return false;
        const bool vertical=candidate.y<b.y+peer.expected.height&&b.y<candidate.y+height;
        if(vertical&&std::hypot(candidate.x-b.x,candidate.z-b.z)<double(radius)+peer.expected.radius+.015F)return false;
    }
    return true;
}
bool AuthoredSimulation::State::initial_peers_clear(world::PersistentId owner,world::RegionId region,
    std::span<const ragdoll::Pose> poses,std::span<const ragdoll::Part> parts)const noexcept{
    // Conservative virtual bounding-sphere against every live peer capsule.
    // The actual rigid shapes and links get precise separate Domain checks.
    const auto* d=domain(region);if(!d||poses.size()!=parts.size())return false;
    for(std::size_t i=0;i<parts.size();++i){
        const float r=std::visit([](const auto& s)->float{
            using T=std::decay_t<decltype(s)>;
            if constexpr(std::is_same_v<T,std::monostate>)return 0;
            else if constexpr(std::is_same_v<T,BoxShapeDesc>)return ragdoll::detail::norm(s.half_extents);
            else if constexpr(std::is_same_v<T,SphereShapeDesc>)return s.radius;
            else return s.radius+s.half_height;
        },parts[i].authored_shape);
        auto foot=poses[i].position;foot.y-=r;
        if(r<=0||!peer_clear(owner,region,foot,r,2*r))return false;
    }
    return true;
}
bool AuthoredSimulation::State::post_articulation()noexcept{
    for(auto& a:articulations){
        const auto p=articulation_leases->phase(a.token);
        if(p==articulated_host::Phase::quarantined){unpublished_step=true;return false;}
        if(p!=articulated_host::Phase::physical)continue;
        auto* d=domain_lookup.at(a.token.id.region);
        const auto step=coordinator.step_index();
        if(capsule_witness(*d,a.token.id.capsule)!=articulated_host::Capsule::absent||
           graph_witness(*d,a.profile)!=articulated_host::Graph::intact||a.session->post_step(step)!=ragdoll::Result::applied){
            quarantine(a);return false;
        }
        const auto snapshot=a.session->snapshot();
        if(!snapshot||!articulation_leases->record_physical_tick(a.token,step,*snapshot)){quarantine(a);return false;}
        std::array<world::ArticulatedNodePose,world::max_articulated_nodes> nodes{};
        for(unsigned i=0;i<snapshot->count;++i){const auto& j=snapshot->joints[i];nodes[i]={j.node,j.domain_pose.position,j.domain_pose.orientation};}
        bool published=false;
        try{published=world->publish_articulated_pose(a.token.id.generation,a.token.activation,step,{nodes.data(),snapshot->count});}
        catch(...){quarantine(a);return false;}
        if(!published){quarantine(a);return false;}
    }
    return true;
}
bool AuthoredSimulation::State::complete_articulated_return(ArticulatedRecord& a,const world::AnimationPlayer& playback,bool reviewed){
    using namespace articulated_host;
    if(!reviewed||articulation_leases->phase(a.token)!=Phase::return_verification)return false;
    auto* d=domain_lookup.at(a.token.id.region);const auto& token=a.token;
    if(graph_witness(*d,a.profile)!=Graph::absent||!d->character_state(token.id.capsule))return false;
    auto actual=d->character_state(token.id.capsule);
    // This is a new real contact-cache refresh after the owned graph has
    // disappeared. A prior raw recover() result alone is never sufficient.
    if(!actual||!d->set_character_position(token.id.capsule,actual->position))return false;
    actual=d->character_state(token.id.capsule);
    const auto r=world->region(token.id.region);
    const auto lookup=character_lookup.find(token.id.actor);
    if(!actual||!stationary(*actual)||!r||lookup==character_lookup.end()||!matches(characters[lookup->second]))return false;
    auto& c=characters[lookup->second];const auto global=world::to_global_position({actual->position.x,actual->position.y,actual->position.z},r->origin);
    if(!global||!peer_clear(c.owner,r->id,actual->position,c.expected.radius,c.expected.height)||playback.rig!=token.id.rig)return false;
    auto returned=c.expected;returned.velocity=actual->velocity;returned.horizontal_velocity=actual->horizontal_velocity;returned.pending_jump_speed=actual->pending_jump_speed;
    const world::SpatialState corrected{*global,r->id};
    if(!world->stage_articulated_return(c.entity,token.activation,corrected,returned,playback,a.accepted_facing))return false;
    c.expected=returned;c.expected_spatial=corrected;character_revision=world->character_revision();
    const auto presentation_ready=world->articulated_pose(c.entity);
    if(!presentation_ready||!presentation_ready->return_presentation_ready)return false;
    if(!bridge.release_reserved_character(*world,coordinator,c.entity)){
        quarantine(a);return false;
    }
    const ReturnWitness witness{token.id,token.world_epoch,coordinator.step_index(),d->fidelity(),Capsule::present,Graph::absent,
        true,true,true,true,true,true,true,true,true};
    // Fixed-update owner is the only writer. World still reserves the actor
    // while the ledger accepts the exact handoff, then clears atomically.
    if(!articulation_leases->finish_return(token,witness)||!world->release_articulated_pose(c.entity,token.activation)){
        quarantine(a);return false;
    }
    return true;
}
ragdoll::Result AuthoredSimulation::begin_articulation(world::PersistentId owner,world::ResourceId rig,
    ragdoll::Profile profile,const presentation::System& presented,bool exclusive){
    using namespace articulated_host;
    using R=ragdoll::Result;
    if(!exclusive||!profile.authored||!state_->controllers_current()||!state_->articulation_leases||
       state_->active_articulation(owner)||profile.count<2||profile.count>ragdoll::max_parts||!state_->world||!presented.bound_to(*state_->world))return R::invalid;
    const auto index=state_->character_lookup.find(owner);
    if(index==state_->character_lookup.end())return R::invalid;
    auto& c=state_->characters[index->second];
    const auto p=state_->world->animation(c.entity);const auto actual=state_->observed_character(c);
    const auto r=state_->world->region(c.expected_spatial.region);
    if(c.attachment||!p||p->rig!=rig||!actual||!stationary(actual->state)||!r||r->fidelity!=world::RegionFidelity::full||
       state_->world->has_physical_rig_bindings(owner)||state_->articulations.size()>=capacity)return R::invalid;
    auto* d=state_->domain_lookup.at(r->id);if(d->fidelity()!=simulation::Fidelity::full)return R::invalid;
    std::array<std::uint32_t,world::max_articulated_nodes> nodes{};
    for(unsigned i=0;i<profile.count;++i)nodes[i]=profile.parts[i].node;
    if(!state_->world->can_reserve_articulated_pose(c.entity,{nodes.data(),profile.count})||
       state_->bridge.character_reserved(owner)||!presented.can_sample_animation(owner,*p))return R::invalid;
    const auto observed_rig=presented.animation(owner);
    const auto local=state_->world->local_position(c.entity);
    const auto transform=state_->world->authored_transform(c.entity).value_or(world::AuthoredTransform{});
    if(!observed_rig||observed_rig->node_count!=profile.rig_node_count||!local||
       std::hypot(double(local->x)-actual->state.position.x,double(local->y)-actual->state.position.y,
           double(local->z)-actual->state.position.z)>.005)return R::invalid;
    const ragdoll::Pose root{{local->x,local->y,local->z},
        {transform.rotation.x,transform.rotation.y,transform.rotation.z,transform.rotation.w}};
    if(!ragdoll::detail::valid(root))return R::invalid;
    std::array<ragdoll::Pose,ragdoll::max_parts> sampled_com{};
    for(unsigned i=0;i<profile.count;++i){
        // Physical shapes and local COM offsets remain explicitly authored.
        // Initial placement is derived from the actual current visible rig
        // rather than allowing an arbitrary supplied body or nonexistent bone.
        const auto visual=presented.visual_node_pose(owner,nodes[i]);
        const auto& offset=profile.parts[i].body_to_node;
        if(!visual||std::abs(visual->scale-1.F)>.001F||!ragdoll::detail::valid(offset))return R::invalid;
        const ragdoll::Pose local_node{visual->translation,visual->rotation};
        if(!ragdoll::detail::valid(local_node))return R::invalid;
        const auto node=ragdoll::detail::compose(root,local_node);
        const auto q=offset.orientation;const math::Quat inv{-q.x,-q.y,-q.z,q.w};
        const ragdoll::Pose inverse_offset{ragdoll::detail::rotate(inv,{-offset.position.x,-offset.position.y,-offset.position.z}),inv};
        auto& body=sampled_com[i];body=ragdoll::detail::compose(node,inverse_offset);
        const auto global=world::to_global_position({body.position.x,body.position.y,body.position.z},r->origin);
        if(!ragdoll::detail::valid(body)||!global||(r->bounds&&!world::contains(*r,*global))||
           ragdoll::detail::norm(body.position-actual->state.position)>10.F||
           ragdoll::detail::norm(node.position-root.position)>10.F)return R::invalid;
    }
    const std::span<const ragdoll::Pose> poses{sampled_com.data(),profile.count};
    // Host allocates all ephemeral IDs from a monotonically increasing
    // region/domain-lifetime space, disjoint from authored contiguous IDs.
    // Caller cannot request IDs or commandeer an existing graph.
    if(state_->next_articulated_id>std::numeric_limits<std::uint64_t>::max()-4*ragdoll::max_parts)return R::unavailable;
    const auto allocate=[&]{return state_->next_articulated_id++;};
    profile.standing_probe={allocate()};
    for(unsigned i=0;i<profile.count;++i){
        profile.parts[i].body={allocate()};profile.parts[i].shape={allocate()};
        if(i)profile.links[i-1].id={allocate()};
    }
    if(!ragdoll::detail::valid(profile))return R::invalid;
    for(unsigned i=1;i<profile.count;++i){
        const auto& l=profile.links[i-1];
        const auto a=ragdoll::detail::add(poses[l.parent].position,ragdoll::detail::rotate(poses[l.parent].orientation,l.local_frames[0].anchor));
        const auto b=ragdoll::detail::add(poses[l.child].position,ragdoll::detail::rotate(poses[l.child].orientation,l.local_frames[1].anchor));
        if(ragdoll::detail::norm(a-b)>.05F)return R::invalid;
    }
    if(!state_->initial_peers_clear(owner,r->id,poses,{profile.parts.data(),profile.count}))return R::peer_blocked;
    const Identity identity{owner,c.entity,rig,r->id,d->id(),actual->id};
    const Admission observation{identity,state_->articulation_world_epoch,state_->coordinator.step_index(),d->fidelity(),true,true,true,true,true,
        Capsule::present,Graph::absent};
    // No allocation after beginning the actual transfer: fixed bounded
    // vector pre-reserved at reset; construct the DomainSession first.
    auto session=std::make_unique<ragdoll::DomainSession>(*d);
    const auto lease=state_->articulation_leases->reserve(observation,profile,[&](const auto&,const auto& candidate){return graph_witness(*d,candidate)==Graph::absent;});
    if(!lease)return R::invalid;
    state_->articulations.push_back({*lease,profile,std::move(session),*p,std::nullopt});
    auto& a=state_->articulations.back();
    bool reserved=false;
    try{reserved=state_->world->reserve_articulated_pose(c.entity,lease->activation,{nodes.data(),profile.count});}catch(...){}
    if(!reserved){
        // No physical or bridge call has happened. Only this exact untouched
        // provisional witness may release without a recovery transition.
        const NativeOutcome untouched{R::unavailable,a.session->mode(),capsule_witness(*d,actual->id),graph_witness(*d,profile),state_->coordinator.step_index()};
        if(state_->articulation_leases->release_untransferred(a.token,untouched,
            !state_->world->articulated_owned(c.entity),!state_->bridge.character_reserved(owner))){
            state_->articulations.pop_back();return R::unavailable;
        }
        state_->quarantine(a);return R::quarantined;
    }
    const auto desc=state_->bridge.reserve_character(*state_->world,state_->coordinator,c.entity);
    if(!desc||desc->id!=actual->id){state_->quarantine(a);return R::quarantined;}
    R result=R::quarantined;
    try{
        result=a.session->begin(profile,*desc,poses,lease->activation,[&](auto points,auto parts){
            return state_->initial_peers_clear(owner,r->id,points,parts);
        },true);
    }catch(...){state_->quarantine(a);return R::quarantined;}
    const NativeOutcome outcome{result,a.session->mode(),capsule_witness(*d,desc->id),graph_witness(*d,profile),state_->coordinator.step_index()};
    const auto phase=state_->articulation_leases->observe_begin(a.token,outcome);
    if(phase==Phase::physical)return R::applied;
    if(phase==Phase::return_verification&&state_->world->transition_articulated_pose(c.entity,lease->activation,world::ArticulatedPosePhase::return_verification)){
        if(state_->complete_articulated_return(a,a.original_playback,true)){state_->articulations.pop_back();return result;}
        return R::unavailable;
    }
    state_->quarantine(a);return R::quarantined;
}
namespace {
bool matches_grounded_handoff(world::World& w,world::PersistentId id,world::EntityId e,
    const presentation::System& presented,const world::AnimationPlayer& clip,
    math::Vec3 grounded_local,unsigned parts,std::optional<world::AuthoredRotation> facing){
    const auto live=w.articulated_pose(e);
    const auto tr=w.authored_transform(e).value_or(world::AuthoredTransform{});
    if(!live||live->phase!=world::ArticulatedPosePhase::live||!live->solver_tick||live->nodes.size()!=parts||
       std::abs(tr.scale.x-1.F)>.001F||std::abs(tr.scale.y-1.F)>.001F||std::abs(tr.scale.z-1.F)>.001F)return false;
    const auto basis=facing.value_or(tr.rotation);
    const ragdoll::Pose root{grounded_local,{basis.x,basis.y,basis.z,basis.w}};
    if(!ragdoll::detail::valid(root))return false;
    std::vector<presentation::Pose> poses;if(!presented.sample_animation_intent(id,clip,poses))return false;
    for(const auto& n:live->nodes){
        if(n.node>=poses.size())return false;
        const auto& p=poses[n.node];if(!std::isfinite(p.scale)||std::abs(p.scale-1.F)>.001F)return false;
        const auto x=ragdoll::detail::compose(root,{p.translation,p.rotation});const auto u=x.orientation,v=n.domain_rotation;
        const float dot=std::abs(u.x*v.x+u.y*v.y+u.z*v.z+u.w*v.w);
        // Maximum 7.5 cm / 15 degrees per actual physical link at the join.
        if(!ragdoll::detail::valid(x)||!ragdoll::detail::valid({n.domain_position,v})||
           ragdoll::detail::norm(x.position-n.domain_position)>.075F||dot<.99145F)return false;
    }
    return true;
}
}
ragdoll::Result AuthoredSimulation::recover_articulation(world::PersistentId owner,world::GlobalPosition candidate,
    const world::AnimationPlayer& playback,const presentation::System& presented,bool reviewed){
    return recover_articulation_impl(owner,candidate,playback,presented,reviewed,false);
}
ragdoll::Result AuthoredSimulation::start_matching_articulation_alignment(world::PersistentId owner,std::uint64_t activation,
    world::GlobalPosition candidate,const world::AnimationPlayer& clip,const presentation::System& shown,ragdoll::AlignPolicy policy){
    using R=ragdoll::Result;auto* a=state_->active_articulation(owner);
    if(!state_->world||state_->unpublished_step||!state_->controllers_current()||!state_->articulation_leases||!a||!activation||a->token.activation!=activation||
       state_->articulation_leases->phase(a->token)!=articulated_host::Phase::physical||!a->profile.active_balance||
       clip.rig!=a->token.id.rig||!world::valid(clip)||clip.time!=0||!clip.playing||clip.looping||!shown.bound_to(*state_->world))return R::invalid;
    const auto live=state_->world->articulated_pose(a->token.id.generation);
    const auto region=state_->world->region(a->token.id.region);
    auto loc=region?world::to_local_position(candidate,region->origin):std::nullopt;
    auto tr=state_->world->authored_transform(a->token.id.generation).value_or(world::AuthoredTransform{});
    if(!loc||!live||live->activation!=activation||live->phase!=world::ArticulatedPosePhase::live||!live->solver_tick||
       std::abs(tr.scale.x-1.F)>.001F||std::abs(tr.scale.y-1.F)>.001F||std::abs(tr.scale.z-1.F)>.001F||(policy.heading_parts&&(std::abs(tr.rotation.x)>.00001F||std::abs(tr.rotation.z)>.00001F)))return R::invalid;
    try{
        math::Vec3 root_pos{loc->x,loc->y,loc->z};
        const auto support=a->session->inspect_return_base(root_pos,true);if(support!=R::applied)return support;
        // No existing peer character may be moved aside for the alignment.
        const auto index=state_->character_lookup.find(owner);if(index==state_->character_lookup.end())return R::invalid;
        const auto& c=state_->characters[index->second];
        if(!state_->peer_clear(owner,a->token.id.region,root_pos,c.expected.radius,c.expected.height))return R::peer_blocked;
        const ragdoll::Pose root{root_pos,{tr.rotation.x,tr.rotation.y,tr.rotation.z,tr.rotation.w}};
        if(!ragdoll::detail::valid(root))return R::invalid;
        std::vector<presentation::Pose> samples;if(!shown.sample_animation_intent(owner,clip,samples))return R::invalid;
        std::array<ragdoll::JointPose,ragdoll::max_parts> goal{};
        for(unsigned i=0;i<a->profile.count;++i){const auto n=a->profile.parts[i].node;if(n>=samples.size())return R::invalid;
            const auto& node=samples[n];if(!std::isfinite(node.scale)||std::abs(node.scale-1.F)>.001F)return R::invalid;
            goal[i]={n,ragdoll::detail::compose(root,{node.translation,node.rotation})};
        }
        const auto result=a->session->start_alignment({goal.data(),a->profile.count},policy,activation,true);
        if(result==R::applied){a->alignment_playback=clip;if(auto ix=policy.heading_parts){a->comparison_root=root;a->accepted_reference=std::array<std::uint32_t,3>{a->profile.parts[(*ix)[0]].node,a->profile.parts[(*ix)[1]].node,a->profile.parts[(*ix)[2]].node};}}
        return result;
    }catch(...){state_->quarantine(*a);return R::quarantined;}
}
std::optional<AuthoredSimulation::AlignmentObservation> AuthoredSimulation::articulation_alignment(world::PersistentId owner,std::uint64_t activation)const noexcept{
    const auto* a=state_->active_articulation(owner);
    if(!a||!activation||a->token.activation!=activation||!state_->articulation_leases||
       state_->articulation_leases->phase(a->token)!=articulated_host::Phase::physical)return std::nullopt;
    return AlignmentObservation{a->session->alignment_state(),a->session->alignment_error()};
}
ragdoll::Result AuthoredSimulation::recover_matching_articulation(world::PersistentId owner,world::GlobalPosition candidate,
    const world::AnimationPlayer& playback,const presentation::System& presented){
    return recover_articulation_impl(owner,candidate,playback,presented,true,true);
}
ragdoll::Result AuthoredSimulation::recover_anatomical_articulation(world::PersistentId owner,std::uint64_t activation,
    std::uint32_t pelvis,std::uint32_t left,std::uint32_t right,const world::AnimationPlayer& clip,const presentation::System& presented){
    using R=ragdoll::Result; auto* a=state_->active_articulation(owner);
    if(!a||!activation||activation!=a->token.activation||!state_->world||!a->profile.active_balance||!state_->controllers_current()||
       a->accepted_reference!=std::array<std::uint32_t,3>{pelvis,left,right}||pelvis==left||pelvis==right||left==right||!world::valid(clip)||clip.time!=0||!clip.playing||clip.looping||clip.blend_weight!=0||
       clip.rig!=a->token.id.rig||!presented.bound_to(*state_->world)||!state_->articulation_leases)return R::invalid;
    auto phase=state_->articulation_leases->phase(a->token);if(phase==articulated_host::Phase::return_verification){
       if(!a->accepted_facing||!a->alignment_playback||*a->alignment_playback!=clip)return R::invalid;
       return recover_articulation_impl(owner,{},clip,presented,true,true,a->accepted_facing);
    }
    if(phase!=articulated_host::Phase::physical||!a->alignment_playback||*a->alignment_playback!=clip)return R::invalid;
    const auto basis=a->session->matched_registration();const auto reg=state_->world->region(a->token.id.region);
    if(!basis||!a->comparison_root||!reg)return R::not_settled;
    const auto matched=basis->apply(*a->comparison_root);
    auto& q=matched.orientation;const world::AuthoredRotation facing{q.x,q.y,q.z,q.w};
    const auto previous=state_->world->authored_transform(a->token.id.generation).value_or(world::AuthoredTransform{}).rotation;
    if(!world::valid(facing)||std::abs(q.x)>.00001F||std::abs(q.z)>.00001F||std::abs(q.w*previous.w+q.y*previous.y)<.9848F)return R::invalid;
    const auto pos=matched.position;auto glob=world::to_global_position({pos.x,pos.y,pos.z},reg->origin);
    if(!glob)return R::invalid;
    return recover_articulation_impl(owner,*glob,clip,presented,true,true,facing);
}
ragdoll::Result AuthoredSimulation::recover_articulation_impl(world::PersistentId owner,world::GlobalPosition candidate,
    const world::AnimationPlayer& playback,const presentation::System& presented,bool reviewed,bool strict,std::optional<world::AuthoredRotation> facing){
    using R=ragdoll::Result;using namespace articulated_host;
    if(!reviewed||!state_->world||!state_->articulation_leases||state_->unpublished_step||!state_->controllers_current())return R::invalid;
    auto* a=state_->active_articulation(owner);
    if(!a||playback.rig!=a->token.id.rig||!world::valid(playback)||!presented.bound_to(*state_->world)||!presented.can_sample_animation(owner,playback))return R::invalid;
    if(a->alignment_playback&&(!strict||*a->alignment_playback!=playback))return R::peer_blocked;
    auto* d=state_->domain_lookup.at(a->token.id.region);
    auto phase=state_->articulation_leases->phase(a->token);
    if(phase==Phase::physical){
        const auto r=state_->world->region(a->token.id.region);
        const auto local=r?world::to_local_position(candidate,r->origin):std::nullopt;
        if(!local)return R::invalid;
        R result=R::quarantined;
        try{
            result=a->session->recover({local->x,local->y,local->z},[&](auto point,float radius,float height){
                // Session has already resolved the ground height. Check BEFORE graph teardown.
                return state_->peer_clear(owner,a->token.id.region,point,radius,height)&&
                    (!strict||matches_grounded_handoff(*state_->world,owner,a->token.id.generation,
                        presented,playback,point,a->profile.count,facing));
            },true);
        }catch(...){state_->quarantine(*a);return R::quarantined;}
        const NativeOutcome observed{result,a->session->mode(),capsule_witness(*d,a->token.id.capsule),graph_witness(*d,a->profile),state_->coordinator.step_index()};
        phase=state_->articulation_leases->observe_recovery(a->token,observed);
        if(phase==Phase::physical)return result;
        if(phase==Phase::return_verification)a->accepted_facing=facing;
        if(phase!=Phase::return_verification||!state_->world->transition_articulated_pose(a->token.id.generation,a->token.activation,world::ArticulatedPosePhase::return_verification)){
            state_->quarantine(*a);return R::quarantined;
        }
    }
    if(phase!=Phase::return_verification)return R::quarantined;
    if(!state_->complete_articulated_return(*a,playback,reviewed))return R::unavailable;
    std::erase_if(state_->articulations,[&](const auto& x){return x.token.id.actor==owner;});
    return R::applied;
}
articulated_host::Phase AuthoredSimulation::articulation_phase(world::PersistentId owner)const noexcept{
    const auto* a=state_->active_articulation(owner);
    return a&&state_->articulation_leases?state_->articulation_leases->phase(a->token):articulated_host::Phase::unowned;
}
std::optional<ragdoll::BalancePhase> AuthoredSimulation::articulation_balance_phase(world::PersistentId owner)const noexcept{
    const auto* a=state_->active_articulation(owner);
    if(!a||!a->profile.active_balance||!state_->articulation_leases||
       state_->articulation_leases->phase(a->token)!=articulated_host::Phase::physical||
       a->session->mode()!=ragdoll::Mode::physical)return std::nullopt;
    return a->session->balance_phase();
}
std::uint64_t AuthoredSimulation::articulation_epoch()const noexcept{return state_->articulation_world_epoch;}
bool AuthoredSimulation::articulation_checkpoint_allowed()const noexcept{
    return !state_->articulation_leases||state_->articulation_leases->may_checkpoint_or_live_reset();
}
