#pragma once

#include <vice/platform/event.hpp>
#include <vice/runtime/environment_debug.hpp>
#include <vice/runtime/render_resolution.hpp>
#include <vice/runtime/module_api.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

namespace vice::runtime {

// Values from the actual local, currently attached carrier. A provider must
// clear the sample upon detach/focus loss, invalid readback or stale tick.
// Gear and RPM are modeled drivetrain observations, not physical sensors.
struct DeveloperVehicleHudSample {
    std::optional<float> speed_mps;
    std::optional<float> throttle;
    std::optional<float> brake;
    std::optional<float> steering;
    std::optional<float> modeled_rpm;
    std::optional<int> modeled_gear;
    std::optional<float> requested_force_n;
    std::optional<float> realized_force_n;
};

// The module may supply only explicitly modeled RPM/gear/force, never
// claimed physical speed or readback. Actual carrier state is read by the host.
[[nodiscard]] inline bool valid_developer_vehicle_packet(const module::DeveloperVehicleTelemetry& p) noexcept {
    if(p.size!=sizeof(p)||(p.flags&~module::developer_vehicle_flags)!=0U)return false;
    bool actor=false,carrier=false,distinct=false;
    for(std::size_t i=0;i<16U;++i){actor=actor||p.actor.bytes[i]!=0;carrier=carrier||p.carrier.bytes[i]!=0;distinct=distinct||p.actor.bytes[i]!=p.carrier.bytes[i];}
    if(!actor||!carrier||!distinct)return false;
    if((p.flags&module::developer_vehicle_rpm)&&(!std::isfinite(p.modeled_rpm)||p.modeled_rpm<100.F||p.modeled_rpm>30000.F))return false;
    if((p.flags&module::developer_vehicle_gear)&&(p.modeled_gear< -1||p.modeled_gear>10))return false;
    if((p.flags&module::developer_vehicle_force)&&(!std::isfinite(p.requested_force_n)||std::abs(p.requested_force_n)>1e7F))return false;
    return true;
}

struct DeveloperHudSnapshot {
    std::string_view profile;
    platform::WindowMetrics presentation{};
    platform::WindowMetrics scene{};
    RenderResolution resolution=RenderResolution::native;
    std::optional<double> fps, frame_ms, p95_ms, update_ms, render_wall_ms, gpu_completed_ms;
    std::optional<std::uint64_t> device_allocated_bytes, process_resident_bytes;
    std::optional<DeveloperVehicleHudSample> vehicle;
    std::optional<RuntimeEnvironmentDebugSnapshot> environment;
    std::string_view status;
};

[[nodiscard]] inline std::string developer_hud_label(const DeveloperHudSnapshot& s,bool menu_open) {
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << std::fixed << std::setprecision(1);
    const auto value=[&](std::optional<double> x,double lower,double upper,std::string_view unit={}) {
        if(x && std::isfinite(*x) && *x>=lower && *x<=upper) text << *x << unit;
        else text << "n/a";
    };
    const auto dims=[&](const platform::WindowMetrics& m) {
        if(m.drawable_width && m.drawable_height) text << m.drawable_width << 'x' << m.drawable_height;
        else text << "n/a";
    };
    text << "VICE DEV  |  " << s.profile << "  |  F10 " << (menu_open?"close menu":"menu");
    text << "\nFPS ";value(s.fps,0,1e6);text<<"  Frame ";value(s.frame_ms,0,1e9,"ms");text<<"  P95 ";value(s.p95_ms,0,1e9,"ms");
    text << "\nScene ";dims(s.scene);text<<" ["<<render_resolution_name(s.resolution)<<"]  Output ";dims(s.presentation);
    text << "\nCPU update ";value(s.update_ms,0,1e9,"ms");text<<"  Render wall ";value(s.render_wall_ms,0,1e9,"ms");
    text << "\nGPU completed ";value(s.gpu_completed_ms,0,1e9,"ms");text<<"  Device ";
    if(s.device_allocated_bytes && *s.device_allocated_bytes) text << *s.device_allocated_bytes/1048576U << "MiB";
    else text<<"n/a";
    text<<"  Resident ";if(s.process_resident_bytes&&*s.process_resident_bytes)text<<*s.process_resident_bytes/1048576U<<"MiB";else text<<"n/a";
    if(s.vehicle) {
        const auto& v=*s.vehicle;
        text<<"\nDrive ";
        if(v.speed_mps&&std::isfinite(*v.speed_mps)&&std::abs(*v.speed_mps)<=2000.F)value(static_cast<double>(*v.speed_mps)*3.6,-7200,7200,"km/h");else text<<"n/a";
        text<<"  Gear(est) ";
        if(v.modeled_gear&&*v.modeled_gear>=-1&&*v.modeled_gear<=32){if(*v.modeled_gear==-1)text<<'R';else if(*v.modeled_gear==0)text<<'N';else text<<*v.modeled_gear;}else text<<"n/a";
        text<<"  RPM(est) ";value(v.modeled_rpm,0,1e5);
        text<<"\nApplied T ";value(v.throttle,-1,1);text<<" B ";value(v.brake,0,1);text<<" S ";value(v.steering,-1,1);
        if(v.requested_force_n||v.realized_force_n){text<<"\nForce requested ";value(v.requested_force_n,-1e9,1e9,"N");text<<"  wheel sum ";value(v.realized_force_n,-1e9,1e9,"N");}
    } else text<<"\nDriving telemetry n/a";
    if(s.environment) {
        const auto& e=*s.environment;
        text<<"\nEnv "<<e.utc_iso8601;
        if(e.paused) text<<" [PAUSED]";
        else if(e.cycle_24h_period_seconds>0.0) text<<" [24h/"<<e.cycle_24h_period_seconds<<"s]";
        else text<<" ["<<e.time_scale<<"x]";
        text<<"  Sun "<<e.sun_elevation_degrees<<"/"<<e.sun_azimuth_degrees<<(e.sun_override?"*":"");
        text<<"\nMoon ph "<<std::setprecision(2)<<e.moon_phase<<" il "<<e.moon_illumination
            <<" el "<<std::setprecision(1)<<e.moon_elevation_degrees
            <<"  Wx ";
        if(e.weather_override) text<<weather_preset_name(e.weather_preset)<<(e.weather_cycle?"(cyc)":"*");
        else if(e.weather_source==RuntimeWeatherSource::simulation)
            text<<"sim("<<weather_regime_name(e.weather_regime)<<") "<<std::setprecision(1)<<e.temperature_c<<"C RH"<<static_cast<int>(e.relative_humidity*100.0F+0.5F)<<"% "<<std::setprecision(0)<<e.pressure_hpa<<"hPa";
        else text<<weather_source_name(e.weather_source)<<"("<<weather_preset_name(e.weather_preset)<<")";
    }
    if(menu_open) {
        text << "\n-- Internal resolution (cap) --";
        text << "\nF7 720p   F8 1080p   F9 Native";
        if constexpr (runtime_environment_debug_compiled) {
            text << "\n-- Env scrubber (F10 menu) --";
            text << "\nF1 Pause  F2 Scale  F3/F4 -/+1h (Shift:15m)";
            text << "\nF5 Wx preset  F6 Wx cycle  Shift+M Moon  Shift+R Reset";
        }
    }
    if(!s.status.empty()) text<<"\n"<<s.status;
    return text.str();
}

// Explicit dev session by default. Preserve the existing env opt-in, and
// allow a developer to opt out with an explicit zero.
[[nodiscard]] inline bool developer_hud_enabled(bool development_session,const char* setting) noexcept {
    if(setting&&std::string_view{setting}=="0")return false;
    return development_session||(setting&&std::string_view{setting}=="1");
}

enum class DeveloperEnvHotkey : std::uint8_t {
    toggle_pause,
    cycle_time_scale,
    step_back,
    step_forward,
    step_back_fine,
    step_forward_fine,
    cycle_weather,
    toggle_weather_cycle,
    step_moon_phase,
    reset_env,
};

struct DeveloperHudAction {
    bool consumed=false;
    bool redraw=false;
    std::optional<RenderResolution> resolution=std::nullopt;
    std::optional<DeveloperEnvHotkey> env_hotkey=std::nullopt;
};

// Only developer function keys (F1..F9 plus Shift+M/Shift+R when menu open, F10 always) are owned
// here. A keydown passed to gameplay remains gameplay-owned until its keyup,
// even if the developer menu opens in between. No movement, camera, radio,
// gameplay keys or pad events are swallowed; repeated function keys never
// generate repeated requests.
class DeveloperHudState final {
public:
    explicit DeveloperHudState(bool enabled) noexcept:enabled_(enabled){}
    [[nodiscard]] bool enabled() const noexcept{return enabled_;}
    [[nodiscard]] bool menu_open() const noexcept{return menu_open_;}
    [[nodiscard]] DeveloperHudAction handle(const platform::Event& event,platform::WindowId game_window) noexcept {
        if(!enabled_)return {};
        if(const auto* focus=std::get_if<platform::WindowFocusChanged>(&event.payload);focus&&focus->window==game_window&&!focus->focused){keys_={};return {};}
        const auto* key=std::get_if<platform::KeyEvent>(&event.payload);
        if(!key||key->window!=game_window)return {};
        const auto index=key_index(key->key);
        if(!index)return {};
        auto& state=keys_[*index];
        if(!key->pressed){const bool own=state.down&&state.developer;state={};return {.consumed=own};}
        if(state.down)return {.consumed=state.developer};
        constexpr auto non_shift_modifiers=platform::modifier_mask(platform::Modifier::control)|platform::modifier_mask(platform::Modifier::alt)|platform::modifier_mask(platform::Modifier::super);
        constexpr auto shift_mask=platform::modifier_mask(platform::Modifier::shift);
        const bool shift_only=(key->modifiers&non_shift_modifiers)==0U;
        const bool no_mods=shift_only&&(key->modifiers&shift_mask)==0U;
        const bool is_step_key=(*index==2U||*index==3U); // F3 or F4
        const bool is_letter_key=(*index==10U||*index==11U); // Shift+M / Shift+R; avoids macOS F11/F12.
        const bool mods_ok=is_letter_key?(shift_only&&(key->modifiers&shift_mask)!=0U):(is_step_key?shift_only:no_mods);
        const bool is_menu_key=(*index==9U); // F10
        state.down=true;
        state.developer=mods_ok&&(is_menu_key||(menu_open_&&(runtime_environment_debug_compiled||(*index>=6U&&*index<=8U))));
        if(!state.developer||key->repeat)return {.consumed=state.developer};
        if(is_menu_key){menu_open_=!menu_open_;return {.consumed=true,.redraw=true};}
        if(*index>=6U&&*index<=8U){
            constexpr std::array choices{RenderResolution::p720,RenderResolution::p1080,RenderResolution::native};
            return {.consumed=true,.redraw=true,.resolution=choices[*index-6U]};
        }
        if constexpr (runtime_environment_debug_compiled) {
            const bool shifted=(key->modifiers&shift_mask)!=0U;
            switch(*index){
            case 0U: return {.consumed=true,.redraw=true,.env_hotkey=DeveloperEnvHotkey::toggle_pause};
            case 1U: return {.consumed=true,.redraw=true,.env_hotkey=DeveloperEnvHotkey::cycle_time_scale};
            case 2U: return {.consumed=true,.redraw=true,.env_hotkey=shifted?DeveloperEnvHotkey::step_back_fine:DeveloperEnvHotkey::step_back};
            case 3U: return {.consumed=true,.redraw=true,.env_hotkey=shifted?DeveloperEnvHotkey::step_forward_fine:DeveloperEnvHotkey::step_forward};
            case 4U: return {.consumed=true,.redraw=true,.env_hotkey=DeveloperEnvHotkey::cycle_weather};
            case 5U: return {.consumed=true,.redraw=true,.env_hotkey=DeveloperEnvHotkey::toggle_weather_cycle};
            case 10U: return {.consumed=true,.redraw=true,.env_hotkey=DeveloperEnvHotkey::step_moon_phase};
            case 11U: return {.consumed=true,.redraw=true,.env_hotkey=DeveloperEnvHotkey::reset_env};
            default: break;
            }
        }
        return {.consumed=true};
    }
private:
    struct KeyState{bool down=false,developer=false;};
    static constexpr std::optional<std::size_t> key_index(platform::Key key) noexcept {
        switch(key){
        case platform::Key::f1:return 0U;
        case platform::Key::f2:return 1U;
        case platform::Key::f3:return 2U;
        case platform::Key::f4:return 3U;
        case platform::Key::f5:return 4U;
        case platform::Key::f6:return 5U;
        case platform::Key::f7:return 6U;
        case platform::Key::f8:return 7U;
        case platform::Key::f9:return 8U;
        case platform::Key::f10:return 9U;
        case platform::Key::m:return 10U;
        case platform::Key::r:return 11U;
        default:return std::nullopt;
        }
    }
    bool enabled_=false,menu_open_=false;
    std::array<KeyState,12> keys_{};
};

} // namespace vice::runtime
