#pragma once
// Game-owned, windowed/borderless Win32 display for the same catalog and wheel
// state as macOS. No engine pin or global hooks. All calls on game tick thread.
#include "wheel_view.hpp"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cwchar>
#include <string>
#ifdef _MSC_VER
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"gdi32.lib")
#pragma comment(lib,"gdiplus.lib")
#pragma comment(lib,"ole32.lib")
#endif

namespace vice::runtime::radio_ui::winhud {
namespace gp=Gdiplus;
inline const char* safe(const char*s){return s?s:"";}
inline std::wstring wide(const char* utf) {
  if(!utf||!*utf)return {};
  int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf,-1,nullptr,0);
  if(n<2||n>65536)return {};
  std::wstring s(static_cast<size_t>(n),L'\0');
  if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf,-1,s.data(),n))return {};
  s.resize(static_cast<size_t>(n-1));return s;
}
struct Frame {
  int tuned=-2,hover=-2,pixels=0;
  std::string title,artist;std::array<std::string,8> names{};
  std::array<const unsigned char*,8> png{};std::array<unsigned,8> sizes{};std::array<bool,8> enabled{};
  bool update(const View& v,int width){
    bool dirty=pixels!=width||tuned!=v.tuned||hover!=v.hover||title!=safe(v.title)||artist!=safe(v.artist);
    for(int i=0;i<8;++i){const auto&s=v.slots[i];dirty=dirty||names[i]!=safe(s.name)||png[i]!=s.png||sizes[i]!=s.png_bytes||enabled[i]!=s.available;
      names[i]=safe(s.name);png[i]=s.png;sizes[i]=s.png_bytes;enabled[i]=s.available;}
    pixels=width;tuned=v.tuned;hover=v.hover;title=safe(v.title);artist=safe(v.artist);return dirty;
  }
};
struct State { HWND popup=nullptr,owner=nullptr; ULONG_PTR token=0; Frame last{}; };
inline State& state(){static State s;return s;}
inline void close(State& s){if(s.popup&&IsWindow(s.popup))DestroyWindow(s.popup);s.popup=nullptr;s.owner=nullptr;s.last.pixels=0;}
inline HWND foreground_game(){
  HWND w=GetForegroundWindow();if(!w)return nullptr;
  DWORD pid=0;GetWindowThreadProcessId(w,&pid);
  if(pid!=GetCurrentProcessId()||!IsWindowVisible(w)||IsIconic(w))return nullptr;
  // Pin 20342ac0: engine/platform/src/windows/platform.cpp uses this class.
  wchar_t klass[96]{};
  return GetClassNameW(w,klass,96)&&std::wcscmp(klass,L"VICE.PlatformWindow")==0?w:nullptr;
}
inline void ellipse(gp::Graphics&g,float x,float y,float r,gp::Color c){
  gp::SolidBrush b(c);g.FillEllipse(&b,x-r,y-r,2*r,2*r);
}
inline void label(gp::Graphics&g,const char* s,float x,float y,float size,float width,gp::Color color,bool bold){
  std::wstring w=wide(s);if(w.empty())return;
  gp::Font font(L"Segoe UI",size,bold?gp::FontStyleBold:gp::FontStyleRegular,gp::UnitPixel);
  gp::StringFormat fmt;fmt.SetAlignment(gp::StringAlignmentCenter);fmt.SetLineAlignment(gp::StringAlignmentCenter);
  fmt.SetFormatFlags(gp::StringFormatFlagsNoWrap);fmt.SetTrimming(gp::StringTrimmingEllipsisCharacter);
  gp::SolidBrush b(color),shadow(gp::Color(190,0,0,0));
  g.DrawString(w.data(),static_cast<INT>(w.size()),&font,gp::RectF(x-width/2,y-size+1,width,size*2),&fmt,&shadow);
  g.DrawString(w.data(),static_cast<INT>(w.size()),&font,gp::RectF(x-width/2,y-size,width,size*2),&fmt,&b);
}
inline bool logo(gp::Graphics&g,const Slot&s,float x,float y,bool full){
  if(!s.png||s.png_bytes<24||s.png_bytes>16U*1024*1024)return false;
  HGLOBAL data=GlobalAlloc(GMEM_MOVEABLE,s.png_bytes);if(!data)return false;
  void* dest=GlobalLock(data);if(!dest){GlobalFree(data);return false;}
  CopyMemory(dest,s.png,s.png_bytes);GlobalUnlock(data);
  IStream* stream=nullptr;if(FAILED(CreateStreamOnHGlobal(data,TRUE,&stream))){GlobalFree(data);return false;}
  bool drawn=false;{
    gp::Bitmap im(stream);
    const auto w=im.GetWidth(),h=im.GetHeight();
    if(im.GetLastStatus()==gp::Ok&&w&&h&&w<=4096&&h<=4096){
      float scale=(std::min)(77.f/w,58.f/h)*(full?1.11f:1.f);
      gp::RectF out(x-w*scale/2,y-h*scale/2,w*scale,h*scale);
      gp::ImageAttributes attr;
      gp::ColorMatrix grayscale={{{.2126f,.2126f,.2126f,0.f,0.f},{.7152f,.7152f,.7152f,0.f,0.f},
                                  {.0722f,.0722f,.0722f,0.f,0.f},{0.f,0.f,0.f,1.f,0.f},{0.f,0.f,0.f,0.f,1.f}}};
      if(!full)attr.SetColorMatrix(&grayscale);
      drawn=g.DrawImage(&im,out,0.f,0.f,static_cast<float>(w),static_cast<float>(h),gp::UnitPixel,full?nullptr:&attr)==gp::Ok;
    }
  }stream->Release();return drawn;
}
inline void paint(gp::Graphics&g,const View&v,int px){
  using gp::Color;
  const Color white(255,251,250,255),neutral(255,176,176,186),pink(255,255,110,189),cyan(255,110,252,237),ring(117,12,13,19),hub(179,9,10,15);
  g.Clear(Color(0,0,0,0));g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
  // Grayscale (not subpixel ClearType) text on the per-pixel-alpha surface.
  g.SetTextRenderingHint(gp::TextRenderingHintAntiAliasGridFit);g.SetInterpolationMode(gp::InterpolationModeHighQualityBicubic);
  g.ScaleTransform(px/640.f,px/640.f);
  ellipse(g,320,320,304,Color(26,3,3,6));
  for(int i=0;i<8;++i){
    bool available=v.slots[i].available,active=available&&v.tuned==i,hover=available&&!active&&v.hover==i;
    float degrees=-90.f+45.f*i,start=degrees-21.87f,sweep=43.74f;
    gp::GraphicsPath path;path.AddArc(21.f,21.f,598.f,598.f,start,sweep);
    path.AddArc(167.f,167.f,306.f,306.f,start+sweep,-sweep);path.CloseFigure();
    gp::SolidBrush b(!available?Color(56,11,13,17):active?Color(158,34,17,33):ring);
    gp::Pen pen(active?pink:hover?cyan:Color(available?51:26,184,191,212),active?4.25f:hover?2.1f:1.f);
    g.FillPath(&b,&path);g.DrawPath(&pen,&path);
    if(!available)continue;
    float a=degrees*3.14159265f/180.f,r=active?230.f:226.f,x=320+r*std::cos(a),y=320+r*std::sin(a);
    bool img=logo(g,v.slots[i],x,y-9,active);
    label(g,v.slots[i].name,x,y+(img?31.f:0.f),13,126,active?white:neutral,true);
  }
  ellipse(g,320,320,147,hub);
  if(v.has_preview()){
    label(g,v.slots[v.hover].name,320,281,25,244,white,true);
    label(g,v.title,320,321,17,247,white,true);
    label(g,v.artist,320,345,14,238,neutral,false);
  }else if(v.hover==-1){
    label(g,"Radio off",320,320,25,244,white,true);
    if(v.tuned>=0){
      gp::Pen outline(cyan,2.25f);g.DrawEllipse(&outline,173.f,173.f,294.f,294.f);
      gp::Pen power(cyan,2.25f);power.SetStartCap(gp::LineCapRound);power.SetEndCap(gp::LineCapRound);
      g.DrawArc(&power,314.f,377.f,12.f,12.f,-39.6f,280.8f);
      g.DrawLine(&power,320.f,375.f,320.f,382.f);
    }
  }
}
inline bool upload(HWND popup,const View& v,POINT where,int px){
  // A top-down premultiplied BGRA backing store for UpdateLayeredWindow.
  BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=px;info.bmiHeader.biHeight=-px;
  info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
  HDC dc=CreateCompatibleDC(nullptr);if(!dc)return false;void* bits=nullptr;
  HBITMAP hb=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
  bool ok=false;
  if(hb&&bits){
    HGDIOBJ prev=SelectObject(dc,hb);
    if(prev&&prev!=HGDI_ERROR){
      bool ready=false;{
        gp::Bitmap bitmap(px,px,px*4,PixelFormat32bppPARGB,static_cast<BYTE*>(bits));
        gp::Graphics g(&bitmap);
        if(bitmap.GetLastStatus()==gp::Ok&&g.GetLastStatus()==gp::Ok){paint(g,v,px);g.Flush(gp::FlushIntentionSync);ready=true;}
      }
      SIZE size{px,px};POINT src{0,0};BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
      if(ready)ok=UpdateLayeredWindow(popup,nullptr,&where,&size,dc,&src,0,&blend,ULW_ALPHA)!=FALSE;
      SelectObject(dc,prev);
    }
  }
  if(hb)DeleteObject(hb);
  DeleteDC(dc);return ok;
}
} // namespace vice::runtime::radio_ui::winhud
namespace vice::runtime::radio_ui {
inline PresentResult present(const View&v){
  using namespace winhud;auto&s=state();
  if(!v.visible){close(s);return PresentResult::hidden;}
  if(!valid(v)){close(s);return PresentResult::unavailable;}
  HWND owner=foreground_game();
  if(!owner){close(s);return PresentResult::unavailable;}
  if(s.owner!=owner||!IsWindow(s.popup)){close(s);if(!s.token){
    gp::GdiplusStartupInput startup;if(gp::GdiplusStartup(&s.token,&startup,nullptr)!=gp::Ok){s.token=0;return PresentResult::unavailable;}
  }
    // Built-in window class leaves no stale DLL window proc on module teardown.
    s.popup=CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,
      L"STATIC",L"VICE Radio",WS_POPUP,0,0,0,0,owner,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!s.popup){close(s);return PresentResult::unavailable;}
    s.owner=owner;
  }
  RECT rect{};POINT origin{};if(!GetClientRect(owner,&rect)||!ClientToScreen(owner,&origin)){close(s);return PresentResult::unavailable;}
  const int w=rect.right-rect.left,h=rect.bottom-rect.top;
  using GetDpi=UINT(WINAPI*)(HWND);
  static const auto dpiFn=reinterpret_cast<GetDpi>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetDpiForWindow"));
  UINT dpi=dpiFn?dpiFn(owner):96;
  int px=(std::min)({1536,static_cast<int>(620*(dpi?dpi:96)/96),static_cast<int>((std::min)(w,h)*.84)});
  if(px<16){close(s);return PresentResult::unavailable;}
  POINT where{origin.x+(w-px)/2,origin.y+(h-px)/2};
  if(s.last.update(v,px)){
    if(!upload(s.popup,v,where,px)){close(s);return PresentResult::unavailable;}
  }else{
    RECT current{};
    if(!GetWindowRect(s.popup,&current)){close(s);return PresentResult::unavailable;}
    if((current.left!=where.x||current.top!=where.y)&&
       !SetWindowPos(s.popup,nullptr,where.x,where.y,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE)){close(s);return PresentResult::unavailable;}
  }
  if(!IsWindowVisible(s.popup))ShowWindow(s.popup,SW_SHOWNOACTIVATE);
  if(!IsWindowVisible(s.popup)){close(s);return PresentResult::unavailable;}
  return PresentResult::presented;
}
inline void shutdown(){
  auto&s=winhud::state();winhud::close(s);
  if(s.token){Gdiplus::GdiplusShutdown(s.token);s.token=0;}
}
} // namespace vice::runtime::radio_ui
