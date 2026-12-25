#pragma once
#include "wheel_view.hpp"

#if defined(__APPLE__) && defined(__MACH__)
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>
#include <ImageIO/ImageIO.h>
#include <objc/message.h>
#include <objc/runtime.h>
#include <pthread.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

// VICE builds game.cpp alone as a C++ module. Declare Apple SDK dependencies
// in the object file instead of changing its build, engine pin, or ObjC mode.
__asm__(".linker_option \"-framework\", \"CoreGraphics\"\n"
        ".linker_option \"-framework\", \"CoreFoundation\"\n"
        ".linker_option \"-framework\", \"CoreText\"\n"
        ".linker_option \"-framework\", \"ImageIO\"\n"
        ".linker_option \"-lobjc\"");

namespace vice::runtime::radio_ui::hud_detail {
constexpr double pi = 3.14159265358979323846;
struct Color { CGFloat r, g, b, a; };
constexpr Color white{.985,.981,1,1}, neutral{.69,.69,.73,1}, pink{1,.43,.74,1},
                cyan{.43,.99,.93,1}, ring{.046,.052,.074,.46}, hub{.037,.041,.059,.70};
inline void fill(CGContextRef c, Color v) { CGContextSetRGBFillColor(c,v.r,v.g,v.b,v.a); }
inline void stroke(CGContextRef c, Color v) { CGContextSetRGBStrokeColor(c,v.r,v.g,v.b,v.a); }
inline const char *safe(const char *s) { return s ? s : ""; }

template<class R, class... A> inline R call(id o, const char *name, A... a) {
  return reinterpret_cast<R (*)(id,SEL,A...)>(objc_msgSend)(o,sel_registerName(name),a...);
}
inline id klass(const char *s) { return reinterpret_cast<id>(objc_getClass(s)); }
inline CGRect layerBounds(id layer) {
#if defined(__x86_64__)
  CGRect out{};
  reinterpret_cast<void (*)(CGRect*,id,SEL)>(objc_msgSend_stret)(&out,layer,sel_registerName("bounds"));
  return out;
#else
  return call<CGRect>(layer,"bounds");
#endif
}
inline void ellipse(CGContextRef c,double x,double y,double r,Color color) {
  fill(c,color); CGContextFillEllipseInRect(c,CGRectMake(x-r,y-r,2*r,2*r));
}
inline void label(CGContextRef c, const char *str,double x,double baseline,double size,
                  double maxWidth,Color color,bool bold=false) {
  if(!str || !*str) return;
  CFStringRef s=CFStringCreateWithCString(nullptr,str,kCFStringEncodingUTF8);
  if(!s) return;
  CTFontRef font=CTFontCreateUIFontForLanguage(bold?kCTFontUIFontEmphasizedSystem:kCTFontUIFontSystem,size,nullptr);
  const void *keys[]={kCTFontAttributeName,kCTForegroundColorFromContextAttributeName};
  const void *vals[]={font,kCFBooleanTrue};
  auto attrs=CFDictionaryCreate(nullptr,keys,vals,2,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
  auto as=CFAttributedStringCreate(nullptr,s,attrs);
  auto line=CTLineCreateWithAttributedString(as);
  double width=CTLineGetTypographicBounds(line,nullptr,nullptr,nullptr);
  if(width>maxWidth) {
    auto ell=CFAttributedStringCreate(nullptr,CFSTR("\u2026"),attrs);
    auto tok=CTLineCreateWithAttributedString(ell);
    auto clipped=CTLineCreateTruncatedLine(line,maxWidth,kCTLineTruncationEnd,tok);
    if(clipped){CFRelease(line);line=clipped;width=CTLineGetTypographicBounds(line,nullptr,nullptr,nullptr);}
    CFRelease(tok); CFRelease(ell);
  }
  CGContextSaveGState(c);
  auto shadow=CGColorCreateGenericRGB(0,0,0,.78);
  CGContextSetShadowWithColor(c,CGSizeMake(0,-1),2,shadow);CGColorRelease(shadow);
  fill(c,color); CGContextSetTextMatrix(c,CGAffineTransformIdentity);
  CGContextSetTextPosition(c,x-width*.5,baseline); CTLineDraw(line,c);
  CGContextRestoreGState(c);
  CFRelease(line); CFRelease(as); CFRelease(attrs); CFRelease(font); CFRelease(s);
}

struct Logo {
  const unsigned char *key=nullptr; unsigned count=0;
  CGImageRef rgb=nullptr, gray=nullptr;
  ~Logo(){clear();}
  void clear() { if(rgb) CGImageRelease(rgb); if(gray) CGImageRelease(gray);
                 rgb=gray=nullptr; key=nullptr; count=0; }
  void prepare(const Slot &slot) {
    if(key==slot.png && count==slot.png_bytes) return;
    clear(); key=slot.png; count=slot.png_bytes;
    if(!key||!count||count>16*1024*1024) return;
    auto data=CFDataCreate(nullptr,key,count);
    auto src=CGImageSourceCreateWithData(data,nullptr);
    if(src) {
      int maxpx=224;
      auto n=CFNumberCreate(nullptr,kCFNumberIntType,&maxpx);
      const void *ks[]={kCGImageSourceCreateThumbnailFromImageAlways,kCGImageSourceThumbnailMaxPixelSize};
      const void *vs[]={kCFBooleanTrue,n};
      auto opts=CFDictionaryCreate(nullptr,ks,vs,2,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
      rgb=CGImageSourceCreateThumbnailAtIndex(src,0,opts);
      CFRelease(opts);CFRelease(n);CFRelease(src);
    }
    CFRelease(data);
    if(!rgb) return;
    // Preserve the original transparency, including antialiased logo edges.
    size_t w=CGImageGetWidth(rgb),h=CGImageGetHeight(rgb);
    auto space=CGColorSpaceCreateDeviceRGB();
    auto g=CGBitmapContextCreate(nullptr,w,h,8,0,space,CGBitmapInfo(kCGImageAlphaPremultipliedLast)|CGBitmapInfo(kCGBitmapByteOrder32Big));
    CGColorSpaceRelease(space);
    if(!g) return;
    CGContextDrawImage(g,CGRectMake(0,0,w,h),rgb);
    auto *p=static_cast<unsigned char*>(CGBitmapContextGetData(g));
    for(size_t y=0;y<h;y++)for(size_t x=0;x<w;x++) {
      auto *v=p+y*CGBitmapContextGetBytesPerRow(g)+4*x;
      auto lum=static_cast<unsigned char>((54u*v[0]+183u*v[1]+19u*v[2])/256u);
      v[0]=v[1]=v[2]=lum;
    }
    gray=CGBitmapContextCreateImage(g); CGContextRelease(g);
  }
};
inline std::array<Logo,8> &logos(){static std::array<Logo,8> a;return a;}
inline void wedge(CGContextRef c, int i,double inner,double outer,double gap) {
  double a=pi/2-i*pi/4,lo=a-pi/8+gap,hi=a+pi/8-gap;
  CGContextBeginPath(c);CGContextAddArc(c,320,320,outer,lo,hi,0);
  CGContextAddArc(c,320,320,inner,hi,lo,1);CGContextClosePath(c);
}
inline CGImageRef render(const View &v,size_t pixels) {
  if(!pixels || pixels>2048) return nullptr;
  auto sp=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  auto c=CGBitmapContextCreate(nullptr,pixels,pixels,8,0,sp,CGBitmapInfo(kCGImageAlphaPremultipliedLast)|CGBitmapInfo(kCGBitmapByteOrder32Big));
  CGColorSpaceRelease(sp);if(!c)return nullptr;
  CGContextScaleCTM(c,CGFloat(pixels)/640.,CGFloat(pixels)/640.);
  CGContextSetAllowsAntialiasing(c,true);
  constexpr double cx=320,cy=320,outer=299,inner=153;
  ellipse(c,cx,cy,304,{.01,.01,.023,.10});
  for(int i=0;i<8;i++){
    const Slot &slot=v.slots[i];bool live=slot.available,active=live&&v.tuned==i,hover=live&&!active&&v.hover==i;
    wedge(c,i,inner,outer,.011);
    fill(c,!live?Color{.045,.05,.066,.22}:active?Color{.135,.068,.129,.62}:ring);CGContextFillPath(c);
    wedge(c,i,inner,outer,.011);stroke(c,active?pink:hover?cyan:Color{.72,.75,.83,live?.20:.10});
    CGContextSetLineWidth(c,active?4.25:hover?2.1:1);CGContextStrokePath(c);
    if(!live)continue;  // Empty sectors are intentionally blank.
    const double a=pi/2-i*pi/4,r=active?230:226,x=cx+r*std::cos(a),y=cy+r*std::sin(a);
    auto &logo=logos()[i];logo.prepare(slot);auto im=active?logo.rgb:logo.gray;
    if(im){
      auto w=CGImageGetWidth(im),h=CGImageGetHeight(im);
      double scale=std::min(77./double(w),58./double(h))*(active?1.11:1.);
      CGContextSetInterpolationQuality(c,kCGInterpolationHigh);
      CGContextDrawImage(c,CGRectMake(x-w*scale/2,y+9-h*scale/2,w*scale,h*scale),im);
    }
    label(c,slot.name,x,y-(im?36:4),13,126,active?white:neutral,true);
  }
  ellipse(c,cx,cy,147,hub);
  if(v.has_preview()){
    label(c,safe(v.slots[v.hover].name),cx,cy+30,25,244,white,true);
    label(c,safe(v.title),cx,cy-7,17,247,white,true);
    label(c,safe(v.artist),cx,cy-30,14,238,neutral);
  }else if(v.hover==-1){
    label(c,"Radio off",cx,cy-9,25,244,white,true);
    if(v.tuned>=0){
      // Mark Off as a pending choice until release.
      stroke(c,cyan);CGContextSetLineWidth(c,2.25);
      CGContextStrokeEllipseInRect(c,CGRectMake(cx-147,cy-147,294,294));
      const double oy=cy-63;
      CGContextSetLineCap(c,kCGLineCapRound);
      CGContextBeginPath(c);CGContextAddArc(c,cx,oy,6,pi*.72,pi*2.28,0);
      CGContextStrokePath(c);CGContextMoveToPoint(c,cx,oy+8);CGContextAddLineToPoint(c,cx,oy+1);
      CGContextStrokePath(c);
    }
  }
  auto image=CGBitmapContextCreateImage(c);CGContextRelease(c);return image;
}
struct Snapshot {
  std::array<std::string,8> names{}; std::array<const unsigned char*,8> png{};
  std::array<unsigned,8> sizes{}; std::array<bool,8> available{};
  int tuned=-1,hover=-1;std::string title,artist;size_t pixels=0;
  bool update(const View &v,size_t newPixels){
    bool dirty=tuned!=v.tuned||hover!=v.hover||title!=safe(v.title)||artist!=safe(v.artist)||pixels!=newPixels;
    for(int i=0;i<8;i++){const auto &s=v.slots[i];
      dirty=dirty||names[i]!=safe(s.name)||png[i]!=s.png||sizes[i]!=s.png_bytes||available[i]!=s.available;
      names[i]=safe(s.name);png[i]=s.png;sizes[i]=s.png_bytes;available[i]=s.available;
    }
    tuned=v.tuned;hover=v.hover;title=safe(v.title);artist=safe(v.artist);pixels=newPixels;return dirty;
  }
};
struct Display {id layer=nullptr;Snapshot snapshot;};
inline Display &display(){static Display h;return h;}
struct Transaction {id cls=klass("CATransaction");Transaction(){call<void>(cls,"begin");call<void>(cls,"setDisableActions:",YES);}~Transaction(){call<void>(cls,"commit");}};
inline void detach() {auto &d=display();if(!d.layer)return;
  Transaction t;call<void>(d.layer,"removeFromSuperlayer");call<void>(d.layer,"release");d.layer=nullptr;d.snapshot.pixels=0;}
inline bool attach(id host,const View &v,CGFloat scale) {
  auto &d=display(); if(!host){detach();return false;}
  Transaction t;
  if(!d.layer){d.layer=call<id>(call<id>(klass("CALayer"),"alloc"),"init");if(!d.layer)return false;
    call<void>(d.layer,"setZPosition:",CGFloat(2048));}
  if(call<id>(d.layer,"superlayer")!=host){call<void>(d.layer,"removeFromSuperlayer");call<void>(host,"addSublayer:",d.layer);}
  const CGRect b=layerBounds(host);
  const CGFloat size=std::min(CGFloat(620),std::min(b.size.width,b.size.height)*.84);
  if(size<6){call<void>(d.layer,"setHidden:",YES);return false;}
  call<void>(d.layer,"setHidden:",NO);
  const CGRect rect=CGRectMake(CGRectGetMidX(b)-size/2,CGRectGetMidY(b)-size/2,size,size);
  call<void>(d.layer,"setFrame:",rect);
  const auto px=size_t(std::clamp(std::ceil(size*std::clamp(scale,CGFloat(1),CGFloat(3))),CGFloat(1),CGFloat(1536)));
  if(d.snapshot.update(v,px)){
    auto im=render(v,px);
    if(im){call<void>(d.layer,"setContents:",reinterpret_cast<id>(im));CGImageRelease(im);}
    else d.snapshot.pixels=0;
  }
  return d.snapshot.pixels!=0;
}
} // namespace vice::runtime::radio_ui::hud_detail

namespace vice::runtime::radio_ui {
inline PresentResult present(const View &v){
  using namespace hud_detail;
  if(!pthread_main_np())return PresentResult::unavailable;  // Cocoa main thread only.
  if(!v.visible){detach();return PresentResult::hidden;}
  if(!valid(v)){detach();return PresentResult::unavailable;}
  id app=call<id>(klass("NSApplication"),"sharedApplication");
  id win=call<id>(app,"keyWindow");
  id host=call<id>(call<id>(win,"contentView"),"layer");
  if(!host||!call<BOOL>(host,"isKindOfClass:",klass("CAMetalLayer"))){detach();return PresentResult::unavailable;}
  if(!attach(host,v,call<CGFloat>(win,"backingScaleFactor"))){detach();return PresentResult::unavailable;}
  return PresentResult::presented;
}
inline void shutdown(){if(!pthread_main_np())return;hud_detail::detach();for(auto &l:hud_detail::logos())l.clear();}
} // namespace vice::runtime::radio_ui
#elif defined(_WIN32)
#include "native_wheel_win32.hpp"
#else
namespace vice::runtime::radio_ui { inline PresentResult present(const View& v){return v.visible?PresentResult::unavailable:PresentResult::hidden;} inline void shutdown(){} }
#endif
