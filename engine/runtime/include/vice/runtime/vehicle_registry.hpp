#pragma once
#include <vice/runtime/standard_gameplay_camera.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <iterator>
#include <optional>
#include <span>
#include <string_view>

// Explicit, game-owned vehicle instances. No assets, IDs, geometry, radio or
// lamp roles are inferred from a filename. This is a header-only SDK utility,
// not a new native module ABI. Source receipts are caller-verified provenance,
// not cryptographic authority to mutate an unrelated entity.
namespace vice::runtime::module::gameplay::vehicles {
inline constexpr std::size_t max_vehicles=16, max_lamp_entities=12;
enum class RadioMode : std::uint8_t { none, shared_listener_program };
enum class LampMode : std::uint8_t { none, external_owner, selected_driver };
struct AssetId { std::array<std::uint8_t,16> bytes{}; };
struct Profile {
    AssetId asset{};
    EntityId carrier{};
    std::string_view source_sha256{},cooked_sha256{},typed_receipt_sha256{};
    // Actual metric anchors in the authoritative physics carrier's +Z basis.
    Vector3 entry_anchor{},seat_anchor{},exit_anchor{},cabin_eye{};
    float entry_reach=0,seat_reach=0,entry_max_vehicle_speed=0,exit_speed=0,exit_drop=0;
    float seat_yaw_offset=0; bool reviewed_carrier_forward_positive_z=false;
    // A compatible playable-character seated pose is separately admitted.
    std::string_view player_rig_sha256{},seat_pose_receipt_sha256{},seat_clip_name{};
    std::uint32_t seat_clip=0; double seat_clip_duration=0;
    RadioMode radio=RadioMode::none;EntityId shared_receiver{};std::string_view radio_receipt_sha256{};
    LampMode lamps=LampMode::none;std::array<EntityId,max_lamp_entities> lamp_entities{};
    std::size_t lamp_count=0;std::string_view lamp_receipt_sha256{};
    // Optional measured visual AABB, in the same authoritative chassis basis.
    // No seat/actor anchor or vehicle-size estimate is substituted.
    std::optional<VehicleOrbitBounds> third_person_orbit{};
};
inline bool same(EntityId a,EntityId b) noexcept {return std::equal(std::begin(a.bytes),std::end(a.bytes),std::begin(b.bytes));}
inline bool present(EntityId a) noexcept {return std::any_of(std::begin(a.bytes),std::end(a.bytes),[](auto b){return b!=0;});}
inline bool before(EntityId a,EntityId b) noexcept {return std::lexicographical_compare(std::begin(a.bytes),std::end(a.bytes),std::begin(b.bytes),std::end(b.bytes));}
inline bool sha256(std::string_view s) noexcept {
    return s.size()==64&&std::all_of(s.begin(),s.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});
}
inline bool length_at_most(Vector3 v,float n) noexcept {
    return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z)&&std::hypot(v.x,v.y,v.z)<=n;
}
inline bool bound(float v,float low,float high) noexcept {return std::isfinite(v)&&v>=low&&v<=high;}
inline bool checked_profile(const Profile& p) noexcept {
    if(p.third_person_orbit&&!valid_vehicle_orbit_bounds(*p.third_person_orbit))return false;
    if(!present(p.carrier)||std::none_of(p.asset.bytes.begin(),p.asset.bytes.end(),[](auto b){return b!=0;})||
       !sha256(p.source_sha256)||!sha256(p.cooked_sha256)||!sha256(p.typed_receipt_sha256)||
       !p.reviewed_carrier_forward_positive_z||
       !length_at_most(p.entry_anchor,100)||!length_at_most(p.seat_anchor,100)||
       !length_at_most(p.exit_anchor,100)||!length_at_most(p.cabin_eye,100)||
       !bound(p.entry_reach,.01F,100)||!bound(p.seat_reach,.01F,100)||
       !bound(p.entry_max_vehicle_speed,0,100)||!bound(p.exit_speed,0,100)||!bound(p.exit_drop,0,5)||
       !bound(p.seat_yaw_offset,-pi,pi)||!sha256(p.player_rig_sha256)||!sha256(p.seat_pose_receipt_sha256)||
       p.seat_clip_name.empty()||p.seat_clip_name.size()>128||p.seat_clip>=256||
       !std::isfinite(p.seat_clip_duration)||p.seat_clip_duration<=0||p.seat_clip_duration>600)return false;
    if(p.radio==RadioMode::none){if(present(p.shared_receiver)||!p.radio_receipt_sha256.empty())return false;}
    else if(p.radio==RadioMode::shared_listener_program){if(!present(p.shared_receiver)||!sha256(p.radio_receipt_sha256))return false;}
    else return false;
    if(p.lamps==LampMode::none){if(p.lamp_count||!p.lamp_receipt_sha256.empty())return false;}
    else if(p.lamps==LampMode::external_owner||p.lamps==LampMode::selected_driver){
        if(!p.lamp_count||p.lamp_count>p.lamp_entities.size()||!sha256(p.lamp_receipt_sha256))return false;
    }else return false;
    for(std::size_t i=0;i<p.lamp_entities.size();++i){
        const auto id=p.lamp_entities[i];if(present(id)!=(i<p.lamp_count))return false;
        if(i<p.lamp_count&&(same(id,p.carrier)||same(id,p.shared_receiver)))return false;
        for(std::size_t j=0;j<i&&i<p.lamp_count;++j)if(same(id,p.lamp_entities[j]))return false;
    }
    return !same(p.carrier,p.shared_receiver);
}
struct Selection {
    bool available=false,attached=false;
    std::optional<std::size_t> slot{};
    EntityId carrier{},actor{};
    std::uint64_t region=0;
};
struct LiveVehicle { EntitySnapshot body{};VehicleSnapshot vehicle{}; };
inline bool live_entity(Context& c,EntityId id,std::uint32_t flags,EntitySnapshot& e) noexcept {
    return present(id)&&c.read_entity(id,e)==Result::success&&same(e.id,id)&&e.fidelity==2&&
        (e.flags&flags)==flags&&valid_pose_entity(e);
}
inline std::optional<LiveVehicle> live_vehicle(Context& c,EntityId carrier,std::uint64_t region) noexcept {
    LiveVehicle v;
    if(!live_entity(c,carrier,3U,v.body)||v.body.motion!=Motion::dynamic_body||v.body.region!=region||
       c.read_vehicle(carrier,v.vehicle)!=Result::success||v.vehicle.size<sizeof(VehicleSnapshot)||
       !std::isfinite(v.vehicle.forward_speed)||!std::isfinite(v.body.linear_velocity.x)||
       !std::isfinite(v.body.linear_velocity.y)||!std::isfinite(v.body.linear_velocity.z))return {};
    return v;
}
inline double anchor_distance(const EntitySnapshot& actor,const EntitySnapshot& car,Vector3 anchor) noexcept {
    const auto local=rotate_vector(car.rotation,anchor);
    return std::hypot(car.position[0]+local.x-actor.position[0],car.position[1]+local.y-actor.position[1],car.position[2]+local.z-actor.position[2]);
}
class Registry {
    // Configuration input may be generated transiently. Own the bounded
    // provenance strings rather than leave string_views into caller memory.
    struct ProfileText {
        std::array<char,64> source{},cooked{},typed{},rig{},seat{},radio{},lamp{};
        std::array<char,128> clip{};
    };
    std::array<ProfileText,max_vehicles> text_{};
    std::array<Profile,max_vehicles> profiles_{};
    template<std::size_t N> static std::string_view retain(std::array<char,N>& out,std::string_view in)noexcept{
        if(in.empty())return {};
        std::copy(in.begin(),in.end(),out.begin());return {out.data(),in.size()};
    }
    std::size_t count_=0;
    EntityId shared_receiver_{};
    [[nodiscard]] bool usable_slot(std::size_t i)const noexcept{return i<count_;}
    [[nodiscard]] bool aliases_protected(EntityId id,std::span<const EntityId> protected_ids)const noexcept {
        return present(id)&&std::any_of(protected_ids.begin(),protected_ids.end(),[&](EntityId x){return same(id,x);});
    }
    [[nodiscard]] bool attachment(Context& c,EntityId actor,CharacterAttachmentSnapshot& a,EntitySnapshot& body)const noexcept {
        if(!live_entity(c,actor,5U,body)||c.read_character_attachment(actor,a)!=Result::success||a.size<sizeof(a)||a.attached>1)return false;
        return bool(a.attached)==present(a.carrier);
    }
    [[nodiscard]] std::optional<double> entry_distance(Context& c,const EntitySnapshot& actor,const Profile& p)const noexcept {
        const auto car=live_vehicle(c,p.carrier,actor.region);if(!car)return {};
        const auto& v=car->body.linear_velocity;
        if(std::abs(car->vehicle.forward_speed)>p.entry_max_vehicle_speed||
           std::hypot(v.x,v.y,v.z)>p.entry_max_vehicle_speed)return {};
        const double entry=anchor_distance(actor,car->body,p.entry_anchor);
        const double seat=anchor_distance(actor,car->body,p.seat_anchor);
        if(!std::isfinite(entry)||!std::isfinite(seat)||entry>p.entry_reach||seat>p.seat_reach)return {};
        return entry;
    }
public:
    Registry()=default;
    Registry(const Registry&)=delete;Registry& operator=(const Registry&)=delete;
    Registry(Registry&&)=delete;Registry& operator=(Registry&&)=delete;
    void reset() noexcept {count_=0;shared_receiver_={};profiles_={};text_={};}
    [[nodiscard]] bool configured()const noexcept{return count_>0;}
    [[nodiscard]] std::span<const Profile> profiles()const noexcept{return {profiles_.data(),count_};}
    [[nodiscard]] const Profile* profile(std::size_t slot)const noexcept{return usable_slot(slot)?&profiles_[slot]:nullptr;}
    [[nodiscard]] const Profile* find(EntityId carrier)const noexcept {
        if(!present(carrier))return nullptr;
        for(const auto& p:profiles())if(same(p.carrier,carrier))return &p;
        return nullptr;
    }
    // protected_ids include camera, player, other actors, scene and commerce
    // entities and all actual radio outputs. Only the intentionally shared
    // receiver is allowed to be referenced (never owned as a vehicle/lamp).
    [[nodiscard]] bool configure(std::span<const Profile> input,EntityId shared_receiver,
                                 std::span<const EntityId> protected_ids) noexcept {
        for(const auto& own:profiles_)if(input.data()==&own){reset();return false;}
        reset();
        if(input.empty()||input.size()>max_vehicles)return false;
        for(std::size_t i=0;i<input.size();++i){
            const auto& p=input[i];
            if(!checked_profile(p)||aliases_protected(p.carrier,protected_ids)||same(p.carrier,shared_receiver))return false;
            if(p.radio==RadioMode::shared_listener_program&&(!present(shared_receiver)||!same(p.shared_receiver,shared_receiver)))return false;
            for(std::size_t l=0;l<p.lamp_count;++l)
                if(aliases_protected(p.lamp_entities[l],protected_ids)||same(p.lamp_entities[l],shared_receiver))return false;
            for(std::size_t j=0;j<i;++j){
                const auto& q=input[j];
                if(same(p.carrier,q.carrier))return false;
                // Identical assets may have many distinct instances, but not
                // silently conflicting source/cook identities in one stage.
                if(p.asset.bytes==q.asset.bytes&&(p.source_sha256!=q.source_sha256||p.cooked_sha256!=q.cooked_sha256))return false;
                for(std::size_t l=0;l<p.lamp_count;++l){
                    if(same(p.lamp_entities[l],q.carrier))return false;
                    for(std::size_t m=0;m<q.lamp_count;++m)if(same(p.lamp_entities[l],q.lamp_entities[m]))return false;
                }
                for(std::size_t m=0;m<q.lamp_count;++m)if(same(q.lamp_entities[m],p.carrier))return false;
            }
        }
        for(std::size_t i=0;i<input.size();++i){
            profiles_[i]=input[i];auto& p=profiles_[i];auto& t=text_[i];
            p.source_sha256=retain(t.source,p.source_sha256);p.cooked_sha256=retain(t.cooked,p.cooked_sha256);
            p.typed_receipt_sha256=retain(t.typed,p.typed_receipt_sha256);
            p.player_rig_sha256=retain(t.rig,p.player_rig_sha256);p.seat_pose_receipt_sha256=retain(t.seat,p.seat_pose_receipt_sha256);
            p.radio_receipt_sha256=retain(t.radio,p.radio_receipt_sha256);p.lamp_receipt_sha256=retain(t.lamp,p.lamp_receipt_sha256);
            p.seat_clip_name=retain(t.clip,p.seat_clip_name);
        }
        count_=input.size();shared_receiver_=shared_receiver;return true;
    }
    [[nodiscard]] Selection observe(Context& c,EntityId actor)const noexcept {
        if(!configured())return {};
        CharacterAttachmentSnapshot a{};EntitySnapshot body{};
        if(!attachment(c,actor,a,body))return {};
        if(a.attached){
            for(std::size_t i=0;i<count_;++i)if(same(profiles_[i].carrier,a.carrier)){
                if(!live_vehicle(c,a.carrier,body.region))return {};
                return {true,true,i,a.carrier,actor,body.region};
            }
            return {}; // NEVER control, camera-follow, or detach an unknown carrier
        }
        Selection out{true,false,std::nullopt,{},actor,body.region};
        double best=std::numeric_limits<double>::infinity();
        for(std::size_t i=0;i<count_;++i){
            const auto dist=entry_distance(c,body,profiles_[i]);if(!dist)continue;
            if(*dist<best||(*dist==best&&before(profiles_[i].carrier,out.carrier))){
                best=*dist;out.slot=i;out.carrier=profiles_[i].carrier;
            }
        }
        return out;
    }
    // Re-read before any attach/detach write. A changed nearest candidate,
    // vanished actor/vehicle, attachment race, or stale slot cancels the edge;
    // never redirect that same input to a new carrier.
    [[nodiscard]] bool revalidate(Context& c,EntityId actor,const Selection& prior)const noexcept {
        if(!prior.available||!prior.slot||!usable_slot(*prior.slot)||!same(prior.actor,actor)||!prior.region)return false;
        const auto next=observe(c,actor);
        return next.available&&same(next.actor,prior.actor)&&next.region==prior.region&&next.attached==prior.attached&&next.slot==prior.slot&&
            same(next.carrier,prior.carrier)&&same(profiles_[*prior.slot].carrier,prior.carrier);
    }
    [[nodiscard]] bool cabin_radio(Context& c,EntityId actor,EntityId actual_carrier)const noexcept {
        const auto* p=find(actual_carrier);if(!p||p->radio!=RadioMode::shared_listener_program||!same(p->shared_receiver,shared_receiver_))return false;
        CharacterAttachmentSnapshot seat{};EntitySnapshot body{};
        if(!attachment(c,actor,seat,body)||!seat.attached||!same(seat.carrier,actual_carrier)||!live_vehicle(c,actual_carrier,body.region))return false;
        AudioSnapshot a{};return c.read_audio(shared_receiver_,a)==Result::success&&a.size>=sizeof(a);
    }
    [[nodiscard]] bool lamps_ready(Context& c,EntityId actual_carrier,std::uint64_t region)const noexcept {
        const auto* p=find(actual_carrier);if(!p||p->lamps==LampMode::none||!live_vehicle(c,actual_carrier,region))return false;
        bool head=false,reverse=false,brake=false;
        if(c.read_vehicle_lamp_mode(actual_carrier,head,reverse,brake)!=Result::success)return false;
        for(std::size_t i=0;i<p->lamp_count;++i){EntitySnapshot e{};if(!live_entity(c,p->lamp_entities[i],1U,e)||e.region!=region)return false;}
        return true;
    }
};
} // namespace vice::runtime::module::gameplay::vehicles
