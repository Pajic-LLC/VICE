"""Measure both sparse lighting profiles against one deterministic standard render."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

from compare_gameplay_profiles import compare


def sweep(args):
    # Prevent inherited diagnostic overrides from silently changing the workload.
    env = {k: v for k, v in os.environ.items() if k not in (
        'VICE_REFERENCE_DISABLE', 'VICE_REFERENCE_GI_INTERLEAVE',
        'VICE_WORLD_RADIANCE', 'VICE_METAL_PASS_PROFILE', 'VICE_LEGACY_FORWARD_PROFILE')}
    env['VICE_GAMEPLAY_LINEAR'] = '1'
    args.output.mkdir(parents=True, exist_ok=False)
    with tempfile.TemporaryDirectory(dir=args.output) as scratch:
        root = Path(scratch)
        for profile in ('standard', 'interleaved', 'quarter'):
            dest = root / profile
            dest.mkdir()
            env['VICE_GAMEPLAY_RENDER_PROFILE'] = profile
            subprocess.run([args.capture, args.manifest, args.content, dest, '1920', '1080',
                            str(args.warmup), str(args.frames), '0', '1', '0',
                            '--gameplay', args.tape, str(args.stride)], env=env, check=True)
            shutil.copyfile(dest / 'frames.csv', args.output / f'{profile}.csv')
            if profile == 'standard':
                continue
            result = compare(root / 'standard', dest, profile)
            result['capture'] = dict(warmup=args.warmup, frames=args.frames, stride=args.stride)
            (args.output / f'{profile}.json').write_text(
                json.dumps(result, indent=2, allow_nan=False) + '\n')
            shutil.rmtree(dest)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('capture', 'manifest', 'content', 'tape', 'output'):
        parser.add_argument(name, type=Path)
    parser.add_argument('--warmup', type=int, default=8)
    parser.add_argument('--frames', type=int, default=16)
    parser.add_argument('--stride', type=int, default=20)
    args = parser.parse_args()
    if args.frames < 2 or args.stride < 1 or args.warmup < 0:
        parser.error('Need at least two frames, a positive tick stride and nonnegative warmup')
    sweep(args)
