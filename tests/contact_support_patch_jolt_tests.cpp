#include <vice/rigid_body/rigid_body.hpp>
#include <vice/rigid_body/active_balance.hpp>
#include <vice/rigid_body/contact_footprint.hpp>
#include <algorithm>
#include <stdexcept>
#include <iostream>
#include <limits>
using namespace vice;
using namespace vice::rigid_body;
using support::ContactFootprint;
#define CK(x) do{if(!(x))throw std::runtime_error(#x);}while(0)
namespace {
math::Vec3 outside(const std::vector<QueryHit>& hits,math::Vec3 p){
    ContactFootprint a;for(auto& h:hits)if(!h.trigger&&h.normal.y>.65F)a.add(h.point);CK(a.any());auto e=a.evaluate(p);CK(e);return e->outside;
}
void native_patch(float center,float half,bool ledge){
    auto d=Domain::create({920},"support-patch",DomainConfig{.worker_threads=1});CK(bool(d));
    BoxBodyDesc f;f.participant={50};f.motion=MotionType::static_body;f.position={center,-.2F,0};f.half_extents={half,.2F,2};
    BoxBodyDesc foot;foot.participant={51};foot.position={0,.098F,0};foot.half_extents={.24F,.1F,.14F};
    CK(d->create_box(f)&&d->create_box(foot));
    QueryFilter q;q.include_dynamic=false;q.include_triggers=false;
    auto old=d->body_contacts(foot.participant,.005F,q);auto h=d->body_contact_patch(foot.participant,.005F,q);
    CK(old.size()==1&&h.size()>=3);
    const auto projected = ragdoll::balance_detail::clipped_support_xz(h,foot.position);
    CK(projected && std::abs(projected->z)<.0001F);
    if (ledge) CK(projected->x<-.06F && projected->x>-.16F);
    else CK(std::abs(projected->x)<.0001F);
    auto invalid=h;for(auto& hit:invalid)hit.trigger=true;
    CK(!ragdoll::balance_detail::clipped_support_xz(invalid,foot.position));
    for(auto& hit:invalid){hit.trigger=false;hit.normal={1,0,0};}
    CK(!ragdoll::balance_detail::clipped_support_xz(invalid,foot.position));
    CK(!ragdoll::balance_detail::clipped_support_xz({},foot.position));
    const auto zero=outside(h,{0,0,0}),left=outside(h,{-.15F,0,.03F}),far=outside(h,{1,0,0});
    std::cout<<"ledge="<<ledge<<" old="<<old.size()<<" manifold="<<h.size()<<" centerError="<<zero.x<<","<<zero.z<<" far="<<far.x<<std::endl;
    if(ledge){CK(zero.x>.06F&&zero.x<.16F);CK(std::hypot(left.x,left.z)<.015F);}
    else{CK(std::hypot(zero.x,zero.z)<1e-5F&&std::hypot(left.x,left.z)<.015F);}
    CK(far.x>.7F);
    q.exclude_participant=f.participant;CK(d->body_contact_patch(foot.participant,.005F,q).empty());
    q.exclude_participant={};CK(d->destroy_body(f.participant));CK(d->body_contact_patch(foot.participant,.005F,q).empty());
}
void bounded(){
    ContactFootprint a,b,single,line;auto test=[](math::Vec3 d,float x,float z){return std::abs(d.x-x)<1.e-5F&&std::abs(d.z-z)<1.e-5F;};
    CK(!a.any()&&!a.evaluate({}));single.add({1,2,3});CK(test(single.evaluate({3,4,6})->outside,2,3));
    line.add({-1,0,0});line.add({1,0,0});CK(test(line.evaluate({0,0,.4F})->outside,0,.4F));
    ContactFootprint triangle;triangle.add({10000,0,-9000});triangle.add({10003,0,-9000});triangle.add({10000,0,-8997});
    auto t=triangle.evaluate({10001,0,-8999});CK(t&&test(t->outside,0,0)&&test(t->center,0,0));
    CK(!triangle.evaluate({std::numeric_limits<float>::infinity(),0,0}));
    math::Vec3 corners[]={{-1,0,-1},{1,0,-1},{1,0,1},{-1,0,1}};
    for(int i=0;i<4;++i){a.add(corners[i]);for(int repeat=0;repeat<60;++repeat)b.add(corners[3-i]);}
    for(float x: {-2.F,-.4F,0.F,.8F,2.F})for(float z:{-1.5F,0.F,1.5F}){
        const auto da=a.evaluate({x,0,z}),db=b.evaluate({x,0,z});CK(da&&db);const auto d=da->outside,e=db->outside;CK(test(da->center,x,z)&&test(db->center,x,z));
        CK(test(d,x-std::clamp(x,-1.F,1.F),z-std::clamp(z,-1.F,1.F))&&test(e,d.x,d.z));
    }
}
}
int main(){try{bounded();native_patch(0,2,false);native_patch(68,160,false);native_patch(-.17F,.07F,true);return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
