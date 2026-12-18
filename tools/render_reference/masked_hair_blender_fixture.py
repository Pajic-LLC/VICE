"""Create synthetic hair card GLBs for the native coverage and tangent test."""
from pathlib import Path
import sys

sys.dont_write_bytecode = True

import bpy

out = Path(sys.argv[sys.argv.index("--") + 1]).resolve()
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "blender_export"))
from export import export_scene

charts = {
    "u_horizontal": [(0, 0), (1, 0), (1, 1), (0, 1)],
    "u_vertical": [(0, 1), (0, 0), (1, 0), (1, 1)],
    "collapsed": [(0, 0)] * 4,
}
for axis, coords in charts.items():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    mesh = bpy.data.meshes.new("RibbonMesh")
    mesh.from_pydata([(-.7, 0, -.7), (.7, 0, -.7), (.7, 0, .7), (-.7, 0, .7)],
                     [], [(0, 1, 2, 3)])
    mesh.update()
    ribbon = bpy.data.objects.new("NeutralRibbon", mesh)
    bpy.context.collection.objects.link(ribbon)
    mesh.materials.append(bpy.data.materials.new("Ribbon"))
    stripe = mesh.uv_layers.new(name="Strands")
    for corner, uv in zip(stripe.data, coords):
        corner.uv = uv
    export_scene(out / axis)
