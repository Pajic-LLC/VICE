#include <vice/runtime/vehicle_registry.hpp>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
using namespace vice::runtime::module;
namespace vr=gameplay::vehicles;
#define CK(x) do{if(!(x))throw std::runtime_error(std::string(__func__)+":"+std::to_string(__LINE__)+" " #x);}while(false)
constexpr std::string_view digest="aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
EntityId id(unsigned n){EntityId x{};x.bytes[15]=static_cast<std::uint8_t>(n);return x;}
vr::Profile model(unsigned carrier,unsigned asset){
    vr::Profile p;p.asset.bytes[0]=static_cast<std::uint8_t>(asset);p.carrier=id(carrier);
    p.source_sha256=p.cooked_sha256=p.typed_receipt_sha256=digest;
    p.entry_anchor={0,0,0};p.seat_anchor={0,.2F,0};p.exit_anchor={1,.2F,0};p.cabin_eye={0,.8F,.2F};
    p.entry_reach=p.seat_reach=2.6F;p.entry_max_vehicle_speed=.8F;p.exit_speed=.8F;p.exit_drop=.5F;
    p.reviewed_carrier_forward_positive_z=true;p.player_rig_sha256=p.seat_pose_receipt_sha256=digest;
    p.seat_clip_name="Neutral seated";p.seat_clip_duration=.25;p.seat_clip=18;return p;
}
struct Host {
    HostApi api{};std::array<EntitySnapshot,7> entities{};std::array<VehicleSnapshot,3> cars{};
    CharacterAttachmentSnapshot attachment{};bool audio=true,lamps=true;
    Host(){
        api.context=this;
        for(unsigned i=0;i<entities.size();++i){auto& e=entities[i];e.id=id(i+1);e.flags=i==0?5U:i<=3?3U:1U;e.region=1;e.fidelity=2;e.motion=i>=1&&i<=3?Motion::dynamic_body:Motion::static_body;}
        entities[1].position[0]=2.;entities[2].position[0]=.8;entities[3].position[0]=1.6;
        api.read_entity=[](void* p,EntityId id_,EntitySnapshot* out)noexcept{
            auto& h=*static_cast<Host*>(p);for(const auto& e:h.entities)if(vr::same(id_,e.id)){*out=e;return Result::success;}return Result::not_found;};
        api.read_character_attachment=[](void* p,EntityId id_,CharacterAttachmentSnapshot* out)noexcept{auto&h=*static_cast<Host*>(p);if(!vr::same(id_,id(1)))return Result::no_character;*out=h.attachment;return Result::success;};
        api.read_vehicle=[](void* p,EntityId carrier,VehicleSnapshot* out)noexcept{auto&h=*static_cast<Host*>(p);for(unsigned j=0;j<3;++j)if(vr::same(carrier,id(j+2))){*out=h.cars[j];return Result::success;}return Result::no_vehicle;};
        api.read_audio=[](void* p,EntityId receiver,AudioSnapshot* out)noexcept{
            auto&h=*static_cast<Host*>(p);if(!h.audio||!vr::same(receiver,id(5)))return Result::not_found;*out={};return Result::success;};
        constexpr EntityId lamp_type{{0x1d,0xb2,0xef,0x12,0xee,0xbf,0x42,0xc9,0xb6,0xb5,0x23,0x5e,0x67,0x1b,0x6c,0xfb}};
        api.read_component_schema=[](void*,EntityId type,ComponentSchema* out)noexcept{
            constexpr EntityId expected{{0x1d,0xb2,0xef,0x12,0xee,0xbf,0x42,0xc9,0xb6,0xb5,0x23,0x5e,0x67,0x1b,0x6c,0xfb}};
            if(!vr::same(type,expected))return Result::not_found;
            *out={};out->type=type;out->field_count=3;
            std::memcpy(out->name,"Vehicle lamp state",sizeof("Vehicle lamp state"));
            const char* names[]={"headlamps","reverse_gear","service_brake"};
            for(unsigned i=0;i<3;++i){out->fields[i].id=i+1;out->fields[i].kind=ComponentKind::boolean;std::memcpy(out->fields[i].name,names[i],std::strlen(names[i])+1);}
            return Result::success;
        };
        api.read_component=[](void* p,EntityId owner,EntityId type,ComponentData* out)noexcept{
            auto& h=*static_cast<Host*>(p);if(!h.lamps||!vr::same(owner,id(3)))return Result::no_component;
            *out={};out->type=type;out->version=1;out->field_count=3;
            for(unsigned i=0;i<3;++i){out->fields[i].id=i+1;out->fields[i].kind=ComponentKind::boolean;out->fields[i].boolean=0;}
            return Result::success;
        };
        (void)lamp_type;
    }
};
void test_strict_roles(){
    vr::Registry r;auto a=model(2,1),b=model(3,2);
    CK(r.configure(std::array{a,b},{},std::array{id(1)}));
    a.third_person_orbit=gameplay::VehicleOrbitBounds{{-1,-.5F,-2},{1,.8F,2}};
    CK(r.configure(std::array{a,b},{},std::array{id(1)}));
    CK(r.profile(0)&&r.profile(0)->third_person_orbit.has_value());
    b.third_person_orbit=gameplay::VehicleOrbitBounds{{1,0,0},{0,1,1}};
    CK(!r.configure(std::array{a,b},{},std::array{id(1)})&&!r.configured());
    a=model(2,1);b=model(3,2);

    b.carrier=a.carrier;CK(!r.configure(std::array{a,b},{},std::array{id(1)})&&!r.configured());
    b=model(3,2);b.seat_reach=0;CK(!r.configure(std::array{a,b},{},{}));
    b=model(3,2);b.reviewed_carrier_forward_positive_z=false;CK(!r.configure(std::array{a,b},{},{}));
    b=model(3,2);b.asset=a.asset;b.cooked_sha256="bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";CK(!r.configure(std::array{a,b},{},{}));
    CK(!r.configure(std::array{a}, {},std::array{id(2)}));
    b=model(3,2);b.lamps=vr::LampMode::external_owner;b.lamp_count=1;b.lamp_entities[0]=id(2);b.lamp_receipt_sha256=digest;CK(!r.configure(std::array{a,b},{},{}));
    b.lamp_entities[0]=id(6);a.lamps=b.lamps;a.lamp_count=1;a.lamp_entities[0]=id(6);a.lamp_receipt_sha256=digest;CK(!r.configure(std::array{a,b},{},{}));
}
void test_profile_text_owned(){
    vr::Registry r;auto p=model(2,1);std::string label="Transient seated clip";p.seat_clip_name=label;
    CK(r.configure(std::array{p},{},{}));label.assign(label.size(),'x');
    CK(r.profile(0)&&r.profile(0)->seat_clip_name=="Transient seated clip");
}
void test_nearest_and_stale(){
    Host h;Context c(&h.api);vr::Registry r;CK(r.configure(std::array{model(2,1),model(3,2),model(4,3)},{},std::array{id(1)}));
    auto s=r.observe(c,id(1));CK(s.available&&!s.attached&&s.slot&&vr::same(s.carrier,id(3))&&r.revalidate(c,id(1),s));
    h.entities[2].region=2;CK(vr::same(r.observe(c,id(1)).carrier,id(4)));CK(!r.revalidate(c,id(1),s));
    h.entities[2].region=1;h.cars[1].forward_speed=2;CK(vr::same(r.observe(c,id(1)).carrier,id(4)));
    h.cars[1].forward_speed=0;h.entities[2].linear_velocity.z=2;CK(vr::same(r.observe(c,id(1)).carrier,id(4)));
    h.entities[2].linear_velocity.z=0;h.entities[2].motion=Motion::static_body;CK(vr::same(r.observe(c,id(1)).carrier,id(4)));
    h.entities[2].motion=Motion::dynamic_body;h.entities[3].position[0]=.8;CK(vr::same(r.observe(c,id(1)).carrier,id(3)));
    CK(!r.revalidate(c,id(7),s));h.entities[0].position[0]=20;CK(r.observe(c,id(1)).available&&!r.observe(c,id(1)).slot);
}
void test_exact_attachment(){
    Host h;Context c(&h.api);vr::Registry r;CK(r.configure(std::array{model(2,1),model(3,2)},{},std::array{id(1)}));
    h.attachment.attached=1;h.attachment.carrier=id(2);auto s=r.observe(c,id(1));CK(s.available&&s.attached&&vr::same(s.carrier,id(2))&&r.revalidate(c,id(1),s));
    h.attachment.carrier=id(3);CK(!r.revalidate(c,id(1),s));h.attachment.carrier=id(4);CK(!r.observe(c,id(1)).available);
    h.attachment.carrier=id(2);h.entities[1].fidelity=1;CK(!r.observe(c,id(1)).available);
    h.attachment.attached=0;CK(!r.observe(c,id(1)).available);
}
void test_receiver_and_lamps(){
    Host h;Context c(&h.api);vr::Registry r;auto a=model(2,1),b=model(3,2);
    a.radio=b.radio=vr::RadioMode::shared_listener_program;a.shared_receiver=b.shared_receiver=id(5);
    a.radio_receipt_sha256=b.radio_receipt_sha256=digest;
    b.lamps=vr::LampMode::selected_driver;b.lamp_count=2;b.lamp_entities[0]=id(6);b.lamp_entities[1]=id(7);b.lamp_receipt_sha256=digest;
    CK(r.configure(std::array{a,b},id(5),std::array{id(1),id(5)}));
    CK(!r.cabin_radio(c,id(1),id(2)));
    h.attachment.attached=1;h.attachment.carrier=id(2);
    CK(r.cabin_radio(c,id(1),id(2))&&!r.cabin_radio(c,id(1),id(3)));
    h.attachment.carrier=id(3);CK(r.cabin_radio(c,id(1),id(3))&&!r.cabin_radio(c,id(1),id(4)));
    CK(!r.lamps_ready(c,id(2),1)&&r.lamps_ready(c,id(3),1));
    h.entities[5].region=2;CK(!r.lamps_ready(c,id(3),1));h.entities[5].region=1;h.lamps=false;CK(!r.lamps_ready(c,id(3),1));
    h.audio=false;CK(!r.cabin_radio(c,id(1),id(3)));
    b.shared_receiver=id(7);CK(!r.configure(std::array{a,b},id(5),{}));
}
int main(){try{test_strict_roles();test_profile_text_owned();test_nearest_and_stale();test_exact_attachment();test_receiver_and_lamps();std::cout<<"5 shared vehicle registry groups PASS (synthetic actual SDK callbacks; no assets/physics)\n";}catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}}
