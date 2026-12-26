#include <vice/runtime/presentation_proxy_session.hpp>
#include <algorithm>
#include <limits>
namespace vice::runtime {
namespace {
world::PersistentId pid(module::EntityId a) noexcept {world::PersistentId::Bytes v{};std::copy_n(a.bytes,16,v.begin());return world::PersistentId(v);}
module::EntityId mid(world::PersistentId a) noexcept {module::EntityId o{};std::copy_n(a.bytes().begin(),16,o.bytes);return o;}
module::Result status(ProxyStatus s) noexcept{
    switch(s){case ProxyStatus::ok:return module::Result::success;case ProxyStatus::unavailable:return module::Result::unavailable;
    case ProxyStatus::stale_reference:return module::Result::not_found;default:return module::Result::invalid_argument;}
}
std::optional<FinalVisualNodeSample> actual_final(const void* raw,const world::World& world,world::PersistentId root,std::uint32_t node,std::uint64_t frame) noexcept {
    try{
        const auto& system=*static_cast<const presentation::System*>(raw);
        if(!system.bound_to(world))return {};
        auto handle=world.find(root);if(!handle)return {};
        auto player=world.animation(*handle);if(!player)return {};
        const auto visual=world.visual_rotation_revision(*handle),revision=world.presentation_revision();
        const auto articulated=world.articulated_pose_revision(*handle),ownership=world.articulated_ownership_revision();
        auto pose=system.visual_node_pose(root,node);
        if(!pose||world.find(root)!=handle||world.animation(*handle)!=player||
            world.presentation_revision()!=revision||world.visual_rotation_revision(*handle)!=visual||
            world.articulated_pose_revision(*handle)!=articulated||world.articulated_ownership_revision()!=ownership)return {};
        return FinalVisualNodeSample{frame,revision,root,*handle,player->rig,node,*player,*pose,visual,articulated,ownership};
    }catch(...){return {};}
}
}
const world::ComponentTypeDesc& PresentationProxySession::authored_pool_schema(){
    using K=world::ComponentValueKind;
    static const world::ComponentTypeDesc schema{{*world::PersistentId::parse("1ee041ef-2c28-4bae-95bf-bdf6680c31aa")},"Presentation proxy pool",1,{{1,K::boolean,"eligible"}}};
    return schema;
}
bool PresentationProxySession::capture_authored_pool(const world::World& world) noexcept {
    if(authored_world_||active())return false;
    try{
        const auto& schema=authored_pool_schema();
        const auto present=world.component_type(schema.id);
        if(present&&*present!=schema)return false;
        std::array<AuthoredPoolEntry,max_presentation_proxies> frozen{};
        std::size_t count=0;
        if(present)for(const auto& entity:world.snapshot(world::ComponentPayloadSnapshot::render).entities){
            const auto handle=world.find(entity.persistent_id);if(!handle)return false;
            const auto* tag=world.component_view(*handle,schema.id);if(!tag)continue;
            if(!world::valid_component_payload(*tag,schema))return false;
            if(!std::get<bool>(tag->fields.front().value))continue;
            const auto mesh=world.resource_reference(*handle,world::ResourceRole::render_mesh);
            const auto resource=mesh?world.find_resource(*mesh):std::nullopt;
            if(count==frozen.size()||!mesh||!resource||!catalogue_.contains(*mesh))return false;
            frozen[count++]={entity.persistent_id,*handle,*mesh,*resource,world.rig_part(*handle)};
        }
        authored_world_=&world;authored_pool_=frozen;authored_count_=count;return true;
    }catch(...){return false;}
}
bool PresentationProxySession::authored_current(const world::World& world,world::PersistentId id)const{
    if(authored_world_!=&world)return false;
    const auto& schema=authored_pool_schema();if(world.component_type(schema.id)!=schema)return false;
    const auto found=std::find_if(authored_pool_.begin(),authored_pool_.begin()+authored_count_,[&](const auto& x){return x.id==id;});
    if(found==authored_pool_.begin()+authored_count_||world.find(id)!=found->owner||
        world.resource_reference(found->owner,world::ResourceRole::render_mesh)!=found->mesh||
        world.find_resource(found->mesh)!=found->mesh_handle||world.rig_part(found->owner)!=found->rig_part)return false;
    const auto* tag=world.component_view(found->owner,schema.id);
    return tag&&world::valid_component_payload(*tag,schema)&&std::get<bool>(tag->fields.front().value);
}
bool PresentationProxySession::active_current(const world::World& world)const noexcept{
    try{
        if(world_!=&world||!activation_||world_revision_!=world.presentation_revision()||!active_count_)return false;
        return std::all_of(active_pool_.begin(),active_pool_.begin()+active_count_,[&](auto id){return authored_current(world,id);});
    }catch(...){return false;}
}
void PresentationProxySession::clear() noexcept{
    registry_.clear();receipt_={};world_=nullptr;activation_=world_revision_=frame_=render_ticks_=0;
    authored_world_=nullptr;authored_pool_={};active_pool_={};authored_count_=active_count_=0;
}
module::Result PresentationProxySession::admit(const world::World& world,std::uint64_t activation,const module::PresentationProxySpec* specs,std::uint32_t count) noexcept{
    try{
        if(!activation||!specs||!count||count>max_presentation_proxies||!catalogue_.contains_authored_mesh||!system_||!system_->bound_to(world))return module::Result::invalid_argument;
        const auto& schema=authored_pool_schema();
        if(world.component_type(schema.id)!=schema||authored_world_!=&world)return module::Result::unavailable;
        std::array<ProxySpec,max_presentation_proxies> copied{};
        for(std::uint32_t i=0;i<count;++i){
            auto& out=copied[i];const auto& in=specs[i];out.entity=pid(in.entity);
            if(in.size!=sizeof(in)||in.reserved||out.entity.is_nil()||in.alternate_count>4||in.node_count>4)return module::Result::invalid_argument;
            const auto entity=world.find(out.entity);
            if(!entity||world.resource_reference(*entity,world::ResourceRole::render_mesh)!=world::ResourceId{pid(in.expected_mesh)})return module::Result::invalid_argument;
            const auto* tag=world.component_view(*entity,schema.id);
            if(!tag||!world::valid_component_payload(*tag,schema)||!std::get<bool>(tag->fields.front().value)||!authored_current(world,out.entity))return module::Result::unavailable;
            out.alternate_count=in.alternate_count;out.node_count=in.node_count;
            for(std::size_t j=0;j<4;++j){
                out.alternate_meshes[j]={pid(in.alternate_meshes[j])};
                const auto& n=in.node_bindings[j];
                if(n.reserved)return module::Result::invalid_argument;
                out.node_bindings[j]={pid(n.root),{pid(n.rig)},n.node,{{n.local_translation.x,n.local_translation.y,n.local_translation.z},{n.local_rotation.x,n.local_rotation.y,n.local_rotation.z,n.local_rotation.w},n.local_scale}};
                if(j<out.node_count){
                    // Actual renderer-matched final visual node, no guessed rig/bone.
                    const auto root=world.find(pid(n.root));const auto player=root?world.animation(*root):std::nullopt;
                    if(!root||!player||player->rig!=world::ResourceId{pid(n.rig)}||!system_->visual_node_pose(pid(n.root),n.node))return module::Result::unavailable;
                }
            }
        }
        const auto result=registry_.admit(world,activation,{copied.data(),count},catalogue_);
        if(result!=ProxyStatus::ok)return status(result);
        receipt_={};world_=&world;activation_=activation;world_revision_=world.presentation_revision();frame_=render_ticks_=0;
        active_pool_={};active_count_=count;for(std::size_t i=0;i<count;++i)active_pool_[i]=copied[i].entity;
        return module::Result::success;
    }catch(...){return module::Result::unavailable;}
}
module::Result PresentationProxySession::apply(const world::World& world,std::uint64_t activation,const module::PresentationProxyCommand* commands,std::uint32_t count) noexcept{
    if(activation_!=activation||!commands||!count||count>max_presentation_proxies)return module::Result::invalid_argument;
    if(!active_current(world))return module::Result::unavailable;
    std::array<ProxyCommand,max_presentation_proxies> copied{};
    for(std::uint32_t i=0;i<count;++i){
        const auto& in=commands[i];auto& out=copied[i];
        if(in.size!=sizeof(in)||in.visible>1||in.activation!=activation||static_cast<std::uint32_t>(in.placement)>2)return module::Result::invalid_argument;
        out.ref={in.activation,in.slot,in.revision};out.visible=in.visible!=0;out.mesh_index=in.mesh_index;out.placement=static_cast<ProxyPlacement>(in.placement);
        out.binding_index=in.node_binding;out.free_spatial={{in.position[0],in.position[1],in.position[2]},{in.region}};out.free_rotation={in.rotation.x,in.rotation.y,in.rotation.z,in.rotation.w};
    }
    const auto result=registry_.apply(world,activation,{copied.data(),count},catalogue_);
    // Keep unaffected item receipts; per-slot revision below rejects a changed
    // item immediately until the actual next renderer list is built.
    return status(result);
}
module::Result PresentationProxySession::read(const world::World& world,module::EntityId id,module::PresentationProxySnapshot& out) const noexcept{
    if(out.size!=sizeof(out))return module::Result::invalid_argument;
    if(!active_current(world))return module::Result::unavailable;
    const auto request=registry_.request(pid(id));if(!request)return module::Result::not_found;
    module::PresentationProxySnapshot result{};result.entity=id;result.activation=request->ref.activation;result.slot=request->ref.slot;result.revision=request->ref.revision;
    result.requested_visible=request->requested_visible;result.mesh_index=request->mesh_index;result.placement=static_cast<module::PresentationProxyPlacement>(request->placement);
    result.authored_rig_part=request->authored_rig_part;
    if(receipt_.activation==activation_)for(std::size_t i=0;i<receipt_.count;++i){
        const auto& sample=receipt_.entries[i];
        if(sample.ref!=request->ref||sample.entity!=request->entity)continue;
        result.render_frame=receipt_.render_frame;result.render_world_ticks=render_ticks_;
        result.listing=sample.status==ProxyRenderStatus::hidden?module::PresentationProxyListing::hidden:sample.status==ProxyRenderStatus::listed?module::PresentationProxyListing::listed:module::PresentationProxyListing::unavailable;
        if(sample.status==ProxyRenderStatus::listed){
            result.mesh=mid(sample.mesh.value);result.attachment_root=mid(sample.visual_attachment_root);result.node=sample.node;
            result.region=sample.spatial.region.value;result.position[0]=sample.spatial.global_position.x;result.position[1]=sample.spatial.global_position.y;result.position[2]=sample.spatial.global_position.z;
            result.rotation={sample.authored.rotation.x,sample.authored.rotation.y,sample.authored.rotation.z,sample.authored.rotation.w};
            result.scale={sample.authored.scale.x,sample.authored.scale.y,sample.authored.scale.z};
        }
    }
    out=result;return module::Result::success;
}
bool PresentationProxySession::project(const world::World& world,RuntimeRenderResidentScene& scene) noexcept{
    receipt_={};scene.presentation_proxy_receipt.reset();
    if(!active_current(world)||!system_||!system_->bound_to(world)||frame_==std::numeric_limits<std::uint64_t>::max())return false;
    ++frame_;
    const auto projection=registry_.project(world,activation_,frame_,catalogue_,{system_,&actual_final});
    if(!projection||!apply_presentation_proxy_projection(world,registry_,projection.projection,scene.meshes,receipt_))return false;
    render_ticks_=world.world_clock().ticks;scene.presentation_proxy_receipt=receipt_;
    try{
        for(std::size_t i=0;i<receipt_.count;++i){const auto& item=receipt_.entries[i];
            if(item.status==ProxyRenderStatus::listed&&(item.transform_override||!item.visual_attachment_root.is_nil()))
                scene.additional_interactive_entities.push_back(item.entity);
        }
    }catch(...){receipt_={};scene.presentation_proxy_receipt.reset();return false;}
    return true;
}
} // namespace vice::runtime
