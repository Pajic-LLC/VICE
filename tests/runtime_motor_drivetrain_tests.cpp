#include <vice/runtime/combustion_voice.hpp>
#include <vice/runtime/brake_contact.hpp>
#include <vice/runtime/vehicle_cabin.hpp>
#include <vice/runtime/induction_voice.hpp>
#include <vice/runtime/drive_feedback.hpp>
#include <vice/runtime/standard_gameplay_controls.hpp>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
namespace g=vice::runtime::module::gameplay::vehicles;
namespace sdk=vice::runtime::module;
void ck(bool b,const char*why){if(!b){std::cerr<<why<<'\n';std::exit(1);}}
g::CouplingProfile profile(){g::CouplingProfile p{};p.motor={};p.motor.induction_start=1100;p.motor.induction_full=2800;p.launch_ticks=30;p.neutral_rev_speed=.5F;p.launch_max_speed=4;p.launch_min_pedal=.25F;p.launch_min_rpm_fraction=.55F;return p;}
sdk::VehicleSnapshot observation(float speed=0,bool contact=true){sdk::VehicleSnapshot v{};v.forward_speed=speed;for(auto& w:v.wheels)w.grounded=contact;return v;}
constexpr double dt=1./120;
int main(){
    {
        g::ShiftShaft shaft;
        g::LinkedDrive d{};
        d.valid = d.force_authorized = true;
        d.rpm = 6000;
        d.estimated_gear = 1;
        auto sample = [&] { return shaft.step(d, .15F, 1.F / 120); };
        ck(sample() == 6000, "shaft follows drive");
        d.shift_cut = true;
        d.rpm = 4150;
        d.estimated_gear = 2;
        float prev = sample();
        ck(prev > 5950 && prev < 6000, "upshift inertia");
        for (int i = 1; i < 18; ++i) {
            d.rpm -= 2;
            const float next = sample();
            ck(next <= prev && next >= d.rpm, "bounded shift");
            prev = next;
        }
        ck(std::abs(prev - d.rpm) < .01F, "recoupled");
        d.estimated_gear = 1;
        d.rpm = 5600;
        ck(sample() == d.rpm, "downshift unchanged");
        d.estimated_gear = 2;
        d.rpm = 3900;
        ck(sample() > d.rpm, "second shift");
        d.shift_cut = false;
        ck(sample() == d.rpm, "cancel shift");
    }
    {
        g::SlipVoice left(11), right(43), replay(11);
        for (int i = 0; i < 720; ++i) {
            for (auto* v : {&left, &right, &replay}) v->step(-18, 1, .7F, 1.F / 120);
            ck(left.pitch == replay.pitch && left.gain == replay.gain && left.pitch > .5F &&
               left.pitch < 1.5F && left.gain <= 1, "bounded replayable contact");
        }
        ck(left.gain > .65F && left.pitch != right.pitch, "independent contacts");
        for (int i = 0; i < 180; ++i) left.step(18, 0, 1, 1.F / 120);
        ck(left.gain == 0, "unloaded tire releases");
        right.step(NAN, 1, 0, 1.F / 120);
        ck(right.pitch == 1 && right.gain == 0, "invalid contact resets");
    }
    {
        g::BrakeSlip tire;
        ck(!tire.step(.3F, 1, 32, 1) && !tire.step(1, .2F, 32, 1), "light braking");
        ck(tire.step(.8F, .82F, -32, 1) && tire.level < .08F, "brake attack");
        const float fast = tire.pitch;
        for (int i = 0; i < 80; ++i)
            ck(!tire.step(.95F, i % 3 ? 1.F : .64F, 12, 1), "no retrigger under modulation");
        ck(tire.level > .7F && tire.pitch < fast, "loaded tire slows down");
        for (int i = 0; i < 80; ++i) tire.step(1, 1, 0, 1);
        ck(!tire.engaged && tire.level == 0 && !tire.step(1, 1, 21, 0), "stop and lift");
        ck(tire.step(1, 1, 21, 1), "new stop");
        ck(!tire.step(1, NAN, 10, 1) && !tire.engaged && tire.level == 0, "invalid contact");
        const auto core = g::tire_plume(.2F, 1, 1, false);
        const auto cloud = g::tire_plume(.2F, 1, 1, true);
        ck(core.opacity > cloud.opacity && core.radius < cloud.radius, "dense core");
        ck(g::tire_plume(.8F, 1, 1, true).rise > cloud.rise &&
           g::tire_plume(1, 1, 1, false).opacity == 0 &&
           g::tire_plume(0, 1, NAN, false).opacity == 0, "suspended fade");
    }
    {
        g::CabinStereo seat;
        seat.profile = {0, .12F, .14F, 1, true, .11F, 1, -.68F};
        for (int i = 0; i < 18000; ++i) seat.step(0, 0, 1, 1);
        const auto impulse = seat.step(.45F, 0, 1, 1);
        ck(impulse[0] > .3F && impulse[1] == 0, "near door precedes crossfeed");
        float far = 0;
        for (int i = 1; i < 40; ++i) {
            const auto p = seat.step(0, 0, 1, 1);
            if (i < 16) ck(p[1] == 0, "head delay");
            far += p[1];
        }
        ck(far > .05F && far < .11F, "opposite ear receives filtered speaker");
        for (int i = 0; i < 18000; ++i) seat.step(0, 0, 0, 1);
        const auto dry = seat.step(.43F, -.31F, 0, 1);
        ck(std::abs(dry[0] - .43F) < .0001F && std::abs(dry[1] + .31F) < .0001F, "direct outside");
    }
    {
        g::RoadTexture road;
        auto v = observation(20);
        for (auto& w : v.wheels) w.normal_force = 4200;
        sdk::TireMotion rolling{};
        for (int i = 0; i < 240; ++i) road.step(v, rolling);
        ck(road.tread > .7F && road.air > .14F && road.breakaway == 0, "coasting contact");
        rolling.spin_mps[2] = 15;
        rolling.side_mps[3] = -9;
        for (int i = 0; i < 80; ++i) road.step(v, rolling);
        ck(road.breakaway > .99F, "rear spin and slip");
        for (int i = 0; i < 320; ++i) road.step(observation(20, false), rolling);
        ck(road.tread == 0 && road.air > .1F && road.breakaway == 0, "airborne");
        road.step(observation(NAN), rolling);
        ck(road.air == 0, "invalid speed reset");
    }
    {
        auto v = observation(25);
        for (auto& w : v.wheels) w.normal_force = 5000;
        g::ServiceBrake service;
        const auto first = service.step(v, 1, 20000, 1, .6F);
        ck(first.pressure > 0 && first.pressure < .25F && first.grip_use == 0, "progressive bite");
        for (int ticks : {6, 12}) for (float pedal : {.1F, .2F, 1.F}) {
            g::ServiceBrake tap;
            g::BrakeResponse response;
            for (int i = 0; i < ticks; ++i) response = tap.step(v, pedal, 20000, 1, .6F);
            const float target = sdk::gameplay::brake_pedal_curve(pedal);
            ck(std::abs(response.pressure - target) < .0001F, "service brake tap reaches curved pedal");
            if (pedal < 1) ck(target > pedal && target * 1.05F >= .1F && target * 1.05F <= .3F,
                              "service brake light pedal");
            const auto release = tap.step(v, 0, 20000, 1, .6F);
            ck(release.pressure < response.pressure &&
               std::abs(release.pressure - std::max(0.F, response.pressure - 9.F / 120.F)) < .0001F,
               "service brake gradual release");
        }
        {
            g::ServiceBrake custom;
            sdk::gameplay::BrakePedalSettings settings;
            settings.early_bite = 0;
            ck(custom.configure(settings), "configure service brake");
            ck(std::abs(custom.step(v, .02F, 20000, 1, .6F).pressure - .02F) < .0001F,
               "service brake custom linear curve");
            settings.early_bite = 2;
            ck(!custom.configure(settings) && custom.settings().early_bite == 0,
               "reject invalid service brake settings");
        }
        for (int i = 0; i < 60; ++i) service.step(v, 1, 20000, 1, .6F);
        const auto full = service.step(v, 1, 20000, 1, .6F);
        ck(full.pressure > .99F, "full service effort");
        for (auto& w : v.wheels) w.longitudinal_force = -4750;
        const auto straight = service.step(v, 1, 20000, 1, .6F);
        ck(std::abs(straight.grip_use - .95F) < .001F, "braking grip without wheelspin");
        for (auto& w : v.wheels) { w.lateral_force = 4000; w.longitudinal_force = -3000; }
        const auto corner = service.step(v, 1, 20000, 1, .6F);
        ck(std::abs(corner.pressure - .6F) < .001F && corner.grip_use > .999F, "combined grip");
        for (auto& w : v.wheels) w.lateral_force = 0;
        v.wheels[0].normal_force = v.wheels[1].normal_force = 8000;
        v.forward_speed = -.25F;
        auto near = service.step(v, 1, 20000, 1, .6F);
        ck(near.pressure < .5F && near.front_share > full.front_share, "settle and load transfer");
        for (int i = 0; i < 40; ++i) service.step(v, 0, 20000, 1, .6F);
        ck(service.step(v, 0, 20000, 1, .6F).pressure == 0, "pedal release");
        ck(service.step(observation(12, false), 1, 20000, 1, .6F).pressure == 0 &&
           service.step(v, NAN, 20000, 1, .6F).pressure == 0, "airborne and invalid");
    }
    {
        g::ExhaustLoad slow, fast;
        const float idle = slow.step(1, 750, false);
        const float pull = fast.step(1, 5200, false);
        ck(idle > 0 && idle < pull && pull < 1, "progressive load at idle and speed");
        for (int i = 0; i < 60; ++i) slow.step(1, 750, false);
        auto cut = slow;
        ck(slow.step(1, 750, false) > .99F && cut.step(0, 3500, true) < slow.step(0, 3500, false),
           "settled load and faster shift release");
        ck(slow.step(1, 0, false) == 0 && fast.step(NAN, 900, false) == 0, "invalid load resets");

        g::BrakePressure brake, light, reverse, airborne;
        float last = 0;
        for (int i = 0; i <= 100; ++i) {
            const float speed = 20.F - i * .08F;
            const float amount = brake.step(1, speed, 1);
            ck(amount > last && amount <= 1 && (i > 0 || amount < .005F), "smooth pressure onset");
            ck(amount == reverse.step(1, -speed, 1), "direction independent braking");
            ck(light.step(.3F, speed, 1) < amount && airborne.step(1, speed, 0) == 0,
               "effort and wheel contact");
            last = amount;
        }
        ck(last > .9F && brake.step(0, 12, 1) > .5F, "sustained braking releases progressively");
        for (int i = 0; i < 160; ++i) brake.step(0, 12, 1);
        ck(brake.step(0, 12, 1) < .0001F && reverse.step(1, 0, 1) == 0, "release and stop");
        ck(light.step(1, NAN, 1) == 0 && light.step(0, 10, 1) == 0, "invalid input resets contact");
    }
    {
        g::BrakeContact left(42),right(143);
        float energy=0,difference=0;
        for(int i=0;i<24000;++i){
            ck(left.step(0,30,.35F)==0 && right.step(1,0,.35F)==0,"rolling free or clamped at rest");
        }
        for(int i=0;i<24000;++i){
            const float l=left.step(.8F,21,.35F),r=right.step(.8F,21,.35F);
            ck(std::abs(l)<1 && std::abs(r)<1,"bounded friction");
            energy+=l*l;
            difference+=std::abs(l-r);
        }
        ck(energy>30 && difference>500,"decorrelated wheel contacts");
        for(int i=0;i<18000;++i)left.step(0,0,.35F);
        ck(left.step(0,1,.35F)==0 && left.step(1,1,0)==0,"release and invalid radius");
        g::CabinStereo monitor;
        monitor.profile.direct_outside=true;
        monitor.profile.rear_fill=.2F;
        for(int i=0;i<16000;++i)monitor.step(.3F,-.3F,1,1);
        for(int i=0;i<16000;++i)monitor.step(0,0,0,1);
        const auto pair=monitor.step(.94F,-.43F,0,1);
        ck(std::abs(pair[0]-.94F)<.0001F && std::abs(pair[1]+.43F)<.0001F,"direct exterior stereo");
        g::RoadSteering slow,fast;
        for(int i=0;i<120;++i){
            slow.step(1,2,.008F);
            fast.step(1,32,.008F);
        }
        ck(slow.rack>.99F&&fast.rack<.2F&&fast.rack>.04F,"speed-sensitive lock");
        for(int i=0;i<120;++i)fast.step(0,30,.008F);
        ck(fast.rack<.001F,"rack return");
        g::TireHeat tire;
        bool emitted=false;
        for(int i=0;i<120;++i)ck(!tire.advance(15,0,.008F),"no airborne smoke");
        for(int i=0;i<120;++i)emitted|=tire.advance(16,4000,.008F);
        ck(emitted&&tire.heat>.9F,"sustained slip heats tire");
        const auto a=g::plume(.1F,1,1,.1F,.7F),b=g::plume(.8F,1,1,.1F,.7F);
        ck(a.radius<b.radius&&a.opacity>b.opacity&&g::plume(1,1,1,.1F,.7F).opacity==0,"plume lifetime");
        g::CabinStereo sound;
        for(int i=0;i<8000;++i)sound.step(0,0,1,1);
        auto impulse=sound.step(.4F,-.4F,1,1);
        ck(impulse[0]>.4F&&impulse[1]<-.4F,"preserve stereo polarity");
        float tail=0;
        for(int i=0;i<600;++i){
            const auto y=sound.step(0,0,1,1);
            if(i>100)tail+=std::abs(y[0]);
        }
        ck(tail>.01F&&std::abs(sound.step(4,4,1,2)[0])<1,"reflection and limiter");
    }
 {
    sdk::GamepadSnapshot p;
    p.connected=p.focused=p.armed=1;
    p.right_trigger=p.left_trigger=p.right_x=1;
    p.buttons=sdk::gamepad_mask(sdk::GamepadButton::right_shoulder);
    const auto input=g::driving_pad(p,false);
    ck(input.hand && input.gas>.99F && input.brake>.99F && input.look.x>.99F,"independent controls");
    ck(g::driving_pad(p,true).look.x==0,"wheel owns orbit");
    p.armed=0;ck(!g::driving_pad(p,false).hand,"unarmed pad");
    g::RoadFeedback fx;
    sdk::TireMotion slip{{0,0,45,45},{}};
    fx.observe(slip,0,.1F);
    g::LinkedDrive d{};
    d.valid=d.force_authorized=true;d.estimated_gear=1;d.throttle=1;d.rpm=900;
    fx.couple(d,{},0);
    ck(d.throttle==0 && d.rpm==6000 && fx.scrub>.9F,"driven axle reaches limiter");
    ck(fx.governor(observation(),.2F).forward_speed==0 &&
       fx.governor(observation(10),.2F).forward_speed==12,"bounded governor");
    g::VehicleWake<2> wake;
    wake.emit({1e8,0,0},{2,1,0},.12F);
    wake.advance(.1F,2,1);
    ck(wake.particles[0].point[0]>1e8 && wake.particles[0].velocity.x<2,"detached plume");
    wake.advance(.1F,2,1);
    ck(wake.particles[0].remaining==0,"plume expiry");
    fx.observe(slip,1,.1F);ck(fx.driven_spin==0,"undriven wheel");
    for(int j=0;j<120;++j)fx.receiver(0,.4F,.01F);
    ck(fx.receiver(1,.4F,.2F)<.65F,"radio envelope");
    g::InductionVoice blower;
    g::InductionProfile ip{1500,3000,.008F,.04F,.54F,1,.1F,.4F,3};
    ip.pedal_presence=.25F;d.rpm=900;
    ck(blower.configure(ip)&&blower.step(d,1,true).gain>.15F,"first tick induction");
    ip.pedal_presence=NAN;ck(!blower.configure(ip),"invalid presence");
 }
 {
    g::InductionVoice blower;
    g::LinkedDrive driven{};
    driven.valid = driven.force_authorized = true;
    driven.rpm = 4000;
    g::InductionProfile profile{1000,3200,.01F,.025F,.65F,.75F,.1F,.5F,9};
    ck(blower.configure(profile), "configure induction");
    ck(!blower.step(driven,1,true).tip_in, "no edge at startup on held input");
    blower.step(driven,0,true);
    ck(blower.step(driven,1,true).tip_in, "new pedal opens bypass voice");
    blower.step(driven,0,true);
    ck(!blower.step(driven,1,true).tip_in, "debounce");
    for (int i=0;i<30;++i) ck(!blower.step(driven,1,true).tip_in, "no held retrigger");
    driven.shift_cut = true;
    for (int i=0;i<20;++i) ck(blower.step(driven,1,true).gain >= .64F, "retain loaded whine");
    ck(blower.step(driven,1,true).release == 0, "held pedal does not vent on shift");
    ck(blower.step(driven,0,true).release > .64F, "lift reports pressure before decay");
    for (int i=0;i<20;++i) ck(blower.step(driven,0,true).release == 0, "one vent per lift");
    ck(blower.step(driven,0,true).gain < .01F, "actual lift vents even in shift");
    driven.shift_cut = false;
    driven.neutral_rev = true;
    for (int i=0;i<30;++i) blower.step(driven,1,true);
    ck(std::abs(blower.step(driven,1,true).gain-.75F)<.001F, "free rev tuning");
    driven.force_authorized = false;
    ck(blower.step(driven,1,true).gain==0, "authority reset");
    driven.force_authorized = true;
    ck(!blower.step(driven,1,true).tip_in && !blower.step(driven,0,false).tip_in, "rearm");
    profile.shift_recovery_seconds = .12F;
    ck(blower.configure(profile), "opt in to shift recovery");
    driven.neutral_rev = false;
    blower.step(driven,0,true);
    driven.shift_cut = true;
    for (int i=0; i<20; ++i) {
        auto cut = blower.step(driven,1,true);
        ck(!cut.tip_in && cut.gain==0, "store fresh opening through cut");
    }
    driven.shift_cut = false;
    auto resume = blower.step(driven,1,true);
    ck(resume.tip_in && resume.gain>0 && resume.gain<.1F, "delayed attack on re-engagement");
    for (int i=0; i<90; ++i) ck(!blower.step(driven,1,true).tip_in, "one deferred edge");
    ck(blower.step(driven,1,true).gain>.99F, "pressure recovers");
    driven.shift_cut = true;
    blower.step(driven,0,true);
    blower.step(driven,1,true);
    blower.step(driven,0,true);
    driven.shift_cut = false;
    ck(!blower.step(driven,0,true).tip_in, "release cancels queued attack");
    profile.shift_recovery_seconds = std::numeric_limits<float>::infinity();
    ck(!blower.configure(profile), "invalid recovery time");
    profile.shift_recovery_seconds = 0;
    profile.pressure_variation = .25F;
    g::InductionVoice repeat;
    ck(blower.configure(profile) && repeat.configure(profile), "pressure opt-in");
    float lo = 1, hi = 0;
    for (int i=0; i<1800; ++i) {
        const auto a = blower.step(driven,.8F,true);
        const auto b = repeat.step(driven,.8F,true);
        ck(a.gain==b.gain && !a.tip_in && !a.release, "repeatable hold with no new edges");
        if (i>60) { lo = std::min(lo,a.gain); hi = std::max(hi,a.gain); }
    }
    ck(lo >= .479F && hi <= .801F && hi-lo > .1F, "bounded moving pressure");
    ck(blower.step(driven,0,true).release>.63F, "physical stored pressure independent of variation");
    for (int i=0; i<90; ++i) blower.step(driven,0,true);
    ck(blower.step(driven,0,true).gain==0, "no flutter at rest");
    profile.pressure_variation = .51F;
    ck(!blower.configure(profile), "excess pressure modulation");
    profile.pressure_variation = 0;
    profile.trigger_pedal = profile.rearm_pedal;
    ck(!blower.configure(profile) && blower.step(driven,1,true).gain==0, "invalid profile clears state");
 }

 {
    g::InductionVoice base, tuned;
    g::InductionProfile p{1000,4000,.025F,.09F,.12F,.8F,.1F,.5F,10,.1F};
    ck(base.configure(p), "legacy bypass");
    p.upshift_fall_seconds = .024F;
    p.downshift_gain = .3F;
    ck(tuned.configure(p), "directional shift response");
    g::LinkedDrive d{};
    d.valid=d.force_authorized=true;
    d.rpm=5000;
    d.estimated_gear=2;
    for (int i=0; i<90; ++i) ck(tuned.step(d,1,true).gain==base.step(d,1,true).gain, "unchanged hold");
    d.estimated_gear=3;
    d.shift_cut=true;
    for (int i=0; i<8; ++i) ck(tuned.step(d,1,true).gain<base.step(d,1,true).gain, "faster powered cut");
    d.shift_cut=false;
    d.rpm=2600;
    for (int i=0; i<160; ++i) tuned.step(d,0,true);
    d.estimated_gear=2;
    d.shift_cut=true;
    d.rpm=3000;
    auto match=tuned.step(d,0,true);
    ck(match.gain>0 && !match.tip_in && !match.release, "rev match follows rising crank without a pedal edge");
    ck(tuned.step(d,0,true).gain<match.gain, "no repeated blip");
    d.force_authorized=false;
    ck(tuned.step(d,0,true).gain==0, "cancel on authority loss");
    d.force_authorized=true;
    d.rpm=4700;
    ck(tuned.step(d,0,true).gain==0, "no stale downshift on reentry");
    p.downshift_gain=1.01F;
    ck(!tuned.configure(p), "invalid blip");
    p.downshift_gain=0;
    p.upshift_fall_seconds=std::numeric_limits<float>::quiet_NaN();
    ck(!tuned.configure(p), "invalid shift fall time");
 }
 {
    g::SweepMotion sweep;
    for (int i=0; i<120; ++i) ck(sweep.step(1+i/120.F,true)==1, "uninterrupted sweep");
    for (int i=0; i<90; ++i) sweep.step(2+(i%2)*.012F,true);
    ck(sweep.step(2,true)==0, "oscillating hold falls back to steady layers");
    for (int i=0; i<30; ++i) sweep.step(2+i/120.F,true);
    ck(sweep.step(2.25F,true)==1, "pull recovers after hold");
    ck(sweep.step(2,false)==0 && sweep.step(1,true)==1, "reopen immediately");
    ck(sweep.step(std::numeric_limits<float>::quiet_NaN(),true)==0, "invalid sweep target");

    sdk::MotorTune tune{};
    auto v = observation(16);
    v.brake = 1;
    sdk::MotorDrive motor{};
    motor.gear = 3;
    ck(motor.update(tune,v,1.F/120) && motor.gear == 3, "unchanged coast threshold by default");
    tune.brake_downshift_rpm = 2800;
    v.brake = .1F;
    ck(motor.update(tune,v,1.F/120) && motor.gear == 3, "light brake retains gear");
    v.brake = 1;
    ck(motor.update(tune,v,1.F/120) && motor.gear == 2 && motor.shift_left > 0 &&
       motor.load == 0 && motor.boost == 0, "firm brake selects lower gear without power");
    tune.brake_downshift_rpm = 5000;
    v.forward_speed = 19;
    ck(motor.update(tune,v,.6F) && motor.gear == 2, "reject projected over-rev in first");
    tune.brake_downshift_rpm = std::numeric_limits<float>::quiet_NaN();
    ck(!tune.valid(), "non-finite brake tune");
 }

 g::MotorDrivetrain link;ck(link.configure(profile()),"explicit game tune");
 auto p=profile();
 auto out=link.step(observation(),{1,0,true},{0,.88F,false},false,false,dt);
 ck(out.valid&&!out.neutral_rev&&!out.launch_active&&out.throttle==0&&out.brake==0&&!out.force_authorized&&out.rpm==p.motor.idle,"ignition gate prevents rev or force");
 for(int j=0;j<300;++j)out=link.step(observation(),{1,0,true},{0,.88F,false},true,true,dt);
 ck(out.valid&&out.neutral_rev&&out.throttle==0&&out.brake>=.88F&&out.rpm>p.motor.limit*.92F&&out.boost>.2&&out.estimated_gear==0,"stationary held handbrake free rev, no traction");
 float rpm=out.rpm;out=link.step(observation(),{1,0,false},{0,.8F,false},true,true,dt);
 ck(out.launch_active&&!out.neutral_rev&&out.throttle>.95F&&out.brake==0&&out.rpm>=rpm-.001F&&out.load>.6,"first release strong positive launch and continuous existing RPM/load");
 for(int j=0;j<29;++j){out=link.step(observation(static_cast<float>(j)*.11F),{1,0,false},{.15F,.3F,false},true,true,dt);ck(out.launch_active&&out.throttle<=1&&out.brake==0,"bounded release phase retains authorized throttle; no extra solver torque");}
 out=link.step(observation(3.5F),{1,0,false},{.65F,0,false},true,true,dt);
 ck(!out.launch_active&&out.throttle<=.65F,"launch window ends; original Handling resumed");
 bool shifted=false,last_cut=false;int gear=out.estimated_gear;
 // Measured accelerating chassis (portable simulated observations, not an
 // actual car recording/gear readback); shift load and propulsion share phase.
 for(int j=0;j<1800;++j){float s=std::min(55.F,3.5F+j*.035F);const bool prior_shift=link.estimate().shift_left>0;
   out=link.step(observation(s),{1,0,false},{.7F,0,false},true,true,dt);
   if(prior_shift&&link.estimate().shift_left==0){last_cut=true;ck(out.shift_cut&&out.throttle<=.7F*.16F+1e-6F,"final motor audio cut tick also cuts force");}
   ck(out.valid&&std::isfinite(out.rpm)&&out.rpm>=p.motor.idle&&out.rpm<=p.motor.limit+.001F,"RPM finite within authored limit");
   if(out.shift_cut){shifted=true;ck(out.throttle<=.7F*.16F+1e-6F,"estimated shift cuts actual propulsion consistently");}
   gear=std::max(gear,out.estimated_gear);
 }
 ck(shifted&&last_cut&&gear>=4,"multiple actual estimated gear changes including final cut tick");
 for(int j=0;j<120;++j)out=link.step(observation(40),{0,0,false},{0,.04F,false},true,true,dt);
 ck(out.load<.02F&&out.boost<.02F&&out.throttle==0,"coast preserves road-speed pitch while load/boost decay");
 const auto running_rpm=out.rpm;
 out=link.step(observation(40),{1,0,false},{1,1,false},true,false,dt);
 ck(out.valid&&!out.force_authorized&&out.throttle==0&&out.brake==0&&out.rpm>p.motor.idle&&out.rpm>running_rpm*.85F,"unoccupied running coast keeps speed-coupled audio, no force or brake command");

 link.reset_running();for(int j=0;j<300;++j)out=link.step(observation(),{1,0,true},{0,.88F,false},true,true,dt);
 out=link.step(observation(),{1,1,false},{0,.9F,false},true,true,dt);
 ck(!out.launch_active&&out.throttle==0&&out.brake>.8F,"conflicting pedals cannot launch");
 link.reset_running();for(int j=0;j<300;++j)out=link.step(observation(),{1,0,true},{0,.88F,false},true,true,dt);
 out=link.step(observation(0,false),{1,0,false},{0,.8F,false},true,true,dt);
 ck(!out.launch_active&&out.throttle==0,"no grounded contact, no synthetic launch");
 link.reset_running();for(int j=0;j<300;++j)out=link.step(observation(),{1,0,true},{0,.88F,false},true,true,dt);
 out=link.step(observation(),{.8F,0,false},{0,.8F,false},true,true,dt);
 ck(out.launch_active&&out.throttle<=.8F,"launch never exceeds actual accelerator demand");
 out=link.step(observation(1),{0,0,false},{0,.2F,false},true,true,dt);
 ck(!out.launch_active&&out.throttle==0,"release during launch cancels immediately");
 // A reverse free rev is not a forward launch permission.
 link.reset_running();for(int j=0;j<300;++j)out=link.step(observation(),{0,1,true},{0,.88F,false},true,true,dt);
 out=link.step(observation(),{1,0,false},{0,.8F,false},true,true,dt);
 ck(!out.launch_active&&out.brake==.8F,"reverse neutral rev then forward is not the same held pedal");
 // Wire actual shared Handling interlock and signed negative speed: never
 // cancel authoritative service braking merely because a neutral rev occurred.
 link.reset_running();for(int j=0;j<300;++j)out=link.step(observation(),{1,0,true},{0,.88F,false},true,true,dt);
 sdk::gameplay::Handling handling;
 const auto brake=handling.update(static_cast<float>(dt),-.3F,1,0,0,false);
 ck(brake.service_brake&&brake.throttle==0,"actual Handling opposite signed speed service brake");
 out=link.step(observation(-.3F),{1,0,false},{brake.throttle,brake.brake,brake.service_brake},true,true,dt);
 ck(!out.launch_active&&out.throttle==0&&out.brake==brake.brake,"actual service brake preserved, no launch on backwards roll");
 link.reset_running();for(int j=0;j<300;++j)out=link.step(observation(),{1,0,true},{0,.88F,false},true,true,dt);
 out=link.step(observation(),{1,0,false},{0,.64F,true},true,true,dt);
 ck(!out.launch_active&&out.throttle==0&&out.brake==.64F,"resolved service interlock at zero speed also authoritative");
 out=link.step(observation(std::numeric_limits<float>::quiet_NaN()),{1,0,false},{1,0,false},true,true,dt);
 ck(!out.valid&&out.throttle==0&&out.brake==1,"invalid measured state fails closed");
 std::cout<<"PASS measured-speed estimated motor/traction coupling, shifted torque, neutral rev, continuous bounded stationary launch, lift/reverse conflict/contact gates, ignition and invalid-input denial\n";
}
