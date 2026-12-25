#include <vice/presentation/visual_offsets.hpp>
#include <vice/world/snapshot_file.hpp>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <limits>
using namespace vice::presentation;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string(__func__)+":"+std::to_string(__LINE__)+" " #x);}while(false)
inline bool close(float a,float b){return std::abs(a-b)<.0001F;}
inline bool same_pose(Pose a,Pose b){return a.translation.x==b.translation.x&&a.translation.y==b.translation.y&&a.translation.z==b.translation.z&&
    a.rotation.x==b.rotation.x&&a.rotation.y==b.rotation.y&&a.rotation.z==b.rotation.z&&a.rotation.w==b.rotation.w&&a.scale==b.scale;}
Rig rig(){
    Rig r;r.nodes={{"root",-1,{}},{"flex",0,{}},{"tip",1,{}},{"accessory",2,{}},{"other",0,{}},{"physical",4,{}}};return r;
}
std::array<Pose,6> sample(){
    return {{{{0,0,0},{},1},{{0,1,0},{},1},{{0,2,0},{},1},{{0,3,0},{},1},{{2,0,0},{},1},{{2,1,0},{},1}}};
}
void parent_local_descendants(){
    auto r=rig();auto base=sample();std::vector<Pose> out;
    // 60 degrees around local Z; unrelated physical branch stays identical.
    const std::array offs={LocalVisualRotationOffset{1,{0,0,.5F,.8660254F}}};const std::array<std::uint32_t,1> protected_nodes{5};
    CHECK(apply_local_visual_rotation_offsets(r,base,offs,protected_nodes,out)&&out.size()==base.size());
    CHECK(same_pose(out[0],base[0])&&same_pose(out[4],base[4])&&same_pose(out[5],base[5]));
    CHECK(close(out[1].translation.y,1)&&close(out[2].translation.x,-.8660254F)&&close(out[2].translation.y,1.5F));
    CHECK(close(out[3].translation.x,-1.7320508F)&&close(out[3].translation.y,2));
    CHECK(close(out[3].rotation.z,.5F)&&close(out[3].scale,1));
}
void local_not_world_delta(){
    auto r=rig();auto base=sample();
    // The existing parent/child chain already turns around Y. Apply a delta
    // around X to node1 and prove it is composed AFTER the base local q.
    const vice::math::Quat q{0,.38268343F,0,.92387953F};
    for(unsigned i=1;i<=3;++i)base[i].rotation=q;
    const std::array os={LocalVisualRotationOffset{1,{.5F,0,0,.8660254F}}};std::vector<Pose> out;
    CHECK(apply_local_visual_rotation_offsets(r,base,os,{},out));
    const auto expected=compose({{},q,1},{{},{.5F,0,0,.8660254F},1}).rotation;
    CHECK(close(out[1].rotation.x,expected.x)&&close(out[1].rotation.y,expected.y)&&close(out[1].rotation.z,expected.z)&&close(out[1].rotation.w,expected.w));
}
void protected_and_root(){
    auto r=rig();auto b=sample();std::vector<Pose> out{b[0]};const std::array<std::uint32_t,1> phys{5};
    for(unsigned n:{0U,4U,5U}){const std::array o={LocalVisualRotationOffset{n,{.1F,0,0,.9949874F}}};CHECK(!apply_local_visual_rotation_offsets(r,b,o,phys,out));CHECK(out.size()==1&&same_pose(out[0],b[0]));}
}
void duplicate_and_invalid(){
    auto r=rig();auto b=sample();std::vector<Pose> out{b[0]};
    const std::array duplicate={LocalVisualRotationOffset{1,{}},LocalVisualRotationOffset{1,{}}};
    CHECK(!apply_local_visual_rotation_offsets(r,b,duplicate,{},out));
    const std::array invalid={LocalVisualRotationOffset{1,{1,0,0,0}}};CHECK(!apply_local_visual_rotation_offsets(r,b,invalid,{},out));
    const std::array nan={LocalVisualRotationOffset{1,{std::numeric_limits<float>::quiet_NaN(),0,0,1}}};CHECK(!apply_local_visual_rotation_offsets(r,b,nan,{},out));
    r.nodes[2].parent=4;CHECK(!apply_local_visual_rotation_offsets(r,b,{}, {},out));CHECK(out.size()==1);
}
void identity_preserves_exact(){
    auto r=rig();auto b=sample();std::vector<Pose> out;
    const std::array identity={LocalVisualRotationOffset{1,{0,0,0,-1}}};
    CHECK(apply_local_visual_rotation_offsets(r,b,identity,{},out));
    for(unsigned i=0;i<b.size();++i)CHECK(same_pose(out[i],b[i]));
}
void ordered_two_joint_composition(){
    auto r=rig();auto b=sample();std::vector<Pose> out;
    const std::array offsets={LocalVisualRotationOffset{2,{0,0,.258819045F,.965925826F}},LocalVisualRotationOffset{1,{0,0,.258819045F,.965925826F}}};
    CHECK(apply_local_visual_rotation_offsets(r,b,offsets,{},out));
    CHECK(close(out[3].rotation.z,.5F)&&close(out[3].rotation.w,.8660254F));
    CHECK(close(out[3].translation.x,-1.3660254F)&&close(out[3].translation.y,2.3660254F));
}

vice::world::PersistentId iid(unsigned n){
    vice::world::PersistentId::Bytes b{};b[0]=0xab;b[6]=0x40;b[8]=0x80;b[15]=static_cast<std::uint8_t>(n);return vice::world::PersistentId{b};
}
struct WorldFixture {
    vice::world::World w;Rig asset=rig();
    WorldFixture(){
        auto r=asset;r.id={iid(10)};r.nodes[1].rest.translation={0,1,0};
        r.nodes[2].rest.translation={0,1,0};r.nodes[3].rest.translation={0,1,0};
        r.nodes[4].rest.translation={2,0,0};r.nodes[5].rest.translation={0,1,0};
        r.clips={{"rest",1,{}}};asset=std::move(r);CHECK(valid(asset));
        vice::world::RegionDesc region;region.id={1};region.simulation_island={1};region.streaming_cell={1};region.origin={1e12,0,0};
        CHECK(w.register_region(region));CHECK(w.create_resource({iid(10)}));CHECK(w.create_resource({iid(11)}));
        for(unsigned n=1;n<=4;++n){auto e=w.create_entity(iid(n));CHECK(e&&w.set_spatial_state(*e,{{1e12,0,0},{1}}));}
        for(unsigned n=1;n<=2;++n){vice::world::AnimationPlayer p;p.rig={iid(10)};p.playing=false;CHECK(w.set_animation(root(n),p));}
        CHECK(w.set_rig_part(root(3),{iid(1),3}));
        CHECK(w.set_rigid_box(root(4),{}));
    }
    vice::world::EntityId root(unsigned n=1)const{return *w.find(iid(n));}
    std::vector<Pose> base(unsigned n=1){std::vector<Pose> p;CHECK(sample_world_pose(w,root(n),asset,0,0,p));return p;}
    std::vector<Pose> visual(unsigned n=1){std::vector<Pose> p;CHECK(sample_world_visual_pose(w,root(n),asset,0,0,p));return p;}
};
const std::array offset={LocalVisualRotationOffset{1,{0,0,.5F,.8660254F}}};
void shared_world_pose_and_snapshot(){
    WorldFixture f;
    auto base=f.base();auto before=vice::world::encode_world_snapshot(f.w.snapshot());
    CHECK(before);CHECK(!f.w.store_visual_rotations(f.root(),offset));
    f.w.begin_visual_rotation_epoch();CHECK(f.w.store_visual_rotations(f.root(),offset));
    auto visible=f.visual();auto untouched=f.base();
    CHECK(close(visible[3].translation.x,-1.7320508F)&&close(visible[3].rotation.z,.5F));
    CHECK(same_pose(untouched[3],base[3])&&same_pose(f.visual(2)[3],base[3]));
    auto after=vice::world::encode_world_snapshot(f.w.snapshot());
    CHECK(after&&before.bytes==after.bytes);
    CHECK(f.w.visual_rotation_revision(f.root())!=0&&f.w.visual_rotation_revision(f.root(2))==0);
    vice::world::World restored;
    CHECK(restored.restore(*vice::world::decode_world_snapshot(after.bytes).snapshot));
    auto root=*restored.find(iid(1));CHECK(restored.visual_rotations(root).empty()&&restored.visual_rotation_revision(root)==0);
    std::vector<Pose> out;CHECK(sample_world_visual_pose(restored,root,f.asset,0,0,out));
    CHECK(same_pose(out[3],base[3]));
}
void epoch_and_revision(){
    WorldFixture f;f.w.begin_visual_rotation_epoch();
    CHECK(f.w.store_visual_rotations(f.root(),offset));const auto first=f.w.visual_rotation_revision(f.root());CHECK(first);
    CHECK(f.w.store_visual_rotations(f.root(2),offset));const auto other=f.w.visual_rotation_revision(f.root(2));CHECK(other&&other!=first);
    f.w.begin_visual_rotation_epoch();CHECK(f.w.visual_rotations(f.root()).empty());
    CHECK(f.w.store_visual_rotations(f.root(),offset));CHECK(f.w.visual_rotation_revision(f.root())==first);
    CHECK(f.w.visual_rotation_revision(f.root(2))==0);
    const std::array different={LocalVisualRotationOffset{1,{.5F,0,0,.8660254F}}};
    CHECK(f.w.store_visual_rotations(f.root(),different));
    CHECK(f.w.visual_rotation_revision(f.root())!=first);
    const auto now=f.w.visual_rotation_revision(f.root());
    const std::array invalid={LocalVisualRotationOffset{1,{1,0,0,0}}};
    CHECK(!f.w.store_visual_rotations(f.root(),invalid)&&f.w.visual_rotation_revision(f.root())==now);
    CHECK(f.w.store_visual_rotations(f.root(),{}));CHECK(f.w.visual_rotation_revision(f.root())==0);
    CHECK(same_pose(f.base()[3],f.visual()[3]));CHECK(f.w.store_visual_rotations(f.root(),offset));
    f.w.clear_visual_rotations();CHECK(f.w.visual_rotation_revision(f.root())==0);
}
void world_fidelity_and_physical_guard(){
    using namespace vice;WorldFixture f;f.w.begin_visual_rotation_epoch();CHECK(f.w.store_visual_rotations(f.root(),offset));
    // A physical binding established later is authoritative; prior visual data
    // cannot move that node or its ancestor, and old revisions are cleared.
    CHECK(f.w.set_physical_rig_binding(f.root(4),{iid(1),2}));
    CHECK(!f.w.visual_rotation_revision(f.root()));
    // Even a low-level raw batch cannot move a newly protected branch.
    CHECK(f.w.store_visual_rotations(f.root(),offset));
    auto base=f.base();auto visible=f.visual();CHECK(same_pose(base[2],visible[2])&&same_pose(base[3],visible[3]));
    CHECK(f.w.clear_physical_rig_binding(f.root(4)));CHECK(!f.w.visual_rotation_revision(f.root()));
    CHECK(f.w.store_visual_rotations(f.root(),offset));
    // Region downgrade immediately hides and rejects transient batches.
    CHECK(f.w.set_region_fidelity({1},world::RegionFidelity::reduced));
    CHECK(f.w.visual_rotation_revision(f.root())==0&&!f.w.store_visual_rotations(f.root(),offset));
    CHECK(same_pose(f.base()[3],f.visual()[3]));
    // Restore within same epoch cannot resurrect an old overlay.
    CHECK(f.w.set_region_fidelity({1},world::RegionFidelity::full));
    CHECK(f.w.visual_rotation_revision(f.root())==0);
    CHECK(f.w.store_visual_rotations(f.root(),offset));
    // An actual rig resource change invalidates a previous transient batch.
    auto p=*f.w.animation(f.root());p.rig={iid(11)};CHECK(f.w.set_animation(f.root(),p));CHECK(!f.w.visual_rotation_revision(f.root()));
    p.rig={iid(10)};CHECK(f.w.set_animation(f.root(),p));CHECK(!f.w.visual_rotation_revision(f.root()));
}
int main(){try{parent_local_descendants();local_not_world_delta();protected_and_root();duplicate_and_invalid();identity_preserves_exact();ordered_two_joint_composition();
    shared_world_pose_and_snapshot();epoch_and_revision();world_fidelity_and_physical_guard();
    std::cout<<"9 actual VICE Pose/World additive visual-only cases passed; GPU rendering not exercised\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
