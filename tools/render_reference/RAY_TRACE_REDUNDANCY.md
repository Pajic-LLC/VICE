# Native ray-work reduction comparison

`ray_trace_redundancy_gate.py` cooks one static neutral world and compares
otherwise identical packaged copies with the candidate AO and diffuse-GI
trace kernels. Supply the previous revision's built `--vice` and
`--capture`, a `--shader-cooker` with DXC/Metal Converter, and a new
`--work` directory. Candidate sources default to this checkout, or set
`--shader-root`. It requires the active ray scene and actual selected
balanced, standard and odd-sized quarter sampling. It checks finite HDR
readbacks with the same camera/workload; GI and beauty must match exactly
and AO permits only isolated one-half-float rounding. Add `--timing` for
an order-bracketed 720p benchmark with independent per-pass Metal timings.
A native neutral result is not a particular game's frame-rate result.
