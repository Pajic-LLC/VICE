#include <vice/rigid_body/rigid_body.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace vice;
using namespace vice::rigid_body;
namespace {
constexpr float dt = 1.F / 120.F;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)
struct Sink final : simulation::InteractionEmitter {
    bool emit(std::optional<simulation::DomainId>, std::string, std::vector<std::byte>) override { return true; }
};
struct Measured { float deflection = 0, peak_torque = 0; };
Measured load(bool absolute, float capacity, bool set_after_creation) {
    auto domain = Domain::create({74}, "angular-drive-load", DomainConfig{.worker_threads = 1});
    CHECK(domain);
    BoxBodyDesc anchor{}, arm{};
    anchor.participant = {21}; anchor.position = {0, 2, 0}; anchor.motion = MotionType::static_body;
    arm.participant = {22}; arm.position = {0, 2, .25F}; arm.half_extents = {.025F, .025F, .25F}; arm.density = 1600.F;
    CHECK(domain->create_box(anchor) && domain->create_box(arm)); // 2 kg, gravity load ~4.9 N m
    SwingTwistConstraintDesc joint{}; joint.id = {31}; joint.first = anchor.participant; joint.second = arm.participant;
    for (auto &frame : joint.local_frames) { frame.axis = {1,0,0}; frame.normal = {0,1,0}; }
    joint.local_frames[1].anchor = {0,0,-.25F};
    joint.twist_min = -1.45F; joint.twist_max = 1.45F;
    SwingTwistMotorDesc motor{}; motor.max_swing_axis_torque = motor.max_twist_torque = capacity;
    motor.drive_spring = {1.F, 1.F};
    if (absolute) motor.physical_spring = AngularDriveSpring{135.F, 6.F};
    if (!set_after_creation) joint.motor = motor;
    else if (!absolute) joint.motor.physical_spring = AngularDriveSpring{135.F,6.F};
    CHECK(domain->create_constraint(joint));
    if (set_after_creation) CHECK(domain->set_swing_twist_motor(joint.id, motor));
    // Rejected descriptors must not disturb the running drive.
    for (const AngularDriveSpring bad : {AngularDriveSpring{-1,1}, AngularDriveSpring{0,1},
         AngularDriveSpring{1,-1}, AngularDriveSpring{1e7F,1}, AngularDriveSpring{1,1e6F},
         AngularDriveSpring{std::numeric_limits<float>::quiet_NaN(),1}}) {
        auto x=motor; x.physical_spring=bad; CHECK(!domain->set_swing_twist_motor(joint.id,x));
    }
    Sink sink; Measured m;
    for (unsigned t=1;t<=480;++t) {
        domain->step({t,dt,{}},sink);
        const auto state=domain->constraint_state(joint.id); CHECK(state && state->relative_orientation);
        CHECK(std::isfinite(state->motor_impulses.x));
        m.peak_torque=std::max(m.peak_torque,std::abs(state->motor_impulses.x)/dt);
        const auto rot=*state->relative_orientation;
        m.deflection=2.F*std::atan2(std::abs(rot.x),std::abs(rot.w));
    }
    CHECK(std::isfinite(m.deflection) && m.peak_torque<=capacity+.02F);
    return m;
}
}
int main() {try{
    const auto legacy=load(false,20,false), direct=load(true,20,false), setter=load(true,20,true), limited=load(true,2,true), restored=load(false,20,true);
    std::cout<<"legacy "<<legacy.deflection<<" absolute "<<direct.deflection<<" updated "<<setter.deflection<<" torque-limited "<<limited.deflection<<" peak "<<limited.peak_torque<<'\n';
    CHECK(direct.deflection < .08F && direct.deflection > .012F && legacy.deflection > direct.deflection*3);
    CHECK(std::abs(setter.deflection-direct.deflection) < 1e-4F);
    CHECK(std::abs(restored.deflection-legacy.deflection) < 1e-4F);
    CHECK(limited.deflection>direct.deflection+.5F && limited.peak_torque>1.8F);
    return 0;
}catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}}
