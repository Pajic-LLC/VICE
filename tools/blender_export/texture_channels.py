"""Convert Blender tangent normals for VICE's derivative frame."""

from PIL import Image, ImageOps


def to_vice_tangent_normal(image):
    """Map Blender positive V to the opposite V direction used in VICE mesh UVs."""
    red, green, blue, alpha = image.convert("RGBA").split()
    return Image.merge("RGBA", (red, ImageOps.invert(green), blue, alpha))
