"""Analyze captured HID payloads framed as <host_perf_ns:u64, length:u16, bytes>.
Usage: python analyze_readback.py ds4|dse|switch SESSION_DIRECTORY
The source-follow Nintendo profile has no per-slot timestamp. Report its newest
sample on the host receive clock and the three-slot mean separately.
"""
import argparse
import csv
import math
from pathlib import Path
import struct


def camera(gyro, accel):
    length = math.hypot(*accel)
    if not length:
        return (0., 0.)
    x, y, z = (a / length for a in accel)
    yaw = sum(a*b for a, b in zip((x, y, z), gyro))
    side = min(1., max(0., (max(abs(y), abs(z)) - .125) / .125))
    pitch = side * (gyro[0] - x*yaw) / math.sqrt(max(1e-16, 1-x*x))
    return yaw, pitch


def integrate_up(up, gyro, seconds):
    # Rodrigues formula in body coordinates, independent of the Bridge quaternion code.
    v = tuple(-math.radians(w)*seconds for w in gyro)
    angle = math.hypot(*v)
    if angle == 0:
        return up
    x, y, z = (k/angle for k in v)
    a, b, c = up
    sine, cosine = math.sin(angle), math.cos(angle)
    parallel = (x*a+y*b+z*c)*(1-cosine)
    cross = (y*c-z*b, z*a-x*c, x*b-y*a)
    return tuple(k*cosine+t*sine+n*parallel for k,t,n in zip(up,cross,(x,y,z)))


def decode(persona, payload, host):
    if persona == 'switch':
        if payload[0] != 0x30 or len(payload) < 49:
            raise ValueError('incomplete Nintendo full report')
        samples = []
        for at in (13, 25, 37):
            az, ax, ay, gz, gx, gy = struct.unpack_from('<6h', payload, at)
            gyro = [v*936/13371 for v in (-gx, gy, -gz)]
            accel = [v/4096 for v in (-ax, ay, -az)]
            samples.append(camera(gyro, accel))
        return host, 2**64, 1e-9, samples, gyro, accel
    if payload[0] != 1 or len(payload) != 64:
        raise ValueError('unexpected Sony USB report')
    ds4 = persona == 'ds4'
    timestamp = int.from_bytes(payload[10:12] if ds4 else payload[28:32], 'little')
    gx, gy, gz, ax, ay, az = struct.unpack_from('<6h', payload, 13 if ds4 else 16)
    gyro = [v/16 for v in (gx, gy, gz)]
    accel = [v/8192 for v in (ax, ay, az)]
    return timestamp, 2**(16 if ds4 else 32), (16 if ds4 else 1)/3e6, [camera(gyro, accel)], gyro, accel


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('persona', choices=('ds4', 'dse', 'switch'))
    parser.add_argument('directory', type=Path)
    args = parser.parse_args()
    ideal, direct, newest, mean = ([0., 0.] for _ in range(4))
    scale = 13371/936 if args.persona == 'switch' else 16
    with (args.directory / 'trace.csv').open() as f:
        for row in csv.DictReader(f):
            if row['virtual_imu_valid'] != '1':
                continue
            rate = [round(math.degrees(float(row[f'virtual_g{k}_rad_s']))*scale)/scale for k in 'xyz']
            a = [float(row[f'virtual_a{k}_m_s2']) for k in 'xyz']
            hv = camera(rate, a)
            for k, axis in enumerate('xy'):
                ideal[k] += math.degrees(float(row[f'gravity_ray_d{axis}_rad']))
                direct[k] += hv[k]*float(row['dt_s'])
    previous = up = None
    gravity_error = 0.
    gyro = None
    reports = duplicate = long_gap = 0
    with (args.directory / 'reports.bin').open('rb') as f:
        while header := f.read(10):
            host, size = struct.unpack('<QH', header)
            payload = f.read(size)
            if len(payload) != size:
                raise ValueError('truncated capture')
            stamp, modulus, unit, samples, gyro, accel = decode(args.persona, payload, host)
            if previous is not None:
                dt = (stamp-previous) % modulus * unit
                duplicate += dt == 0
                long_gap += dt > .05
                if any(accel):
                    up = (integrate_up(up, gyro, dt) if up is not None
                          else tuple(v/math.hypot(*accel) for v in accel))
                    gravity_error = max(gravity_error, math.dist(up, accel))
                for k in range(2):
                    newest[k] += samples[-1][k]*dt
                    mean[k] += sum(s[k] for s in samples)*dt/len(samples)
            previous = stamp
            reports += 1
    print(f'reports={reports} duplicate_timestamps={duplicate} intervals_over_50ms={long_gap}')
    print(f'peak_gravity_difference_g={gravity_error:.7g} final_gyro_deg_s={gyro}')
    print(f'Core={ideal} direct_round_source_clock={direct} newest_HID={newest} mean_slots_HID={mean}')


if __name__ == '__main__':
    main()
