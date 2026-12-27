#include <vice/runtime/ambient_lighting.hpp>
#include <vice/runtime/module_api.hpp>
#include <cstdlib>
#include <cstdio>
namespace s=vice::runtime::module;
static void require(bool ok, int line) { if(!ok) { std::fprintf(stderr, "Lamp driver check failed on line %d\n",line); std::exit(1); } }
#define CHECK(expression) require((expression), __LINE__)
using s::Result;using s::EntityId;
struct Mock {
 bool heads[2]={},rev[2]={},brake[2]={};
 bool absent=false; bool fail=false; unsigned reads=0,writes=0;
 Result read_vehicle_lamp_mode(EntityId id,bool& h,bool& r,bool& b) {
   ++reads;if(absent)return Result::no_component;auto n=id.bytes[15]; h=heads[n];r=rev[n];b=brake[n];return Result::success;
 }
 Result set_vehicle_lamp_mode(EntityId id,bool h,bool r,bool b) {
   if(fail)return Result::blocked;
   ++writes;auto n=id.bytes[15];heads[n]=h;rev[n]=r;brake[n]=b;return Result::success;
 }
};
struct FixtureHost {
    s::RenderMeshPose pose;
    s::LightControl light;
    bool blocked = false;
    int updates = 0;
    Result set_render_mesh_pose(EntityId, const s::RenderMeshPose& p) {
        pose = p;
        return blocked ? Result::blocked : Result::success;
    }
    Result control_light(EntityId, const s::LightControl& l) {
        light = l;
        ++updates;
        return Result::success;
    }
};
void test_ambient() {
    FixtureHost host;
    s::AmbientLighting circuit;
    s::EntitySnapshot car;
    car.position[0] = 1.e9;
    car.rotation[1] = car.rotation[3] = std::sqrt(.5F);
    s::AmbientFixture fixture{{}, {.25F,.5F,1}, {.7F,.8F,1}, 2};
    CHECK(circuit.apply(host,car,fixture)==Result::no_component);
    car.flags = 1;
    circuit.step(1,.5F,.125F);
    CHECK(circuit.apply(host,car,fixture)==Result::success);
    CHECK(host.light.intensity==.5F && host.light.enabled && host.light.color.x==.7F);
    CHECK(std::abs(host.pose.position[0]-1.e9-1)<.00001);
    CHECK(std::abs(host.pose.position[2]+.25)<.00001 && host.pose.position[1]==.5);
    CHECK(host.light.rotation[1]==car.rotation[1]);
    car.position[0] += 3;
    circuit.step(-1,.5F,1);
    CHECK(circuit.apply(host,car,fixture)==Result::success && !host.light.enabled);
    CHECK(std::abs(host.pose.position[0]-1.e9-4)<.00001);
    host.blocked = true;
    CHECK(circuit.apply(host,car,fixture)==Result::blocked && host.updates==2);
    fixture.intensity = -1;
    CHECK(circuit.apply(host,car,fixture)==Result::invalid_argument);
}
int main(){
 test_ambient();
 Mock m;s::VehicleLampDriver driver;EntityId a{},b{};b.bytes[15]=1;
 CHECK(driver.apply(m,a,false,std::nullopt,false)==Result::success&&m.writes==0);
 CHECK(driver.apply(m,a,true,std::nullopt,false)==Result::success&&m.heads[0]);
 CHECK(driver.apply(m,a,false,true,true)==Result::success&&m.rev[0]&&m.brake[0]);
 unsigned reads=m.reads; for(int i=0;i<80;++i)CHECK(driver.apply(m,a,false,std::nullopt,true)==Result::success);
 CHECK(m.reads==reads); driver.release(m,a);CHECK(m.heads[0]&&!m.rev[0]&&!m.brake[0]);
 m.absent=true;auto writes=m.writes;CHECK(driver.apply(m,b,true,true,true)==Result::no_component);reads=m.reads;
 CHECK(driver.apply(m,b,true,true,true)==Result::unavailable&&m.reads==reads&&m.writes==writes);
 driver.forget();m.absent=false;m.fail=true;CHECK(driver.apply(m,b,true,true,true)==Result::blocked&&!m.heads[1]);
 m.fail=false;CHECK(driver.apply(m,b,true,true,false)==Result::success&&m.heads[1]&&m.rev[1]);
 CHECK(m.heads[0]&&!m.rev[0]&&!m.brake[0]);driver.release(m,b);CHECK(m.heads[1]&&!m.rev[1]&&!m.brake[1]);
 puts("PASS: two carriers, initial read, cached steady state, absent row, neutral, toggle and failed publication retry.");
}
