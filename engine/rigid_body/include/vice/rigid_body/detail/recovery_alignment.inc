// Included after the validated articulated pose/profile definitions.
#pragma once
namespace alignment_detail {
inline math::Quat conj(math::Quat q) noexcept {return {-q.x,-q.y,-q.z,q.w};}
inline float qdot(math::Quat a,math::Quat b) noexcept{return a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w;}
inline math::Quat normalized(math::Quat q) noexcept {const float n=std::sqrt(qdot(q,q));return n>1.e-7F?math::Quat{q.x/n,q.y/n,q.z/n,q.w/n}:math::Quat{};}
inline float angle(math::Quat a,math::Quat b) noexcept {
    a=normalized(a);b=normalized(b);
    if(qdot(a,b)<0.F)b={-b.x,-b.y,-b.z,-b.w};
    // atan2 of chord lengths avoids loss of precision at the sub-degree slew limit.
    auto n=[](double x,double y,double z,double w){return std::sqrt(x*x+y*y+z*z+w*w);};
    return static_cast<float>(4.*std::atan2(n(a.x-b.x,a.y-b.y,a.z-b.z,a.w-b.w),n(a.x+b.x,a.y+b.y,a.z+b.z,a.w+b.w)));
}
inline math::Quat toward(math::Quat a,math::Quat b,float max_angle) noexcept {
    a=normalized(a);b=normalized(b);float c=qdot(a,b);if(c<0){b={-b.x,-b.y,-b.z,-b.w};c=-c;}
    const float half=.5F*angle(a,b);if(2*half<=max_angle)return b;
    const float t=max_angle/(2*half),inv=1.F/std::sin(half),u=std::sin((1-t)*half)*inv,v=std::sin(t*half)*inv;
    return normalized({a.x*u+b.x*v,a.y*u+b.y*v,a.z*u+b.z*v,a.w*u+b.w*v});
}
// Joint X=twist, Y=authored normal, Z=X cross Y, matching the VICE/Jolt adapter.
inline math::Quat basis(HingeLocalFrame f) noexcept {
    const auto x=f.axis,y=f.normal,z=math::cross(x,y);const float trace=x.x+y.y+z.z;
    if(trace>0){float v=std::sqrt(1+trace)*2;return normalized({(y.z-z.y)/v,(z.x-x.z)/v,(x.y-y.x)/v,.25F*v});}
    if(x.x>=y.y&&x.x>=z.z){float v=std::sqrt(1+x.x-y.y-z.z)*2;return normalized({.25F*v,(x.y+y.x)/v,(z.x+x.z)/v,(y.z-z.y)/v});}
    if(y.y>z.z){float v=std::sqrt(1+y.y-z.z-x.x)*2;return normalized({(x.y+y.x)/v,.25F*v,(z.y+y.z)/v,(z.x-x.z)/v});}
    float v=std::sqrt(1+z.z-y.y-x.x)*2;return normalized({(z.x+x.z)/v,(z.y+y.z)/v,.25F*v,(x.y-y.x)/v});
}
inline Pose inverse(Pose p) noexcept {auto q=conj(p.orientation);return {detail::rotate(q,{-p.position.x,-p.position.y,-p.position.z}),q};}
inline math::Quat relative(Pose a,Pose b,const Link& l) noexcept {
    return normalized(detail::multiply(conj(detail::multiply(a.orientation,basis(l.local_frames[0]))),detail::multiply(b.orientation,basis(l.local_frames[1]))));
}
inline bool within(math::Quat q,const Link& l) noexcept {
    if(!detail::unit(q))return false;
    const double t=std::hypot(q.x,q.w);if(t<1.e-8)return false;
    const double swing=2*std::acos(std::clamp(t,0.,1.)),twist=std::remainder(2*std::atan2(double(q.x),double(q.w)),2*3.141592653589793);
    return swing<=l.swing_half_angle+1.e-6&&twist>=l.twist_min-1.e-6&&twist<=l.twist_max+1.e-6;
}

// A solver may rest a fraction outside its mathematical stops even when movement is quiet.
// Only the measured motor *seed* may re-enter that small region. Clip goals still pass within()
// without projection. Never write an out-of-limit target or change an actual body/constraint.
inline std::optional<math::Quat> legal_seed(math::Quat q,const Link& l,float budget) noexcept {
    if(!detail::unit(q)||!std::isfinite(budget)||budget<=0.F)return std::nullopt;
    q=normalized(q);if(within(q,l))return q;
    if(q.w<0.F)q={-q.x,-q.y,-q.z,-q.w};
    const float t=std::hypot(q.x,q.w);if(t<1.e-6F)return std::nullopt;
    const math::Quat twist{q.x/t,0,0,q.w/t};
    const auto swing=normalized(detail::multiply(q,conj(twist)));
    const float yaw=std::clamp(2.F*std::atan2(twist.x,twist.w),l.twist_min,l.twist_max);
    const auto candidate=normalized(detail::multiply(toward(math::Quat{},swing,l.swing_half_angle),
        {std::sin(.5F*yaw),0,0,std::cos(.5F*yaw)}));
    // Budget is <= one command slew and never more than 0.02 rad (~1.15 degrees).
    if(!within(candidate,l)||angle(q,candidate)>std::min(.02F,budget))return std::nullopt;
    return candidate;
}

// A reference deliberately contains only horizontal registration. Keeping local
// anchors instead of p - R*p avoids cancellation far from a region origin.
struct PlanarRegistration {
    math::Vec3 from{},to{}; math::Quat rotation{};
    [[nodiscard]] Pose apply(Pose p) const noexcept {
        const auto d=detail::rotate(rotation,{p.position.x-from.x,0,p.position.z-from.z});
        return {{to.x+d.x,p.position.y,to.z+d.z},detail::multiply(rotation,p.orientation)};
    }
};
inline std::optional<PlanarRegistration> measured_registration(std::span<const JointPose> goal,
    std::span<const Pose> live, std::array<unsigned,3> ids) noexcept {
    if(goal.size()!=live.size()||!goal.size()||ids[0]>=live.size()||ids[1]>=live.size()||ids[2]>=live.size()||
       ids[0]==ids[1]||ids[0]==ids[2]||ids[1]==ids[2])return {};
    auto src=[&](unsigned i){return goal[ids[i]].domain_pose.position;};
    auto dst=[&](unsigned i){return live[ids[i]].position;};
    const auto u=src(2)-src(1),v=dst(2)-dst(1);
    if(!(std::hypot(u.x,u.z)>.10F&&std::hypot(v.x,v.z)>.10F))return {};
    const float t=std::atan2(u.z*v.x-u.x*v.z,u.x*v.x+u.z*v.z);
    if(!std::isfinite(t)||std::abs(t)>.349F||std::hypot(dst(0).x-src(0).x,dst(0).z-src(0).z)>.25F)return {};
    const PlanarRegistration candidate{src(0),dst(0),{0,std::sin(.5F*t),0,std::cos(.5F*t)}};
    for(unsigned i=0;i<goal.size();i++){const auto p=candidate.apply(goal[i].domain_pose);
        if(!detail::valid(p)||!detail::valid(live[i])||detail::norm(p.position-live[i].position)>.075F||
           angle(p.orientation,live[i].orientation)>.2617993878F)return {};}
    return candidate;
}

}
enum class AlignState { idle, approaching, matched, refused, expired };
struct AlignPolicy {
    unsigned max_ticks=240, confirmation_ticks=10;
    float max_target_radians_per_tick=.015F, torque_fraction=.5F;
    // Optional declared indices into the bound reviewed profile: pelvis, left hip, right hip.
    std::optional<std::array<unsigned,3>> heading_parts;
};
struct AlignError { float position=0,orientation=0,linear_speed=0,angular_speed=0; };
