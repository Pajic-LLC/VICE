# Colored transmission for architectural glass (opt-in)

`colored_architectural_glass` is a separate forward material for planar panes with authored tint. It does not change existing `architectural_glass`, `window_room`, opaque, foliage, or water materials. It does not refract the image spatially, write a separate depth buffer, or trace dynamic reflected objects.

In the Blender material mapping, enter `surface: "colored_architectural_glass"`. RGB is the linear single-pass transmittance factor (white is neutral); sampled base-color maps are decoded from sRGB as usual. Neutral alpha is an independent absorption factor. The texture's embedded alpha is deliberately ignored unless bound explicitly through the `alpha` channel. For example:

```json
{
  "id": "529bea8e-e11d-46db-9dcd-fdeea24af730",
  "uv": "UVMap",
  "surface": "colored_architectural_glass",
  "channels": {},
  "base_factor": [0.88, 0.96, 0.92, 0.025],
  "roughness": 0.1
}
```

The dielectric fixes IOR at 1.5. It applies angle-dependent Fresnel and Beer–Lambert attenuation in linear HDR. Each fragment returns two GPU sources: reflected/emitted radiance and RGB transmission. The framebuffer updates as `radiance + previous_color × transmission`. Alpha still accumulates one luminance-derived coverage for the temporal resolve. With no reflection environment, transmission still operates on the live underlying color. Use existing local probes for stable parallax-corrected reflections, and real lit geometry behind enterable storefronts.

This relies on the existing far-to-near object sort. Separate non-intersecting panes into independent drawables with sensible origins. Crossing or interpenetrating glass, multi-layer thickness refraction, intersections where one object crosses another sorted layer, and changing dynamic reflections are not addressed. Old cooked content is unchanged until a pane explicitly opts in, is re-staged, and is re-cooked. For unsupported tooling, retain the old neutral glass material at authoring time rather than silently rendering a materially different optical result.

## Verification

Run `python tools/render_reference/colored_glass_fixture.py --cli /path/to/vice --capture /path/to/vice_render_reference --output ./colored-glass-results` with native Metal and DXC/Metal Shader Converter configured. The synthetic fixture checks per-channel transmission; depth-sorted layering; neutral old/new parity; the dynamic backing; absence of reflection probes; and opaque occlusion. The isolated contribution uses colored light and panel textures, not a commercial location.

The Metal shader converter must support forced dual-source blending for the new entry. The project cook also emits valid DXIL with `SV_Target0` and `SV_Target1`; D3D12 uses `SRC1_COLOR` on the one bound attachment and the same coverage factors. A hardware D3D12 A/B capture remains a separate requirement.
