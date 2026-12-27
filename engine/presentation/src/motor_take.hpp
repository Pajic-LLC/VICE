#pragma once
#include <vice/presentation/system.hpp>
#include <algorithm>
#include <cmath>

namespace vice::presentation::detail {
// The caller maps RPM to a frame in a recorded sweep. Let short passages play
// freely, realigning only when shaft acceleration and the take diverge.
struct MotorTake {
    const Sound* sound = nullptr;
    double frame = 0;
    float blend = 0;
    static constexpr unsigned overlap = 672;
    struct Head {
        const Sound* source = nullptr;
        double pos = 0;
        float read(float step) {
            const auto& pcm = source->samples;
            const auto i = static_cast<std::size_t>(pos);
            if (i + 1 >= pcm.size()) return 0;
            const float v = std::lerp(pcm[i], pcm[i+1], static_cast<float>(pos - static_cast<double>(i)));
            pos += step;
            return v;
        }
    };
    struct Cursor {
        Head current{}, fading{};
        float blend = 0;
        unsigned remaining = 0;
    };

    // Pick a nearby, correlated waveform for the new head. Decimate the
    // comparison only. A 100 ms source guard covers search and overlap even
    // at the maximum path Doppler factor. No scratch allocation on playback.
    double align(const Head& old) const {
        const auto& a = old.source->samples;
        const auto& b = sound->samples;
        const auto at = static_cast<std::size_t>(old.pos);
        if (at + overlap >= a.size()) return frame;
        const auto center = static_cast<std::size_t>(frame);
        double best = frame;
        float score = 0;
        for (auto j = center - 480; j <= center + 480; j += 3) {
            float xy = 0, energy = 1.e-9F;
            for (unsigned k = 0; k < overlap; k += 6) {
                xy += a[at+k] * b[j+k];
                energy += b[j+k] * b[j+k];
            }
            // The outgoing energy is constant for all candidates.
            if (xy > 0 && xy * xy > score * energy) {
                score = xy * xy / energy;
                best = static_cast<double>(j);
            }
        }
        return best;
    }
    float mix(Cursor& c, float bank, float t, float step) const {
        if (!c.current.source) c.current = {sound, frame};
        if (!c.remaining && (c.current.source != sound || std::abs(c.current.pos - frame) > 2880)) {
            c.fading = c.current;
            c.current = {sound, align(c.fading)};
            c.remaining = overlap;
        }
        float v = c.current.read(step);
        if (c.remaining) {
            const float u = static_cast<float>(c.remaining--) / overlap;
            v = std::lerp(v, c.fading.read(step), u*u*(3-2*u));
        }
        return std::lerp(bank, v, std::lerp(c.blend, blend, t));
    }
};
} // namespace vice::presentation::detail
