"""Bake alpha-tested leaf boundaries into triangles on the existing UV mesh."""

import numpy as np


def alpha_at(mask, uv):
    extent = np.array(mask.shape[::-1])
    position = np.clip(uv * extent - .5, 0, extent - 1)
    lower = position.astype(int)
    upper = np.minimum(lower + 1, extent - 1)
    fx, fy = (position - lower).T
    x0, y0 = lower.T
    x1, y1 = upper.T
    a = mask[y0, x0] * (1-fx) + mask[y0, x1] * fx
    b = mask[y1, x0] * (1-fx) + mask[y1, x1] * fx
    return a * (1-fy) + b * fy


def clip(triangle, opacity):
    """Interpolate every vertex attribute at the 50% opacity contour."""
    polygon = []
    for a, b in ((2, 0), (0, 1), (1, 2)):
        inside_a, inside_b = opacity[a] >= .5, opacity[b] >= .5
        if inside_a != inside_b:
            t = (.5 - opacity[a]) / (opacity[b] - opacity[a])
            polygon.append(triangle[a] + (triangle[b] - triangle[a]) * t)
        if inside_b:
            polygon.append(triangle[b])
    yield from ((polygon[0], polygon[i], polygon[i + 1]) for i in range(1, len(polygon) - 1))


def bake_silhouette(vertices, indices, mask, contour_texels=8):
    """Keep original geometry away from the mask edge and split only mixed regions."""
    if contour_texels < 2:
        raise ValueError("Leaf contour resolution must be at least two texels")
    if np.any(vertices[:, -2:] < 0) or np.any(vertices[:, -2:] > 1):
        raise ValueError("The leaf contour bake requires an untiled zero-to-one UV atlas")
    height, width = mask.shape
    extent = np.array([width, height])
    integral = np.pad((mask >= .5).cumsum(axis=0).cumsum(axis=1), ((1, 0), (1, 0)))
    pending = vertices[indices]
    solid = []
    while len(pending):
        position = pending[..., -2:] * extent - .5
        lo = np.clip(np.floor(position.min(axis=1)).astype(int), 0, extent - 1)
        hi = np.clip(np.ceil(position.max(axis=1)).astype(int), 0, extent - 1) + 1
        x0, y0 = lo.T
        x1, y1 = hi.T
        area = (x1 - x0) * (y1 - y0)
        filled = integral[y1, x1] - integral[y1, x0] - integral[y0, x1] + integral[y0, x0]
        solid.append(pending[filled == area])
        mixed = pending[(filled > 0) & (filled < area)]
        size = (hi - lo).max(axis=1)[(filled > 0) & (filled < area)]
        boundary = mixed[size <= contour_texels]
        if len(boundary):
            samples = alpha_at(mask, boundary[..., -2:].reshape(-1, 2)).reshape(-1, 3)
            clipped = [part for tri, alpha in zip(boundary, samples) for part in clip(tri, alpha)]
            if clipped:
                solid.append(np.asarray(clipped))
        a, b, c = mixed[size > contour_texels].transpose(1, 0, 2)
        ab, bc, ca = (a+b)*.5, (b+c)*.5, (c+a)*.5
        pending = np.concatenate([np.stack(part, axis=1) for part in (
            (a, ab, ca), (ab, b, bc), (ca, bc, c), (ab, bc, ca)
        )])
    baked = np.concatenate(solid).astype("f")
    baked = baked[np.linalg.norm(np.cross(baked[:, 1, :3] - baked[:, 0, :3],
                                          baked[:, 2, :3] - baked[:, 0, :3]), axis=1) > 1e-14]
    if not len(baked):
        raise ValueError("The texture cutout removed all source faces")
    # Shared boundary vertices remain indexed and preserve split UV and normals.
    points, indices = np.unique(baked.reshape(-1, vertices.shape[1]), axis=0, return_inverse=True)
    return points, indices.reshape(-1, 3)
