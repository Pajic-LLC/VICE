"""Encode scene-linear RGB for Radiance HDR files."""

import numpy as np


def rgbe(rgb):
    maximum = np.max(rgb, axis=-1)
    fraction, exponent = np.frexp(maximum)
    scale = np.divide(256 * fraction, maximum, out=np.zeros_like(maximum), where=maximum > 0)
    return np.concatenate(((rgb * scale[..., None]).astype("u1"),
                           np.where(maximum > 0, exponent + 128, 0)[..., None].astype("u1")), axis=-1)
