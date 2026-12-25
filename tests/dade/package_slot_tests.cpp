#include <vice/runtime/package_metadata.hpp>
#ifdef VICE_TEST_NATIVE_PACKAGE_HOST
#include <vice/platform/process.hpp>
#endif
#include <vice/world/persistent_id.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {
using Bytes = std::vector<std::uint8_t>;
namespace fs = std::filesystem;
void require(const bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}
void put32(Bytes& v, std::size_t o, std::uint32_t x) {
    for (unsigned i = 0; i < 4; ++i) v[o+i] = static_cast<std::uint8_t>(x >> (i*8U));
}
void put64(Bytes& v, std::size_t o, std::uint64_t x) {
    put32(v,o,static_cast<std::uint32_t>(x)); put32(v,o+4,static_cast<std::uint32_t>(x>>32U));
}
void name(Bytes& v, std::size_t o, std::string_view text) {
    std::copy(text.begin(),text.end(),v.begin()+static_cast<std::ptrdiff_t>(o));
}
void write(const fs::path& p,const Bytes& b) {
    std::ofstream f(p,std::ios::binary|std::ios::trunc);
    f.write(reinterpret_cast<const char*>(b.data()),static_cast<std::streamsize>(b.size()));
    require(static_cast<bool>(f),"write test player");
}
Bytes bytes(const fs::path& p) {
    std::ifstream f(p,std::ios::binary);
    Bytes b;
    for (char x; f.get(x);) b.push_back(static_cast<std::uint8_t>(x));
    return b;
}
constexpr std::size_t segment=32, section=104, signature=184, slot=256, size=320, sigdata=640;
Bytes host() {
    Bytes b(704);
    put32(b,0,0xfeedfacfU); put32(b,4,0x0100000cU); put32(b,12,2);
    put32(b,16,2); put32(b,20,168);
    put32(b,segment,0x19);put32(b,segment+4,152); name(b,segment+8,"__DATA");
    put64(b,segment+40,slot);put64(b,segment+48,size);put32(b,segment+64,1);
    name(b,section,"__vicepkg");name(b,section+16,"__DATA");
    put64(b,section+40,size);put32(b,section+48,slot);
    put32(b,signature,0x1d);put32(b,signature+4,16);put32(b,signature+8,sigdata);put32(b,signature+12,64);
    std::fill_n(b.begin()+slot,size,static_cast<std::uint8_t>('V'));
    std::fill(b.begin()+sigdata,b.end(),0xE7U); // opaque synthetic signature witness
    return b;
}
}
int main() {
    using namespace vice::runtime;
    const auto root=fs::temp_directory_path()/("vice-package-slot-"+vice::world::PersistentId::random().to_string());
    fs::create_directory(root);
    struct Cleanup { fs::path p; ~Cleanup(){std::error_code ec;fs::remove_all(p,ec);} } cleanup{root};
    const auto path=root/"staged-player";
    auto original=host();
    write(path,original);
    require(!load_staged_package_metadata(path),"linked placeholder must not allow staged launch");
    PackageStampPlacement placement{};
    std::string diagnostic;
    require(stamp_staged_package_metadata(path,true,"com.pajic.vice",&diagnostic,&placement),"stamp valid Mach-O in place");
    require(placement==PackageStampPlacement::mach_o_section,"layout requests platform signing");
    const auto protected_bytes=bytes(path);
    require(protected_bytes.size()==original.size()&&std::equal(original.begin(),original.begin()+slot,protected_bytes.begin())&&
        std::equal(original.begin()+slot+size,original.end(),protected_bytes.begin()+slot+size),
        "metadata write leaves every byte outside the linked slot unchanged, including signature");
    const auto protected_metadata=load_staged_package_metadata(path);
    require(protected_metadata&&protected_metadata.dade_required&&protected_metadata.dade_asset_id=="com.pajic.vice","exact original v1 ownership parser accepts internal section");
    require(!stamp_staged_package_metadata(path,false,{},&diagnostic)&&bytes(path)==protected_bytes,"already-filled Mach-O cannot be restamped");
    auto tampered=protected_bytes;tampered[slot+20]^=1U;write(path,tampered);
    require(!load_staged_package_metadata(path),"existing integrity check rejects internal tamper");
    auto duplicate=protected_bytes;duplicate.insert(duplicate.end(),protected_bytes.begin()+slot,protected_bytes.begin()+slot+size);write(path,duplicate);
    require(!load_staged_package_metadata(path),"existing uniqueness check rejects duplicate trailers");
    auto rejects=[&](Bytes bad,const char* test) {
        write(path,bad);
        require(!stamp_staged_package_metadata(path,true,"com.pajic.vice",&diagnostic)&&bytes(path)==bad,test);
    };
    auto bad=original;bad[section]='X';rejects(bad,"missing linked slot refused rather than appended");
    bad=original;put32(bad,section+48,sigdata);rejects(bad,"signature-overlap/out-of-range offset refused");
    bad=original;put32(bad,signature+8,slot+100);rejects(bad,"valid-size but overlapping signature refused");
    bad=original;put32(bad,section+48,100);rejects(bad,"header-overlapping slot refused");
    bad=original;put64(bad,section+40,319);rejects(bad,"malformed slot size refused");
    bad=original;bad[slot]='X';rejects(bad,"non-placeholder slot refused");
    bad=original;put32(bad,section+64,1);rejects(bad,"zerofill section refused");
    bad=original;put32(bad,segment+64,UINT32_MAX);rejects(bad,"overflow-sized section table refused");
    // Two explicitly named sections must be rejected, even when their bytes
    // refer to the same otherwise valid slot.
    bad=original;put32(bad,16,1);put32(bad,20,232);put32(bad,segment+4,232);put32(bad,segment+64,2);
    std::copy_n(bad.begin()+section,80,bad.begin()+section+80);
    // Move the shared slot behind the enlarged command table.
    put64(bad,segment+40,288);put64(bad,segment+48,size);
    put32(bad,section+48,288);put32(bad,section+80+48,288);
    std::fill_n(bad.begin()+288,size,static_cast<std::uint8_t>('V'));
    rejects(bad,"duplicate linked slot refused");
    bad=original;put32(bad,segment+4,7);rejects(bad,"malformed load command refused");
    bad=original;put32(bad,20,UINT32_MAX);rejects(bad,"overflow-sized command extent refused");
    bad=original;put32(bad,0,0xcafebabe);rejects(bad,"unsupported universal host refused");
    bad=original;put32(bad,0,0xfeedface);rejects(bad,"unsupported 32-bit host refused");
    // Unsigned thin Intel host; signing is still requested for the staged copy.
    bad=original;put32(bad,4,0x01000007);put32(bad,16,1);put32(bad,20,152);
    write(path,bad);
    require(stamp_staged_package_metadata(path,false,{},&diagnostic,&placement)&&placement==PackageStampPlacement::mach_o_section,"unsigned Intel slot accepted");
    const auto open_metadata=load_staged_package_metadata(path);
    require(open_metadata&&!open_metadata.dade_required&&open_metadata.dade_asset_id.empty(),"ordinary open package remains open");
    write(path,Bytes{'M','Z','x'});
    require(stamp_staged_package_metadata(path,false,{},&diagnostic,&placement)&&placement==PackageStampPlacement::legacy_trailer&&bytes(path).size()==323&&load_staged_package_metadata(path),"legacy non-Mach-O trailer format unchanged");
#ifdef VICE_TEST_NATIVE_PACKAGE_HOST
    // Use the real linked VICE host, not a simulated signature, on hosted Mac.
    const auto actual=root/"native-protected-player";
    fs::copy_file(VICE_TEST_NATIVE_PACKAGE_HOST,actual);
    require(stamp_staged_package_metadata(actual,true,"com.pajic.vice",&diagnostic,&placement)&&
        placement==PackageStampPlacement::mach_o_section,"actual linked player ownership slot");
    vice::platform::ProcessLaunchRequest sign;
    sign.executable="/usr/bin/codesign";
    sign.working_directory=root;
    sign.arguments={"--force","--sign","-","--timestamp=none",actual.string()};
    require(static_cast<bool>(vice::platform::run_process(sign)),"actual native development signature");
    sign.arguments={"--verify","--strict",actual.string()};
    require(static_cast<bool>(vice::platform::run_process(sign)),"actual strict native signature verification");
    const auto native=load_staged_package_metadata(actual);
    require(native&&native.dade_required&&native.dade_asset_id=="com.pajic.vice","actual native signed ownership stamp unchanged");
#endif
    std::cout << "Mach-O package slot, ownership, malformed layouts and legacy trailer passed\n";
}
