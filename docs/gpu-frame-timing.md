# GPU frame measurements

A scene render returns a scene submission ID. On Metal, completed GPU time is the
difference of that command buffer’s GPU end and start timestamps. It excludes
setup/uploads or other command buffers and is not CPU wall time or a sum of pass
durations. A device-wide cumulative timer remains available for aggregate
instrumentation, not frame attribution.

Runtime CSV rows retain their original CPU frame, resolution, and scene
submission while GPU work is pending. The bounded queue emits rows in order,
with an empty `gpu_ms` when timing is unavailable (including unsupported
backends and shutdown failures). `scene_submission` is appended to the CSV.
The HUD displays the latest completed measured scene available, not the duration
of the frame currently being encoded. The existing frame-slot synchronization
feeds the dynamic-resolution input one scene duration, not an accumulation of
retirements. No profiling query waits for the GPU. On D3D12, per-submission GPU
timestamps are currently unavailable.

This is diagnostic correctness, not itself a frame-rate optimization.
