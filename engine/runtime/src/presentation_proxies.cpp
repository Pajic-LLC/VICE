#include <vice/runtime/presentation_proxies.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace vice::runtime {
namespace {

bool eligible_proxy(const world::World& world,world::EntityId e) noexcept {
    return world.alive(e)&&world.spatial_state(e)&&world.resource_reference(e,world::ResourceRole::render_mesh)&&
        !world.character(e)&&!world.rigid_box(e)&&!world.camera(e)&&!world.light(e)&&!world.reflection_probe(e)&&
        !world.vehicle(e)&&!world.character_attachment(e)&&!world.animation(e)&&!world.audio_emitter(e)&&
        !world.distance_link(e)&&!world.powered_hinge(e)&&!world.swing_twist_joint(e)&&!world.physical_rig_binding(e)&&
        !world.dependency(e)&&!world.resource_reference(e,world::ResourceRole::static_collision_mesh)&&
        !world.resource_reference(e,world::ResourceRole::reflection_environment)&&!world.resource_reference(e,world::ResourceRole::sky_environment);
}
bool position_allowed(const world::World& world,world::SpatialState position) noexcept {
    if(!position.region.valid()||!world::finite(position.global_position))return false;
    const auto r=world.region(position.region);
    if(!r||r->fidelity!=world::RegionFidelity::full)return false;
    const auto local=world::to_local_position(position.global_position,r->origin);
    return local&&std::max({std::abs(local->x),std::abs(local->y),std::abs(local->z)})<=1e6F&&
        (!r->bounds||world::contains(*r->bounds,*local));
}
bool valid_pose(const presentation::Pose& p) noexcept {
    const auto& t=p.translation;
    return std::isfinite(t.x)&&std::isfinite(t.y)&&std::isfinite(t.z)&&
        std::abs(t.x)<=1e6F&&std::abs(t.y)<=1e6F&&std::abs(t.z)<=1e6F&&
        world::valid(world::AuthoredRotation{p.rotation.x,p.rotation.y,p.rotation.z,p.rotation.w})&&
        std::isfinite(p.scale)&&p.scale>0&&p.scale<=1e3F;
}
bool valid_location(ProxyPlacement mode) noexcept {
    return mode==ProxyPlacement::authored||mode==ProxyPlacement::free_pose||mode==ProxyPlacement::rigid_node;
}
bool mesh_available(const void* data,world::ResourceId id) noexcept {
    if(!data)return false;
    const auto* r=static_cast<const CookedMeshCatalog*>(data)->find(id);
    return r&&r->resource_id==id&&!r->runtime_generated&&r->vertex_count() != 0U&&r->index_count() != 0U;
}
bool matching_root(const world::World& world,world::EntityId root,world::PersistentId id,
    world::ResourceId rig,world::ResourceHandle rig_handle,world::RegionId region) noexcept {
    const auto current=world.find(id);
    const auto anim=current?world.animation(*current):std::nullopt;
    const auto location=current?world.spatial_state(*current):std::nullopt;
    if(!current||*current!=root||!world.alive(root)||!anim||anim->rig!=rig||
       world.find_resource(rig)!=rig_handle||!location||location->region!=region||!position_allowed(world,*location))return false;
    const auto t=world.authored_transform(root).value_or(world::AuthoredTransform{});
    return world::valid(t)&&t.scale.x==t.scale.y&&t.scale.y==t.scale.z&&t.scale.x<=1e3F;
}
std::optional<std::pair<world::SpatialState,world::AuthoredTransform>> attach_pose(
    const world::World& world,world::EntityId root,world::RegionId region,
    world::AuthoredScale proxy_scale,const presentation::Pose& node,const presentation::Pose& offset) noexcept {
    const auto root_spatial=world.spatial_state(root);
    if(!root_spatial||root_spatial->region!=region||!valid_pose(node)||!valid_pose(offset))return std::nullopt;
    const auto authored=world.authored_transform(root).value_or(world::AuthoredTransform{});
    if(!world::valid(authored)||authored.scale.x!=authored.scale.y||authored.scale.x!=authored.scale.z||
        authored.scale.x>1e3F||!world::valid(proxy_scale))return std::nullopt;
    const presentation::Pose root_pose{{},{authored.rotation.x,authored.rotation.y,authored.rotation.z,authored.rotation.w},authored.scale.x};
    const auto combined=presentation::compose(root_pose,presentation::compose(node,offset));
    if(!valid_pose(combined))return std::nullopt;
    world::SpatialState spatial{{root_spatial->global_position.x+combined.translation.x,
        root_spatial->global_position.y+combined.translation.y,root_spatial->global_position.z+combined.translation.z},region};
    const world::AuthoredTransform transform{{combined.rotation.x,combined.rotation.y,combined.rotation.z,combined.rotation.w},
        {proxy_scale.x*combined.scale,proxy_scale.y*combined.scale,proxy_scale.z*combined.scale}};
    if(!position_allowed(world,spatial)||!world::valid(transform))return std::nullopt;
    return std::pair{spatial,transform};
}
} // namespace

ProxyMeshCatalogueView presentation_proxy_catalogue(const CookedMeshCatalog& catalog) noexcept {
    return {&catalog,&mesh_available};
}
bool PresentationProxyRegistry::current(const world::World& world,std::uint64_t activation) const noexcept {
    return world_==&world&&activation&&activation_==activation&&world_revision_==world.presentation_revision();
}
const PresentationProxyRegistry::Entry* PresentationProxyRegistry::entry(ProxyRef ref) const noexcept {
    if(!activation_||ref.activation!=activation_||!ref.slot||ref.slot>count_)return nullptr;
    const auto& e=entries_[ref.slot-1];
    return ref.revision==e.revision?&e:nullptr;
}
void PresentationProxyRegistry::clear() noexcept {
    world_=nullptr;activation_=world_revision_=last_frame_=bank_revision_=applied_frame_=0;entries_={};count_=0;
}
ProxyStatus PresentationProxyRegistry::admit(const world::World& world,std::uint64_t activation,
    std::span<const ProxySpec> specs,ProxyMeshCatalogueView catalogue) noexcept {
    if(!activation||activation<=last_activation_)return ProxyStatus::invalid_scope;
    if(specs.empty()||specs.size()>entries_.size()||!catalogue.contains_authored_mesh)return ProxyStatus::invalid_catalog;
    std::array<Entry,max_presentation_proxies> candidate{};
    for(std::size_t i=0;i<specs.size();++i){
        const auto& spec=specs[i];auto& e=candidate[i];
        if(spec.entity.is_nil()||spec.alternate_count>spec.alternate_meshes.size()||spec.node_count>spec.node_bindings.size())return ProxyStatus::invalid_catalog;
        for(std::size_t j=0;j<i;++j)if(candidate[j].id==spec.entity)return ProxyStatus::invalid_catalog;
        const auto handle=world.find(spec.entity);
        if(!handle||!eligible_proxy(world,*handle))return ProxyStatus::invalid_catalog;
        e.id=spec.entity;e.handle=*handle;
        const auto spatial=world.spatial_state(*handle);
        if(!spatial||!position_allowed(world,*spatial))return ProxyStatus::invalid_catalog;
        e.region=spatial->region;e.rig_part=world.rig_part(*handle);e.mesh_count=1+spec.alternate_count;e.node_count=spec.node_count;
        const auto primary=world.resource_reference(*handle,world::ResourceRole::render_mesh);
        if(!primary)return ProxyStatus::invalid_catalog;
        if(e.rig_part){
            if(spec.alternate_count||spec.node_count)return ProxyStatus::invalid_catalog;
            const auto root=world.find(e.rig_part->root);
            const auto anim=root?world.animation(*root):std::nullopt;
            const auto rig=anim?world.find_resource(anim->rig):std::nullopt;
            if(!root||!anim||!rig||!matching_root(world,*root,e.rig_part->root,anim->rig,*rig,e.region))return ProxyStatus::invalid_catalog;
            e.rig_root=*root;e.rig_resource=anim->rig;e.rig_handle=*rig;
        }
        for(std::size_t j=0;j<e.mesh_count;++j){
            const auto id=j==0?*primary:spec.alternate_meshes[j-1];
            const auto resource=world.find_resource(id);
            if(!id.valid()||!resource||!catalogue.contains(id))return ProxyStatus::invalid_catalog;
            for(std::size_t k=0;k<j;++k)if(e.meshes[k].id==id)return ProxyStatus::invalid_catalog;
            e.meshes[j]={id,*resource};
        }
        for(std::size_t j=0;j<spec.node_count;++j){
            const auto& node=spec.node_bindings[j];
            if(node.root.is_nil()||node.root==e.id||node.node>=128||!valid_pose(node.local_offset)||
               std::max({std::abs(node.local_offset.translation.x),std::abs(node.local_offset.translation.y),std::abs(node.local_offset.translation.z)})>1000.F)
                return ProxyStatus::invalid_catalog;
            for(std::size_t k=0;k<j;++k)if(e.nodes[k].spec.root==node.root&&e.nodes[k].spec.node==node.node)return ProxyStatus::invalid_catalog;
            const auto root=world.find(node.root);const auto rig=world.find_resource(node.rig);
            if(!root||!rig||!matching_root(world,*root,node.root,node.rig,*rig,e.region))return ProxyStatus::invalid_catalog;
            e.nodes[j]={node,*root,*rig};
        }
        for(std::size_t j=spec.alternate_count;j<spec.alternate_meshes.size();++j)
            if(spec.alternate_meshes[j].valid())return ProxyStatus::invalid_catalog;
        for(std::size_t j=spec.node_count;j<spec.node_bindings.size();++j)
            if(!spec.node_bindings[j].root.is_nil()||spec.node_bindings[j].rig.valid())return ProxyStatus::invalid_catalog;
        e.state.ref={activation,static_cast<std::uint32_t>(i+1),1}; // initially hidden
    }
    world_=&world;activation_=last_activation_=activation;world_revision_=world.presentation_revision();last_frame_=applied_frame_=0;bank_revision_=1;
    entries_=candidate;count_=specs.size();return ProxyStatus::ok;
}
std::optional<ProxyRequestView> PresentationProxyRegistry::request(world::PersistentId id) const noexcept {
    for(std::size_t i=0;i<count_;++i)if(entries_[i].id==id){
        const auto& e=entries_[i];return ProxyRequestView{e.state.ref,e.id,e.state.visible,e.state.mesh_index,e.state.placement,e.rig_part.has_value()};
    }
    return std::nullopt;
}
ProxyStatus PresentationProxyRegistry::apply(const world::World& world,std::uint64_t activation,
    std::span<const ProxyCommand> commands,ProxyMeshCatalogueView catalogue) noexcept {
    if(!current(world,activation))return ProxyStatus::invalid_scope;
    if(commands.empty()||commands.size()>count_||bank_revision_==std::numeric_limits<std::uint64_t>::max())return ProxyStatus::invalid_request;
    std::array<bool,max_presentation_proxies> used{};
    for(const auto& command:commands){
        const auto* found=entry(command.ref);
        if(!found||found->revision==std::numeric_limits<std::uint64_t>::max())return ProxyStatus::stale_reference;
        const auto& e=*found;
        if(used[command.ref.slot-1])return ProxyStatus::invalid_request;
        used[command.ref.slot-1]=true;
        if(world.find(e.id)!=e.handle||!eligible_proxy(world,e.handle)||world.rig_part(e.handle)!=e.rig_part||
           world.resource_reference(e.handle,world::ResourceRole::render_mesh)!=e.meshes[0].id||
           world.find_resource(e.meshes[0].id)!=e.meshes[0].handle)return ProxyStatus::invalid_scope;
        if(!valid_location(command.placement)||command.mesh_index>=e.mesh_count||
           (e.rig_part&&(command.mesh_index!=0||command.placement!=ProxyPlacement::authored))||
           (command.placement!=ProxyPlacement::rigid_node&&command.binding_index!=0))return ProxyStatus::invalid_request;
        const auto& mesh=e.meshes[command.mesh_index];
        if(world.find_resource(mesh.id)!=mesh.handle||!catalogue.contains(mesh.id))return ProxyStatus::unavailable;
        if(command.placement==ProxyPlacement::free_pose&&
            (command.free_spatial.region!=e.region||!position_allowed(world,command.free_spatial)||!world::valid(command.free_rotation)))return ProxyStatus::invalid_request;
        if(command.placement==ProxyPlacement::rigid_node){
            if(command.binding_index>=e.node_count)return ProxyStatus::invalid_request;
            const auto& binding=e.nodes[command.binding_index];
            if(!matching_root(world,binding.root,binding.spec.root,binding.spec.rig,binding.rig,e.region))return ProxyStatus::unavailable;
        }
    }
    for(const auto& command:commands){
        auto& e=entries_[command.ref.slot-1];e.state=command;e.state.ref.revision=++e.revision;
    }
    ++bank_revision_;return ProxyStatus::ok;
}
ProxyProjectionResult PresentationProxyRegistry::project(const world::World& world,std::uint64_t activation,
    std::uint64_t render_frame,ProxyMeshCatalogueView catalogue,FinalVisualNodeReader nodes) noexcept {
    ProxyProjectionResult out{};
    if(!current(world,activation)||!render_frame||render_frame<=last_frame_)return out;
    auto& frame=out.projection;frame.world_=&world;frame.registry_=this;frame.bank_revision_=bank_revision_;frame.activation_=activation;frame.revision_=world_revision_;frame.frame_=render_frame;frame.count_=count_;
    frame.ownership_revision_=world.articulated_ownership_revision();
    for(std::size_t i=0;i<count_;++i){
        const auto& e=entries_[i];auto& projection=frame.entries_[i];auto& view=projection.readback;
        if(world.find(e.id)!=e.handle||!eligible_proxy(world,e.handle)||world.rig_part(e.handle)!=e.rig_part||
           world.resource_reference(e.handle,world::ResourceRole::render_mesh)!=e.meshes[0].id||
           world.find_resource(e.meshes[0].id)!=e.meshes[0].handle){
            out.status=ProxyStatus::invalid_scope;return out;
        }
        projection.owner=e.handle;projection.original_mesh=e.meshes[0].id;
        projection.original_handle=e.meshes[0].handle;projection.selected_handle=e.meshes[e.state.mesh_index].handle;
        projection.source_spatial=world.spatial_state(e.handle);projection.source_transform=world.authored_transform(e.handle);
        view.ref=e.state.ref;view.entity=e.id;view.mesh=e.meshes[e.state.mesh_index].id;
        view.status=ProxyRenderStatus::hidden;
        if(!e.state.visible)continue;
        view.status=ProxyRenderStatus::unavailable;
        const auto location=world.spatial_state(e.handle);
        const auto transform=world.authored_transform(e.handle).value_or(world::AuthoredTransform{});
        const auto& mesh=e.meshes[e.state.mesh_index];
        if(!location||location->region!=e.region||!position_allowed(world,*location)||!world::valid(transform)||
           world.find_resource(mesh.id)!=mesh.handle||!catalogue.contains(mesh.id))continue;
        view.spatial=*location;view.authored=transform;
        if(e.rig_part){
            if(!matching_root(world,e.rig_root,e.rig_part->root,e.rig_resource,e.rig_handle,e.region))continue;
            view.visual_attachment_root=e.rig_part->root;view.node=e.rig_part->node;
            projection.sampled_root=e.rig_root;projection.root_spatial=world.spatial_state(e.rig_root);
            projection.root_transform=world.authored_transform(e.rig_root);projection.root_playback=world.animation(e.rig_root);
            projection.root_visual_rotation_revision=world.visual_rotation_revision(e.rig_root);
            projection.root_articulated_pose_revision=world.articulated_pose_revision(e.rig_root);
            const auto articulated=world.articulated_pose(e.rig_root);
            if(articulated&&articulated->phase!=world::ArticulatedPosePhase::live)continue;
            // Existing authored skinned/rigid part is shown/hidden only. Its
            // mesh/topology and actual skinning path remain authoritative.
        }else if(e.state.placement==ProxyPlacement::free_pose){
            if(!position_allowed(world,e.state.free_spatial))continue;
            view.spatial=e.state.free_spatial;view.authored.rotation=e.state.free_rotation;view.transform_override=true;
        }else if(e.state.placement==ProxyPlacement::rigid_node){
            const auto& binding=e.nodes[e.state.binding_index];
            if(!nodes.read||!matching_root(world,binding.root,binding.spec.root,binding.spec.rig,binding.rig,e.region))continue;
            const auto actual=world.animation(binding.root);
            const auto root_spatial=world.spatial_state(binding.root);
            const auto root_transform=world.authored_transform(binding.root);
            const auto visual_revision=world.visual_rotation_revision(binding.root);
            const auto articulated_revision=world.articulated_pose_revision(binding.root);
            const auto articulated=world.articulated_pose(binding.root);
            // Stamp even unavailable projections; a later release or solver
            // publish must not consume a stale hide/list decision.
            projection.sampled_root=binding.root;projection.root_spatial=root_spatial;
            projection.root_transform=root_transform;projection.root_playback=actual;
            projection.root_visual_rotation_revision=visual_revision;
            projection.root_articulated_pose_revision=articulated_revision;
            view.visual_attachment_root=binding.spec.root;view.node=binding.spec.node;
            if(articulated&&articulated->phase!=world::ArticulatedPosePhase::live)continue;
            const auto sample=nodes.read(nodes.context,world,binding.spec.root,binding.spec.node,render_frame);
            if(!actual||!sample||sample->render_frame!=render_frame||sample->presentation_revision!=world_revision_||
               sample->root!=binding.spec.root||sample->root_handle!=binding.root||sample->rig!=binding.spec.rig||
               sample->node!=binding.spec.node||sample->playback!=*actual||sample->visual_rotation_revision!=visual_revision||
               sample->articulated_pose_revision!=articulated_revision||sample->articulated_ownership_revision!=frame.ownership_revision_||
               world.animation(binding.root)!=actual||world.spatial_state(binding.root)!=root_spatial||
               world.authored_transform(binding.root)!=root_transform||world.visual_rotation_revision(binding.root)!=visual_revision||
               world.articulated_pose_revision(binding.root)!=articulated_revision)continue;
            const auto placement=attach_pose(world,binding.root,e.region,transform.scale,
                sample->root_space_visual_pose,binding.spec.local_offset);
            if(!placement)continue;
            view.spatial=placement->first;view.authored=placement->second;view.transform_override=true;

        }
        view.status=ProxyRenderStatus::listed; // candidate; final receipt validates actual mesh-list inclusion
    }
    if(!current(world,activation)||frame.ownership_revision_!=world.articulated_ownership_revision()){out.status=ProxyStatus::invalid_scope;return out;}
    last_frame_=render_frame;out.status=ProxyStatus::ok;return out;
}
bool PresentationProxyRegistry::accepts_projection(const world::World& world,const ProxyProjection& p) const noexcept {
    return p.registry_==this&&p.current(world)&&current(world,p.activation_)&&p.frame_==last_frame_&&
        p.frame_!=applied_frame_&&p.bank_revision_==bank_revision_&&p.count_==count_;
}
bool PresentationProxyRegistry::consume_projection(const world::World& world,const ProxyProjection& p) noexcept {
    if(!accepts_projection(world,p))return false;
    applied_frame_=p.frame_;return true;
}
bool apply_presentation_proxy_projection(const world::World& world,PresentationProxyRegistry& registry,const ProxyProjection& projection,
    std::vector<RenderMeshInstance>& instances,ProxyMeshListReceipt& receipt) noexcept {
    receipt={}; // a failed operation never exposes an old list receipt
    if(!registry.accepts_projection(world,projection)||projection.entries().empty()||projection.entries().size()>max_presentation_proxies)return false;
    const auto entries=projection.entries();
    std::array<unsigned,max_presentation_proxies> matches{};
    std::array<std::size_t,max_presentation_proxies> indices{};
    for(std::size_t i=0;i<entries.size();++i){
        const auto& e=entries[i];
        if(world.find(e.readback.entity)!=e.owner||!eligible_proxy(world,e.owner)||
           world.resource_reference(e.owner,world::ResourceRole::render_mesh)!=e.original_mesh||
           world.find_resource(e.original_mesh)!=e.original_handle||
           world.spatial_state(e.owner)!=e.source_spatial||world.authored_transform(e.owner)!=e.source_transform)return false;
        if(e.readback.status==ProxyRenderStatus::listed&&world.find_resource(e.readback.mesh)!=e.selected_handle)return false;
        if(e.sampled_root.valid()&&(world.find(e.readback.visual_attachment_root)!=e.sampled_root||
           world.spatial_state(e.sampled_root)!=e.root_spatial||
           world.authored_transform(e.sampled_root)!=e.root_transform||world.animation(e.sampled_root)!=e.root_playback||
           world.visual_rotation_revision(e.sampled_root)!=e.root_visual_rotation_revision||
           world.articulated_pose_revision(e.sampled_root)!=e.root_articulated_pose_revision))return false;
        for(std::size_t j=0;j<i;++j)if(entries[i].readback.entity==entries[j].readback.entity)return false;
    }
    for(std::size_t n=0;n<instances.size();++n)for(std::size_t i=0;i<entries.size();++i)
        if(instances[n].entity==entries[i].readback.entity){
            if(++matches[i]!=1||instances[n].mesh!=entries[i].original_mesh)return false;
            indices[i]=n;
        }
    for(std::size_t i=0;i<entries.size();++i)
        if(entries[i].readback.status==ProxyRenderStatus::listed&&matches[i]!=1)return false;
    if(!registry.consume_projection(world,projection))return false;
    ProxyMeshListReceipt accepted{};accepted.activation=projection.activation();accepted.render_frame=projection.frame();accepted.count=entries.size();
    for(std::size_t i=0;i<entries.size();++i){
        const auto& v=entries[i].readback;accepted.entries[i]=v;
        if(v.status!=ProxyRenderStatus::listed)continue;
        auto& instance=instances[indices[i]];instance.mesh=v.mesh;
        if(v.transform_override){instance.spatial=v.spatial;instance.authored=v.authored;}
    }
    std::erase_if(instances,[&](const RenderMeshInstance& instance){
        return std::any_of(entries.begin(),entries.end(),[&](const ProxyProjectionEntry& e){
            return e.readback.entity==instance.entity&&e.readback.status!=ProxyRenderStatus::listed;
        });
    });
    receipt=accepted;return true;
}
} // namespace vice::runtime
