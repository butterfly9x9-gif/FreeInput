"""Independent Switch mode-1 wire recorder. Never supplies data to the mapper.

Only capture needs the Python 'hidapi' package (import name: hid).
Analyze uses the standard library. See switch-imu-probe.md.
"""
import argparse
from collections import Counter
from datetime import datetime, timezone
import json
from pathlib import Path
import statistics
import struct
import time


def slots(payload, gyro_only=False):
    if len(payload) < 49 or payload[0] not in (0x30, 0x31):
        return None
    values = [struct.unpack_from('<6h', payload, at) for at in (13, 25, 37)]
    return [v[3:] for v in values] if gyro_only else values


def overlap(previous, current):
    for n in (3, 2, 1):
        if previous[-n:] == current[:n]:
            return n
    return 0


def summarize(records):
    rows = []
    ids = Counter()
    short = 0
    for row in records:
        if row.get('kind') != 'rx' or row.get('phase') != 'capture':
            continue
        data = bytes.fromhex(row['hex'])
        ids[f'{data[0]:02x}' if data else 'empty'] += 1
        sample = slots(data)
        if sample is None:
            short += bool(data and data[0] in (0x30, 0x31))
            continue
        stamp = row['host_ns']
        if rows and stamp <= rows[-1][0]:
            raise ValueError('Capture timestamps must be strictly increasing')
        rows.append((stamp, data[1], sample))
    result = {'reports': len(rows), 'report_ids': dict(ids), 'short_imu_reports': short,
              'warning': 'Value changes/overlap are observations, NOT proof of physical sampling rate. Mode 1 only.'}
    if len(rows) < 2:
        return result
    duration = (rows[-1][0] - rows[0][0]) / 1e9
    gaps = [(b[0] - a[0]) / 1e6 for a, b in zip(rows, rows[1:])]
    timer = Counter((b[1] - a[1]) % 256 for a, b in zip(rows, rows[1:]))
    result.update(duration_s=duration, report_hz=(len(rows)-1)/duration,
                  gap_ms_median=statistics.median(gaps), gap_ms_max=max(gaps),
                  timer_delta_mod256=dict(sorted(timer.items())))
    for kind in ('six_axis', 'gyro'):
        arrays = [[s if kind == 'six_axis' else s[3:] for s in r[2]] for r in rows]
        equal = sum(a[0] == a[1] == a[2] for a in arrays)
        result[kind] = {'all_three_equal_fraction': equal/len(arrays),
            'slot_change_hz': [sum(a[j] != b[j] for a, b in zip(arrays, arrays[1:]))/duration for j in range(3)]}
        for reverse in (False, True):
            ordered = [list(reversed(a)) if reverse else a for a in arrays]
            matches = Counter()
            # Count only transitions after the first report (not startup slots).
            transitions = 0
            emitted_positions = 0
            run = 0
            runs = Counter()
            for previous, current in zip(ordered, ordered[1:]):
                n = overlap(previous, current)
                matches[n] += 1
                emitted_positions += 3-n
                last = previous[-1]
                for value in current[n:]:
                    transitions += value != last
                    last = value
                if previous == current:
                    run += 1
                else:
                    if run:
                        runs[run] += 1
                    run = 0
            if run:
                runs[run] += 1
            name = 'wire_reverse' if reverse else 'wire_forward'
            result[kind][name] = {
                'overlap_slots_histogram': dict(sorted(matches.items())),
                'positions_after_overlap_per_s': emitted_positions/duration,
                'value_transitions_after_overlap_per_s': transitions/duration,
                'repeated_window_run_lengths': dict(sorted(runs.items())),
            }
    # Separate one-second windows expose a stationary/moving mixture and stalls.
    buckets = {}
    for row in rows:
        key = int((row[0]-rows[0][0])/1e9)
        buckets.setdefault(key, []).append(row)
    result['windows_1s'] = [
        {'second': k, 'reports': len(v),
         'changed_gyro_slots': [sum(a[2][j][3:] != b[2][j][3:] for a, b in zip(v, v[1:])) for j in range(3)]}
        for k, v in buckets.items()]
    return result


def analyze(path):
    with path.open(encoding='utf-8') as stream:
        rows = [json.loads(line) for line in stream if line.strip()]
    header = next((r for r in rows if r.get('kind') == 'metadata'), {})
    if header.get('mode') != 'raw_imu_1':
        raise ValueError('Raw IMU mode 1 was not declared; refusing to decode compressed quaternion data as axes')
    result = summarize(rows)
    target = path.with_suffix('.analysis.json')
    target.write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding='utf-8')
    print(json.dumps(result, ensure_ascii=False, indent=2))
    print('Analysis:', target)


def devices(args):
    import hid
    # Do not open keyboard/mouse interfaces; explicit VID/PID permits compatible pads.
    return [d for d in hid.enumerate() if
            (d['vendor_id'] == args.vid if args.vid is not None else d['vendor_id'] == 0x057e)
            and (args.pid is None or d['product_id'] == args.pid)
            and d.get('usage_page') == 1 and d.get('usage') in (4, 5)]


def display(found):
    for i, d in enumerate(found):
        print(f"{i}: {d['vendor_id']:04x}:{d['product_id']:04x} {d.get('product_string')} interface={d.get('interface_number')}")
    if not found:
        print('No matching controller. Connect in Switch mode; do not change HidHide automatically.')


def capture(args):
    import hid
    found = devices(args)
    display(found)
    if not found:
        raise RuntimeError('No matching controller connected')
    if args.index is None and len(found) != 1:
        raise RuntimeError('Multiple interfaces: select --index from --list')
    index = 0 if args.index is None else args.index
    if not 0 <= index < len(found):
        raise ValueError('Invalid device index')
    d = found[index]
    args.out.mkdir(parents=True, exist_ok=True)
    filename = datetime.now().strftime('switch-%Y%m%d-%H%M%S-%f') + '.jsonl'
    path = args.out / filename
    records = []
    phase = 'initialize'
    counter = 0
    device = hid.device()
    initialized = False

    def rx(timeout=20):
        data = bytes(device.read(512, timeout))
        stamp = time.perf_counter_ns()  # Host read completion, NOT a device sample clock.
        if data:
            records.append({'kind': 'rx', 'phase': phase, 'host_ns': stamp, 'hex': data.hex()})
        return data

    def write(data):
        sent = device.write(data)
        records.append({'kind': 'tx', 'phase': phase, 'host_ns': time.perf_counter_ns(), 'hex': bytes(data).hex(), 'written': sent})
        if sent != len(data):
            raise RuntimeError('Short HID write')

    def command(command_id, value):
        nonlocal counter
        data = bytes([1, counter % 16] + [0, 1, 0x40, 0x40]*2 + [command_id, value])
        counter += 1
        write(data.ljust(64 if args.transport == 'usb' else 49, b'\0'))
        end = time.perf_counter() + 1
        while time.perf_counter() < end:
            reply = rx()
            if len(reply) >= 15 and reply[0] == 0x21 and reply[14] == command_id:
                if not reply[13] & 0x80:
                    raise RuntimeError(f'Subcommand {command_id:02x} rejected')
                return
        raise RuntimeError(f'Subcommand {command_id:02x} ACK timeout')

    def usb(cmd, required=True, wait=True):
        write(bytes([0x80, cmd]).ljust(64, b'\0'))
        if not wait:
            return
        end = time.perf_counter()+0.5
        while time.perf_counter() < end:
            data = rx()
            if len(data) >= 2 and data[:2] == bytes([0x81, cmd]):
                return
        if required:
            raise RuntimeError(f'USB handshake {cmd:02x} timeout')

    metadata = {'kind': 'metadata', 'schema': 1, 'utc': datetime.now(timezone.utc).isoformat(),
                'vid': d['vendor_id'], 'pid': d['product_id'], 'product': d.get('product_string'),
                'label': args.label, 'transport': args.transport, 'mode': 'raw_imu_1',
                'initialize': args.initialize, 'timestamp': 'perf_counter_ns immediately after hid.read; host observation only',
                'slot_order': 'unchanged wire offsets 13,25,37; both order hypotheses analyzed',
                'requested_seconds': args.seconds}
    records.append(metadata)
    print('Saving to:', path, flush=True)
    try:
        device.open_path(d['path'])
        if args.initialize:
            initialized = True
            if args.transport == 'usb':
                usb(1); usb(2); usb(3, required=False); usb(2, required=False); usb(4, wait=False)
            command(3, 0x30)
            command(0x40, 1)
        phase = 'settle'
        end = time.perf_counter()+0.5
        while time.perf_counter() < end:
            rx()
        phase = 'capture'
        print('CAPTURING: follow the selected stationary or continuous-rotation trial. Ctrl+C saves partial data.', flush=True)
        end = time.perf_counter()+args.seconds
        while time.perf_counter() < end:
            rx()
    except KeyboardInterrupt:
        metadata['interrupted'] = True
    except Exception as error:
        metadata['error'] = str(error)
        raise
    finally:
        phase = 'cleanup'
        if initialized:
            # Only for an exclusive diagnostic session, not restore of unknown prior state.
            for cmd, value in ((0x40, 0), (3, 0x3f)):
                try:
                    command(cmd, value)
                except Exception as error:
                    records.append({'kind': 'cleanup_error', 'message': str(error)})
        device.close()
        with path.open('x', encoding='utf-8') as stream:
            for record in records:
                stream.write(json.dumps(record, ensure_ascii=False)+'\n')
        print('Saved:', path, flush=True)
    analyze(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--list', action='store_true')
    parser.add_argument('--analyze', type=Path)
    parser.add_argument('--vid', type=lambda s: int(s, 0))
    parser.add_argument('--pid', type=lambda s: int(s, 0))
    parser.add_argument('--index', type=int)
    parser.add_argument('--transport', choices=['usb', 'bluetooth'])
    parser.add_argument('--initialize', action='store_true', help='Exclusive diagnostic: set volatile raw IMU/report modes, then disable IMU and return to simple mode')
    parser.add_argument('--raw-mode-confirmed', action='store_true', help='Passive capture: caller has verified raw IMU mode 1')
    parser.add_argument('--seconds', type=float, default=15)
    parser.add_argument('--label', default='unspecified')
    parser.add_argument('--out', type=Path)
    args = parser.parse_args()
    if args.analyze:
        analyze(args.analyze)
    elif args.list:
        display(devices(args))
    else:
        if not args.out or not args.transport:
            parser.error('Capture requires --out and --transport')
        if not 0 < args.seconds <= 60:
            parser.error('--seconds must be in (0,60]')
        if not (args.initialize or args.raw_mode_confirmed):
            parser.error('Use --initialize in an exclusive session, or --raw-mode-confirmed for known mode-1 passive capture')
        capture(args)


if __name__ == '__main__':
    main()
