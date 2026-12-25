#include <vice/runtime/standard_gameplay_camera.hpp>
#include <cstdlib>
#include <iostream>
#include <cmath>
#include <cstring>
#include <limits>
using namespace vice::runtime::module;
using namespace vice::runtime::module::gameplay;
namespace {
void check(bool v,const char* why){if(!v){std::cerr<<why<<'\n';std::exit(1);}}
bool near(double a,double b,double eps=1e-5){return std::abs(a-b)<eps;}
EntityId id(unsigned n){EntityId x{};x.bytes[0]=0x71;x.bytes[6]=0x40;x.bytes[8]=0x80;x.bytes[15]=static_cast<std::uint8_t>(n);return x;}
EntitySnapshot entity(unsigned n,double x,double y,double z,float yaw=0){EntitySnapshot e{};e.id=id(n);e.flags=1;e.region=1;e.fidelity=2;e.position[0]=x;e.position[1]=y;e.position[2]=z;e.rotation[1]=std::sin(yaw*.5F);e.rotation[3]=std::cos(yaw*.5F);return e;}
struct Host {
 HostApi api{};CameraLens lens{};CameraPose pose{};Quaternion facing{};unsigned rays=0,poses=0,lenses=0,first=0;bool blocked=false,invalid=false,deny_lens=false;float hit=.5F;LocalFirstPersonRequest last{};
 Host(){api.context=this;lens.vertical_fov_radians=1.134464F;lens.near_plane=.05F;lens.far_plane=850.F;
    api.read_camera_lens=[](void*p,EntityId,CameraLens*out)noexcept{auto&h=*static_cast<Host*>(p);*out=h.lens;return Result::success;};
    api.set_camera_lens=[](void*p,EntityId,const CameraLens*in)noexcept{auto&h=*static_cast<Host*>(p);++h.lenses;if(h.deny_lens)return Result::unavailable;h.lens=*in;return Result::success;};
    api.set_camera_pose=[](void*p,EntityId,const CameraPose*in)noexcept{auto&h=*static_cast<Host*>(p);h.pose=*in;++h.poses;return Result::success;};
    api.raycast_solid=[](void*p,const SolidRayQuery*q,SolidRaySnapshot*out)noexcept{auto&h=*static_cast<Host*>(p);++h.rays;*out={};if(h.invalid)return Result::unavailable;out->hit=h.blocked;out->distance=std::min(h.hit,q->max_distance);return Result::success;};
    api.set_character_facing=[](void*p,EntityId,Quaternion q)noexcept{static_cast<Host*>(p)->facing=q;return Result::success;};
    api.read_world_clock=[](void*,WorldClockSnapshot*out)noexcept{*out={};out->ticks=100;return Result::success;};
    api.request_local_first_person=[](void*p,const LocalFirstPersonRequest*in)noexcept{auto&h=*static_cast<Host*>(p);h.last=*in;++h.first;return Result::success;};
 }
};
void standard_motion(){
 check(shape_stick(.16F,0).x==0&&near(shape_stick(.58F,0).x,.5),"exact original radial .16 deadzone");
 auto d=shape_stick(1,1);check(near(std::hypot(d.x,d.y),1),"radial clamp");
 check(shape_trigger(.045F)==0&&near(shape_trigger(1),1),"exact trigger deadzone");
 auto r=camera_relative({1,0},0),f=camera_relative({0,1},0);
 check(near(r.x,-1)&&near(r.y,0)&&near(f.x,0)&&near(f.y,1),"screen-right sign matches original +Z-facing camera");
 r=camera_relative({1,0},pi*.5F);check(near(r.x,0)&&near(r.y,1),"camera-relative strafe across yaw");
 check(near(yaw_step(.5F,.2F),-.165)&&near(pitch_step(.5F,.2F),.075),"signed quadratic right-stick camera rates");
 check(near(walk_speed(.4F,true,false,false),1.28)&&near(walk_speed(1,true,false,false),2.43)&&near(walk_speed(1,false,true,false),4.1),"original walk/jog/sprint speeds");
 auto cmd=ground_velocity_command({0,0},{0,1},true,false,false,.1F);check(near(cmd.y,.5),"actual measured analog acceleration");
 cmd=ground_velocity_command({0,2},{0,-1},true,false,false,.1F);check(near(cmd.y,1.3),"actual measured analog reversal");
 cmd=ground_velocity_command({0,2},{},false,false,false,.1F);check(near(cmd.y,1.48),"actual measured stop response");
 cmd=ground_velocity_command({0,0},{0,1},false,false,false,.1F);check(near(cmd.y,.315),"keyboard acceleration");
}
void held_basis_and_car(){
 FootFollow foot;foot.reset();foot.input(0,1,.2F,.01F);const auto basis=foot.basis;
 for(unsigned t=0;t<200;++t)foot.input(0,1,2.6F,.01F);
 check(near(foot.basis,basis),"held movement doesn't turn with camera orbit");
 foot.input(0,-1,2.6F,.01F);check(near(foot.basis,2.6F),"intentional reversal reacquires camera basis");
 auto turn=foot.follow(2.6F,-.09F,1,0,-1,.1F,false);check(turn.yaw==0,"backpedal doesn't auto-swing");
 foot.release();foot.input(0,1,0,.2F);for(unsigned n=0;n<20;++n){foot.input(0,1,0,.1F);turn=foot.follow(0,-.09F,2,0,1,.1F,false);}check(turn.yaw>0,"on-foot camera behind real forward motion");
 Handling handling;auto v=handling.update(1.F/120,0,1,0,1,false);check(v.steer<0&&v.throttle>0,"right input correct actual rack sign");
 for(unsigned n=0;n<120;++n)v=handling.update(1.F/120,8,0,1,0,false);
 check(v.throttle==0&&v.brake>.5F&&v.service_brake,"LT brakes before reversing");
 for(unsigned n=0;n<240;++n)v=handling.update(1.F/120,0,0,1,0,false);
 check(v.throttle<0&&v.reverse_gear&&!v.service_brake,"actual near-stop reverse gear");
 for(unsigned n=0;n<60;++n)v=handling.update(1.F/120,4,1,0,0,true);
 check(v.throttle==0&&v.brake>.8F,"RB handbrake independent");
}
void camera_parity(){
 Host h;Context c(&h.api);const auto actor=entity(1,0,0,0),view=entity(4,0,1.56,4.12);auto car=entity(2,2,.69,0,pi*.5F);
 CameraController camera;check(camera.restore(c,view.id,view,actor),"restore original authored viewpoint/lens");
 check(near(std::abs(camera.heading()),pi),"actual authored camera heading");
 FirstPersonAnchors anchors{1.2F,{.30F,.385F,.12F},0};constexpr float dt=1.F/120;
 check(camera.apply(c,view.id,actor.id,view,actor,nullptr,anchors,dt)==Result::success&&h.rays==3,"original three ray chase arm");
 const auto length=[&]{return std::hypot(h.pose.position[0],h.pose.position[1]-1.13,h.pose.position[2]);};
 const auto original=length();check(original>3.9&&original<4.4&&near(h.lens.far_plane,850),"authored distant frame/lens kept");
 h.blocked=true;check(camera.apply(c,view.id,actor.id,view,actor,nullptr,anchors,dt)==Result::success&&length()<.71,"collision arm retracts immediately");
 h.blocked=false;check(camera.apply(c,view.id,actor.id,view,actor,nullptr,anchors,dt)==Result::success&&length()<1,"camera extension damped rather than clipping");
 h.invalid=true;auto n=h.poses;check(camera.apply(c,view.id,actor.id,view,actor,nullptr,anchors,dt)!=Result::success&&h.poses==n,"missing collision fails closed");h.invalid=false;
 auto before=camera.heading();camera.advance({0,1},{1,0},{0,0},nullptr,false,false,true,dt);check(wrap(camera.heading()-before)<0,"original right-stick yaw sign");const auto basis=camera.movement_basis();
 camera.advance({0,1},{1,0},{0,0},nullptr,false,false,true,dt);check(near(camera.movement_basis(),basis),"held direction unaffected by look");
 before=camera.heading();camera.advance({},{1,0},{},nullptr,false,true,true,dt);camera.advance({},{1,0},{},nullptr,false,false,true,dt);check(near(camera.heading(),before),"radio ownership and release require centered look");
 camera.advance({},{},{},nullptr,false,false,true,dt);camera.advance({},{1,0},{},nullptr,false,false,true,dt);check(!near(camera.heading(),before),"manual look rearmed after neutral");
 check(camera.cycle(false)&&camera.mode()==ViewMode::wide&&camera.cycle(false)&&camera.mode()==ViewMode::close&&camera.cycle(false)&&camera.first_person(),"View cycles actual four-mode sequence");
 n=h.rays;check(camera.apply(c,view.id,actor.id,view,actor,nullptr,anchors,dt)==Result::success&&h.rays==n+5&&h.first==1&&near(h.pose.position[1],1.2)&&near(h.lens.vertical_fov_radians,1.05),"first-person authored actor eye and five-ray clearance, local current tick");
 check(camera.apply(c,view.id,actor.id,view,actor,&car,anchors,dt)==Result::success&&h.first==2&&std::memcmp(h.last.carrier.bytes,car.id.bytes,16)==0&&near(h.last.carrier_local_eye.x,.30),"first-person exact carrier role/cabin anchor");
 check(camera.cycle(false)&&camera.mode()==ViewMode::standard,"return standard View");
 check(camera.apply(c,view.id,actor.id,view,actor,&car,anchors,dt)==Result::success&&near(h.lens.far_plane,850),"restore original lens/normal car camera");
 const float h0=heading(car);car.rotation[1]=0;car.rotation[3]=1;
 for(unsigned t=0;t<360;++t)camera.advance({},{},{},&car,false,false,true,dt);
 check(std::abs(wrap(camera.heading()))<.05F&&std::abs(h0)>.3F,"coasting behind actual changed car heading after quiet interval");
 auto start=camera.heading();for(unsigned t=0;t<30;++t)camera.advance({},{},{},&car,true,false,true,dt);check(std::abs(wrap(camera.heading()-start))>1.F,"R3 rear look while seated");
}
void guarded_public_api(){
    Host h;Context c(&h.api);const auto actor=entity(1,0,0,0),view=entity(4,0,1.56,4.12);auto car=entity(2,2,.69,0,pi*.5F);
    CameraController camera;constexpr float dt=1.F/120;FirstPersonAnchors anchors{1.2F,{.30F,.385F,.12F},0};
    check(camera.restore(c,view.id,view,actor),"guard fixture restore");const float original=camera.heading();
    const float nan=std::numeric_limits<float>::quiet_NaN();
    camera.advance({nan,0},{1,0},{},nullptr,false,false,true,dt);camera.advance({0,1},{nan,0},{},nullptr,false,false,true,dt);
    camera.advance({0,1},{1,0},{nan,0},nullptr,false,false,true,dt);
    camera.focus_toward(1,-.1F);camera.focus_toward(nan,.1F);camera.nudge(nan,false);
    auto invalid=car;invalid.rotation[1]=nan;camera.sync_seat(view,actor,&invalid);
    check(near(camera.heading(),original)&&std::isfinite(camera.movement_basis()),"malformed telemetry/seat/negative gain never poison camera");
    camera.advance({0,1},{1,0},{},nullptr,false,false,true,dt);check(!near(camera.heading(),original),"valid manual look after rejected state");
    auto bad=view;bad.rotation[1]=nan;check(!camera.restore(c,view.id,bad,actor),"invalid restore blocked");
    check(camera.apply(c,view.id,actor.id,view,actor,nullptr,anchors,dt)!=Result::success,"failed restore clears readiness");
    check(camera.restore(c,view.id,view,actor),"valid restore reacquires");
    check(camera.inspect(actor,false)&&camera.inspect(actor,true)&&camera.inspect(actor,true),"toggle original face/feet inspector");
    check(!camera.inspect(actor,false,true)&&!camera.change_fov(.1F,true)&&!camera.change_fov(nan),"modal or invalid inspection/FOV ignored");
    check(camera.change_fov(-.06981317F),"original valid FOV nudge");
    camera.sync_seat(view,actor,&car);check(!camera.inspect(actor,false),"no actor inspector in car");
    // Direct original-style chase: rejected lens changes cannot be silently cached.
    FollowCamera follow;check(follow.restore(c,view.id,view,actor),"lens guard restore");
    h.deny_lens=true;const auto old_lens=h.lens.vertical_fov_radians;for(unsigned n=0;n<300;++n)check(follow.update(c,view.id,car.id,car,true,dt)!=Result::success,"denied lens fails closed");
    check(near(h.lens.vertical_fov_radians,old_lens),"host lens never changed on denial");h.deny_lens=false;
    check(follow.update(c,view.id,car.id,car,true,dt)==Result::success&&h.lens.vertical_fov_radians>old_lens,"retry accepted lens resumes real writes");
}

}
int main(){standard_motion();held_basis_and_car();camera_parity();guarded_public_api();std::cout<<"Original standard controls, grounded velocity, stable camera basis, chase/collision/first person, steering/brake/recenter and ownership and rejected-state recovery passed\n";return 0;}
