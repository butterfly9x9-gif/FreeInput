"""Offline evidence for the diagnostic analyzer; no hardware access."""
import importlib.util
from pathlib import Path
import struct
import unittest

spec = importlib.util.spec_from_file_location('probe', Path(__file__).resolve().parents[1]/'tools/switch-imu-probe.py')
probe = importlib.util.module_from_spec(spec)
spec.loader.exec_module(probe)


def record(i, values, step=8_000_000):
    packet = bytearray(49)
    packet[0] = 0x30
    packet[1] = i % 256
    for offset, v in zip((13, 25, 37), values):
        struct.pack_into('<6h', packet, offset, v, v+1, 4096, v, v+2, v+3)
    return {'kind': 'rx', 'phase': 'capture', 'host_ns': 1_000_000_000+i*step, 'hex': packet.hex()}


class AnalyzerTests(unittest.TestCase):
    def test_200hz_sliding_window_over_125hz_transport(self):
        rows = [record(i, [i*8//5+j for j in range(3)]) for i in range(501)]
        result = probe.summarize(rows)
        self.assertEqual(result['report_hz'], 125)
        route = result['gyro']['wire_forward']
        self.assertEqual(route['value_transitions_after_overlap_per_s'], 200)
        self.assertEqual(route['positions_after_overlap_per_s'], 200)

    def test_reverse_order_is_not_assumed(self):
        rows = [record(i, [i*8//5+j for j in (2, 1, 0)]) for i in range(501)]
        result = probe.summarize(rows)
        self.assertEqual(result['gyro']['wire_reverse']['value_transitions_after_overlap_per_s'], 200)

    def test_identical_slots_do_not_imply_three_updates(self):
        result = probe.summarize([record(i, [i]*3) for i in range(501)])
        route = result['gyro']['wire_forward']
        self.assertEqual(route['positions_after_overlap_per_s'], 375)
        self.assertEqual(route['value_transitions_after_overlap_per_s'], 125)
        self.assertEqual(result['gyro']['all_three_equal_fraction'], 1)

    def test_genuine_three_new_slots(self):
        result = probe.summarize([record(i, [i*3+j for j in range(3)]) for i in range(501)])
        self.assertEqual(result['gyro']['wire_forward']['value_transitions_after_overlap_per_s'], 375)

    def test_stationary_not_claimed_200(self):
        result = probe.summarize([record(i, [7]*3) for i in range(501)])
        self.assertEqual(result['gyro']['wire_forward']['value_transitions_after_overlap_per_s'], 0)
        self.assertIn('NOT proof', result['warning'])

    def test_six_four_repeat_at_1khz(self):
        def v(i):
            return 2*(i//10)+(i % 10 >= 6)
        result = probe.summarize([record(i, [v(i)]*3, 1_000_000) for i in range(1001)])
        self.assertEqual(result['report_hz'], 1000)
        self.assertEqual(result['gyro']['wire_forward']['value_transitions_after_overlap_per_s'], 200)

    def test_init_excluded_short_reports_and_timer_wrap(self):
        a, b = record(255, [1]*3), record(256, [2]*3)
        ignored = record(0, [0]*3)
        ignored['phase'] = 'initialize'
        result = probe.summarize([ignored, a, b, {'kind':'rx','phase':'capture','host_ns':4_000_000_000,'hex':'3000'}])
        self.assertEqual(result['reports'], 2)
        self.assertEqual(result['timer_delta_mod256'], {1:1})
        self.assertEqual(result['short_imu_reports'], 1)

    def test_bad_clock_rejected(self):
        with self.assertRaises(ValueError):
            probe.summarize([record(1, [1]*3), record(0, [1]*3)])


if __name__ == '__main__':
    unittest.main()
