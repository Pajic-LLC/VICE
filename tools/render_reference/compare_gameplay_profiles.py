"""Compare synchronized VICE_GAMEPLAY_LINEAR captures without retaining a video in RAM."""
import argparse
import csv
import json
from pathlib import Path
import statistics

import numpy as np
from PIL import Image
from metrics import hdr, crop, LUMINANCE


def rows(root, profile):
    with (root / 'frames.csv').open(newline='') as f:
        data = list(csv.DictReader(f))
    if not data or any(int(r['frame']) != i or r['presentation_profile'] != profile
                       or r['gi_active'] != '1' for i, r in enumerate(data)):
        raise ValueError(f'{root} needs ordered {profile} frames with active diffuse GI')
    return data


def paired(a, b):
    for key in ('world_ticks', 'camera_sky', 'shadow_ray', 'ray_instances'):
        if a[key] != b[key]:
            raise ValueError(f"Frame {a['frame']} differs in {key}")
    for axis in ('x', 'y', 'z', 'qx', 'qy', 'qz', 'qw'):
        key = 'camera_' + axis
        if not np.isclose(float(a[key]), float(b[key]), rtol=0, atol=1e-5):
            raise ValueError(f"Frame {a['frame']} differs in {key}")


def edge_error(reference_luma, delta_luma):
    """Measure lost or displaced detail on the same standard-image edges."""
    count = 0
    squared = 0.0
    for axis in (0, 1):
        edges = np.abs(np.diff(reference_luma, axis=axis)) >= 16.0
        errors = np.diff(delta_luma, axis=axis)[edges]
        count += errors.size
        squared += float(np.sum(errors ** 2, dtype=np.float64))
    return dict(edge_count=count, edge_rmse=float(np.sqrt(squared/count)) if count else None)


def compare(reference, candidate, profile="interleaved", reference_profile="standard"):
    a, b = rows(reference, reference_profile), rows(candidate, profile)
    if len(a) != len(b):
        raise ValueError('Frame counts differ')
    with Image.open(reference / '0-display.ppm') as image:
        width, height = image.size
    previous = {}
    frames = []
    for i, (left, right) in enumerate(zip(a, b)):
        paired(left, right)
        frame = {'index': i, 'ticks': left['world_ticks'], 'sky': left['camera_sky']}
        for layer in ('raw', 'resolved', 'display'):
            def read(root):
                if layer != 'display':
                    return hdr(root / f'{i}-{layer}.rgba16f', width, height)
                with Image.open(root / f'{i}-display.ppm') as image:
                    if image.size != (width, height):
                        raise ValueError('Display dimensions differ')
                    return np.asarray(image, dtype=np.float32)
            baseline = read(reference)
            delta = read(candidate) - baseline
            luma = delta @ LUMINANCE
            frame[layer] = dict(changed_pixels=int(np.count_nonzero(np.any(delta != 0, axis=2))),
                                rgb_rmse=float(np.sqrt(np.mean(delta**2))),
                                peak=float(np.abs(delta).max()),
                                luma_bias=float(luma.mean()),
                                center_rmse=float(np.sqrt(np.mean(crop(delta, (.25,.25,.75,.75))**2))))
            if layer == 'display':
                frame[layer].update(edge_error(baseline @ LUMINANCE, luma))
                frame[layer]['p99_abs_luma'] = float(np.percentile(np.abs(luma), 99))
            if layer in previous:
                frame[layer]['change_error'] = float(np.mean(np.abs(luma-previous[layer])))
            previous[layer] = luma
        frames.append(frame)
    labels = ('reference', 'candidate') if profile == reference_profile else (reference_profile, profile)
    return {'size': [width, height], 'frames': frames,
            'median_gpu_ms': {key: statistics.median(float(r['gpu_ms']) for r in data)
                              for key, data in zip(labels, (a, b))}}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('reference', type=Path)
    profiles = ['standard', 'interleaved', 'quarter']
    parser.add_argument('--reference-profile', choices=profiles, default='standard')
    parser.add_argument('candidate', type=Path)
    parser.add_argument('--profile', choices=profiles, default='interleaved')
    args = parser.parse_args()
    print(json.dumps(compare(args.reference, args.candidate, args.profile, args.reference_profile), indent=2, allow_nan=False))
