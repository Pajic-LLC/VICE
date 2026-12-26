#pragma once
#include <vice/runtime/radio/keyboard_wheel.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <utility>

namespace vice::runtime::radio_ui {
// Exact original eight-slot clockface selection. Receiver supplies only
// available(slot); -1 is Off, -2 a reserved blank (never a tune request).
enum class Owner { none, keyboard, pad };
class Selection {
    Owner owner_=Owner::none;
    int hover_=-1, sector_=-1;
    bool blank_=false,direct_off_=false;
public:
    static constexpr int off=-1, blank=-2;
    [[nodiscard]] Owner owner() const noexcept{return owner_;}
    [[nodiscard]] bool active() const noexcept{return owner_!=Owner::none;}
    [[nodiscard]] int preview() const noexcept{return blank_?blank:hover_;}
    // The highlighted clockface wedge is retained even when empty; cycle
    // starts from the last valid choice (not the blank sector).
    [[nodiscard]] int aimed_slot() const noexcept{return sector_>=0?sector_:(preview()>=0?preview():off);}
    [[nodiscard]] int last_valid() const noexcept{return hover_>=0&&hover_<8?hover_:off;}
    template<class Receiver> bool begin(Owner input,int tuned,const Receiver& receiver) noexcept {
        if(active()||input==Owner::none)return false;
        owner_=input;sector_=-1;hover_=tuned;direct_off_=false;
        blank_=tuned!=off&&(tuned<0||tuned>=8||!receiver.available(tuned));
        return true;
    }
    void cancel() noexcept {owner_=Owner::none;sector_=-1;blank_=false;hover_=off;direct_off_=false;}
    template<class Receiver> std::optional<int> finish(Owner input,const Receiver& receiver) noexcept {
        if(!active()||owner_!=input)return std::nullopt;
        const auto out=!direct_off_&&!blank_&&(hover_==off||(hover_>=0&&hover_<8&&receiver.available(hover_)))?
            std::optional<int>{hover_}:std::nullopt;
        cancel();return out;
    }
    void choose_off() noexcept {if(active()&&!direct_off_){hover_=off;sector_=-1;blank_=false;}}
    // Immediate direct X: one receiver Off command; keep owning the visible
    // gesture, freeze Off preview, then release with no second tune.
    [[nodiscard]] bool press_off_now(Owner input) noexcept {
        if(!active()||input!=owner_||direct_off_)return false;
        choose_off();direct_off_=true;return true;
    }
    [[nodiscard]] bool direct_off() const noexcept{return direct_off_;}
    template<class Receiver> void cycle(const Receiver& receiver,int delta) noexcept {
        if(!active()||direct_off_||(delta!=1&&delta!=-1))return;
        for(int i=1;i<=8;++i){
            const int slot=((hover_<0||hover_>=8?(delta>0?-1:0):hover_)+delta*i+16)%8;
            if(receiver.available(slot)){hover_=slot;sector_=slot;blank_=false;return;}
        }
    }
    template<class Receiver> void aim(float x,float y,const Receiver& receiver,float dead=.48F) noexcept {
        if(!active()||direct_off_||!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(dead)||dead<0||std::hypot(x,y)<dead)return;
        constexpr float pi=3.14159265F,step=pi/4;
        const float angle=std::atan2(x,y);
        if(sector_>=0&&std::abs(std::remainder(angle-step*sector_,2*pi))<step*.59F)return;
        sector_=(static_cast<int>(std::floor(angle/step+.5F))+8)%8;
        blank_=!receiver.available(sector_);
        if(!blank_)hover_=sector_;
    }
};

// Single semantic selector for an admitted car or other radio-eligible
// player context. Call keyboard() then gamepad() once per authoritative game
// update, even when the latter is unavailable (empty snapshot). A mode
// change/focus loss cancels both through cancel(); device loss alone does not
// cancel a keyboard-owned wheel. These helpers do not poll devices, tune
// emitters, change physics, grant radio eligibility, or own station data.
class Selector {
    Selection selection_;
    std::uint64_t last_sequence_=0;
    bool seen_=false,pad_ready_=false,require_neutral_=false,keyboard_owned_tick_=false,owns_tick_=false;
    static bool valid(const module::GamepadSnapshot& p) noexcept {
        constexpr std::uint32_t mask=(1U<<14U)-1U;
        auto stick=[](float a){return std::isfinite(a)&&a>=-1.F&&a<=1.F;};
        auto trigger=[](float a){return std::isfinite(a)&&a>=0.F&&a<=1.F;};
        return p.size>=sizeof(p)&&p.sequence!=0&&p.connected==1&&p.focused==1&&p.armed==1&&
            p.reserved==0&&((p.buttons|p.pressed|p.released)&~mask)==0&&
            stick(p.left_x)&&stick(p.left_y)&&stick(p.right_x)&&stick(p.right_y)&&
            trigger(p.left_trigger)&&trigger(p.right_trigger);
    }
    void observe_sequence(std::uint64_t sequence) noexcept {
        if(sequence&&(!seen_||sequence>last_sequence_)){last_sequence_=sequence;seen_=true;}
    }
    void cancel_pad(bool require_neutral=true) noexcept {
        if(owner()==Owner::pad){selection_.cancel();owns_tick_=true;}
        pad_ready_=false;require_neutral_=require_neutral_||require_neutral;
    }
public:
    [[nodiscard]] bool active() const noexcept{return selection_.active();}
    [[nodiscard]] Owner owner() const noexcept{return selection_.owner();}
    [[nodiscard]] int preview() const noexcept{return selection_.preview();}
    [[nodiscard]] int aimed_slot() const noexcept{return selection_.aimed_slot();}
    [[nodiscard]] bool owns_input() const noexcept{return active()||owns_tick_;}
    void cancel() noexcept{
        owns_tick_=owns_tick_||active();selection_.cancel();pad_ready_=false;require_neutral_=true;
        keyboard_owned_tick_=false;
    }
    template<class Receiver> std::optional<int> keyboard(const KeyboardWheelIntent& intent,bool eligible,int tuned,
                                                         const Receiver& receiver) noexcept {
        // This is the first call for the update; preserve exclusive ownership
        // through a release/cancel tick even though active() becomes false.
        owns_tick_=active()||intent.owns_input;keyboard_owned_tick_=(owner()==Owner::keyboard)||intent.owns_input;
        if(!eligible){cancel();return std::nullopt;}
        if(intent.cancel||intent.count>intent.commands.size()||(intent.open&&intent.commit)){
            if(owner()==Owner::keyboard){selection_.cancel();owns_tick_=true;}
            return std::nullopt;
        }
        if(intent.open&&owner()!=Owner::pad){selection_.begin(Owner::keyboard,tuned,receiver);keyboard_owned_tick_=owns_tick_=true;}
        if(owner()!=Owner::keyboard)return std::nullopt;
        bool immediate_off=false;
        for(std::size_t i=0;i<intent.count;++i){
            const auto& c=intent.commands[i];
            switch(c.action){
                case KeyboardWheelAction::aim: selection_.aim(c.x,c.y,receiver);break;
                case KeyboardWheelAction::cycle: selection_.cycle(receiver,c.cycle);break;
                case KeyboardWheelAction::off: selection_.choose_off();break;
                case KeyboardWheelAction::off_now: immediate_off=selection_.press_off_now(Owner::keyboard)||immediate_off;break;
                default:selection_.cancel();return std::nullopt;
            }
        }
        if(intent.commit){owns_tick_=true;const auto released=selection_.finish(Owner::keyboard,receiver);return immediate_off?std::optional<int>{Selection::off}:released;}
        return immediate_off?std::optional<int>{Selection::off}:std::nullopt;
    }
    template<class Receiver> std::optional<int> gamepad(const module::GamepadSnapshot& p,bool eligible,int tuned,
                                                        const Receiver& receiver) noexcept {
        using B=module::GamepadButton;
        constexpr auto hold_bit=module::gamepad_mask(B::dpad_left);
        constexpr auto off_bit=module::gamepad_mask(B::face_west);
        constexpr auto cancel_bit=module::gamepad_mask(B::face_east);
        // Consume the keyboard claim for exactly this update, including a
        // keyboard commit/cancel. A new pad press cannot steal the same tick.
        const bool keyboard_owned=std::exchange(keyboard_owned_tick_,false);
        if(!eligible){cancel();if(p.size>=sizeof(p))observe_sequence(p.sequence);return std::nullopt;}
        if(!valid(p)){
            cancel_pad();
            // Retain an observed transport sequence if present; an invalid
            // snapshot never supplies a release or a neutral re-arm.
            if(p.size>=sizeof(p))observe_sequence(p.sequence);
            return std::nullopt;
        }
        if(seen_&&p.sequence==last_sequence_){
            if(p.sequence==std::numeric_limits<std::uint64_t>::max())cancel_pad();
            return std::nullopt; // do not replay edge bits
        }
        if(seen_&&(p.sequence<last_sequence_||p.sequence-last_sequence_!=1)){
            cancel_pad();observe_sequence(p.sequence);return std::nullopt;
        }
        observe_sequence(p.sequence);
        const bool hold=(p.buttons&hold_bit)!=0,press=(p.pressed&hold_bit)!=0,release=(p.released&hold_bit)!=0;
        // Whole press/release between accepted updates or release/repress in
        // one update is ambiguous. Never infer a completed visible selection.
        if((press&&release)||(hold&&release)||(!hold&&press)){cancel_pad();return std::nullopt;}
        if(!hold&&owner()!=Owner::pad){
            const bool neutral=p.buttons==0&&p.pressed==0&&p.released==0&&
                std::hypot(p.left_x,p.left_y)<=.15F&&std::hypot(p.right_x,p.right_y)<=.15F&&
                p.left_trigger<=.045F&&p.right_trigger<=.045F;
            if(!require_neutral_||neutral){pad_ready_=true;require_neutral_=false;}
            return std::nullopt;
        }
        if(hold&&press&&pad_ready_&&!keyboard_owned&&owner()==Owner::none)
            (void)selection_.begin(Owner::pad,tuned,receiver);
        if(hold)pad_ready_=false;
        if(owner()!=Owner::pad)return std::nullopt;
        owns_tick_=true;
        if(((p.buttons|p.pressed)&cancel_bit)!=0){cancel_pad(false);return std::nullopt;}
        if(!hold){
            if(!release){cancel_pad();return std::nullopt;}
            const bool direct=selection_.direct_off();
            // An X press first reported with menu release is ambiguous: no
            // accepted held-menu interval authorized this new command.
            if(!direct&&(p.pressed&off_bit)!=0){cancel_pad();return std::nullopt;}
            pad_ready_=!direct||(p.buttons&off_bit)==0;require_neutral_=direct&&(p.buttons&off_bit)!=0;
            return selection_.finish(Owner::pad,receiver);
        }
        // Fresh X edge only; a preheld X is never retroactive Off.
        if((p.pressed&off_bit)!=0&&selection_.press_off_now(Owner::pad))
            return Selection::off;
        selection_.aim(p.right_x,p.right_y,receiver);
        return std::nullopt;
    }
};
} // namespace vice::runtime::radio_ui
