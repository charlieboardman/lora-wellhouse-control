"""Parse the same bounded /pump/status response that the Pico sends."""
import json
import subprocess
import unittest


class RadioStatus(unittest.TestCase):
    def test_startup_and_live_trial(self):
        output = subprocess.check_output(['.build/tests/radio_config_test', '--status'], text=True)
        boot, live = map(json.loads, output.splitlines())
        self.assertIsNone(boot['radio']['receiver'])
        self.assertIsNone(boot['radio']['target'])
        self.assertIn(boot['radio']['sender']['good_sf'], range(7, 13))
        self.assertFalse(boot['float_grounded'])
        self.assertTrue(live['wifi'])
        radio = live['radio']
        self.assertEqual(radio['sender'], {'sf': 7, 'dbm': 22, 'good_sf': 12, 'good_dbm': 22})
        self.assertEqual(radio['receiver'], {'sf': 7, 'dbm': -9, 'good_sf': 12, 'good_dbm': -9,
                                             'state': 'probed', 'event': 'confirmed', 'age_ms': 0})
        self.assertEqual(radio['target'], {'side': 'receiver', 'sf': 7, 'dbm': -9})
        self.assertEqual(radio['state'], 'committing')
        self.assertEqual(radio['remaining_ms'], 60000)
        self.assertEqual(radio['last_confirmed_ms'], 100)
        self.assertEqual(radio['last_fallback_ms'], 0)


if __name__ == '__main__':
    unittest.main()
