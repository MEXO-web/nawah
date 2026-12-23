#!/usr/bin/env python3
"""Measure a walk clip: does the planted foot stay planted?

The eye is a poor judge of a foot sliding on the ground, and a video is worse -
it hides the slip behind motion. This reads the skeleton and the clip out of a
.glb, poses it the way the engine does (local T * R * S, parents first, then the
inverse bind matrix), and prints where each foot is at every frame, together with
how fast it moves along the ground.

A walk is right when, for each foot in turn, the horizontal speed of the foot is
near zero while it is on the ground and near twice the walking speed while it is
in the air. The number to look at is "slip": the metres a planted foot travels
while it is in contact. It should be a few centimetres, not half a metre.
"""
import json
import math
import struct
import sys


def load(path):
    data = open(path, 'rb').read()
    length = struct.unpack('<I', data[8:12])[0]
    offset = 12
    document = None
    binary = None
    while offset < length:
        chunk_length, chunk_type = struct.unpack('<II', data[offset:offset + 8])
        payload = data[offset + 8:offset + 8 + chunk_length]
        if chunk_type == 0x4E4F534A:
            document = json.loads(payload.decode('utf-8'))
        elif chunk_type == 0x004E4942:
            binary = payload
        offset += 8 + chunk_length
    return document, binary


def accessor(document, binary, index):
    view = document['bufferViews'][document['accessors'][index]['bufferView']]
    start = view.get('byteOffset', 0) + document['accessors'][index].get('byteOffset', 0)
    count = document['accessors'][index]['count']
    kind = document['accessors'][index]['type']
    component = document['accessors'][index]['componentType']
    size = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}[kind]
    if component == 5126:
        values = struct.unpack_from('<%df' % (count * size), binary, start)
    elif component == 5123:
        values = struct.unpack_from('<%dH' % (count * size), binary, start)
    elif component == 5121:
        values = struct.unpack_from('<%dB' % (count * size), binary, start)
    else:
        raise SystemExit('component type %d not handled' % component)
    return [values[i * size:(i + 1) * size] for i in range(count)]


def mat_mul(a, b):
    out = [0.0] * 16
    for c in range(4):
        for r in range(4):
            out[c * 4 + r] = sum(a[k * 4 + r] * b[c * 4 + k] for k in range(4))
    return out


def translation(x, y, z):
    m = [1.0 if i % 5 == 0 else 0.0 for i in range(16)]
    m[12], m[13], m[14] = x, y, z
    return m


def from_quat(x, y, z, w):
    return [1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y), 0,
            2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x), 0,
            2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y), 0,
            0, 0, 0, 1]


def scale(x, y, z):
    m = [0.0] * 16
    m[0], m[5], m[10], m[15] = x, y, z, 1.0
    return m


def point(m, p):
    return (m[0] * p[0] + m[4] * p[1] + m[8] * p[2] + m[12],
            m[1] * p[0] + m[5] * p[1] + m[9] * p[2] + m[13],
            m[2] * p[0] + m[6] * p[1] + m[10] * p[2] + m[14])


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else 'scenes/player/person-a.glb'
    document, binary = load(path)
    nodes = document['nodes']
    skin = document['skins'][0]
    inverse_bind = accessor(document, binary, skin['inverseBindMatrices'])
    clips = {clip['name']: clip for clip in document['animations']}
    clip = clips['walk']

    # Which joint is each foot, and where its sole is in the model.
    names = [node.get('name', '') for node in nodes]
    # The sole, in the foot bone's own space: the ankle sits at 0.09 and the sole
    # of the shoe is 0.09 below it, so a planted foot reads y = 0.
    feet = {'foot.L': (names.index('foot.L'), (0.10, -0.09, 0.06)),
            'foot.R': (names.index('foot.R'), (-0.10, -0.09, 0.06))}

    samplers = clip['samplers']
    channels = clip['channels']
    duration = 1.0
    frames = 24
    print('%-6s %-8s %-26s %-26s' % ('t', 'leg', 'foot (x, z)', 'step from the last frame'))
    last = {}
    planted = {}
    track = {'foot.L': [], 'foot.R': []}
    for frame in range(frames + 1):
        time = duration * frame / frames
        locals_ = []
        for index, node in enumerate(nodes):
            t = node.get('translation', [0, 0, 0])
            r = node.get('rotation', [0, 0, 0, 1])
            s = node.get('scale', [1, 1, 1])
            locals_.append(mat_mul(mat_mul(translation(*t), from_quat(*r)), scale(*s)))
        for channel in channels:
            node = channel['target']['node']
            sampler = samplers[channel['sampler']]
            times = [v[0] for v in accessor(document, binary, sampler['input'])]
            values = accessor(document, binary, sampler['output'])
            if time <= times[0]:
                value = values[0]
            elif time >= times[-1]:
                value = values[-1]
            else:
                key = max(i for i, tv in enumerate(times) if tv <= time)
                span = times[key + 1] - times[key]
                blend = 0.0 if span <= 0 else (time - times[key]) / span
                value = [values[key][c] + (values[key + 1][c] - values[key][c]) * blend for c in range(len(values[0]))]
            path_name = channel['target']['path']
            t = nodes[node].get('translation', [0, 0, 0])
            r = nodes[node].get('rotation', [0, 0, 0, 1])
            s = nodes[node].get('scale', [1, 1, 1])
            if path_name == 'rotation':
                norm = math.sqrt(sum(v * v for v in value)) or 1.0
                r = [v / norm for v in value]
            elif path_name == 'translation':
                t = list(value)
            else:
                s = list(value)
            locals_[node] = mat_mul(mat_mul(translation(*t), from_quat(*r)), scale(*s))

        world = [None] * len(nodes)
        def resolve(index):
            if world[index] is not None:
                return world[index]
            parent = -1
            for candidate, node in enumerate(nodes):
                if index in node.get('children', []):
                    parent = candidate
            world[index] = locals_[index] if parent < 0 else mat_mul(resolve(parent), locals_[index])
            return world[index]
        for index in range(len(nodes)):
            resolve(index)

        for leg, (joint, sole) in feet.items():
            palette = mat_mul(world[joint], [inverse_bind[joint][i] for i in range(16)])
            position = point(palette, sole)
            step = ''
            if leg in last:
                dx = position[0] - last[leg][0]
                dz = position[2] - last[leg][2]
                step = '%.3f m' % math.hypot(dx, dz)
                # A foot on the ground moves with the ground, which is still.
                if position[1] < 0.06:
                    planted[leg] = planted.get(leg, 0.0) + math.hypot(dx, dz)
            track[leg].append((position[2], position[1]))
            last[leg] = position
            print('%-6.2f %-8s (%6.3f, %6.3f) y=%5.3f  %s' % (time, leg, position[0], position[2], position[1], step))

    print()
    for leg, slip in planted.items():
        print('slip while planted, %s: %.3f m' % (leg, slip))
    # What the clip is worth: how far the foot travels along the ground between
    # its furthest forward and furthest back, which is the step, and the walking
    # speed that step implies when the clip plays at its own one second.
    # The real test. The engine walks the body forward at `speed` and plays the
    # clip at speed / stride; a foot on the ground must then stay where it is in
    # the world. Anything else is a skate, and the number below is how far it
    # skates, in metres, over one cycle.
    speed = float(sys.argv[2]) if len(sys.argv) > 2 else 1.30
    stride = 1.13   # 2 * STEP / STANCE from the clip: what a cycle actually covers
    rate = speed / stride
    dt = 1.0 / frames
    for leg in feet:
        travel = 0.0
        for index in range(1, len(track[leg])):
            previous_z, previous_y = track[leg][index - 1]
            current_z, current_y = track[leg][index]
            if previous_y < 0.05 and current_y < 0.05:
                # The body moved forward by speed * dt * rate; the foot moved
                # back by the clip. What is left is the slide.
                # One frame of the clip is dt / rate of a second of the world,
                # so the body advances speed * dt / rate in that frame.
                travel += abs((current_z - previous_z) + speed * dt / rate)
        print('world slip %s at %.2f m/s: %.3f m a cycle' % (leg, speed, travel))

    for leg in feet:
        forward = max(record[0] for record in track[leg])
        back = min(record[0] for record in track[leg])
        step = forward - back
        print('step %s: %.3f m   -> %.2f m/s at 1 cycle/s, %.2f m/s at 1.5' %
              (leg, step, step / 0.6, step / 0.6 * 1.5))


if __name__ == '__main__':
    main()
