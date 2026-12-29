# Explicit game SDR output contract

Game scene radiance, environment prefilter, exposure, bloom and temporal
history remain linear HDR. The terminal gameplay shader applies the engine
color grade, a tuned ACES filmic curve with highlight desaturation, and the
piecewise sRGB OETF once. Present those encoded values
using the existing BGRA8 UNORM attachment (never an sRGB attachment as well).

The standalone native game explicitly requests the SDR sRGB *presentation
metadata* from its swapchain before drawing and after actual native resize.
Metal assigns a named Core Graphics sRGB space to its CAMetalLayer and
checks that the property was accepted. DXGI requests full-range G22/P709
only when the native swapchain reports present support. Both leave their
existing pixel format unchanged. If explicit tagging is unavailable, the
player logs that fact and retains the platform presentation rather than
applying a second shader transfer or blocking the game. A scene-resolution
change alone never touches the native swapchain. Lab/editor and other
swapchain clients remain platform-default until they explicitly opt in. The
new RHI call is appended to the C++ swapchain interface; the engine host and
backend must be rebuilt together, and no old binary RHI compatibility is
claimed. The separate gameplay-module ABI is unchanged.

Apple documents that a nil layer colorspace is not color-matched and that
the declared space describes the content to the compositor:
[CAMetalLayer colorspace](https://developer.apple.com/documentation/quartzcore/cametallayer/colorspace).
Microsoft specifies G22/P709 as an sRGB-style full-range SDR encoding and the
supported check/set procedures:
[DXGI color-space enum](https://learn.microsoft.com/en-us/windows/win32/api/dxgicommon/ne-dxgicommon-dxgi_color_space_type),
[CheckColorSpaceSupport](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_4/nf-dxgi1_4-idxgiswapchain3-checkcolorspacesupport),
and [SetColorSpace1](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_4/nf-dxgi1_4-idxgiswapchain3-setcolorspace1).

The neutral validation fixture actually cooks constant 18% HDR gray and a
localized colored source. Every GGX roughness mip must preserve constant
radiance; a bright direction must broaden rather than remain a sharp spike.
The production RuntimeEnvironment uploads the real RGBA16F mip chains,
irradiance and BRDF LUT. Native Metal/HLSL compute reads a set of integral and
fractional roughness LODs, irradiance and LUT samples and compares them to an
independent software reconstruction of the cooked bytes. The real production
renderer then displays its fixed-exposure neutral gray panorama with
the default color grade, filmic curve, and OETF. Native GPU readback compares HDR and BGRA8 UNORM
code values to the expected single display transfer. These tests do not
depend on optional offline DXC/Metal shader conversion. They verify the
renderer and sampling contract, not monitor calibration, end-to-end compositor
color matching, actual game asset beauty, full ACES or PBR Neutral.

For final visual qualification on a real display, keep the native and
offscreen test exposures fixed, verify the player log reports the explicit
tag, run the existing material-sphere / gray-card / contact fixtures on the
same engine revision, and compare same-view raw linear and presented frames.
Inspect SDR/wide-gamut monitor color matching separately; do not globally
change light intensity, ambient, roughness or tone-map curve to hide a
presentation metadata issue.
