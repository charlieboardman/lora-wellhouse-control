"""Parse the same bounded /pump/status response that the Pico sends."""
import json
import subprocess
import unittest


class RadioStatus(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        output = subprocess.check_output(['.build/tests/radio_config_test', '--status'], text=True)
        cls.capacity, cls.boot, cls.confirmed, cls.live, cls.power_trial, cls.reverted = (
            json.loads(line) for line in output.splitlines())

    def test_startup_and_live_trial(self):
        boot, live = self.boot, self.live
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

    def test_receiver_power_readback(self):
        for status, active, good, rx_event, state, remaining in (
            (self.confirmed, -9, -9, 'confirmed', 'idle', 0),
            (self.power_trial, 8, -9, 'confirmed', 'committing', 60000),
            (self.reverted, -9, -9, 'fallback', 'idle', 0),
        ):
            radio = status['radio']
            self.assertEqual((radio['receiver']['dbm'], radio['receiver']['good_dbm']), (active, good))
            self.assertEqual(radio['receiver']['event'], rx_event)
            self.assertEqual((radio['state'], radio['remaining_ms']), (state, remaining))
        self.assertIsNone(self.reverted['radio']['target'])
        self.assertEqual(self.reverted['radio']['event'], 'fallback')

    def test_status_capacity(self):
        # live has both optional objects (receiver and target). Inflate every
        # scalar independently: 20 digits also bounds signed dBm ("-9"),
        # "false" is longer than "true", all fixed ASCII enum names <= 12 chars.
        def widest(value):
            if isinstance(value, dict):
                return {k: widest(v) for k, v in value.items()}
            if isinstance(value, bool):
                return False
            if isinstance(value, int):
                return 2**64 - 1
            self.assertIsInstance(value, str)
            self.assertLessEqual(len(value), 16)
            return 'x' * 16

        body = json.dumps(widest(self.live), separators=(',', ':'))
        self.assertLessEqual(len(body) + 1, self.capacity)  # includes C terminator


if __name__ == '__main__':
    unittest.main()
