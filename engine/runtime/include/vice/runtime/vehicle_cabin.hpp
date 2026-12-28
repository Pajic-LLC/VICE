#pragma once
#include <vice/runtime/drive_feedback.hpp>
#include <array>
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <limits>
#include <span>

namespace vice::runtime::module::gameplay::vehicles {
// A station can own one open cursor regardless of playlist length. The game
// selects the cue and absolute frame, so a silent station needs no reads.
class StereoCursor {
    std::FILE* file_=nullptr;
    std::uint64_t frame_=0;
public:
    StereoCursor()=default;
    StereoCursor(const StereoCursor&)=delete;
    StereoCursor& operator=(const StereoCursor&)=delete;
    ~StereoCursor(){close();}
    void close(){
        if(file_)std::fclose(file_);
        file_=nullptr;
        frame_=0;
    }
    bool open(const char* path){
        close();
        if(!path || !*path)return false;
        file_=std::fopen(path,"rb");
        return file_!=nullptr;
    }
    // 48 kHz interleaved little-endian signed PCM16 on supported hosts.
    bool read(std::uint64_t start,std::span<std::int16_t> destination){
        if(!file_ || destination.empty() || destination.size()%2 ||
           start>static_cast<std::uint64_t>(std::numeric_limits<long>::max())/4)return false;
        if(start!=frame_ && std::fseek(file_,static_cast<long>(start*4),SEEK_SET)!=0){close();return false;}
        if(std::fread(destination.data(),sizeof(std::int16_t),destination.size(),file_)!=destination.size()){
            std::fill(destination.begin(),destination.end(),0);
            close();return false;
        }
        frame_=start+destination.size()/2;
        return true;
    }
};

struct CabinVoicing {
    float bass=.47F, presence=.14F, reflection=.12F, width=1.06F;
    bool direct_outside=false;
    float rear_fill=0;
    // Optional driver seat path. Use a negative offset for left-hand drive.
    float speaker_mix=0, seat_offset=0;
};
// Speaker pair plus a mono low-frequency path. Opposite door and
// windshield reflections arrive after the direct path. Outside the
// vehicle the shell progressively cuts treble and stereo separation.
class CabinStereo {
    std::array<std::array<float,512>,2> taps_{};
    std::array<float,2> mid_{},shell_{};
    float woofer_=0,dc_=0,inside_=0,volume_=0;
    unsigned at_=0;
    std::array<float,2> high_{}, low_{}, opposite_{};
    float sub_=0, infrasonic_=0;
public:
    CabinVoicing profile{};
    std::array<float,2> step(float l,float r,float cabin,float volume) noexcept {
        if(!std::isfinite(l)||!std::isfinite(r)||!std::isfinite(cabin)||!std::isfinite(volume))
            return {};
        inside_+=.0014F*(std::clamp(cabin,0.F,1.F)-inside_);
        volume_+=.003F*(std::clamp(volume,0.F,2.F)-volume_);
        const float center=(l+r)*.5F,side=(l-r)*.5F*std::clamp(profile.width,0.F,1.5F);
        woofer_+=.014F*(center-woofer_);
        dc_+=.0033F*(woofer_-dc_);
        std::array<float,2> out{};
        for(unsigned i=0;i<2;++i){
            const float dry=i?r:l;
            shell_[i]+=.13F*(dry-shell_[i]);
            mid_[i]+=.33F*(dry-mid_[i]);
            const float glass=taps_[i][(at_-(i?143U:119U))&511U];
            const float door=taps_[1-i][(at_-(i?229U:281U))&511U];
            taps_[i][at_]=mid_[i];
            const float rear=taps_[i][(at_-(i?457U:383U))&511U];
            const float direct=center+(i?-side:side)+std::clamp(profile.bass,0.F,1.F)*(woofer_-dc_)
                +std::clamp(profile.presence,0.F,.5F)*(dry-mid_[i]);
            out[i]=direct+std::clamp(profile.reflection,0.F,.35F)*(glass+.6F*door)
                +std::clamp(profile.rear_fill,0.F,.25F)*(rear-.5F*door);
        }
        if (profile.speaker_mix > 0 && std::isfinite(profile.seat_offset)) {
            // 48 kHz. The near speaker reaches the opposite ear later,
            // attenuated by the head. The rear pair arrives through trim.
            const float offset = std::clamp(profile.seat_offset, -1.F, 1.F);
            const float mix = std::min(profile.speaker_mix, 1.F);
            sub_ += .013F * (woofer_ - sub_);
            infrasonic_ += .0028F * (sub_ - infrasonic_);
            const float bass = std::clamp(profile.bass, 0.F, 1.F);
            const float sub = bass * (.96F * (woofer_ - dc_) + .59F * (sub_ - infrasonic_));
            for (unsigned i = 0; i < 2; ++i) {
                const float near = i ? offset : -offset;
                const auto delay = static_cast<unsigned>(22.F + 6.F * near);
                const float cross = taps_[1-i][(at_ - delay) & 511U];
                opposite_[i] += .21F * (cross - opposite_[i]);
                const float dry = i ? r : l;
                high_[i] += .66F * (dry - high_[i]);
                low_[i] += .021F * (dry - low_[i]);
                const float glass = taps_[i][(at_ - (i ? 112U : 85U)) & 511U];
                const float rear = taps_[i][(at_ - (i ? 324U : 367U)) & 511U];
                const float door = taps_[1-i][(at_ - (i ? 198U : 254U)) & 511U];
                const float front = .61F * dry + .39F * high_[i] + .11F * (mid_[i] - low_[i]);
                const float seat = (.88F + .035F * near) * front + .19F * opposite_[i]
                    + sub + std::clamp(profile.reflection, 0.F, .35F) * (glass + .48F * door)
                    + std::clamp(profile.rear_fill, 0.F, .25F) * rear;
                out[i] = std::lerp(out[i], seat, mix);
            }
        }
        at_=(at_+1)&511U;
        for(unsigned i=0;i<2;++i){
            const float outside=profile.direct_outside?(i?r:l):.28F*shell_[i]+.14F*shell_[1-i];
            const float x=volume_*std::lerp(outside,out[i],inside_);
            out[i]=(profile.direct_outside && inside_<.00001F)?std::clamp(x,-1.F,1.F):std::abs(x)<.78F?x:std::copysign(.78F+.21F*std::tanh((std::abs(x)-.78F)/.21F),x);
        }
        return out;
    }
};

// Geometry and grip, rather than a fixed fraction of steering at speed.
// Positive command means left. No torque, orientation or grip changes.
struct RoadSteering {
    float wheelbase=2.8F,lock=.55F,corner_g=.95F,compliance=.055F,turn_time=.14F,return_time=.09F;
    float rack=0;
    float step(float command,float speed,float dt) noexcept {
        if(!(wheelbase>0 && lock>.01F && corner_g>0 && turn_time>0 && return_time>0 &&
             dt>0 && dt<=.25F && std::isfinite(command) && std::isfinite(speed)))return rack;
        const float v2=speed*speed;
        const float angle=std::atan(wheelbase*corner_g*9.81F/std::max(v2,.01F))
                         +compliance*v2/(v2+125.F);
        const float x=std::clamp(command,-1.F,1.F);
        const float goal=x*(.60F+.40F*std::abs(x))*std::clamp(angle/lock,0.F,1.F);
        const float tau=goal*rack<=0 || std::abs(goal)<std::abs(rack)?return_time:turn_time;
        rack+=(goal-rack)*-std::expm1(-dt/tau);
        return rack;
    }
};

// Caller owns the particle budget and material atlas. Density is a
// normalized envelope, independent of texture and global scene exposure.
struct Plume {
    float radius,opacity,rise;
};
inline Plume plume(float age,float duration,float energy,float initial,float spread) noexcept {
    if(!(age>=0 && age<duration && duration<=10 && energy>0 && initial>0 && spread>=0))return {};
    const float t=age/duration;
    const float fade=std::min(1.F,t*14.F)*(1.F-t)*(1.F-t);
    return {initial+spread*std::sqrt(t),std::clamp(energy,0.F,1.F)*fade,t*t*spread*.52F};
}
// A turbulent tire wake grows out of a dense contact patch. The core
// clears sooner than the suspended fraction, which lifts as it dilutes.
inline Plume tire_plume(float age, float duration, float energy, bool suspended) noexcept {
    if (!(age >= 0 && age < duration && duration <= 10 && energy > 0 && std::isfinite(energy)))
        return {};
    const float t = age / duration;
    const float hot = std::min(1.F, energy);
    const float fade = (1 - t) * (1 - t) * (1 + 2 * t);
    const float develop = std::min(1.F, age * (suspended ? 4.F : 26.F));
    const float spread = (suspended ? 1.64F : .67F) * (.55F + .45F * hot);
    return {(suspended ? .22F : .10F) + spread * std::sqrt(t),
            hot * develop * fade * (suspended ? .66F : 1.F),
            spread * t * t * (suspended ? .62F : .26F)};
}
struct TireHeat {
    float heat=0,travel=0;
    bool advance(float slip,float load,float dt) noexcept {
        if(!(dt>0 && dt<=.25F && std::isfinite(slip) && std::isfinite(load)))return false;
        const float rate=std::clamp((std::abs(slip)-2.F)/11.F,0.F,1.F)*std::clamp(load/3500.F,0.F,1.F);
        heat+=(rate-heat)*-std::expm1(-dt*(rate>heat?3.4F:1.5F));
        travel+=dt*rate*heat*29.F;
        if(travel<1.F)return false;
        travel-=std::floor(travel);
        return true;
    }
};
} // namespace vice::runtime::module::gameplay::vehicles
