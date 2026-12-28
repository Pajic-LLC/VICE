#pragma once
#include <vice/presentation/system.hpp>
#include "motor_take.hpp"
#include <algorithm>
#include <array>
#include <memory>
#include <cmath>

namespace vice::presentation::detail {
// Two early wall reflections and a damped diffuse return. Preview mixes
// restart from committed history, including across wrap and variable blocks.
struct MotorRoom {
    struct Delay {
        std::array<float,4096> line{};
        unsigned cursor=0;
        float wet=0,feedback=0;
        std::array<std::array<float,4096>,4> diffuse{};
        std::array<float,4> damp{};
    };
    Delay current{},scratch{};
    float send=0,decay=0;
    void commit(){current=scratch;}
    std::array<float,2> process(float input) {
        auto& d=scratch;
        d.wet+=.00065F*(send-d.wet);
        d.feedback+=.001F*(decay-d.feedback);
        auto tap=[&](unsigned frames){return d.line[(d.cursor-frames)&4095U];};
        const float a=tap(859),b=tap(1279),c=tap(2617),e=tap(3943);
        // Four mutually coupled wall paths. The Householder reflection
        // preserves energy before damping and bounded feedback. Keep the
        // early returns separate so successive transients stay distinct.
        constexpr std::array<unsigned,4> length{1499,2081,2999,3911};
        float sum=0;
        for(unsigned i=0;i<4;++i){
            const float past=d.diffuse[i][(d.cursor-length[i])&4095U];
            d.damp[i]+=.49F*(past-d.damp[i]);
            sum+=d.damp[i];
        }
        const float drive=input*d.wet;
        d.line[d.cursor]=drive;
        for(unsigned i=0;i<4;++i)
            d.diffuse[i][d.cursor]=drive*.5F+d.feedback*(d.damp[i]-.5F*sum);
        d.cursor=(d.cursor+1)&4095U;
        const auto& f=d.damp;
        return {.49F*a+.11F*b+.23F*c+.32F*(f[0]+f[1]-f[2]+f[3]),
                .49F*b+.11F*a+.23F*e+.32F*(f[0]-f[1]+f[2]+f[3])};
    }
};
// One clock for the entire bank. World emitter time is seconds at 3600 rpm.
// A silent layer therefore resumes at the same crank angle as every other layer.
struct Powertrain {
    struct Layer {
        const Sound* sound;
        double turns;
        float rpm, gain;
        bool equal_power;
    };
    std::array<std::vector<Layer>, 4> banks;
    struct State { float rpm, load, boost, gain; };
    State from{}, to{};

    bool add(const Sound& sound, const MotorLayer& layer) {
        const auto index = layer.bank & ~MotorLayer::equal_power;
        const bool power = (layer.bank & MotorLayer::equal_power) != 0;
        if (index >= banks.size() || !std::isfinite(layer.gain) ||
            layer.gain < 0 || layer.gain > 1 || !layer.turns || sound.samples.empty()) return false;
        const double turns = layer.turns;
        const float rpm = static_cast<float>(turns * 2880000.0 / static_cast<double>(sound.samples.size()));
        auto& bank = banks[index];
        if (power && bank.empty()) return false;
        if (rpm < 100 || rpm > 30000 || (!bank.empty() && bank.back().rpm >= rpm)) return false;
        bank.push_back({&sound, turns, rpm, layer.gain, power});
        return true;
    }
    static float sample(const Layer& layer, double turns) {
        const auto& pcm = layer.sound->samples;
        const double cycles = turns / layer.turns;
        const double pos = (cycles - std::floor(cycles)) * static_cast<double>(pcm.size());
        const auto index = static_cast<std::size_t>(pos);
        const auto next = index + 1 == pcm.size() ? 0 : index + 1;
        return std::lerp(pcm[index], pcm[next], static_cast<float>(pos - static_cast<double>(index))) * layer.gain;
    }
    static float blend(const std::vector<Layer>& bank, double phase, float rpm) {
        if (bank.empty()) return 0;
        const auto hi = std::lower_bound(bank.begin(), bank.end(), rpm,
            [](const Layer& l, float r) { return l.rpm < r; });
        if (hi == bank.end()) return sample(bank.back(), phase);
        if (hi == bank.begin()) return sample(*hi, phase);
        const auto& lo = *(hi - 1);
        const float t = (rpm - lo.rpm) / (hi->rpm - lo.rpm);
        // Preserve the linear ratio. For unrelated recordings normalize
        // the sum of squared weights, leaving phase and endpoints intact.
        const float mix = std::lerp(sample(lo, phase), sample(*hi, phase), t);
        if (!hi->equal_power) return mix;
        return mix / std::sqrt(t*t + (1.F-t)*(1.F-t));
    }
    struct Path {
        float doppler = 1, cabin = 0, alpha = 1;
    };
    std::unique_ptr<MotorRoom> room;
    MotorTake take{};
    struct History {
        MotorTake::Cursor cursor{};
        const Sound* cue = nullptr;
        double position = 0;
        float level = 0, low = 0, left = 0, right = 0;
        bool initialized = false;
    };
    bool spatial = false;
    Path path{}, target{};
    History history{}, pending{};

    // Integrate exactly the same linear received-frequency ramp used by mix.
    // Actual shaft RPM, not apparent pitch, selects the pair of source layers.
    double advance(std::size_t frames) const {
        return static_cast<double>(frames) * (from.rpm * path.doppler + to.rpm * target.doppler)
               / (2.0 * 48000 * 3600);
    }
    History mix(std::span<float> stereo, double time, float left, float right, bool active) const {
        auto h = history;
        const auto n = stereo.size() / 2;
        if (!n) return h;
        const float center = active ? std::sqrt(.5F) : 0.F;
        left = std::lerp(left, center, target.cabin);
        right = std::lerp(right, center, target.cabin);
        if (!spatial || !h.initialized) {
            h.left = left;
            h.right = right;
        }
        if(room)room->scratch=room->current;
        double phase = time * 60;
        const double initial = from.rpm * path.doppler;
        const double slope = (to.rpm * target.doppler - initial) / static_cast<double>(n);
        for (std::size_t i = 0; i < n; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(n);
            const float r = std::lerp(from.rpm, to.rpm, t);
            const float load = std::lerp(from.load, to.load, t);
            const float boost = std::lerp(from.boost, to.boost, t);
            const float body = std::lerp(blend(banks[0], phase, r), blend(banks[1], phase, r), load);
            const float whine = boost > 0 ? boost * blend(banks[2], phase, r) : 0;
            float v = body + whine;
            if (take.blend > 0 || h.cursor.blend > 0)
                v = take.mix(h.cursor, v, t, std::lerp(path.doppler, target.doppler, t));
            // Optional dry induction survives a full sweep blend. Bank 2
            // still crossfades with the body for takes with baked-in boost.
            if (boost > 0 && !banks[3].empty()) v += boost * blend(banks[3], phase, r);
            v *= std::lerp(from.gain, to.gain, t);
            if (h.cue) {
                const auto& pcm = h.cue->samples;
                const auto at = static_cast<std::size_t>(h.position);
                const float next = at + 1 < pcm.size() ? pcm[at + 1] : 0.F;
                v += h.level * std::lerp(pcm[at], next, static_cast<float>(h.position - static_cast<double>(at)));
                h.position += std::lerp(path.doppler, target.doppler, t);
                if (h.position >= static_cast<double>(pcm.size())) h.cue = nullptr;
            }
            if (spatial) {
                h.low = std::lerp(h.low, v, std::lerp(path.alpha, target.alpha, t));
                v = h.low;
            }
            const auto wet=room?room->process(active?v:0.F):std::array<float,2>{};
            stereo[2*i] += std::lerp(h.left, left, t) * (v+wet[0]);
            stereo[2*i+1] += std::lerp(h.right, right, t) * (v+wet[1]);
            phase += (initial + (static_cast<double>(i) + .5) * slope) / 2880000.0;
        }
        h.left = left;
        h.right = right;
        h.cursor.blend = take.blend;
        if (!take.blend) h.cursor = {};
        h.initialized = true;
        return h;
    }
};
} // namespace vice::presentation::detail
