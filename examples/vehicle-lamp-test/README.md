# Vehicle lamp bench

Build this small scene to compare *visible emitters* with the light they cast. A plain chassis carries two dipped headlamps, two combined tail/brake lamps and a white reverse lamp. Rows of LED bars sit inside dark housings with a silver rim. Only the bars change emission; the rest of the car does not. A road and two walls receive the light.

Generate from an engine checkout with Python 3; give it a **new directory** under an existing parent. It never overwrites an existing path.

```sh
python3 examples/vehicle-lamp-test/generate.py /tmp/vice-lamp-bench
vice project build /tmp/vice-lamp-bench/lamps.viceproj
vice project run /tmp/vice-lamp-bench/lamps.viceproj
```

Use a native VICE build with the vehicle lamp SDK and shader toolchain, or open the generated project in Editor and press Play. Click the game view for keyboard input.

| Input | What to check |
| --- | --- |
| L | Switch the headlights on/off. Look for warm, downward-facing beams on the road and front wall, **not just white bars**. The rear running lamps also switch between dim red and off. |
| Space | Hold the service brake: both rear bars brighten, even with L off. Release it: they return to the running/off state, not permanently bright. |
| R | Select reverse/forward. A white rear bar and rear-facing light follow the selected gear, independent of throttle. |
| Up, Left, Right | Accelerate in the selected gear and steer while rolling. Beam direction and emitters should follow the turning car, not remain at the spawn point. |
| C | Cycle rear-quarter, front-quarter and side views. Compare the shape of the unlit housing and its isolated powered bars at the same angle. |

The generated meshes, textures and layouts are neutral test content. It is a physics test chassis, not finished vehicle art: it has no separate transmissive window or lamp-cover mesh. Keep the existing glass/import tests for that, and inspect the actual game car in its native scene before claiming a visual fix there.
