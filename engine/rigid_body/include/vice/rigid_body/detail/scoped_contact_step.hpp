#pragma once

namespace vice::rigid_body::detail {
// A fixed update may stage more than one transient solver body. A staging
// exception after the first must follow exactly the same teardown path as an
// exception in the solver itself. Quarantine first, even if cleanup fails.
// Retire is required to be noexcept and visit every staged slot.
template<class Stage,class Solve,class Retire>
bool scoped_contact_step(bool& quarantined, Stage&& stage, Solve&& solve, Retire&& retire) {
    static_assert(noexcept(retire(false)));
    if(quarantined)return false;
    try {
        if(!stage()) {
            quarantined=true;
            (void)retire(false);
            return false;
        }
        solve();
    } catch(...) {
        quarantined=true;
        (void)retire(false);
        throw;
    }
    if(retire(true))return true;
    quarantined=true;
    return false;
}
}
