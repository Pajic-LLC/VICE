#pragma once
#include <memory>
#include <span>
#include <vice/presentation/assets.hpp>
namespace vice::presentation {
struct MotorLayer {
    // OR into bank on the higher RPM layer of a decorrelated pair.
    static constexpr std::uint32_t equal_power = 1U << 8;
    world::ResourceId sound;
    std::uint32_t turns, bank; // complete revolutions, 0 coast / 1 drive / 2 induction / 3 independent induction
    float gain;
};
struct AudioObservation {
    double duration = 0;
    float left_gain = 0, right_gain = 0, distance = 0;
    bool output_active = false;
    std::uint64_t delivered_frames = 0, underrun_frames = 0;
};
struct AudioProgramObservation {
    std::uint32_t cue_index = 0, cue_count = 0;
    std::uint64_t program_frame = 0, cue_frame = 0, cycle_frames = 0;
};
struct AnimationObservation {
    std::string clip_name;
    double duration = 0;
    std::size_t node_count = 0, part_count = 0, skin_count = 0, joint_count = 0,
                weighted_vertices = 0;
};
class System {
  public:
    System();
    ~System();
    System(const System &) = delete;
    System &operator=(const System &) = delete;
    bool reset(world::World &world, const std::filesystem::path &cooked_root,
               std::string *diagnostics = nullptr);
    bool advance(double seconds, std::string *diagnostics = nullptr);
    // World/animation time and audio-device time diverge during single-player
    // slow motion. Never undersupply or pitch-shift the output stream.
    bool advance_timed(double animation_seconds, double audio_seconds, std::string *diagnostics = nullptr);
    bool control_animation(world::PersistentId entity, std::uint32_t clip, float rate, bool playing,
                           bool looping, bool restart);
    bool control_animation_mix(world::PersistentId, std::uint32_t, std::uint32_t, float, float);
    bool control_audio(world::PersistentId entity, float gain, float pitch, bool playing,
                       bool restart);
    static constexpr std::size_t max_motor_layers = 24;
    bool bind_motor(world::PersistentId output, std::span<const MotorLayer> layers, float rpm);
    bool control_motor(world::PersistentId output, float rpm, float load, float boost, float gain);
    // Per-emitter wet send and feedback. Dry by default, 48 kHz.
    bool submit_stereo(std::span<const float> interleaved);
    bool motor_room(world::PersistentId output,float send,float decay);
    bool motor_path(world::PersistentId output, float radial_mps, float cabin, float cutoff_hz);
    bool motor_cue(world::PersistentId output, world::ResourceId sound, float gain);
    bool motor_take(world::PersistentId output, world::ResourceId sound, float seconds, float blend);
    static constexpr std::size_t max_audio_program_cues = 128;
    // Cues use existing cooked emitter sound assets. The output's persisted time
    // is the looping program phase; only the mixer clock, not gameplay time, advances it.
    bool bind_audio_program(world::PersistentId output, std::span<const world::PersistentId> cues,
                            std::uint64_t initial_phase_frames);
    // Opt-in centered cabin/UI output: no camera-distance, world-region or panning effects.
    // Only an explicitly bound program can be routed this way.
    bool set_audio_program_listener_relative(world::PersistentId output, bool enabled);
    [[nodiscard]] std::optional<AudioProgramObservation> audio_program(world::PersistentId output) const;

    [[nodiscard]] std::optional<Pose> node_pose(world::PersistentId, std::uint32_t, bool physical) const;
    // Explicit visual-only derived pose; existing base/physical readback is unchanged.
    [[nodiscard]] std::optional<Pose> visual_node_pose(world::PersistentId,std::uint32_t) const;
    [[nodiscard]] bool bound_to(const world::World&) const noexcept;
    bool set_visual_rotations(world::PersistentId,std::span<const world::LocalVisualRotationOffset>);
    [[nodiscard]] std::optional<AnimationObservation> animation(world::PersistentId entity) const;
    // Validate a reviewed authored animation against this actual loaded rig,
    // without sampling a physical overlay or changing playback/ownership.
    // Read authored model-space target pose without the live physical overlay.
    [[nodiscard]] bool sample_animation_intent(world::PersistentId,const world::AnimationPlayer&,std::vector<Pose>&) const;
    [[nodiscard]] bool can_sample_animation(world::PersistentId,const world::AnimationPlayer&) const;
    [[nodiscard]] std::optional<AudioObservation> audio(world::PersistentId entity) const;
    // Deterministic stereo mixer, no device required; does not advance World time.
    [[nodiscard]] std::vector<float> render_audio(std::size_t frames) const;
    bool start_audio();
    // Select a 12-period reserve for hosts rebasing at device start.
    bool start_audio(bool synchronized);
    void stop_audio();
    [[nodiscard]] bool enabled() const noexcept;

  private:
    std::vector<float> mix_audio(std::size_t frames, bool stage) const;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace vice::presentation
