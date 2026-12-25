#pragma once
// Shared module-local eight-slot radio wheel. No station data or media.
// Views are borrowed during synchronous presentation. Presenter caches logo
// identity by pointer+size; keep each PNG immutable/alive for the catalogue
// lifetime, and call shutdown on catalogue replacement/module unload. Native
// presentation and shutdown must run on the owning game UI thread.
#include <cstddef>

namespace vice::runtime::radio_ui {
enum class PresentResult { hidden, presented, unavailable };
struct Slot {
  const char *name = "";
  const unsigned char *png = nullptr;
  unsigned png_bytes = 0;
  bool available = false;
};
struct View {
  bool visible = false;
  int tuned = -1, hover = -1;
  const char *title = "", *artist = "";
  Slot slots[8]{};
  // The hub follows hover; the pink rim always belongs to the tuned station.
  bool has_preview()const{return hover>=0&&hover<8&&slots[hover].available;}
};
inline bool valid(const View& v) noexcept {
  if(v.tuned < -1 || v.tuned >= 8 || v.hover < -2 || v.hover >= 8)return false;
  for(const auto& slot:v.slots){
    if(slot.png_bytes>131072 || (!!slot.png != (slot.png_bytes!=0)))return false;
    if(slot.available&&(!slot.name||!*slot.name))return false;
    if(!slot.available&&(slot.png||slot.png_bytes))return false;
  }
  return (v.tuned<0||v.slots[v.tuned].available) && (v.hover<0||v.slots[v.hover].available);
}
} // namespace vice::runtime::radio_ui
