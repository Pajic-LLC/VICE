"""Compare VICE mesh, texture and material sources with their staged binary assets."""

import argparse
from collections import Counter
import json
import math
from pathlib import Path
import shlex
import struct
from uuid import UUID

import numpy as np


def fields(path):
    return {row[0]: row[1:] for line in path.read_text().splitlines()
            if line and (row := shlex.split(line))}


def read_mesh(path):
    with path.open('rb') as stream:
        header = stream.read(60)
    magic, version, vertex_count, index_count = struct.unpack_from('<8sIII', header)
    if magic != b'VICEMESH' or version not in {5, 6, 7}:
        raise ValueError(f'{path}: expected an extended indexed VICE mesh (v5–v7)')
    header_size = 60 if version == 5 else 80
    vertices = np.memmap(path, dtype='<f4', mode='r', offset=header_size, shape=(vertex_count, 11))
    indices = np.memmap(path, dtype='<u4', mode='r', offset=header_size + vertices.nbytes,
                        shape=(index_count,)).reshape(-1, 3)
    return vertices, indices


def inspect_mesh(source, cooked):
    vertices, indices = read_mesh(cooked)
    text = source.read_bytes()
    vertex_start = text.index(b'vertex ')
    triangle_start = text.index(b'triangle ', vertex_start)
    source_vertices = np.fromstring(text[vertex_start:triangle_start].replace(b'vertex ', b''),
                                   dtype='f', sep=' ').reshape(-1, 11)
    source_indices = np.fromstring(text[triangle_start:].replace(b'triangle ', b''),
                                  dtype='I', sep=' ').reshape(-1, 3)
    normal_delta = np.abs(vertices[:, 6:9] - source_vertices[:, 6:9]).max()
    if not np.array_equal(vertices[:, :6], source_vertices[:, :6]) or not np.array_equal(
            vertices[:, 9:], source_vertices[:, 9:]) or not np.array_equal(indices, source_indices):
        raise ValueError(f'{source.name}: positions, colors, UVs or triangle topology changed in the cook')
    if normal_delta > 0.00001:
        raise ValueError(f'{source.name}: cook changed normals beyond normalization tolerance')
    return {
        'vertices': len(vertices),
        'triangles': len(indices),
        'position_bounds': [vertices[:, :3].min(axis=0).tolist(), vertices[:, :3].max(axis=0).tolist()],
        'uv_bounds': [vertices[:, 9:].min(axis=0).tolist(), vertices[:, 9:].max(axis=0).tolist()],
        'normal_max_delta': float(normal_delta),
    }


def inspect_texture(source, cooked):
    from PIL import Image

    data = cooked.read_bytes()
    if data[:8] != b'VICETEXR' or struct.unpack_from('<I', data, 8)[0] != 2:
        raise ValueError(f'{cooked}: expected a v2 texture')
    width, height, color, mips, tiles = struct.unpack_from('<IIBII', data, 44)
    first = 61 + mips * 32 + tiles * 20
    mip = np.frombuffer(data, dtype='B', count=width * height * 4, offset=first).reshape(height, width, 4)
    desc = fields(source)
    if color != int(desc['color_space'] == ['srgb']):
        raise ValueError(f'{cooked}: cook changed the declared texture color space')
    with Image.open(source.parents[1] / desc['image'][0]) as image:
        if not np.array_equal(np.asarray(image.convert('RGBA')), mip):
            raise ValueError(f'{cooked}: base texture pixels changed in the cook')
    report = {'resolution': [width, height], 'mips': mips, 'color_space': desc['color_space'][0],
              'base_alpha_extrema': [int(mip[..., 3].min()), int(mip[..., 3].max())]}
    if 'alpha_coverage' in desc:
        cutoff = math.ceil(float(desc['alpha_coverage'][0]) * 255)
        coverage = []
        for level in range(mips):
            w, h, offset, size = struct.unpack_from('<IIQQ', data, 61 + level * 32)
            if size != w * h * 4:
                raise ValueError(f'{cooked}: invalid RGBA8 mip descriptor {level}')
            layer = np.frombuffer(data, dtype='B', count=size, offset=first + offset)[3::4]
            coverage.append({'resolution': [w, h], 'coverage': float(np.mean(layer >= cutoff))})
        report['alpha_coverage'] = coverage
    return report


def inspect_material(source, cooked):
    raw = cooked.read_bytes()
    if raw[:8] != b'VICEMATL':
        raise ValueError(f'{cooked}: invalid material')
    version = struct.unpack_from('<I', raw, 8)[0]
    desc = fields(source)
    identifier = str(UUID(bytes=raw[12:28]))
    material_ids = [str(UUID(bytes=raw[i:i + 16])) for i in [68, 94, 110, 126]]
    expected_ids = [desc[f'{kind}_texture'][0] for kind in ['base_color', 'normal', 'orm', 'emissive']]
    if material_ids != expected_ids or identifier != desc['id'][0] or version != int(desc['vice-render-material'][0]):
        raise ValueError(f'{source.name}: material paths or texture bindings differ')
    surface = struct.unpack_from('<6f', raw, 44)
    authored = [*map(float, desc['base_color']), float(desc['metallic'][0]), float(desc['roughness'][0])]
    if not np.allclose(surface, authored, rtol=0, atol=1e-7):
        raise ValueError(f'{source.name}: cook changed the authored material parameters')
    normal_scale = struct.unpack_from('<f', raw, 142)[0]
    if not np.isclose(normal_scale, float(desc['normal_scale'][0]), rtol=0, atol=1e-7):
        raise ValueError(f'{source.name}: cook changed normal strength')
    return {'version': version, 'textures': material_ids, 'base_color': surface[:4],
            'roughness': surface[5], 'metallic': surface[4],
            'normal_scale': normal_scale}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--assets', type=Path, required=True)
    parser.add_argument('--cooked', type=Path, required=True, help='Staged content directory for the project ID')
    parser.add_argument('--world', type=Path, help='Optional source World for placed-triangle accounting')
    parser.add_argument('--report', type=Path, required=True)
    args = parser.parse_args()
    meshes = {path.stem: inspect_mesh(path, args.cooked / 'meshes' / (path.stem + '.vmeshc'))
              for path in sorted((args.assets / 'meshes').glob('*.vmesh'))}
    textures = {path.stem: inspect_texture(path, args.cooked / 'textures' / (path.stem + '.vtexc'))
                for path in sorted((args.assets / 'textures').glob('*.vtex'))}
    materials = {path.stem: inspect_material(path, args.cooked / 'materials' / (path.stem + '.vmatc'))
                 for path in sorted((args.assets / 'materials').glob('*.vmat'))}
    world = args.world.read_text().splitlines() if args.world else []
    instances = Counter(line.split()[line.split().index('render_mesh') + 1]
                        for line in world if ' render_mesh ' in line)
    info = {
        'unique_triangles': sum(record['triangles'] for record in meshes.values()),
        'placed_triangles': sum(meshes[key]['triangles'] * count for key, count in instances.items())
                            if args.world else None,
        'draw_instances': sum(instances.values()) if args.world else None,
        'meshes': meshes, 'textures': textures, 'materials': materials,
        'vertex_attributes': ['position', 'RGB color', 'normal', 'UV0'],
        'tangent_stream': False,
    }
    args.report.write_text(json.dumps(info, indent=2) + '\n')


if __name__ == '__main__':
    main()
