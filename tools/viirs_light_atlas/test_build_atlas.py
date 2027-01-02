import hashlib
import tempfile
import unittest
from pathlib import Path

import numpy as np

from build_atlas import rank_candidates, sha256_file


class AtlasCandidateOrderingTests(unittest.TestCase):
    def test_radiance_descending_then_row_column(self) -> None:
        grid = np.array([
            [2.0, 5.0, 5.0],
            [5.0, 1.0, 5.0],
        ], dtype=np.float32)

        rows, cols, values = rank_candidates(grid, 1.5)

        self.assertEqual(list(zip(rows.tolist(), cols.tolist(), strict=True)), [
            (0, 1), (0, 2), (1, 0), (1, 2), (0, 0)
        ])
        self.assertEqual(values.tolist(), [5.0, 5.0, 5.0, 5.0, 2.0])

    def test_equal_radiance_order_is_repeatable(self) -> None:
        grid = np.full((3, 4), 8.0, dtype=np.float32)
        first = rank_candidates(grid, 8.0)
        second = rank_candidates(grid, 8.0)
        for first_part, second_part in zip(first, second, strict=True):
            np.testing.assert_array_equal(first_part, second_part)

    def test_input_hash_stream_matches_standard_sha256(self) -> None:
        content = b"VIIRS source fixture\\x00" * 100_000
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "source.tif"
            source.write_bytes(content)
            self.assertEqual(sha256_file(source), hashlib.sha256(content).hexdigest())

    def test_empty_result_has_empty_arrays(self) -> None:
        rows, cols, values = rank_candidates(np.zeros((2, 2), dtype=np.float32), 1.0)
        self.assertEqual(rows.size, 0)
        self.assertEqual(cols.size, 0)
        self.assertEqual(values.size, 0)

    def test_invalid_grid_and_threshold_are_rejected(self) -> None:
        with self.assertRaises(ValueError):
            rank_candidates(np.zeros(4, dtype=np.float32), 1.0)
        with self.assertRaises(ValueError):
            rank_candidates(np.zeros((2, 2), dtype=np.float32), float("nan"))


if __name__ == "__main__":
    unittest.main()
