import unittest
from compare_gameplay_profiles import paired


class FramePairTests(unittest.TestCase):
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
