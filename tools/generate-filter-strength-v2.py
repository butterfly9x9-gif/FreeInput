"""Experimental strength scale, anchored to every shipped v1 family at 20.

0..20 compresses v1 by five. Above 20 uses a bounded endpoint interpolation;
positive time/rate parameters interpolate geometrically, fractions linearly.
This is an experimental parameter path, not a perceptual-strength calibration.
"""
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OLD = json.loads((ROOT / 'frontend/service/filter-strength-families-v1.json').read_text())
PEAK = {'peak_tau', 'brake_history', 'confirm', 'peak_min', 'peak_limit'}
END = dict(reference_speed=360, rise_tau=5, strength_limit=.9,
           peak_limit=.8, correction_limit=.95)
WINDOW = dict(observation_window=80, base_tau=100)
JOINT = dict(mix_low=.35, mix_high=.7, peak_tau=160, brake_history=32,
             confirm=1, peak_min=10, event_window=300, reverse_time=1,
             minimum_angle=.0002)
LINEAR = {'mix_low', 'mix_high', 'strength_limit', 'peak_limit', 'correction_limit'}

def generate():
    tables = {}
    for family, modes in OLD['families'].items():
        tables[family] = {}
        for kind, old in modes.items():
            rows = []
            targets = END | (WINDOW if family != 'original' else {}) | (JOINT if family == 'joint' else {})
            for n in range(101):
                anchor = dict(old[min(100, n * 5)], correction_limit=.30)
                if n > 20:
                    t = (n - 20) / 80
                    for key, end in targets.items():
                        if key != 'correction_limit' and kind != 'combined' and ((kind == 'peak') != (key in PEAK)):
                            continue
                        start = anchor[key]
                        anchor[key] = round(start + (end-start)*t if key in LINEAR else start*(end/start)**t, 9)
                assert anchor['mix_low'] < anchor['mix_high']
                assert anchor['event_window']/anchor['reverse_time'] + 1 <= 512
                rows.append(anchor)
            assert rows[20] == dict(old[100], correction_limit=.30)
            tables[family][kind] = rows
    return dict(version=2, parameterVersion=5, defaultLevel=3, oldMaximumLevel=20,
                zero='minimum; select Raw for exact bypass', families=tables)

if __name__ == '__main__':
    path = ROOT / 'frontend/service/filter-strength-families-v2.json'
    path.write_text(json.dumps(generate(), indent=2)+'\n', encoding='utf-8')
    print('v2: 909 parameter groups; new 20 = old 100, new 3 = old 15')
