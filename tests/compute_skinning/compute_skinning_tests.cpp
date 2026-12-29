#include "proof.hpp"

int main() {
    using namespace skin_proof;
    Runner runner{VICE_SKIN_MANIFEST};
    // A non-multiple of the group width exercises the final partial workgroup.
    std::vector<MeshVertex> vertices(137);
    presentation::Skin skin;skin.joints.resize(8);skin.vertices.resize(vertices.size());
    std::array<math::Mat4,8> pose;
    for (unsigned j=0;j<pose.size();++j) {
        pose[j]=math::identity();
        pose[j](0,0)=1.F+.09F*float(j);pose[j](0,1)=.08F*float(j);
        pose[j](2,2)=.7F+.05F*float(j);pose[j](1,3)=.15F*float(j);
    }
    for (unsigned i=0;i<vertices.size();++i) {
        auto& v=vertices[i];v.position[0]=.031F*float(i);v.position[1]=.13F;v.position[2]=-.42F;
        v.normal[0]=.41F;v.normal[1]=.76F;v.normal[2]=.39F;v.uv[0]=float(i)*.001F;v.color[2]=.197F;
        auto& w=skin.vertices[i];
        for(unsigned j=0;j<8;++j){w.joints[j]=static_cast<std::uint16_t>(j);w.weights[j]=i%2? .125F : (i%8==j ? 1.F:0.F);}
    }
    runner.compare(vertices,skin,pose);
    // Opposing joint rotations collapse two axes of the blend. Exercise both
    // the weighted normal and strongest-joint fallbacks using the CPU oracle.
    pose.fill(math::identity());pose[1](0,0)=-1;pose[1](2,2)=-1;
    for(unsigned i=0;i<vertices.size();++i) {
        auto& w=skin.vertices[i];w.weights.fill(0);w.weights[0]=w.weights[1]=.5F;
        vertices[i].normal[0]=1;vertices[i].normal[1]=i%2?0.F:1.F;vertices[i].normal[2]=0;
    }
    runner.compare(vertices,skin,pose);
    skin.vertices.back().joints[0]=129;
    runner.compare(vertices,skin,pose,false);
    std::cout<<runner.compared<<" vertices; max position error "<<runner.max_position
             <<", max normal error "<<runner.max_normal<<'\n';
}
