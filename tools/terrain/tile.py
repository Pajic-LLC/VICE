"""Write indexed VICE terrain tiles from a common elevation sampler."""

from math import floor, hypot, isfinite


def triangle_height(height, x, z, spacing, origin=(0, 0)):
    """Interpolate the same two triangles used by the render and collision mesh."""
    gx, gz = (x - origin[0]) / spacing, (z - origin[1]) / spacing
    ix, iz = floor(gx), floor(gz)
    u, v = gx - ix, gz - iz
    x0, z0 = origin[0] + ix * spacing, origin[1] + iz * spacing
    a = height(x0, z0)
    d = height(x0 + spacing, z0 + spacing)
    if v >= u:
        b = height(x0, z0 + spacing)
        return (1 - v) * a + (v - u) * b + u * d
    c = height(x0 + spacing, z0)
    return (1 - u) * a + (u - v) * c + v * d


def write_tile(path, resource_id, origin, spacing, cells, height, include_cell,
               uv_border=0.0, geometry='dense'):
    """Write one tile in local coordinates, with a matching collision topology.

    The same lattice and sampler must be supplied to adjoining tiles. A hole
    excludes complete cells and keeps its boundary on the elevation lattice.
    With meshlets, VICE can spatially cull the terrain geometry.
    """
    if (not isinstance(cells, int) or cells < 1 or not isfinite(spacing) or spacing <= 0
            or not 0 <= uv_border < 0.5 or geometry not in {'dense', 'streamed'}):
        raise ValueError('Invalid terrain tile parameters')
    x0, z0 = origin
    stride = cells + 1
    coords = [(x0 + i * spacing, z0 + j * spacing)
              for j in range(-1, cells + 2) for i in range(-1, cells + 2)]
    samples = {point: height(*point) for point in coords}
    if not all(isfinite(y) for y in samples.values()):
        raise ValueError('Terrain elevations must be finite')

    def sample(i, j):
        return samples[x0 + i * spacing, z0 + j * spacing]

    triangles = []
    for j in range(cells):
        for i in range(cells):
            if include_cell(x0 + (i + 0.5) * spacing, z0 + (j + 0.5) * spacing):
                a = j * stride + i
                b, c, d = a + stride, a + 1, a + stride + 1
                triangles.extend(((a, b, d), (a, d, c)))
    if not triangles:
        return 0

    with path.open('w') as stream:
        stream.write(f'vice-mesh-source 2\nname {path.stem}\nid {resource_id}\n'
                     f'virtual_geometry {geometry}\n')
        for j in range(stride):
            for i in range(stride):
                nx = sample(i - 1, j) - sample(i + 1, j)
                ny = 2 * spacing
                nz = sample(i, j - 1) - sample(i, j + 1)
                length = hypot(nx, ny, nz)
                u = uv_border + i * (1 - 2 * uv_border) / cells
                v = uv_border + j * (1 - 2 * uv_border) / cells
                stream.write(f'vertex {i * spacing:.9g} {sample(i,j):.9g} {j * spacing:.9g} '
                             f'1 1 1 {nx/length:.9g} {ny/length:.9g} {nz/length:.9g} {u:.9g} {v:.9g}\n')
        for a, b, c in triangles:
            stream.write(f'triangle {a} {b} {c}\n')
    return len(triangles)


def tile_texture(image, origin, size, period, resolution, border, *, prefilter=False):
    """Resample a repeating scan in world space, including shared tile gutters.

    Enable prefilter for production bakes that minify the source substantially.
    It reduces the scan to a matching periodic mip before bilinear sampling.
    """
    from PIL import Image

    if image.width != image.height or min(size, period) <= 0 or not 0 <= 2 * border < resolution:
        raise ValueError('Tile textures require a square scan and a positive size and period')
    x, z = origin
    meters_per_pixel = size / (resolution - 2 * border)
    step = meters_per_pixel * image.width / period
    if prefilter and step >= 2:
        extent = max(1, round(image.width / step))
        image = image.resize((extent, extent), Image.Resampling.BOX)
        step = meters_per_pixel * extent / period
    start_x = ((x - border * meters_per_pixel) % period) * image.width / period
    start_z = ((z - border * meters_per_pixel) % period) * image.width / period
    # Keep interpolation taps on both sides of a repeat boundary valid.
    padding = 1 if prefilter else 0
    columns = int((start_x + step * resolution + padding) / image.width) + 1
    rows = int((start_z + step * resolution + padding) / image.height) + 1
    sheet = Image.new('RGB', (columns * image.width + padding, rows * image.height + padding))
    for i in range(-padding, columns):
        for j in range(-padding, rows):
            sheet.paste(image, (i * image.width + padding, j * image.height + padding))
    return sheet.transform((resolution, resolution), Image.Transform.AFFINE,
                           (step, 0, start_x + padding, 0, step, start_z + padding),
                           Image.Resampling.BILINEAR)


def composite_layers(base, layers):
    """Composite ordered (PBR channel image, artist weight mask) pairs."""
    from PIL import Image

    result = base
    for image, weight in layers:
        result = Image.composite(image, result, weight)
    return result
