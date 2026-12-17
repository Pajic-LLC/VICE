import unittest
import numpy as np
from compare_gameplay_profiles import paired, edge_error


class FramePairTests(unittest.TestCase):
    def test_detail_metric(self):
        step = np.array([[0., 32.], [0., 32.]])
        flat = np.ones_like(step)
        self.assertEqual(edge_error(step, -step), dict(edge_count=2, edge_rmse=32.))
        self.assertEqual(edge_error(step.T, flat)['edge_rmse'], 0.)
        self.assertIsNone(edge_error(flat, step)['edge_rmse'])

    def test_mismatched_workload(self):
        sample = dict(frame='0', world_ticks='8000', camera_sky='day', shadow_ray='1',
                      ray_instances='120', camera_x='0', camera_y='0', camera_z='0',
                      camera_qx='0', camera_qy='0', camera_qz='0', camera_qw='1')
        paired(sample, sample.copy())
        for key in sample.keys() - {'frame'}:
            with self.subTest(key=key), self.assertRaises(ValueError):
                paired(sample, dict(sample, **{key: '999'}))


if __name__ == '__main__':
    unittest.main()
