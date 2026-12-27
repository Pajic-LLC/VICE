// Conservative interior of measured planar support contacts; never an authored footprint,
// remembered contact, foot COM projection, physics force, or moving support substitute.
#pragma once
#include <vice/math/math.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
namespace vice::rigid_body::support {
class ContactFootprint {
    struct Pt{float x=0,z=0;};
    static constexpr std::array<Pt,16> dirs{{{1,0},{2,1},{1,1},{1,2},{0,1},{-1,2},{-1,1},{-2,1},{-1,0},{-2,-1},{-1,-1},{-1,-2},{0,-1},{1,-2},{1,-1},{2,-1}}};
    static bool less(Pt a,Pt b){return a.x!=b.x?a.x<b.x:a.z<b.z;}
    static double cross(Pt a,Pt b,Pt c){return (double(b.x)-a.x)*(double(c.z)-a.z)-(double(b.z)-a.z)*(double(c.x)-a.x);}
    static double dot(Pt a,Pt b){return double(a.x)*b.x+double(a.z)*b.z;}
public:
    void add(math::Vec3 world) noexcept{
        if(!std::isfinite(world.x)||!std::isfinite(world.z))return;
        Pt p{world.x,world.z};
        for(unsigned i=0;i<dirs.size();++i){
            const double d=dot(p,dirs[i]),old=dot(extremes_[i],dirs[i]);
            if(!any_||d>old||(d==old&&less(p,extremes_[i])))extremes_[i]=p;
        }
        any_=true;
    }
    [[nodiscard]] bool any()const noexcept{return any_;}
    struct Errors{math::Vec3 outside{},center{};};
    // Horizontal error from the true polygon boundary (zero inside) and centroid.
    // No support or an invalid query is not permission to assume zero error.
    [[nodiscard]] std::optional<Errors> evaluate(math::Vec3 prediction)const noexcept {
        if(!any_||!std::isfinite(prediction.x)||!std::isfinite(prediction.z))return {};
        auto a=extremes_;std::sort(a.begin(),a.end(),less);
        auto e=std::unique(a.begin(),a.end(),[](Pt p,Pt q){return p.x==q.x&&p.z==q.z;});
        auto n=static_cast<unsigned>(e-a.begin());std::array<Pt,32> h{};unsigned k=0;
        for(unsigned i=0;i<n;++i){while(k>=2&&cross(h[k-2],h[k-1],a[i])<=0)--k;h[k++]=a[i];}
        if(n>1){
            const auto t=k+1;
            for(unsigned j=n-1;j>0;--j){while(k>=t&&cross(h[k-2],h[k-1],a[j-1])<=0)--k;h[k++]=a[j-1];}
            --k;
        }
        const Pt p{prediction.x,prediction.z};if(k==1){math::Vec3 err{p.x-h[0].x,0,p.z-h[0].z};return checked(err,err);}
        // Centroid of the true clipped support (area-weighted, not a count of
        // contact points). All moments use a nearby origin, including a line.
        const Pt o=h[0];double area=0,mx=0,mz=0;
        for(unsigned i=1;i+1<k;++i){
            const double twice=cross(o,h[i],h[i+1]);area+=twice;
            mx+=twice*((double(h[i].x)-o.x)+(double(h[i+1].x)-o.x));
            mz+=twice*((double(h[i].z)-o.z)+(double(h[i+1].z)-o.z));
        }
        double cx=0,cz=0;
        if(area>0){cx=double(o.x)+mx/(3.*area);cz=double(o.z)+mz/(3.*area);}
        else{cx=.5*(double(h[0].x)+h[1].x);cz=.5*(double(h[0].z)+h[1].z);}
        const math::Vec3 center{static_cast<float>(p.x-cx),0,static_cast<float>(p.z-cz)};
        bool inside=k>=3;double best=0,ex=0,ez=0;
        for(unsigned i=0;i<k;++i){
            const auto x=h[i],y=h[(i+1)%k];inside=inside&&cross(x,y,p)>=0;
            const double dx=double(y.x)-x.x,dz=double(y.z)-x.z,px=double(p.x)-x.x,pz=double(p.z)-x.z;
            const double denom=dx*dx+dz*dz;
            const double u=denom>0?std::clamp((px*dx+pz*dz)/denom,0.,1.):0.;
            const double xerr=px-u*dx,zerr=pz-u*dz,dist=xerr*xerr+zerr*zerr;
            if(i==0||dist<best){best=dist;ex=xerr;ez=zerr;}
        }
        return checked(inside?math::Vec3{}:math::Vec3{static_cast<float>(ex),0,static_cast<float>(ez)},center);
    }
private:
    static std::optional<Errors> checked(math::Vec3 outside, math::Vec3 center) noexcept {
        if(!std::isfinite(outside.x)||!std::isfinite(outside.z)||!std::isfinite(center.x)||!std::isfinite(center.z))return {};
        return Errors{outside,center};
    }
    bool any_=false;std::array<Pt,16> extremes_{};
};
}
