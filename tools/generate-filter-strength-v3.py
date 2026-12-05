"""UI v1 strength presets: old 100 == 60; joint family is the product default.

Above 60, continue every parameter participating in the joint trajectory.
Time/rate parameters interpolate geometrically, fractions linearly, matching
the earlier joint curve. The 60 anchor and all lower levels remain exact.
These are parameter presets, not a guarantee of monotonic perceived filtering.
Run the production replay and parameter-linkage tests after regeneration.
"""
import json
import math
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LINEAR = {'mix_low', 'mix_high', 'strength_limit', 'peak_limit', 'correction_limit'}
WDP_END = dict(observation_window=90, reference_speed=720, event_window=350,
               reverse_time=.8, minimum_angle=.0001, base_tau=140,
               mix_low=.30, mix_high=.60, rise_tau=3.5,
               strength_limit=.99, correction_limit=.99)
PEAK_END = dict(peak_tau=240, brake_history=80, confirm=.5,
                peak_min=8, peak_limit=.82, correction_limit=.99)


def generate():
    old = json.loads((ROOT / 'frontend/service/filter-strength-families-v2.json').read_text())
    families = {}
    for family in ('window', 'joint'):
        modes = families[family] = {}
        for kind in ('wdp', 'peak'):
            source = old['families'][family][kind]
            rows = []
            for n in range(61):
                position = n / .6
                lo, hi = math.floor(position), math.ceil(position)
                u = position - lo
                rows.append({key: source[lo][key]*(1-u) + source[hi][key]*u for key in source[lo]})
            anchor = rows[60]
            target = WDP_END if kind == 'wdp' else PEAK_END
            for n in range(61, 101):
                u = (n-60)/40
                row = anchor.copy()
                row.update({key: (anchor[key]+(end-anchor[key])*u if key in LINEAR
                                  else anchor[key]*(end/anchor[key])**u)
                            for key, end in target.items()})
                assert row['mix_low'] < row['mix_high']
                assert math.ceil(row['event_window']/row['reverse_time'])+1 <= 512
                rows.append(row)
            modes[kind] = rows
    return dict(schema=3, revision=3,
                description='UI v1: previous 100 at 60; all active joint parameters continue across 60-100. UI v2 is unchanged.',
                families=families)


if __name__ == '__main__':
    path = ROOT / 'frontend/service/filter-strength-families-v3.json'
    path.write_text(json.dumps(generate(), separators=(',', ':'))+'\n', encoding='utf-8')
