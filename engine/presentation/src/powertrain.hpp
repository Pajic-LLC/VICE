#pragma once
#include <vice/presentation/system.hpp>
#include <algorithm>
#include <array>
#include <cmath>

namespace vice::presentation::detail {
// One clock for the entire bank. World emitter time is seconds at 3600 rpm.
// A silent layer therefore resumes at the same crank angle as every other layer.
struct Powertrain {
    struct Layer {
        const Sound* sound;
        double turns;
        float rpm, gain;
    };
    std::array<std::vector<Layer>, 3> banks;
    struct State { float rpm, load, boost, gain; };
    State from{}, to{};

    bool add(const Sound& sound, const MotorLayer& layer) {
        if (layer.bank >= banks.size() || !std::isfinite(layer.gain) ||
            layer.gain < 0 || layer.gain > 1 || !layer.turns || sound.samples.empty()) return false;
        const double turns = layer.turns;
        const float rpm = static_cast<float>(turns * 2880000.0 / static_cast<double>(sound.samples.size()));
        auto& bank = banks[layer.bank];
        if (rpm < 100 || rpm > 30000 || (!bank.empty() && bank.back().rpm >= rpm)) return false;
        bank.push_back({&sound, turns, rpm, layer.gain});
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
        // Linear fade for crank-aligned harmonics. Avoid doubling coherent tones.
        return std::lerp(sample(lo, phase), sample(*hi, phase), t);
    }
    double advance(std::size_t frames) const {
        return static_cast<double>(frames) * (from.rpm + to.rpm) / (2.0 * 48000 * 3600);
    }
    void mix(std::span<float> stereo, double time, float left, float right) const {
        const auto n = stereo.size() / 2;
        if (!n) return;
        double phase = time * 60;
        const double slope = (to.rpm - from.rpm) / static_cast<double>(n);
        for (std::size_t i = 0; i < n; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(n);
            const double rpm = from.rpm + slope * static_cast<double>(i);
            const float r = static_cast<float>(rpm);
            const float load = std::lerp(from.load, to.load, t);
            const float boost = std::lerp(from.boost, to.boost, t);
            const float body = std::lerp(blend(banks[0], phase, r), blend(banks[1], phase, r), load);
            const float whine = boost > 0 ? boost * blend(banks[2], phase, r) : 0;
            const float v = (body + whine) * std::lerp(from.gain, to.gain, t);
            stereo[2*i] += left * v;
            stereo[2*i+1] += right * v;
            phase += (rpm + 0.5 * slope) / 2880000.0;
        }
    }
};
} // namespace vice::presentation::detail
