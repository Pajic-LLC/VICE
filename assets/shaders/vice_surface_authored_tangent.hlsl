// Optional static dense-mesh authored tangent stream. Legacy source is unchanged
// unless this dedicated vertex/fragment package is selected.
#define VICE_AUTHORED_TANGENT_STREAM 1
#define vice_surface_vs vice_surface_authored_tangent_vs
#define vice_surface_fs vice_surface_authored_tangent_fs
#define vice_imported_thin_glass_fs vice_imported_thin_glass_authored_tangent_fs
#include "vice_surface_v3.hlsl"
