#pragma once
#include <vice/runtime/standard_gameplay_controls.hpp>
#include <iterator>
#include <optional>

// Shared standard chase and first-person control policy: original private
// running Brickell camera (same public CRASHOUT implementation). Game role
// IDs and authored eye/cabin placement must be supplied by callers. No game
// model, textures, camera-only platform poller or physics writes are here.
namespace vice::runtime::module::gameplay {
inline bool valid_pose_entity(const EntitySnapshot& e) noexcept {
    if(e.size<sizeof(e)||!(e.flags&1U)||!e.region)return false;
    for(double v:e.position)if(!std::isfinite(v))return false;
    double n=0;for(float q:e.rotation){if(!std::isfinite(q))return false;n+=double(q)*q;}
    return std::abs(n-1)<.0001;
}
inline bool valid_lens(const CameraLens& l) noexcept {return l.size>=sizeof(l)&&std::isfinite(l.vertical_fov_radians)&&l.vertical_fov_radians>0&&l.vertical_fov_radians<pi&&std::isfinite(l.near_plane)&&std::isfinite(l.far_plane)&&l.near_plane>0&&l.far_plane>l.near_plane;}
// Optional, measured visual envelope in the authoritative chassis-local
// basis before the entity's scale. Never infer this from a driver's seat,
// actor capsule, vehicle filename or a collision box that omits the body.
struct VehicleOrbitBounds { Vector3 minimum{}, maximum{}; };
inline constexpr float vehicle_orbit_home_pitch=-.235F;
inline bool orbit_id_equal(EntityId a,EntityId b) noexcept {
    return std::equal(std::begin(a.bytes),std::end(a.bytes),std::begin(b.bytes));
}
inline bool valid_vehicle_orbit_bounds(const VehicleOrbitBounds& b) noexcept {
    const auto axis=[](float lo,float hi){return std::isfinite(lo)&&std::isfinite(hi)&&
        lo<hi&&lo>=-50.F&&hi<=50.F;};
    if(!axis(b.minimum.x,b.maximum.x)||!axis(b.minimum.y,b.maximum.y)||!axis(b.minimum.z,b.maximum.z))return false;
    const float radius=std::hypot(.5F*(b.maximum.x-b.minimum.x),.5F*(b.maximum.y-b.minimum.y),
        .5F*(b.maximum.z-b.minimum.z));
    return std::isfinite(radius)&&radius>=.1F&&radius<=50.F;
}
struct VehicleOrbitFrame {
    EntityId carrier{};
    double center[3]{};
    float sphere_radius=0;
};
inline Vector3 rotate_vector(const float* q,Vector3 v) noexcept;
inline std::optional<VehicleOrbitFrame> vehicle_orbit_frame(
    const EntitySnapshot& chassis,const VehicleOrbitBounds& bounds) noexcept {
    if(!valid_pose_entity(chassis)||!valid_vehicle_orbit_bounds(bounds)||
       std::none_of(std::begin(chassis.id.bytes),std::end(chassis.id.bytes),[](auto b){return b!=0;}))return std::nullopt;
    for(float scale:chassis.scale)if(!std::isfinite(scale)||scale<=0||scale>50)return std::nullopt;
    const Vector3 local{
        .5F*(bounds.minimum.x+bounds.maximum.x)*chassis.scale[0],
        .5F*(bounds.minimum.y+bounds.maximum.y)*chassis.scale[1],
        .5F*(bounds.minimum.z+bounds.maximum.z)*chassis.scale[2]};
    const float radius=std::hypot(.5F*(bounds.maximum.x-bounds.minimum.x)*chassis.scale[0],
        .5F*(bounds.maximum.y-bounds.minimum.y)*chassis.scale[1],
        .5F*(bounds.maximum.z-bounds.minimum.z)*chassis.scale[2]);
    const auto center=rotate_vector(chassis.rotation,local);
    VehicleOrbitFrame frame{chassis.id,{chassis.position[0]+center.x,chassis.position[1]+center.y,chassis.position[2]+center.z},radius};
    if(!std::isfinite(radius)||radius<.1F||radius>50.F||
       !std::all_of(std::begin(frame.center),std::end(frame.center),[](double x){return std::isfinite(x);}))return std::nullopt;
    return frame;
}
class FollowCamera {
public:
  float heading() const { return desired_yaw_; }
  float pitch() const { return desired_pitch_; }
  void set_heading(float value) {if(std::isfinite(value))desired_yaw_=wrap(value);}
  void set_desired_pitch(float value) {if(std::isfinite(value))desired_pitch_=std::clamp(value,-.48F,.12F);}

  bool restore(Context &context, EntityId camera, const EntitySnapshot &view,
               const EntitySnapshot &focus) {
    CameraLens candidate{};
    if(!valid_pose_entity(view)||!valid_pose_entity(focus)||context.read_camera_lens(camera,candidate)!=Result::success||!valid_lens(candidate))return false;
    const auto &q = view.rotation;
    float view_yaw = std::atan2(2 * (q[3]*q[1]+q[0]*q[2]),
                                1-2*(q[1]*q[1]+q[2]*q[2]));
    yaw_ = desired_yaw_ = std::remainder(view_yaw - pi, 2*pi);
    distance_ = std::clamp(static_cast<float>(std::hypot(
      view.position[0]-focus.position[0], view.position[2]-focus.position[2])), 2.4F, 4.5F);
    lens_=candidate;fov_=lens_.vertical_fov_radians;return true;
  }

  void orbit(float yaw, float pitch) {
    if(!std::isfinite(yaw)||!std::isfinite(pitch))return;
    desired_yaw_ = std::remainder(desired_yaw_+yaw, 2*pi);
    desired_pitch_ = std::clamp(desired_pitch_+pitch, -.48F, .12F);
  }

  void zoom() {
    inspection_ = Inspect::off;
    distance_ = distance_ > 3.35F ? 2.7F : distance_ > 2.9F ? 4.15F : 3.15F;
  }

  void shoulder() { shoulder_ = -shoulder_; }
  [[nodiscard]] bool inspecting()const noexcept{return inspection_!=Inspect::off;}

  void change_fov(float radians) {
    if(std::isfinite(radians))fov_ = std::clamp(fov_+radians, .74F, 1.22F);
  }

  void inspect(const EntitySnapshot &actor, bool feet) {
    if(!valid_pose_entity(actor))return;
    auto next = feet ? Inspect::feet : Inspect::face;
    if (inspection_ == next) {
      inspection_ = Inspect::off;
      desired_yaw_ = saved_yaw_;
      return;
    }
    if (inspection_ == Inspect::off) saved_yaw_ = desired_yaw_;
    inspection_ = next;
    const auto &q = actor.rotation;
    desired_yaw_ = std::atan2(2*(q[3]*q[1]+q[0]*q[2]),
                              1-2*(q[1]*q[1]+q[2]*q[2])) + pi;
  }

  Result update(Context &context, EntityId camera, EntityId target,
                const EntitySnapshot &focus, bool driving, float seconds,bool require_collision=true,
                const VehicleOrbitFrame* framed=nullptr,float zoom_factor=1.13F) {
    if(!valid_pose_entity(focus)||!std::isfinite(seconds)||seconds<=0||seconds>.25F)return Result::invalid_argument;
    if(framed&&(!driving||!orbit_id_equal(target,focus.id)||!orbit_id_equal(target,framed->carrier)||
       !std::isfinite(framed->sphere_radius)||framed->sphere_radius<.1F||framed->sphere_radius>50.F||
       !std::isfinite(zoom_factor)||zoom_factor<1.F||zoom_factor>1.5F||
       !std::all_of(std::begin(framed->center),std::end(framed->center),[](double x){return std::isfinite(x); })))return Result::invalid_argument;
    float framed_radius=0.F;
    if(framed){
      // Bound a sphere enclosing the entire scaled chassis AABB, independent
      // of orbit yaw. Use the narrower of applied/target vertical FOVs during
      // a lens transition; collisions may necessarily shorten the arm.
      const float half_angle=.5F*std::min(lens_.vertical_fov_radians,fov_+.09F);
      const float cone=std::sin(half_angle);
      if(!std::isfinite(cone)||cone<.05F)return Result::invalid_argument;
      framed_radius=std::max(.75F,(framed->sphere_radius/cone)*zoom_factor);
      if(!std::isfinite(framed_radius)||framed_radius>1000.F)return Result::invalid_argument;
    }
    const bool entering_frame=framed&&(!framed_driving_||!orbit_id_equal(framed_carrier_,target));
    const bool leaving_frame=!framed&&framed_driving_;
    const bool leaving_for_other_car=leaving_frame&&driving&&!orbit_id_equal(framed_carrier_,target);
    if(entering_frame){
      if(!framed_driving_)saved_foot_pitch_=desired_pitch_;
      desired_pitch_=vehicle_orbit_home_pitch;
      shoulder_offset_=0.F;
    }else if(leaving_frame){
      desired_pitch_=saved_foot_pitch_;
    }
    if ((driving && !was_driving_) || entering_frame || leaving_for_other_car) {
      inspection_ = Inspect::off;
      const auto &q = focus.rotation;
      desired_yaw_ = std::atan2(2*(q[3]*q[1]+q[0]*q[2]),
                                1-2*(q[1]*q[1]+q[2]*q[2]));
    }
    const bool inspect = !driving && inspection_ != Inspect::off;
    const bool feet = inspect && inspection_ == Inspect::feet;
    yaw_ += std::remainder(desired_yaw_-yaw_, 2*pi)*damp(seconds, .135F);
    pitch_ += ((inspect ? -.06F : desired_pitch_)-pitch_)*damp(seconds, .15F);
    const float rise = feet ? .22F : inspect ? 1.64F : driving ? .90F : 1.13F;
    const float radius = framed?framed_radius:feet ? .95F : inspect ? 1.05F : distance_+(driving ? 1.45F : 0.F);
    const float side = inspect || driving ? 0.F : .64F*shoulder_;
    const Point pivot=framed?Point{framed->center[0],framed->center[1],framed->center[2]}:
      Point{focus.position[0], focus.position[1]+rise, focus.position[2]};
    const bool region_changed=framed&&framed_driving_&&framed_region_!=focus.region;
    if (!initialized_ || driving != was_driving_ || entering_frame || (leaving_frame&&driving) || region_changed) {
      tracked_ = pivot;
      arm_ = radius;
      initialized_ = true;
    }
    was_driving_ = driving;
    framed_driving_=framed!=nullptr;
    if(framed){framed_carrier_=target;framed_region_=focus.region;}
    // A vehicle can cover multiple metres over the old world-position
    // smoothing horizon. Damping this absolute pivot makes the camera aim and
    // cast its obstruction rays behind the actual car, increasingly with
    // road speed. Lock the framed orbit's translational anchor to the fresh
    // chassis observation; yaw, pitch, lens and unobstructed arm extension
    // still supply intentional, time-based camera motion. Legacy walking and
    // unframed vehicle policies retain their exact original damping.
    if(framed) tracked_ = pivot;
    else tracked_ += (pivot-tracked_)*damp(seconds, inspect ? .08F : .115F);
    shoulder_offset_ += (side-shoulder_offset_)*damp(seconds, .19F);
    const float sin_yaw = std::sin(yaw_), cos_yaw = std::cos(yaw_);
    const Point direction{-sin_yaw, -std::tan(pitch_), -cos_yaw};
    const Point lateral{-cos_yaw, 0, sin_yaw};
    const Point desired = direction*radius + lateral*shoulder_offset_;
    const float length = static_cast<float>(desired.length());
    const Point unit = desired*(1/length);
    float available = length;
    for (float lane : {-.13F, 0.F, .13F}) {
      // Cast just outside the capsule and its small physical accessories.
      // The opted-in chassis excludes its carrier and casts from the fresh
      // geometric camera boom center. Legacy foot/vehicle paths stay exact.
      const auto origin = framed ? tracked_ + lateral*lane : pivot + unit*.34 + lateral*lane;
      SolidRayQuery query;
      query.region = focus.region;
      query.origin[0] = origin.x;
      query.origin[1] = origin.y;
      query.origin[2] = origin.z;
      query.direction = {float(unit.x), float(unit.y), float(unit.z)};
      query.max_distance = framed?length:length-.34F;
      query.excluded = target;
      SolidRaySnapshot hit;
      const auto ray=context.raycast_solid(query,hit);
      if(ray!=Result::success||hit.size<sizeof(hit)||hit.hit>1){if(require_collision)return Result::unavailable;continue;}
      if(hit.hit){
        if(!std::isfinite(hit.distance)||hit.distance<0||hit.distance>query.max_distance)return Result::invalid_argument;
        if(framed){
          // Do not clamp past an obstacle closer than the old minimum arm.
          // When there is no usable eye clearance, publish no unsafe pose.
          const float safe_arm=hit.distance-.16F;
          if(safe_arm<.10F)return Result::unavailable;
          available=std::min(available,safe_arm);
        }else available = std::min(available, std::max(.35F, hit.distance+.18F));
      }
    }
    arm_ = available < arm_ ? available : arm_+(available-arm_)*damp(seconds,.21F);
    const Point eye = tracked_ + unit*arm_;
    const Point aim = tracked_ + lateral*(shoulder_offset_*.74);
    const Point look = aim-eye;
    const float angle = static_cast<float>(std::atan2(look.x,look.z)) + pi;
    const float tilt = static_cast<float>(std::atan2(look.y,std::hypot(look.x,look.z)));
    const float sy = std::sin(angle*.5F), cy = std::cos(angle*.5F);
    const float sp = std::sin(tilt*.5F), cp = std::cos(tilt*.5F);
    const CameraPose pose{sizeof(CameraPose),{eye.x,eye.y,eye.z},
                          {cy*sp,sy*cp,-sy*sp,cy*cp}};
    const float target_fov = fov_ + (driving ? .09F : 0.F);
    if (std::abs(lens_.vertical_fov_radians - target_fov) > .0005F) {
      auto proposed=lens_;
      proposed.vertical_fov_radians += (target_fov-lens_.vertical_fov_radians)*damp(seconds,.16F);
      if (const auto result = context.set_camera_lens(camera,proposed); result != Result::success)return result;
      lens_=proposed;
    }
    return context.set_camera_pose(camera,pose);
  }

private:
  struct Point {
    double x, y, z;
    Point operator+(Point value) const { return {x+value.x,y+value.y,z+value.z}; }
    Point operator-(Point value) const { return {x-value.x,y-value.y,z-value.z}; }
    Point operator*(double value) const { return {x*value,y*value,z*value}; }
    void operator+=(Point value) { *this = *this + value; }
    double length() const { return std::hypot(x,y,z); }
  };

  static float damp(float seconds, float time_constant) {
    return -std::expm1(-seconds/time_constant);
  }

  enum class Inspect { off, face, feet };
  static constexpr float pi = 3.14159265358979323846F;
  CameraLens lens_;
  Point tracked_{};
  float yaw_ = 0, desired_yaw_ = 0, saved_yaw_ = 0;
  float pitch_ = -.094F, desired_pitch_ = -.094F;
  float distance_ = 3.15F, arm_ = 3.15F, shoulder_offset_ = .64F;
  float shoulder_ = 1.F, fov_ = .98F;
  Inspect inspection_ = Inspect::off;
  bool initialized_ = false, was_driving_ = false, framed_driving_=false;
  EntityId framed_carrier_{};std::uint64_t framed_region_=0;
  float saved_foot_pitch_=-.094F;
};

inline Vector3 rotate_vector(const float* q,Vector3 v) noexcept {
    const Vector3 k{2.F*(q[1]*v.z-q[2]*v.y),2.F*(q[2]*v.x-q[0]*v.z),2.F*(q[0]*v.y-q[1]*v.x)};
    return {v.x+q[3]*k.x+q[1]*k.z-q[2]*k.y,v.y+q[3]*k.y+q[2]*k.x-q[0]*k.z,v.z+q[3]*k.z+q[0]*k.y-q[1]*k.x};
}
inline Quaternion view_rotation(float yaw,float pitch) noexcept {
    const float a=(yaw+pi)*.5F,b=pitch*.5F,sy=std::sin(a),cy=std::cos(a),sp=std::sin(b),cp=std::cos(b);
    return {cy*sp,sy*cp,-sy*sp,cy*cp};
}
struct FirstPersonAnchors {float actor_eye_height=0;Vector3 cabin_eye{};float model_forward_yaw_offset=0;};
class FirstPersonCamera {
    static float damp(float dt,float rate){return -std::expm1(-std::max(0.F,dt)*rate);}
    bool stock_lens_=false;CameraLens lens_{};
public:
    float yaw=0,pitch=0,look=0,quiet=0;
    void initialize(float heading){if(!std::isfinite(heading))return;yaw=heading;look=pitch=quiet=0;}
    void aim(float dyaw,float dpitch,bool seated){
        if(!std::isfinite(dyaw)||!std::isfinite(dpitch))return;
        quiet=0;
        if(seated){look=std::clamp(look+dyaw,-1.12F,1.12F);pitch=std::clamp(pitch+dpitch,-.45F,.55F);}
        else{yaw=wrap(yaw+dyaw);pitch=std::clamp(pitch+dpitch,-1.22F,1.22F);}
    }
    void idle(float dt,bool seated,bool rear_edge,bool looking){
        if(!seated||!std::isfinite(dt)||dt<0||dt>.25F)return;
        if(rear_edge){look=std::copysign(1.12F,look==0?1.F:look);quiet=.45F;return;}
        if(looking)return;
        quiet+=dt;if(quiet>.56F){const float s=damp(dt,4.3F);look*=1-s;pitch*=1-s;}
    }
    Result restore(Context& c,EntityId camera){
        if(!stock_lens_)return Result::success;
        const auto r=c.set_camera_lens(camera,lens_);if(r==Result::success)stock_lens_=false;return r;
    }
    Result apply(Context& c,EntityId camera,EntityId actor,const EntitySnapshot& player,
        const EntitySnapshot* car,const FirstPersonAnchors& anchors,bool require_collision){
        if(!valid_pose_entity(player)||(car&&!valid_pose_entity(*car))||!std::isfinite(yaw)||!std::isfinite(pitch)||!std::isfinite(look)||!std::isfinite(quiet))return Result::invalid_argument;
        if(!stock_lens_){if(c.read_camera_lens(camera,lens_)!=Result::success||!valid_lens(lens_)){return Result::unavailable;}
            stock_lens_=true;
        }
        CameraPose pose{};const float near_plane=std::clamp(lens_.near_plane,.045F,.075F);
        float az=yaw;
        if(car){
            if(!std::isfinite(anchors.cabin_eye.x)||!std::isfinite(anchors.cabin_eye.y)||!std::isfinite(anchors.cabin_eye.z))return Result::invalid_argument;
            const auto t=rotate_vector(car->rotation,anchors.cabin_eye);pose.position[0]=car->position[0]+t.x;pose.position[1]=car->position[1]+t.y;pose.position[2]=car->position[2]+t.z;
            az=wrap(heading(*car)+look);
        }else{
            if(!std::isfinite(anchors.actor_eye_height)||anchors.actor_eye_height<=0||!std::isfinite(anchors.model_forward_yaw_offset))return Result::invalid_argument;
            const float fx=std::sin(az),fz=std::cos(az);pose.position[0]=player.position[0];pose.position[1]=player.position[1]+anchors.actor_eye_height;pose.position[2]=player.position[2];
            // Original 5-ray near-plane clearance; actor-specific eye height is
            // an authored binding, never a guessed human rig/joint index.
            struct Lane{float side,vertical;};static constexpr std::array<Lane,5> lanes{{{0,0},{.075F,0},{-.075F,0},{0,.045F},{0,-.045F}}};
            float clearance=.23F;
            for(auto lane:lanes){SolidRayQuery ray{};ray.region=player.region;ray.excluded=actor;ray.origin[0]=pose.position[0]+fz*lane.side;ray.origin[1]=pose.position[1]+lane.vertical;ray.origin[2]=pose.position[2]-fx*lane.side;ray.direction={fx,0,fz};ray.max_distance=.23F+near_plane+.005F;
                SolidRaySnapshot hit{};const auto result=c.raycast_solid(ray,hit);if(result!=Result::success||hit.size<sizeof(hit)||hit.hit>1){if(require_collision)return Result::unavailable;continue;}
                if(hit.hit){if(!std::isfinite(hit.distance)||hit.distance<0||hit.distance>ray.max_distance)return Result::invalid_argument;clearance=std::min(clearance,std::max(0.F,hit.distance-near_plane-.005F));}}
            pose.position[0]+=fx*clearance;pose.position[2]+=fz*clearance;
            const float body=az+anchors.model_forward_yaw_offset;(void)c.set_character_facing(actor,{0,std::sin(body*.5F),0,std::cos(body*.5F)});
        }
        const auto q=view_rotation(az,pitch-(car?.075F:0.F));pose.rotation[0]=q.x;pose.rotation[1]=q.y;pose.rotation[2]=q.z;pose.rotation[3]=q.w;
        auto active_lens=lens_;active_lens.near_plane=near_plane;active_lens.vertical_fov_radians=1.05F;
        if(const auto r=c.set_camera_lens(camera,active_lens);r!=Result::success)return r;
        const auto result=c.set_camera_pose(camera,pose);if(result!=Result::success)return result;
        // Current host optional local view support avoids clipping the local
        // avatar without changing its materials or the world. Preserve exact
        // carrier attachment and use a matching authoritative clock.
        WorldClockSnapshot clock{};if(c.read_world_clock(clock)==Result::success&&clock.size>=sizeof(clock)){
            LocalFirstPersonRequest request{};request.world_ticks=clock.ticks;request.actor=actor;request.camera=camera;
            if(car){request.carrier=car->id;request.carrier_local_eye=anchors.cabin_eye;const auto rel=view_rotation(look,pitch-.075F);request.carrier_local_rotation[0]=rel.x;request.carrier_local_rotation[1]=rel.y;request.carrier_local_rotation[2]=rel.z;request.carrier_local_rotation[3]=rel.w;}
            (void)c.request_local_first_person(request);
        }return Result::success;
    }
};
enum class ViewMode:std::uint8_t {standard=0,wide=1,close=2,first_person=3};
class CameraController {
    FollowCamera follow_;FirstPersonCamera ego_;FootFollow foot_;
    ViewMode mode_=ViewMode::standard;bool seated_=false,ready_=false,entered_=false,ignore_look_=false,mouse_=false;
    float quiet_=0;
    struct VehicleOrbitBinding {EntityId carrier{};VehicleOrbitBounds bounds{};};
    std::optional<VehicleOrbitBinding> vehicle_orbit_;
    bool framed_vehicle(const EntitySnapshot* car)const noexcept{
        return car&&vehicle_orbit_&&orbit_id_equal(vehicle_orbit_->carrier,car->id);
    }
    void orbit(float y,float p){follow_.orbit(y,p);}
public:
    // Game-owned, exact carrier admission. Setting the same measured binding
    // each observation is safe; legacy consumers need not opt in.
    bool configure_vehicle_orbit(EntityId carrier,const VehicleOrbitBounds& bounds) noexcept {
        if(std::none_of(std::begin(carrier.bytes),std::end(carrier.bytes),[](auto b){return b!=0;})||
           !valid_vehicle_orbit_bounds(bounds)){vehicle_orbit_.reset();return false;}
        vehicle_orbit_=VehicleOrbitBinding{carrier,bounds};return true;
    }
    void clear_vehicle_orbit() noexcept {vehicle_orbit_.reset();}
    ViewMode mode()const noexcept{return mode_;}
    bool first_person()const noexcept{return mode_==ViewMode::first_person;}
    float heading()const noexcept{return first_person()&&!seated_?ego_.yaw:follow_.heading();}
    float movement_basis()const noexcept{return first_person()?ego_.yaw:(foot_.moving?foot_.basis:follow_.heading());}
    void reset_input() noexcept {foot_.unfocus();quiet_=0;mouse_=false;ignore_look_=true;}
    bool restore(Context& c,EntityId camera,const EntitySnapshot& view,const EntitySnapshot& actor,const EntitySnapshot* car=nullptr){
        ready_=false;
        if(!valid_pose_entity(view)||!valid_pose_entity(actor)||(car&&!valid_pose_entity(*car)))return false;
        FollowCamera fresh;if(!fresh.restore(c,camera,view,car?*car:actor))return false;
        follow_=fresh;
        seated_=car!=nullptr;ready_=true;foot_.reset();quiet_=0;ego_.initialize(seated_?gameplay::heading(*car):follow_.heading());return true;
    }
    void sync_seat(const EntitySnapshot& view,const EntitySnapshot& actor,const EntitySnapshot* car){
        const bool next=car!=nullptr;if(!ready_||next==seated_||!valid_pose_entity(view)||!valid_pose_entity(actor)||(car&&!valid_pose_entity(*car)))return;
        entered_=next;seated_=next;quiet_=0;foot_.reset();ignore_look_=true;
        follow_.set_heading(next?gameplay::heading(*car):wrap(gameplay::heading(view)-pi));
        if(first_person())ego_.initialize(next?gameplay::heading(*car):gameplay::heading(actor));
    }
    bool cycle(bool owner){if(owner)return false;foot_.inspector=false;mode_=static_cast<ViewMode>((static_cast<unsigned>(mode_)+1)%4);if(first_person())ego_.initialize(follow_.heading());else follow_.zoom();return true;}
    void shoulder(){if(ready_&&!first_person())follow_.shoulder();}
    bool inspect(const EntitySnapshot& actor,bool feet,bool owner=false){
        if(!ready_||owner||first_person()||seated_||!valid_pose_entity(actor))return false;
        follow_.inspect(actor,feet);foot_.inspector=follow_.inspecting();return true;
    }
    bool change_fov(float radians,bool owner=false){
        if(!ready_||owner||first_person()||!std::isfinite(radians))return false;
        follow_.change_fov(radians);return true;
    }
    void focus_toward(float desired,float gain){if(std::isfinite(desired)&&std::isfinite(gain)&&gain>=0&&!seated_&&!first_person())orbit(std::clamp(wrap(desired-follow_.heading()),-gain,gain),0);}
    void mouse_button(bool down){mouse_=down;if(down)foot_.manual();}
    void mouse_move(float x,float y,bool owner){if(owner||!std::isfinite(x)||!std::isfinite(y))return;if(first_person()){ego_.aim(-x*.003F,-y*.002F,seated_);return;}if(mouse_){quiet_=0;foot_.manual();orbit(-x*.003F,-y*.002F);}}
    void nudge(float radians,bool owner){if(owner||!std::isfinite(radians))return;if(first_person())ego_.aim(radians,0,seated_);else{quiet_=0;foot_.manual();orbit(radians,0);}}
    // Input axes were shaped once by the standard SDK. Hold a world-stable
    // on-foot basis through manual/automatic camera rotation. A real modal
    // (radio wheel etc.) suppresses camera and requires centered right stick.
    void advance(Stick movement,Stick look,Stick measured_ground_velocity,const EntitySnapshot* car,bool rear_held,bool owner,bool focused,float dt){
        const auto axes=[](Stick a){return std::isfinite(a.x)&&std::isfinite(a.y)&&std::hypot(a.x,a.y)<=1.001F;};
        if(!ready_||!focused||!std::isfinite(dt)||dt<=0||dt>.25F||!axes(movement)||!axes(look)||!std::isfinite(std::hypot(measured_ground_velocity.x,measured_ground_velocity.y))||seated_!=(car!=nullptr)||(car&&(!valid_pose_entity(*car)||!std::isfinite(std::hypot(car->linear_velocity.x,car->linear_velocity.z)))))return;
        if(owner)ignore_look_=true;else if(ignore_look_&&std::hypot(look.x,look.y)<(.20F-.16F)/.84F)ignore_look_=false;
        if(!seated_&&!first_person())foot_.input(movement.x,movement.y,follow_.heading(),dt);
        if(ignore_look_||owner)look={};
        const bool looking=look.x!=0||look.y!=0;
        if(!owner&&!entered_){
            if(first_person()){if(looking)ego_.aim(yaw_step(look.x,dt,true),pitch_step(look.y,dt,true),seated_);ego_.idle(dt,seated_,rear_held,looking);}
            else if(seated_&&car&&rear_held){orbit(wrap(gameplay::heading(*car)+pi-follow_.heading())*-std::expm1(-dt*14.F),0);quiet_=1.4F;}
            else if(looking){quiet_=0;foot_.manual();orbit(yaw_step(look.x,dt),pitch_step(look.y,dt));}
            else if(seated_&&car){quiet_+=dt;if(quiet_>.9F){const float speed=std::hypot(car->linear_velocity.x,car->linear_velocity.z);const float gain=-std::expm1(-dt*std::clamp(2.5F+speed*.08F,2.5F,4.3F));orbit(wrap(gameplay::heading(*car)-follow_.heading())*gain,((framed_vehicle(car)?vehicle_orbit_home_pitch:-.094F)-follow_.pitch())*gain);}}
        }
        if(!owner&&!seated_&&!first_person()){const auto turn=foot_.follow(follow_.heading(),follow_.pitch(),measured_ground_velocity.x,measured_ground_velocity.y,movement.y,dt,mouse_||looking);if(turn.yaw||turn.pitch)orbit(turn.yaw,turn.pitch);}
        entered_=false;
    }
    Result apply(Context& c,EntityId camera,EntityId actor,const EntitySnapshot& view,const EntitySnapshot& player,const EntitySnapshot* car,const FirstPersonAnchors& anchors,float dt,bool require_collision=true){
        if(!ready_||!valid_pose_entity(view)||!valid_pose_entity(player)||(car&&!valid_pose_entity(*car))||!std::isfinite(dt)||dt<=0||dt>.25F)return Result::invalid_argument;
        sync_seat(view,player,car);
        if(first_person())return ego_.apply(c,camera,actor,player,car,anchors,require_collision);
        if(const auto r=ego_.restore(c,camera);r!=Result::success)return r;
        std::optional<VehicleOrbitFrame> frame;
        if(framed_vehicle(car)){
            frame=vehicle_orbit_frame(*car,vehicle_orbit_->bounds);
            if(!frame)return Result::invalid_argument;
        }
        const float zoom=mode_==ViewMode::wide?1.40F:mode_==ViewMode::close?1.02F:1.13F;
        return follow_.update(c,camera,car?car->id:actor,car?*car:player,car!=nullptr,dt,require_collision,
            frame?&*frame:nullptr,zoom);
    }
};
} // namespace vice::runtime::module::gameplay
