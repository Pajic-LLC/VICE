#include <vice/runtime/presentation_proxies.hpp>
#include <vice/runtime/render_streaming.hpp>
#include <vice/world/snapshot_file.hpp>

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
using namespace vice;
using namespace vice::runtime;
#define CHECK(x) do {if(!(x))throw std::runtime_error(std::string(__func__)+":"+std::to_string(__LINE__)+" " #x);}while(false)
static world::PersistentId id(std::uint8_t value){
    world::PersistentId::Bytes bytes{};bytes[0]=77;bytes[15]=value;return world::PersistentId{bytes};
}
struct Fixture {
    world::World world;
    world::RegionId region{1};
    world::ResourceId primary{id(1)},variant{id(2)},rig{id(3)},other_rig{id(4)};
    world::EntityId ground{},ear_left{},ear_right{},body{},shirt{},ordinary{};
    bool allow_variant=true,allow_primary=true;
    Fixture(){
        world::RegionDesc r{};r.id=region;r.simulation_island={1};r.origin={100,200,300};
        CHECK(world.register_region(r));
        world::RegionDesc other{};other.id={2};other.simulation_island={2};other.origin={200,200,300};
        CHECK(world.register_region(other));
        for(auto resource:{primary,variant,rig,other_rig})CHECK(world.create_resource(resource));
        body=*world.create_entity(id(10));CHECK(world.set_spatial_state(body,{{100,200,300},region}));
        CHECK(world.set_authored_transform(body,{{},{2,2,2}}));CHECK(world.set_animation(body,{rig}));
        const auto mesh=[&](std::uint8_t n,double x){
            const auto e=*world.create_entity(id(n));
            CHECK(world.set_spatial_state(e,{{100+x,200,300},region}));
            CHECK(world.set_resource_reference(e,{world::ResourceRole::render_mesh,primary}));
            return e;
        };
        ground=mesh(11,0);ear_left=mesh(12,1);ear_right=mesh(13,2);shirt=mesh(14,3);ordinary=mesh(15,4);
        CHECK(world.set_rig_part(shirt,{id(10),3}));
    }
    [[nodiscard]] ProxyMeshCatalogueView catalogue() noexcept {
        return {this,[](const void* data,world::ResourceId mesh) noexcept {
            const auto& f=*static_cast<const Fixture*>(data);
            return (mesh==f.primary&&f.allow_primary)||(mesh==f.variant&&f.allow_variant);
        }};
    }
    [[nodiscard]] ProxySpec prop(std::uint8_t n=11) const {
        ProxySpec spec{};spec.entity=id(n);spec.alternate_count=1;spec.alternate_meshes[0]=variant;return spec;
    }
    [[nodiscard]] ProxySpec ear(std::uint8_t n,float x) const {
        ProxySpec s{};s.entity=id(n);s.node_count=1;s.node_bindings[0]={id(10),rig,2,{{x,0,0},{},1}};return s;
    }
    [[nodiscard]] ProxySpec skin() const {ProxySpec s{};s.entity=id(14);return s;}
    // Exact authored instance list without renderer/GPU. The actual builder
    // overload separately calls the same projection helper.
    [[nodiscard]] std::vector<RenderMeshInstance> meshes() const {
        std::vector<RenderMeshInstance> out;
        for(const auto& e:world.snapshot(world::ComponentPayloadSnapshot::render).entities){
            if(!e.spatial_state)continue;
            const auto r=world.region(e.spatial_state->region);if(!r||r->fidelity==world::RegionFidelity::inactive)continue;
            for(const auto& ref:e.resource_references)if(ref.role==world::ResourceRole::render_mesh)
                out.push_back({e.persistent_id,ref.resource,std::nullopt,*e.spatial_state,e.authored_transform.value_or(world::AuthoredTransform{})});
        }
        return out;
    }
    [[nodiscard]] std::vector<std::byte> saved() const {
        auto capture=world::encode_world_snapshot(world.snapshot());CHECK(capture);return capture.bytes;
    }
};
static const RenderMeshInstance* mesh(const std::vector<RenderMeshInstance>& list,std::uint8_t n){
    for(const auto& e:list){if(e.entity==id(n))return &e;}return nullptr;
}
static const ProxyRenderReadback* readback(const ProxyMeshListReceipt& receipt,std::uint8_t n){
    for(std::size_t i=0;i<receipt.count;++i)if(receipt.entries[i].entity==id(n))return &receipt.entries[i];
    return nullptr;
}
static ProxyCommand command(PresentationProxyRegistry& registry,std::uint8_t n,bool visible=true){
    const auto view=registry.request(id(n));CHECK(view);
    ProxyCommand c{};c.ref=view->ref;c.visible=visible;return c;
}
static bool near(double a,double b){return std::abs(a-b)<1e-4;}
struct VisualReader {
    bool missing=false,stale_frame=false,stale_playback=false,wrong_node=false,nonfinite=false,stale_visual=false,stale_articulated=false;
    float x=1;
    [[nodiscard]] FinalVisualNodeReader view() noexcept {
        return {this,[](const void* data,const world::World& world,world::PersistentId root,std::uint32_t node,std::uint64_t frame) noexcept
            ->std::optional<FinalVisualNodeSample>{
            const auto& self=*static_cast<const VisualReader*>(data);
            if(self.missing)return std::nullopt;
            const auto handle=world.find(root);if(!handle)return std::nullopt;
            const auto playback=world.animation(*handle);if(!playback)return std::nullopt;
            FinalVisualNodeSample sample{self.stale_frame?frame-1:frame,world.presentation_revision(),root,*handle,playback->rig,
                self.wrong_node?node+1:node,*playback,{{self.nonfinite?std::numeric_limits<float>::quiet_NaN():self.x,2,3},{},1.5F}};
            sample.visual_rotation_revision=world.visual_rotation_revision(*handle)+(self.stale_visual?1:0);
            sample.articulated_pose_revision=world.articulated_pose_revision(*handle)+(self.stale_articulated?1:0);
            sample.articulated_ownership_revision=world.articulated_ownership_revision();
            if(self.stale_playback)sample.playback.time+=1;
            return sample;
        }};
    }
};
void test_hidden_default_and_world_unchanged(){
    Fixture f;const auto before=f.saved();PresentationProxyRegistry registry;
    const auto s=f.prop();CHECK(registry.admit(f.world,10,{&s,1},f.catalogue())==ProxyStatus::ok);
    CHECK(!registry.request(id(11))->requested_visible);
    auto list=f.meshes();CHECK(mesh(list,11)&&mesh(list,15));
    auto projection=registry.project(f.world,10,1,f.catalogue());CHECK(projection);
    ProxyMeshListReceipt receipt;CHECK(apply_presentation_proxy_projection(f.world,registry,projection.projection,list,receipt));
    CHECK(!mesh(list,11)&&mesh(list,15)&&readback(receipt,11)->status==ProxyRenderStatus::hidden);
    CHECK(receipt.activation==10&&receipt.render_frame==1&&f.saved()==before);
}
void test_atomic_variant_free_pose_and_readback(){
    Fixture f;const auto before=f.saved();PresentationProxyRegistry registry;
    const auto s=f.prop();CHECK(registry.admit(f.world,10,{&s,1},f.catalogue())==ProxyStatus::ok);
    auto c=command(registry,11);c.mesh_index=1;c.placement=ProxyPlacement::free_pose;c.free_spatial={{101,202,303},f.region};
    const auto initial=c.ref;
    CHECK(registry.apply(f.world,10,{&c,1},f.catalogue())==ProxyStatus::ok);
    CHECK(registry.apply(f.world,10,{&c,1},f.catalogue())==ProxyStatus::stale_reference);
    CHECK(registry.request(id(11))->ref.revision==initial.revision+1);
    auto result=registry.project(f.world,10,1,f.catalogue());CHECK(result);
    auto list=f.meshes();ProxyMeshListReceipt receipt;
    CHECK(apply_presentation_proxy_projection(f.world,registry,result.projection,list,receipt));
    const auto* found=mesh(list,11);CHECK(found&&found->mesh==f.variant&&found->spatial.global_position==c.free_spatial.global_position);
    CHECK(readback(receipt,11)->status==ProxyRenderStatus::listed&&readback(receipt,11)->mesh==f.variant);
    CHECK(f.saved()==before&&f.world.resource_reference(f.ground,world::ResourceRole::render_mesh)==f.primary);
}
void test_distinct_rigid_proxies_same_node_real_current_visual_pose(){
    Fixture f;const auto before=f.saved();PresentationProxyRegistry registry;
    const std::array catalogue={f.ear(12,-.2F),f.ear(13,.2F)};CHECK(registry.admit(f.world,9,catalogue,f.catalogue())==ProxyStatus::ok);
    std::array requests={command(registry,12),command(registry,13)};
    for(auto& c:requests)c.placement=ProxyPlacement::rigid_node;
    CHECK(registry.apply(f.world,9,requests,f.catalogue())==ProxyStatus::ok);
    VisualReader support;auto frame=registry.project(f.world,9,1,f.catalogue(),support.view());CHECK(frame);
    auto list=f.meshes();ProxyMeshListReceipt receipt;CHECK(apply_presentation_proxy_projection(f.world,registry,frame.projection,list,receipt));
    const auto* left=mesh(list,12);const auto* right=mesh(list,13);
    CHECK(left&&right&&near(left->spatial.global_position.x,101.4)&&near(right->spatial.global_position.x,102.6));
    CHECK(near(left->spatial.global_position.y,204)&&near(left->spatial.global_position.z,306)&&near(right->authored.scale.x,3));
    CHECK(readback(receipt,12)->visual_attachment_root==id(10)&&readback(receipt,13)->node==2);
    CHECK(!f.world.rig_part(f.ear_left)&&!f.world.rig_part(f.ear_right)&&f.saved()==before);
    // The next current sampled pose moves both props, not any persistent entity.
    support.x=2;frame=registry.project(f.world,9,2,f.catalogue(),support.view());CHECK(frame);
    list=f.meshes();CHECK(apply_presentation_proxy_projection(f.world,registry,frame.projection,list,receipt));
    CHECK(near(mesh(list,13)->spatial.global_position.x,104.6)&&f.saved()==before);
}
void test_missing_or_stale_visual_pose_never_falls_back_to_authored(){
    Fixture f;PresentationProxyRegistry registry;const auto s=f.ear(12,0);
    CHECK(registry.admit(f.world,11,{&s,1},f.catalogue())==ProxyStatus::ok);
    auto c=command(registry,12);c.placement=ProxyPlacement::rigid_node;CHECK(registry.apply(f.world,11,{&c,1},f.catalogue())==ProxyStatus::ok);
    for(std::uint64_t n=1;n<=7;++n){
        VisualReader sample;sample.missing=n==2;sample.stale_frame=n==3;sample.stale_playback=n==4;sample.wrong_node=n==5;sample.nonfinite=n==6;sample.stale_visual=n==7;
        auto frame=registry.project(f.world,11,n,f.catalogue(),n==1?FinalVisualNodeReader{}:sample.view());CHECK(frame);
        auto list=f.meshes();ProxyMeshListReceipt receipt;CHECK(apply_presentation_proxy_projection(f.world,registry,frame.projection,list,receipt));
        CHECK(!mesh(list,12)&&mesh(list,15)&&readback(receipt,12)->status==ProxyRenderStatus::unavailable);
    }
}
void test_authored_skin_visibility_no_mesh_or_root_rebind(){
    Fixture f;const auto before=f.saved();PresentationProxyRegistry registry;
    const auto s=f.skin();CHECK(registry.admit(f.world,10,{&s,1},f.catalogue())==ProxyStatus::ok);
    CHECK(registry.request(id(14))->authored_rig_part);
    auto c=command(registry,14);c.placement=ProxyPlacement::free_pose;c.free_spatial={{100,200,300},f.region};
    CHECK(registry.apply(f.world,10,{&c,1},f.catalogue())==ProxyStatus::invalid_request);
    c.placement=ProxyPlacement::authored;c.mesh_index=1;CHECK(registry.apply(f.world,10,{&c,1},f.catalogue())==ProxyStatus::invalid_request);
    c.mesh_index=0;CHECK(registry.apply(f.world,10,{&c,1},f.catalogue())==ProxyStatus::ok);
    auto frame=registry.project(f.world,10,1,f.catalogue());auto list=f.meshes();ProxyMeshListReceipt receipt;
    CHECK(frame&&apply_presentation_proxy_projection(f.world,registry,frame.projection,list,receipt));
    CHECK(mesh(list,14)&&mesh(list,14)->mesh==f.primary&&!readback(receipt,14)->transform_override&&f.saved()==before);
    c=command(registry,14,false);CHECK(registry.apply(f.world,10,{&c,1},f.catalogue())==ProxyStatus::ok);
    frame=registry.project(f.world,10,2,f.catalogue());list=f.meshes();CHECK(frame&&apply_presentation_proxy_projection(f.world,registry,frame.projection,list,receipt));
    CHECK(!mesh(list,14)&&f.saved()==before);
}
void test_atomic_catalog_rejects_invalid_entities_and_duplicate(){
    Fixture f;PresentationProxyRegistry registry;
    auto good=f.prop();auto bad=good;std::array pair={good,bad};
    CHECK(registry.admit(f.world,1,pair,f.catalogue())==ProxyStatus::invalid_catalog);
    CHECK(!registry.request(id(11)));
    bad=f.skin();bad.alternate_count=1;bad.alternate_meshes[0]=f.variant;
    CHECK(registry.admit(f.world,1,{&bad,1},f.catalogue())==ProxyStatus::invalid_catalog);
    CHECK(f.world.set_resource_reference(f.ordinary,{world::ResourceRole::static_collision_mesh,f.primary}));
    bad=f.prop(15);CHECK(registry.admit(f.world,1,{&bad,1},f.catalogue())==ProxyStatus::invalid_catalog);
    bad=f.ear(12,0);bad.node_bindings[0].node=128;CHECK(registry.admit(f.world,1,{&bad,1},f.catalogue())==ProxyStatus::invalid_catalog);
    CHECK(registry.admit(f.world,1,{&good,1},{})==ProxyStatus::invalid_catalog);
    CHECK(registry.admit(f.world,1,{&good,1},f.catalogue())==ProxyStatus::ok);
}
void test_whole_batch_stale_duplicate_and_ownership(){
    Fixture f;PresentationProxyRegistry registry;const std::array specs={f.prop(11),f.prop(12)};
    CHECK(registry.admit(f.world,1,specs,f.catalogue())==ProxyStatus::ok);
    std::array batch={command(registry,11),command(registry,12)};
    ++batch[1].ref.revision;CHECK(registry.apply(f.world,1,batch,f.catalogue())==ProxyStatus::stale_reference);
    CHECK(!registry.request(id(11))->requested_visible&&!registry.request(id(12))->requested_visible);
    batch[1]=batch[0];CHECK(registry.apply(f.world,1,batch,f.catalogue())==ProxyStatus::invalid_request);
    batch[1]=command(registry,12);CHECK(registry.apply(f.world,1,batch,f.catalogue())==ProxyStatus::ok);
    CHECK(registry.request(id(11))->requested_visible&&registry.request(id(12))->requested_visible);
    Fixture different;const auto foreign=command(registry,11);
    CHECK(registry.apply(different.world,1,{&foreign,1},different.catalogue())==ProxyStatus::invalid_scope);
}
void test_projection_old_after_command_new_frame_and_repeat(){
    Fixture f;PresentationProxyRegistry registry;const auto s=f.prop();
    CHECK(registry.admit(f.world,1,{&s,1},f.catalogue())==ProxyStatus::ok);
    auto old=registry.project(f.world,1,1,f.catalogue());CHECK(old);
    auto c=command(registry,11);CHECK(registry.apply(f.world,1,{&c,1},f.catalogue())==ProxyStatus::ok);
    auto list=f.meshes();ProxyMeshListReceipt receipt;
    CHECK(!apply_presentation_proxy_projection(f.world,registry,old.projection,list,receipt)&&mesh(list,11));
    auto newer=registry.project(f.world,1,2,f.catalogue());CHECK(newer);
    CHECK(!registry.project(f.world,1,2,f.catalogue()));
    auto fresh=registry.project(f.world,1,3,f.catalogue());CHECK(fresh);
    CHECK(!apply_presentation_proxy_projection(f.world,registry,newer.projection,list,receipt));
    CHECK(apply_presentation_proxy_projection(f.world,registry,fresh.projection,list,receipt));
    CHECK(!apply_presentation_proxy_projection(f.world,registry,fresh.projection,list,receipt));
}
void test_pose_and_resource_changed_after_projection_rejected(){
    Fixture f;PresentationProxyRegistry registry;const auto s=f.prop();
    CHECK(registry.admit(f.world,1,{&s,1},f.catalogue())==ProxyStatus::ok);
    auto c=command(registry,11);c.mesh_index=1;
    CHECK(registry.apply(f.world,1,{&c,1},f.catalogue())==ProxyStatus::ok);
    auto frame=registry.project(f.world,1,1,f.catalogue());CHECK(frame);
    CHECK(f.world.set_spatial_state(f.ground,{{101,200,300},f.region}));
    auto list=f.meshes();ProxyMeshListReceipt receipt;
    CHECK(!apply_presentation_proxy_projection(f.world,registry,frame.projection,list,receipt)&&mesh(list,11)->mesh==f.primary);
    frame=registry.project(f.world,1,2,f.catalogue());CHECK(frame);
    CHECK(f.world.destroy_resource(*f.world.find_resource(f.variant))&&f.world.create_resource(f.variant));
    list=f.meshes();CHECK(!apply_presentation_proxy_projection(f.world,registry,frame.projection,list,receipt));
}
void test_visual_revision_drift_rejected(){
    Fixture f;PresentationProxyRegistry registry;const auto s=f.ear(12,0);
    CHECK(registry.admit(f.world,1,{&s,1},f.catalogue())==ProxyStatus::ok);
    auto c=command(registry,12);c.placement=ProxyPlacement::rigid_node;
    CHECK(registry.apply(f.world,1,{&c,1},f.catalogue())==ProxyStatus::ok);
    VisualReader reader;
    auto frame=registry.project(f.world,1,1,f.catalogue(),reader.view());CHECK(frame);
    f.world.begin_visual_rotation_epoch();
    const world::LocalVisualRotationOffset offset{2,{0,0,.1F,std::sqrt(.99F)}};
    CHECK(f.world.store_visual_rotations(f.body,{&offset,1})&&f.world.visual_rotation_revision(f.body));
    auto list=f.meshes();ProxyMeshListReceipt receipt;
    CHECK(!apply_presentation_proxy_projection(f.world,registry,frame.projection,list,receipt));
    CHECK(receipt.count==0&&mesh(list,12));
    frame=registry.project(f.world,1,2,f.catalogue(),reader.view());CHECK(frame);
    CHECK(apply_presentation_proxy_projection(f.world,registry,frame.projection,list,receipt));
    CHECK(mesh(list,12)&&readback(receipt,12)->status==ProxyRenderStatus::listed);
}
void test_articulated_pose_revision_and_quarantine(){
    Fixture f;CHECK(f.world.set_authored_transform(f.body,{}));
    world::Character character;character.height=1.2F;character.radius=.22F;
    CHECK(f.world.set_character(f.body,character));
    PresentationProxyRegistry registry;
    const std::array specs={f.ear(12,0),f.skin()};
    CHECK(registry.admit(f.world,1,specs,f.catalogue())==ProxyStatus::ok);
    auto ear=command(registry,12);ear.placement=ProxyPlacement::rigid_node;
    const std::array commands={ear,command(registry,14)};
    CHECK(registry.apply(f.world,1,commands,f.catalogue())==ProxyStatus::ok);
    const std::array<std::uint32_t,2> indices{0,2};
    CHECK(f.world.reserve_articulated_pose(f.body,1,indices));
    std::array<world::ArticulatedNodePose,2> poses{{{0,{0,1,0},{}},{2,{0,1.5F,0},{}}}};
    CHECK(f.world.publish_articulated_pose(f.body,1,1,poses));
    VisualReader reader;
    auto frame=registry.project(f.world,1,1,f.catalogue(),reader.view());CHECK(frame);
    CHECK(f.world.publish_articulated_pose(f.body,1,2,poses));
    auto list=f.meshes();ProxyMeshListReceipt receipt;
    CHECK(!apply_presentation_proxy_projection(f.world,registry,frame.projection,list,receipt));
    reader.stale_articulated=true;
    frame=registry.project(f.world,1,2,f.catalogue(),reader.view());CHECK(frame);
    list=f.meshes();CHECK(apply_presentation_proxy_projection(f.world,registry,frame.projection,list,receipt));
    CHECK(!mesh(list,12)&&mesh(list,14)&&readback(receipt,12)->status==ProxyRenderStatus::unavailable);
    reader.stale_articulated=false;
    frame=registry.project(f.world,1,3,f.catalogue(),reader.view());CHECK(frame);
    CHECK(f.world.transition_articulated_pose(f.body,1,world::ArticulatedPosePhase::quarantined));
    list=f.meshes();
    CHECK(!apply_presentation_proxy_projection(f.world,registry,frame.projection,list,receipt));
    frame=registry.project(f.world,1,4,f.catalogue(),reader.view());CHECK(frame);
    list=f.meshes();CHECK(apply_presentation_proxy_projection(f.world,registry,frame.projection,list,receipt));
    CHECK(!mesh(list,12)&&!mesh(list,14)&&mesh(list,15));
}
void test_articulated_ownership_aba_does_not_reuse_normal_projection(){
    Fixture f;CHECK(f.world.set_authored_transform(f.body,{}));
    world::Character character;character.height=1.2F;character.radius=.22F;CHECK(f.world.set_character(f.body,character));
    PresentationProxyRegistry registry;const std::array specs={f.ear(12,0),f.skin()};
    CHECK(registry.admit(f.world,1,specs,f.catalogue())==ProxyStatus::ok);
    auto ear=command(registry,12);ear.placement=ProxyPlacement::rigid_node;
    std::array commands={ear,command(registry,14)};
    CHECK(registry.apply(f.world,1,commands,f.catalogue())==ProxyStatus::ok);
    VisualReader reader;auto old=registry.project(f.world,1,1,f.catalogue(),reader.view());CHECK(old);
    const auto old_epoch=f.world.articulated_ownership_revision();
    const auto spatial=*f.world.spatial_state(f.body);const auto playback=*f.world.animation(f.body);
    const auto part_spatial=*f.world.spatial_state(f.shirt);
    const auto part_transform=f.world.authored_transform(f.shirt).value_or(world::AuthoredTransform{});
    const std::array<std::uint32_t,2> indices{0,2};
    CHECK(f.world.reserve_articulated_pose(f.body,1,indices));
    const auto leased_epoch=f.world.articulated_ownership_revision();CHECK(leased_epoch==old_epoch+1);
    const std::array<world::ArticulatedNodePose,2> poses{{{0,{0,1,0},{}},{2,{0,1.5F,0},{}}}};
    CHECK(f.world.publish_articulated_pose(f.body,1,1,poses)&&f.world.articulated_ownership_revision()==leased_epoch);
    CHECK(f.world.transition_articulated_pose(f.body,1,world::ArticulatedPosePhase::return_verification));
    CHECK(f.world.stage_articulated_return(f.body,1,spatial,character,playback));
    const std::array<world::ArticulatedReturnPart,1> parts{{{f.shirt,part_spatial,part_transform}}};
    CHECK(f.world.publish_articulated_return_parts(f.body,1,parts)&&f.world.release_articulated_pose(f.body,1));
    CHECK(f.world.articulated_pose_revision(f.body)==0&&f.world.articulated_ownership_revision()==leased_epoch+1);
    CHECK(f.world.spatial_state(f.body)==spatial&&f.world.animation(f.body)==playback);
    ProxyMeshListReceipt receipt;auto list=f.meshes();
    // Even the same returned root/playback/global pose cannot consume an
    // unconsumed pre-admission frame when the per-root stamp returns to 0.
    CHECK(!old.projection.current(f.world)&&!apply_presentation_proxy_projection(f.world,registry,old.projection,list,receipt));
    auto fresh=registry.project(f.world,1,2,f.catalogue(),reader.view());CHECK(fresh&&fresh.projection.current(f.world));
    list=f.meshes();CHECK(apply_presentation_proxy_projection(f.world,registry,fresh.projection,list,receipt)&&mesh(list,12)&&mesh(list,14));
}
void test_duplicate_mesh_list_refusal_no_partial_and_retry(){
    Fixture f;PresentationProxyRegistry registry;const auto s=f.prop();
    CHECK(registry.admit(f.world,1,{&s,1},f.catalogue())==ProxyStatus::ok);
    const auto frame=registry.project(f.world,1,1,f.catalogue());CHECK(frame);
    auto list=f.meshes();const auto duplicate=*mesh(list,11);list.push_back(duplicate);
    const auto size=list.size();ProxyMeshListReceipt receipt;
    CHECK(!apply_presentation_proxy_projection(f.world,registry,frame.projection,list,receipt)&&list.size()==size&&mesh(list,11));
    list=f.meshes();CHECK(apply_presentation_proxy_projection(f.world,registry,frame.projection,list,receipt)&&!mesh(list,11));
}
void test_world_restore_and_reused_handle_refuse_old_scope(){
    Fixture f;PresentationProxyRegistry registry;const auto s=f.prop();
    CHECK(registry.admit(f.world,1,{&s,1},f.catalogue())==ProxyStatus::ok);
    const auto old=registry.project(f.world,1,1,f.catalogue());CHECK(old);const auto previous=registry.request(id(11))->ref;
    const auto snapshot=f.world.snapshot();CHECK(f.world.restore(snapshot));
    auto list=f.meshes();ProxyMeshListReceipt receipt;
    CHECK(!apply_presentation_proxy_projection(f.world,registry,old.projection,list,receipt));
    CHECK(!registry.project(f.world,1,2,f.catalogue()));
    CHECK(registry.admit(f.world,1,{&s,1},f.catalogue())==ProxyStatus::invalid_scope);
    CHECK(registry.admit(f.world,2,{&s,1},f.catalogue())==ProxyStatus::ok);
    ProxyCommand c{};c.ref=previous;c.visible=true;CHECK(registry.apply(f.world,2,{&c,1},f.catalogue())==ProxyStatus::stale_reference);
    registry.clear();CHECK(registry.admit(f.world,2,{&s,1},f.catalogue())==ProxyStatus::invalid_scope);
}
void test_entity_generation_drift_fail_closed(){
    Fixture f;PresentationProxyRegistry registry;const auto s=f.prop();
    CHECK(registry.admit(f.world,1,{&s,1},f.catalogue())==ProxyStatus::ok);
    CHECK(f.world.destroy_entity(f.ground));const auto replacement=*f.world.create_entity(id(11));
    CHECK(f.world.set_spatial_state(replacement,{{100,200,300},f.region}));
    CHECK(f.world.set_resource_reference(replacement,{world::ResourceRole::render_mesh,f.primary}));
    CHECK(!registry.project(f.world,1,1,f.catalogue()));
}
void test_unavailable_actual_resource_and_region_hide_without_fallback(){
    Fixture f;PresentationProxyRegistry registry;const auto s=f.prop();
    CHECK(registry.admit(f.world,1,{&s,1},f.catalogue())==ProxyStatus::ok);
    auto c=command(registry,11);c.mesh_index=1;
    CHECK(registry.apply(f.world,1,{&c,1},f.catalogue())==ProxyStatus::ok);
    f.allow_variant=false;auto frame=registry.project(f.world,1,1,f.catalogue());CHECK(frame);
    auto list=f.meshes();ProxyMeshListReceipt receipt;
    CHECK(apply_presentation_proxy_projection(f.world,registry,frame.projection,list,receipt)&&!mesh(list,11));
    CHECK(readback(receipt,11)->status==ProxyRenderStatus::unavailable);
    f.allow_variant=true;CHECK(f.world.set_region_fidelity(f.region,world::RegionFidelity::reduced));
    frame=registry.project(f.world,1,2,f.catalogue());list=f.meshes();
    CHECK(frame&&apply_presentation_proxy_projection(f.world,registry,frame.projection,list,receipt)&&!mesh(list,11)&&mesh(list,15));
}
#if defined(VICE_PROXY_TEST_ACTUAL_COLLECTOR)
void test_actual_resident_scene_collector_overload(){
    Fixture f;PresentationProxyRegistry registry;const auto s=f.prop();
    CHECK(registry.admit(f.world,1,{&s,1},f.catalogue())==ProxyStatus::ok);
    const auto baseline=build_runtime_render_resident_scene(f.world);
    CHECK(baseline&&mesh(baseline.scene.meshes,11)&&!baseline.scene.presentation_proxy_receipt);
    const auto result=build_runtime_render_resident_scene(f.world,1.6F,registry,1,1,f.catalogue());
    CHECK(result&&!mesh(result.scene.meshes,11)&&mesh(result.scene.meshes,15)&&result.scene.presentation_proxy_receipt);
    CHECK(readback(*result.scene.presentation_proxy_receipt,11)->status==ProxyRenderStatus::hidden);
}
#endif
int main(){
    const std::array tests={test_hidden_default_and_world_unchanged,test_atomic_variant_free_pose_and_readback,
        test_distinct_rigid_proxies_same_node_real_current_visual_pose,test_missing_or_stale_visual_pose_never_falls_back_to_authored,
        test_authored_skin_visibility_no_mesh_or_root_rebind,test_atomic_catalog_rejects_invalid_entities_and_duplicate,
        test_whole_batch_stale_duplicate_and_ownership,test_projection_old_after_command_new_frame_and_repeat,
        test_pose_and_resource_changed_after_projection_rejected,test_visual_revision_drift_rejected,test_articulated_pose_revision_and_quarantine,test_articulated_ownership_aba_does_not_reuse_normal_projection,test_duplicate_mesh_list_refusal_no_partial_and_retry,test_world_restore_and_reused_handle_refuse_old_scope,
        test_entity_generation_drift_fail_closed,test_unavailable_actual_resource_and_region_hide_without_fallback
#if defined(VICE_PROXY_TEST_ACTUAL_COLLECTOR)
        ,test_actual_resident_scene_collector_overload
#endif
    };
    unsigned n=0;for(auto t:tests){try{t();++n;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
    std::cout<<n<<" presentation proxy cases passed (actual World, portable mesh-list projection; no native rendering)\n";
}
