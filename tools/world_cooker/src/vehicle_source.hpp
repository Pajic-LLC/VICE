#pragma once
#include <vice/world/vehicle.hpp>
#include <cctype>
#include <cstdint>
#include <istream>
#include <sstream>
#include <ostream>
#include <string>
namespace vice::tools::world_cooker {
// The optional brake fields follow the original sixteen fields.
// Reads one token only when it is the brake extension, preserving following records.
inline bool read_vehicle(std::istream& input,world::Vehicle& v) {
    if(!(input>>v.wheelbase>>v.track>>v.mount_height>>v.wheel_radius>>v.suspension_travel>>v.spring>>v.damping>>v.drive_force))
        return false;
    std::string brake;
    if(!(input>>brake))return false;
    const bool automatic=brake=="auto";
    if(automatic) {
        v.brake_force=world::default_brake_force;
    } else {
        std::istringstream number(brake);
        number.imbue(input.getloc());
        if(!(number>>v.brake_force))return false;
        char extra=0;
        if(number>>extra)return false;
    }
    if(!(input>>v.lateral_stiffness>>v.max_steer>>v.tire_friction>>v.throttle>>v.steering>>v.brake>>v.distance))
        return false;
    bool explicit_mode=false;
    while(input.peek()!=std::char_traits<char>::eof() &&
          std::isspace(static_cast<unsigned char>(input.peek())))input.get();
    const auto start=input.tellg();
    std::string token;
    if(input>>token) {
        if(token=="brakes") {
            auto& b=v.brakes;std::uint32_t mode=0;
            if(!(input>>mode>>b.front_bias>>b.deceleration_g>>b.front_torque_nm>>b.rear_torque_nm
                      >>b.abs>>b.distribute_by_load>>b.authored_bias_only>>b.locked_grip))return false;
            b.mode=static_cast<world::BrakeMode>(mode);
            explicit_mode=true;
        } else {
            if(start==std::istream::pos_type(-1))return false;
            input.clear();
            input.seekg(start);
            if(!input)return false;
        }
    } else if(input.eof() && !input.bad()) {
        input.clear(input.rdstate() & ~std::ios::failbit);
    }
    // Optional "mass <kg>" may follow the brake extension or the base fields.
    for(int pass=0;pass<2 && v.mass_kg==0;++pass) {
        while(input.peek()!=std::char_traits<char>::eof() &&
              std::isspace(static_cast<unsigned char>(input.peek())))input.get();
        const auto mass_start=input.tellg();
        std::string mass_token;
        if(input>>mass_token) {
            if(mass_token=="mass") {
                if(!(input>>v.mass_kg) || !(v.mass_kg>0))return false;
                break;
            }
            if(mass_start==std::istream::pos_type(-1))return false;
            input.clear();
            input.seekg(mass_start);
            if(!input)return false;
        } else if(input.eof() && !input.bad()) {
            input.clear(input.rdstate() & ~std::ios::failbit);
        }
        break;
    }
    if(automatic && !explicit_mode)v.brakes.mode=world::BrakeMode::mass_derived;
    return world::valid(v);
}
inline void write_vehicle(std::ostream& out,const world::Vehicle& v) {
    out<<v.wheelbase<<' '<<v.track<<' '<<v.mount_height<<' '<<v.wheel_radius<<' '<<v.suspension_travel<<' '<<v.spring<<' '<<v.damping<<' '<<v.drive_force
        <<' '<<v.brake_force<<' '<<v.lateral_stiffness<<' '<<v.max_steer<<' '<<v.tire_friction<<' '<<v.throttle<<' '<<v.steering<<' '<<v.brake<<' '<<v.distance;
    if(v.brakes!=world::VehicleBrakes{}) {
        const auto& b=v.brakes;
        out<<" brakes "<<static_cast<std::uint32_t>(b.mode)<<' '<<b.front_bias<<' '<<b.deceleration_g<<' '
           <<b.front_torque_nm<<' '<<b.rear_torque_nm<<' '<<b.abs<<' '<<b.distribute_by_load<<' '
           <<b.authored_bias_only<<' '<<b.locked_grip;
    }
    if(v.mass_kg>0)out<<" mass "<<v.mass_kg;
}
}
