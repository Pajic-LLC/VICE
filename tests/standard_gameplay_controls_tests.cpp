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
 HostApi api{};CameraLens lens{};CameraPose pose{};Quaternion facing{};unsigned rays=0,poses=0,lenses=0,first=0;bool blocked=false,invalid=false,deny_lens=false;float hit=.5F;LocalFirstPersonRequest last{};std::array<SolidRayQuery,3> recent{};
 Host(){api.context=this;lens.vertical_fov_radians=1.134464F;lens.near_plane=.05F;lens.far_plane=850.F;
    api.read_camera_lens=[](void*p,EntityId,CameraLens*out)noexcept{auto&h=*static_cast<Host*>(p);*out=h.lens;return Result::success;};
    api.set_camera_lens=[](void*p,EntityId,const CameraLens*in)noexcept{auto&h=*static_cast<Host*>(p);++h.lenses;if(h.deny_lens)return Result::unavailable;h.lens=*in;return Result::success;};
    api.set_camera_pose=[](void*p,EntityId,const CameraPose*in)noexcept{auto&h=*static_cast<Host*>(p);h.pose=*in;++h.poses;return Result::success;};
    api.raycast_solid=[](void*p,const SolidRayQuery*q,SolidRaySnapshot*out)noexcept{auto&h=*static_cast<Host*>(p);h.recent[h.rays%3]=*q;++h.rays;*out={};if(h.invalid)return Result::unavailable;out->hit=h.blocked;out->distance=std::min(h.hit,q->max_distance);return Result::success;};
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
void brake_response(){
 constexpr float tick=1.F/120;
 for(unsigned ticks:{6U,12U})for(float pedal:{.1F,.2F,.5F,1.F}){
  Handling h;auto c=h.update(0,20,0,pedal,0,false);
  check(c.brake==0,"zero time does not apply brake pressure");
  for(unsigned i=0;i<ticks;++i)c=h.update(tick,20,0,pedal,0,false);
  const float target=brake_pedal_curve(pedal);
  check(c.service_brake&&c.throttle==0&&near(c.brake,target),"50 and 100 ms taps reach requested brake");
  const auto released=h.update(tick,20,0,0,0,false);
  check(!released.service_brake&&released.brake<c.brake&&
        near(released.brake,std::max(c.brake-BrakePedalSettings{}.release_rate_per_s*tick,.042F)),"brake releases gradually");
  Handling reverse;check(near(reverse.update(ticks*tick,-20,pedal,0,0,false).brake,target),"reverse tap brakes equally");
 }
 Handling first;const auto initial=first.update(tick,20,0,1,0,false);
 check(initial.brake>.15F&&initial.brake<.3F,"keyboard brake bites on first tick");
 check(brake_pedal_curve(0)==0&&near(brake_pedal_curve(1),1),"pedal curve endpoints");
 check(brake_pedal_curve(.1F)*1.05F>=.1F&&brake_pedal_curve(.1F)*1.05F<=.3F&&
       brake_pedal_curve(.2F)*1.05F>=.1F&&brake_pedal_curve(.2F)*1.05F<=.3F,"light pedal gives realistic deceleration");
 check(brake_pedal_curve(.1F)>.1F&&brake_pedal_curve(.2F)>.2F,"early analog bite");
 float previous=0;
 for(int i=1;i<=100;++i){const float value=brake_pedal_curve(i/100.F);check(value>previous&&value<=1,"monotonic bounded pedal curve");previous=value;}
 check(brake_pedal_curve(std::numeric_limits<float>::quiet_NaN())==0&&
       brake_pedal_curve(-1)==0&&near(brake_pedal_curve(2),1),"invalid and out of range pedal");
 Handling linear;BrakePedalSettings settings;settings.early_bite=0;settings.attack_rate_per_s=10;settings.release_rate_per_s=4;
 check(linear.configure_brakes(settings),"configure brake pedal");
 auto invalid=settings;invalid.attack_rate_per_s=std::numeric_limits<float>::infinity();
 check(!linear.configure_brakes(invalid)&&linear.brake_settings().attack_rate_per_s==10,"reject invalid brake settings");
 check(near(linear.update(.05F,20,0,1,0,false).brake,.5F),"configured attack rate");
 linear.reset();
 check(linear.brake_settings().attack_rate_per_s==10&&near(linear.update(.1F,20,0,.2F,0,false).brake,.2F),"reset retains configured linear curve");
 Handling coast;check(near(coast.update(tick,20,0,0,0,false).brake,.042F),"coast drag is not remapped");
 Handling hand;check(near(hand.update(.05F,20,0,0,0,true).brake,.5F),"independent handbrake rise");
 Handling a,b;const auto x=a.update(.05F,20,0,1,0,false);Command y{};
 for(int i=0;i<6;++i)y=b.update(tick,20,0,1,0,false);
 Handling again;const auto z=again.update(.05F,20,0,1,0,false);
 check(near(x.brake,y.brake)&&x.brake==z.brake,"deterministic brake response across frame sizes");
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


void chassis_orbit(){
    Host h;Context c(&h.api);auto car=entity(2,14,.521,-8,.7F);
    auto actor=entity(1,car.position[0]+.3,.2,car.position[2]-.1);
    const auto view=entity(4,12,2,-13,.5F);
    // Representative authored metric bounds, asymmetric axle-center Z and
    // low body Y. This intentionally differs from the driver's seat anchor.
    const VehicleOrbitBounds bounds{{-1.10F,-.52F,-2.49F},{1.10F,.895F,2.229F}};
    const auto frame=vehicle_orbit_frame(car,bounds);
    check(frame.has_value(),"valid chassis envelope");
    const float cz=(bounds.minimum.z+bounds.maximum.z)*.5F;
    check(near(frame->center[0],car.position[0]+std::sin(.7F)*cz)&&
          near(frame->center[1],car.position[1]+.1875F)&&
          near(frame->center[2],car.position[2]+std::cos(.7F)*cz),"exact asymmetric local geometric center in carrier world basis");
    auto scaled=car;scaled.scale[0]=1.2F;scaled.scale[1]=.8F;scaled.scale[2]=1.1F;
    const auto scaled_frame=vehicle_orbit_frame(scaled,bounds);
    check(scaled_frame&&near(scaled_frame->sphere_radius,std::hypot(1.10F*1.2F,.7075F*.8F,2.3595F*1.1F)),"geometry frame respects actual carrier scale");
    CameraController camera;constexpr float dt=1.F/120;FirstPersonAnchors anchors{1.2F,{.3F,.385F,.12F},0};
    check(camera.restore(c,view.id,view,actor),"restore original walking camera");
    check(camera.configure_vehicle_orbit(car.id,bounds),"opt in exact carrier with measured bounds");
    camera.sync_seat(view,actor,&car);
    const auto apply=[&](){return camera.apply(c,view.id,actor.id,view,actor,&car,anchors,dt);};
    const auto neutral=[&](unsigned ticks){for(unsigned i=0;i<ticks;++i){camera.advance({},{},{},&car,false,false,true,dt);check(apply()==Result::success,"clear chassis orbit update");}};
    const auto range=[&](){return std::hypot(h.pose.position[0]-frame->center[0],h.pose.position[1]-frame->center[1],h.pose.position[2]-frame->center[2]);};
    const auto framed_completely=[&](){
        const auto eye_distance=range();
        const auto forward=rotate_vector(h.pose.rotation,{0,0,-1});
        const auto dot=((frame->center[0]-h.pose.position[0])*forward.x+
          (frame->center[1]-h.pose.position[1])*forward.y+
          (frame->center[2]-h.pose.position[2])*forward.z)/eye_distance;
        check(dot>.9999,"aim at actual chassis center, not at the seated player");
        check(eye_distance>=frame->sphere_radius/std::sin(h.lens.vertical_fov_radians*.5F)-.002,"full bounding sphere fits vertical perspective cone when unobstructed");
    };
    neutral(240);framed_completely();
    const auto standard_range=range();
    check(near(camera.heading(),heading(car),.01),"original parked/quiet chase heading");
    check(h.pose.position[1]>frame->center[1]+.8,"elevated rear view, not seated head height");
    for(const auto& q:h.recent)check(orbit_id_equal(q.excluded,car.id)&&q.region==car.region,"all collision rays use exact chassis and region");
    for(unsigned i=0;i<3;++i){
        const double origin=(h.recent[0].origin[i]+h.recent[1].origin[i]+h.recent[2].origin[i])/3.;
        check(near(origin,frame->center[i],.001),"three-lane collision rays originate at actual chassis center");
    }
    const auto start_heading=camera.heading();
    // A full manual orbit with actual shaped right stick cannot reacquire
    // rear heading while held; every opening-angle pose still frames the car.
    for(unsigned i=0;i<260;++i){
        camera.advance({},{1,0},{},&car,false,false,true,dt);
        check(apply()==Result::success,"manual chassis orbit apply");
        framed_completely();
    }
    check(std::abs(wrap(camera.heading()-start_heading))>.3F,"right-stick free orbit retained");
    neutral(360);check(std::abs(wrap(camera.heading()-heading(car)))<.01,"same quiet automatic rear recenter");
    auto prev=h.pose;actor.position[0]+=1.2;actor.position[1]+=.7;actor.position[2]-=.6;
    check(apply()==Result::success&&near(h.pose.position[0],prev.position[0],.001)&&near(h.pose.position[1],prev.position[1],.001),"seat transform not camera focus");
    check(camera.cycle(false)&&camera.mode()==ViewMode::wide,"wide view");
    neutral(180);const auto wide=range();framed_completely();check(wide>standard_range+.5,"wide still follows whole car");
    check(camera.cycle(false)&&camera.mode()==ViewMode::close,"close view");
    neutral(180);const auto close=range();framed_completely();check(close<standard_range-.1&&close>2.F,"close zoom remains meaningful");
    check(camera.cycle(false)&&camera.first_person(),"first person mode");
    check(apply()==Result::success&&h.first==1&&orbit_id_equal(h.last.carrier,car.id)&&near(h.last.carrier_local_eye.x,.3)&&near(h.last.carrier_local_eye.y,.385),"first person exact authored driver eye unaffected");
    check(camera.cycle(false)&&camera.mode()==ViewMode::standard,"return chase");
    neutral(180);framed_completely();
    h.blocked=true;h.hit=.8F;check(apply()==Result::success&&range()<1,"collision instantly retracts actual chassis boom");
    h.hit=.30F;check(apply()==Result::success&&range()<h.hit&&near(range(),.14F,.001),"near obstruction arm never extends through contact");
    h.hit=.10F;auto impossible=h.poses;check(apply()!=Result::success&&h.poses==impossible,"impossible eye clearance publishes no unsafe camera pose");
    h.blocked=false;check(apply()==Result::success&&range()<1,"collision extension remains damped");
    h.invalid=true;auto count=h.poses;check(apply()!=Result::success&&h.poses==count,"missing collision fails closed");
    h.invalid=false;
    auto invalid=car;invalid.scale[0]=0;count=h.poses;
    check(camera.apply(c,view.id,actor.id,view,actor,&invalid,anchors,dt)!=Result::success&&h.poses==count,"invalid configured carrier scale cannot write a pose");
    check(!camera.configure_vehicle_orbit(car.id,{{1,0,0},{0,1,1}}),"invalid envelope rejected");
    // Direct valid carrier changes retarget the actual whole chassis rather
    // than letting a lagging pivot travel from the previously occupied car.
    auto new_car=entity(3,car.position[0]+20,.725,car.position[2]-4,-.8F);
    const VehicleOrbitBounds other_bounds{{-.95F,-.72F,-2.31F},{.95F,.61F,2.19F}};
    auto new_frame=vehicle_orbit_frame(new_car,other_bounds);check(new_frame.has_value(),"new carrier geometry");
    check(camera.configure_vehicle_orbit(new_car.id,other_bounds),"admit new carrier geometry");
    check(camera.apply(c,view.id,actor.id,view,actor,&new_car,anchors,dt)==Result::success,"direct valid carrier retarget");
    for(const auto& q:h.recent)check(orbit_id_equal(q.excluded,new_car.id),"new carrier collision exclusion");
    check(std::hypot(h.pose.position[0]-new_frame->center[0],h.pose.position[2]-new_frame->center[2])<9.F,
          "direct carrier retarget starts at new chassis, not prior car");
    camera.clear_vehicle_orbit();
    auto legacy_car=entity(5,new_car.position[0]+30,.7,new_car.position[2]+17,1.2F);
    check(camera.apply(c,view.id,actor.id,view,actor,&legacy_car,anchors,dt)==Result::success&&
          std::hypot(h.pose.position[0]-legacy_car.position[0],h.pose.position[2]-legacy_car.position[2])<8.F,
          "direct opted-in to unframed carrier resets old tracked center");
    for(const auto& q:h.recent)check(orbit_id_equal(q.excluded,legacy_car.id),"unframed carrier receives correct exclusions");
    check(camera.apply(c,view.id,actor.id,view,actor,nullptr,anchors,dt)==Result::success,"return to unmodified on-foot focus");
    for(const auto& q:h.recent)check(orbit_id_equal(q.excluded,actor.id),"walking collision excludes actor after car exit");

    // Binding a different carrier must have no effect on the original camera.
    Host a,b;Context ca(&a.api),cb(&b.api);CameraController legacy,other;
    check(legacy.restore(ca,view.id,view,actor)&&other.restore(cb,view.id,view,actor),"legacy comparison restore");
    check(other.configure_vehicle_orbit(id(9),bounds),"different valid carrier config");
    for(unsigned i=0;i<120;++i){
        legacy.sync_seat(view,actor,&car);other.sync_seat(view,actor,&car);
        legacy.advance({},{},{},&car,false,false,true,dt);other.advance({},{},{},&car,false,false,true,dt);
        check(legacy.apply(ca,view.id,actor.id,view,actor,&car,anchors,dt)==Result::success&&
              other.apply(cb,view.id,actor.id,view,actor,&car,anchors,dt)==Result::success,"old path comparison apply");
        check(std::memcmp(a.pose.position,b.pose.position,sizeof(a.pose.position))==0&&
              std::memcmp(a.pose.rotation,b.pose.rotation,sizeof(a.pose.rotation))==0&&a.lens.vertical_fov_radians==b.lens.vertical_fov_radians,"unbound carrier retains exact legacy camera behavior");
    }
}


// Exercise the real shared controller, not a second implementation of its
// camera math. Independent checks use the fresh authoritative chassis frame
// and host-observed camera/rays over launch, turns, hard braking and reverse.
void moving_chassis_orbit(){
    constexpr VehicleOrbitBounds bounds{{-1.147F,-.727F,-2.647F},{1.147F,.950F,2.457F}};
    const FirstPersonAnchors anchors{1.2F,{.3F,.385F,.12F},0};
    constexpr std::array nominal_steps{1.F/30,1.F/60,1.F/120,0.F};
    for(const float nominal_dt:nominal_steps){
        Host h;Context c(&h.api);auto car=entity(2,2000,.72,-3000,.2F);
        auto actor=entity(1,2000,.2,-3000);const auto view=entity(4,1999,2,-3005,.2F);
        CameraController camera;
        check(camera.restore(c,view.id,view,actor)&&camera.configure_vehicle_orbit(car.id,bounds),"moving chassis fixture restore and exact binding");
        camera.sync_seat(view,actor,&car);
        float elapsed=0.F;unsigned tick=0;
        double maximum_pivot_error=0.;
        auto verify=[&](float dt,bool obstructed){
            const auto observed=vehicle_orbit_frame(car,bounds);check(observed.has_value(),"valid measured moving chassis frame");
            check(camera.apply(c,view.id,actor.id,view,actor,&car,anchors,dt)==Result::success,"moving chassis camera apply");
            const double range=std::hypot(observed->center[0]-h.pose.position[0],observed->center[1]-h.pose.position[1],observed->center[2]-h.pose.position[2]);
            check(range>0.1&&range<12.,"moving orbit arm stays at measured car scale");
            const auto forward=rotate_vector(h.pose.rotation,{0,0,-1});
            const auto dot=((observed->center[0]-h.pose.position[0])*forward.x+
              (observed->center[1]-h.pose.position[1])*forward.y+
              (observed->center[2]-h.pose.position[2])*forward.z)/range;
            check(dot>.99999,"moving orbit aims at fresh chassis not smoothed historical position");
            double delta[3]{};
            for(unsigned a=0;a<3;++a){
                const double ray_center=(h.recent[0].origin[a]+h.recent[1].origin[a]+h.recent[2].origin[a])/3.;
                delta[a]=ray_center-observed->center[a];
            }
            maximum_pivot_error=std::max(maximum_pivot_error,std::hypot(delta[0],delta[1],delta[2]));
            check(maximum_pivot_error<.00001,"moving boom/collision anchor does not trail or lead with velocity");
            for(const auto& ray:h.recent)check(orbit_id_equal(ray.excluded,car.id)&&ray.region==car.region,"moving rays exclude current carrier only");
            if(obstructed)check(range<h.hit,"moving collision retracts before contact");
            return range;
        };
        // Establish the original standard angular/lens/arm home in clear space.
        for(unsigned i=0;i<240;++i){camera.advance({},{},{},&car,false,false,true,1.F/120);verify(1.F/120,false);}
        for(;elapsed<12.F;){
            const float dt=nominal_dt>0?nominal_dt:std::array{1.F/120,1.F/45,1.F/90,1.F/30}[tick%4];
            elapsed+=dt;++tick;
            const float speed=elapsed<4.F?12.F*elapsed:elapsed<5.F?48.F:
                elapsed<8.F?48.F-21.F*(elapsed-5.F):-15.F+std::min(15.F,5.F*(elapsed-8.F));
            const float yaw=.2F+(elapsed>2.F?std::min(elapsed-2.F,3.F)*.40F:0.F);
            car.rotation[1]=std::sin(yaw*.5F);car.rotation[3]=std::cos(yaw*.5F);
            car.linear_velocity={std::sin(yaw)*speed,0,std::cos(yaw)*speed};
            car.position[0]+=car.linear_velocity.x*dt;car.position[2]+=car.linear_velocity.z*dt;
            car.position[1]=.72+.06*std::sin(elapsed*3.F); // bounded suspension heave
            // Deliberately move the attached actor offset independently; it cannot alter the boom.
            actor.position[0]=car.position[0]+.3;actor.position[1]=car.position[1]-.6;actor.position[2]=car.position[2]-.2;
            const Stick look=elapsed>5.5F&&elapsed<7.F?Stick{.85F,.15F}:Stick{};
            const bool blocked=elapsed>8.2F&&elapsed<8.5F;
            h.blocked=blocked;h.hit=.8F;
            camera.advance({},look,{},&car,false,false,true,dt);
            verify(dt,blocked);
        }
        check(std::abs(wrap(camera.heading()-heading(car)))<.05F,"moving manual orbit releases to original chassis rear recenter");
        h.blocked=false;
        for(unsigned i=0;i<180;++i){camera.advance({},{},{},&car,false,false,true,1.F/120);verify(1.F/120,false);}
        const auto f=vehicle_orbit_frame(car,bounds);check(f.has_value(),"settled moved chassis");
        check(verify(1.F/120,false)>=f->sphere_radius/std::sin(h.lens.vertical_fov_radians*.5F)-.002,
              "moved chassis retains original unobstructed full-car framing");
        check(camera.cycle(false)&&camera.cycle(false)&&camera.cycle(false)&&camera.first_person(),"moving carrier enters existing first person");
        check(camera.apply(c,view.id,actor.id,view,actor,&car,anchors,1.F/120)==Result::success&&h.first==1&&
              orbit_id_equal(h.last.carrier,car.id),"car cabin view unchanged after moving orbit");
        const auto eye=rotate_vector(car.rotation,anchors.cabin_eye);
        check(near(h.pose.position[0],car.position[0]+eye.x)&&near(h.pose.position[1],car.position[1]+eye.y)&&
              near(h.pose.position[2],car.position[2]+eye.z),"moving first person retains exact authored eye");
        std::cout<<"PASS actual shared controller moving chassis at dt="<<nominal_dt<<" maximum ray-pivot error="<<maximum_pivot_error<<"m\n";
    }
}

}
int main(){standard_motion();held_basis_and_car();brake_response();camera_parity();guarded_public_api();chassis_orbit();moving_chassis_orbit();std::cout<<"Original standard controls, grounded velocity, stable camera basis, chase/collision/first person, steering/brake/recenter and ownership and opt-in full-chassis orbit/framing, collision, exact legacy and rejected-state recovery passed\n";return 0;}
