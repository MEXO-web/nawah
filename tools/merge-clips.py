#!/usr/bin/env python3
"""Put a character's skin and an animation library's clips in one glTF binary.

The engine plays a clip from the model's own file: Model::FindClip walks that
model's animation list. Quaternius ships the bodies in one pack and the clips in
another, so a body with a walk needs the two joined before the engine can see it.

The two files share a skeleton by name - the animation library is authored on
the same UE-style rig (pelvis, spine_01, upperarm_l) the base characters are
rigged with - so this is a name-mapped merge, not a retarget: every channel is
pointed at the node with the same name in the character, and a channel whose
bone does not exist in the character is dropped rather than left pointing at
whatever sits at that index.

  tools/merge-clips.py --body male.gltf --clips ual1.glb --out person-male.glb
  tools/merge-clips.py --body male.gltf --clips ual1.glb --only Walk_Loop,Idle_Loop
"""
import argparse
import json
import os
import struct
import sys

GLB_MAGIC = 0x46546C67
CHUNK_JSON = 0x4E4F534A
CHUNK_BIN = 0x004E4942


def align4(n):
    return (n + 3) & ~3


def read_gltf(path):
    """A .gltf plus its .bin, or a .glb. Returns (json, binary) with the binary
    being the file's own buffer 0 (the only one either pack uses)."""
    with open(path, 'rb') as f:
        head = f.read(4)
    if head == b'glTF':
        with open(path, 'rb') as f:
            data = f.read()
        off = 12
        js, binary = None, b''
        while off + 8 <= len(data):
            length, kind = struct.unpack_from('<II', data, off)
            off += 8
            chunk = data[off:off + length]
            off += length
            if kind == CHUNK_JSON:
                js = json.loads(chunk)
            elif kind == CHUNK_BIN:
                binary = chunk
        if js is None:
            raise SystemExit('%s: no JSON chunk' % path)
        return js, binary

    js = json.load(open(path))
    binary = b''
    buffers = js.get('buffers') or []
    if buffers:
        uri = buffers[0].get('uri', '')
        if uri.startswith('data:'):
            import base64
            binary = base64.b64decode(uri.split(',', 1)[1])
        elif uri:
            with open(os.path.join(os.path.dirname(path), uri), 'rb') as f:
                binary = f.read()
    return js, binary


def write_glb(path, js, binary):
    text = json.dumps(js, separators=(',', ':')).encode('utf-8')
    text += b' ' * (align4(len(text)) - len(text))
    binary = binary + b'\x00' * (align4(len(binary)) - len(binary))
    total = 12 + 8 + len(text) + (8 + len(binary) if binary else 0)
    with open(path, 'wb') as f:
        f.write(struct.pack('<III', GLB_MAGIC, 2, total))
        f.write(struct.pack('<II', len(text), CHUNK_JSON))
        f.write(text)
        if binary:
            f.write(struct.pack('<II', len(binary), CHUNK_BIN))
            f.write(binary)


def merge(body_path, clips_path, out_path, only=None):
    body, body_bin = read_gltf(body_path)
    clips, clips_bin = read_gltf(clips_path)

    body = json.loads(json.dumps(body))  # deep copy; the input stays untouched
    body_nodes = [n.get('name', '') for n in body.get('nodes', [])]
    index_by_name = {}
    for i, name in enumerate(body_nodes):
        if name and name not in index_by_name:
            index_by_name[name] = i
    clip_nodes = [n.get('name', '') for n in clips.get('nodes', [])]

    accessor_base = len(body.get('accessors', []))
    view_base = len(body.get('bufferViews', []))
    bin_base = align4(len(body_bin))

    body.setdefault('accessors', [])
    body.setdefault('bufferViews', [])
    for view in clips.get('bufferViews', []):
        copy = dict(view)
        copy['buffer'] = 0
        copy['byteOffset'] = copy.get('byteOffset', 0) + bin_base
        body['bufferViews'].append(copy)
    for accessor in clips.get('accessors', []):
        copy = dict(accessor)
        if 'bufferView' in copy:
            copy['bufferView'] = copy['bufferView'] + view_base
        body['accessors'].append(copy)

    animations = body.setdefault('animations', [])
    added, dropped, kept_clips = 0, 0, []
    for animation in clips.get('animations', []):
        name = animation.get('name', '')
        if only and not any(name.endswith(want) or want in name for want in only):
            continue
        channels, samplers = [], []
        for channel in animation.get('channels', []):
            node = channel.get('target', {}).get('node')
            bone = clip_nodes[node] if isinstance(node, int) and node < len(clip_nodes) else ''
            target = index_by_name.get(bone)
            if target is None:
                dropped += 1
                continue
            channels.append({'sampler': channel['sampler'], 'target': {'node': target, 'path': channel['target']['path']}})
        if not channels:
            continue
        for sampler in animation.get('samplers', []):
            samplers.append({'input': sampler['input'] + accessor_base, 'output': sampler['output'] + accessor_base})
        animations.append({'name': name, 'channels': channels, 'samplers': samplers})
        kept_clips.append(name)
        added += 1

    combined = body_bin + b'\x00' * (bin_base - len(body_bin)) + clips_bin
    body['buffers'] = [{'byteLength': len(combined)}]
    if body.get('buffers'):
        body['buffers'][0].pop('uri', None)

    write_glb(out_path, body, combined)
    return {'clips': added, 'dropped_channels': dropped, 'names': kept_clips,
            'bytes': os.path.getsize(out_path), 'joints': len(body_nodes)}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--body', required=True, help='the character, .gltf or .glb')
    parser.add_argument('--clips', required=True, help='the animation file, .glb or .fbx-converted glb')
    parser.add_argument('--out', required=True)
    parser.add_argument('--only', default='', help='comma-separated clip name fragments to keep')
    args = parser.parse_args()
    only = [w.strip() for w in args.only.split(',') if w.strip()]
    result = merge(args.body, args.clips, args.out, only or None)
    print('%s: %d clips, %d channels dropped, %d bytes' % (args.out, result['clips'], result['dropped_channels'], result['bytes']))
    if result['clips'] == 0:
        print('no clip survived: the two files do not share a skeleton by name', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
