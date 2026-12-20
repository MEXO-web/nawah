#!/usr/bin/env python3
"""Pack a scene so it opens without the asset library.

The kit models in this repository name their textures by relative path into
Assets/Library, which is 1.8 GB of 1K and 4K originals. A packed scene carries
its own copy of just the textures it uses, resampled to the size the scene asks
for, and rewrites each model's image URIs to point at that copy. Geometry is not
duplicated: a model with no external texture is referenced where it already
lives.

    ./tools/pack-scene.py --scene scenes/street-real.nawah --out scenes/packed \
        --name corner --z-max 60

Prints what it copied and how big the result is.
"""
import argparse
import json
import os
import struct
import sys

from PIL import Image

GLB_MAGIC = 0x46546C67
JSON_CHUNK = 0x4E4F534A


def read_glb(path):
    raw = open(path, 'rb').read()
    magic, version, total = struct.unpack('<III', raw[:12])
    if magic != GLB_MAGIC:
        raise ValueError('%s is not a glb' % path)
    chunks = []
    offset = 12
    while offset + 8 <= total:
        length, kind = struct.unpack('<II', raw[offset:offset + 8])
        chunks.append((kind, raw[offset + 8:offset + 8 + length]))
        offset += 8 + length
    if not chunks or chunks[0][0] != JSON_CHUNK:
        raise ValueError('%s has no JSON chunk' % path)
    return json.loads(chunks[0][1]), chunks[1:]


def write_glb(path, document, rest):
    body = []
    encoded = json.dumps(document, separators=(',', ':')).encode('utf-8')
    encoded += b' ' * ((4 - len(encoded) % 4) % 4)
    body.append(struct.pack('<II', len(encoded), JSON_CHUNK) + encoded)
    for kind, data in rest:
        data = data + b'\0' * ((4 - len(data) % 4) % 4)
        body.append(struct.pack('<II', len(data), kind) + data)
    payload = b''.join(body)
    with open(path, 'wb') as handle:
        handle.write(struct.pack('<III', GLB_MAGIC, 2, 12 + len(payload)) + payload)


def texture_name(source):
    """A stable, collision-free name: the folder it came from plus its own name."""
    parts = os.path.normpath(source).split(os.sep)
    folder = parts[-2] if len(parts) > 1 else 'textures'
    return '%s_%s' % (folder, parts[-1])


def pack_texture(source, destination, max_size):
    image = Image.open(source)
    had_alpha = image.mode in ('RGBA', 'LA') or 'transparency' in image.info
    image = image.convert('RGBA' if had_alpha else 'RGB')
    width, height = image.size
    scale = min(1.0, float(max_size) / float(max(width, height)))
    if scale < 1.0:
        image = image.resize((max(1, int(round(width * scale))), max(1, int(round(height * scale)))),
                             Image.LANCZOS)
    image.save(destination, 'PNG', optimize=True)
    return image.size


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--scene', required=True)
    parser.add_argument('--out', required=True, help='directory for the packed scene')
    parser.add_argument('--name', required=True, help='name of the packed scene file')
    parser.add_argument('--z-max', type=float, default=None,
                        help='keep only placements with z below this')
    parser.add_argument('--z-min', type=float, default=None)
    parser.add_argument('--max-size', type=int, default=None,
                        help='override the texture.maxSize the scene asks for')
    parser.add_argument('--camera', default=None,
                        help='"x y z tx ty tz" to replace the scene camera')
    parser.add_argument('--header', default=None, help='comment block for the top of the scene')
    arguments = parser.parse_args()

    lines = open(arguments.scene).read().splitlines()
    max_size = arguments.max_size
    if max_size is None:
        for line in lines:
            parts = line.split()
            if parts and parts[0] == 'texture.maxSize':
                max_size = int(parts[1])
    if not max_size:
        max_size = 512

    os.makedirs(os.path.join(arguments.out, 'models'), exist_ok=True)
    os.makedirs(os.path.join(arguments.out, 'textures'), exist_ok=True)

    packed_textures = {}
    model_paths = {}
    kept = 0
    dropped = 0
    output = []

    if arguments.header:
        output.extend('#' + line if line else '#' for line in arguments.header.splitlines())
        output.append('')

    for line in lines:
        parts = line.split()
        if parts and parts[0] == 'model':
            source = parts[1]
            if 'at' in parts:
                z = float(parts[parts.index('at') + 3])
                if arguments.z_max is not None and z > arguments.z_max:
                    dropped += 1
                    continue
                if arguments.z_min is not None and z < arguments.z_min:
                    dropped += 1
                    continue
            kept += 1

            if source not in model_paths:
                document, rest = read_glb(source)
                images = [image for image in document.get('images', []) if 'uri' in image]
                if images:
                    rewritten = {}
                    for image in images:
                        resolved = os.path.normpath(os.path.join(os.path.dirname(source), image['uri']))
                        if resolved not in packed_textures:
                            name = texture_name(resolved)
                            destination = os.path.join(arguments.out, 'textures', name)
                            pack_texture(resolved, destination, max_size)
                            packed_textures[resolved] = name
                        rewritten[image['uri']] = '../textures/' + packed_textures[resolved]
                    for image in images:
                        image['uri'] = rewritten[image['uri']]
                    name = os.path.basename(source)
                    target = os.path.join(arguments.out, 'models', name)
                    write_glb(target, document, rest)
                    model_paths[source] = '%s/models/%s' % (arguments.out, name)
                else:
                    model_paths[source] = source
            output.append(line.replace('model ' + source, 'model ' + model_paths[source], 1))
            continue

        if arguments.camera and line.startswith('camera.position'):
            values = arguments.camera.split()
            output.append('camera.position %s %s %s' % tuple(values[0:3]))
            continue
        if arguments.camera and line.startswith('camera.target'):
            values = arguments.camera.split()
            output.append('camera.target %s %s %s' % tuple(values[3:6]))
            continue
        output.append(line)

    scene_path = os.path.join(arguments.out, arguments.name + '.nawah')
    open(scene_path, 'w').write('\n'.join(output) + '\n')

    texture_bytes = sum(os.path.getsize(os.path.join(arguments.out, 'textures', name))
                        for name in os.listdir(os.path.join(arguments.out, 'textures')))
    model_bytes = sum(os.path.getsize(os.path.join(arguments.out, 'models', name))
                      for name in os.listdir(os.path.join(arguments.out, 'models')))
    print('%s: %d placements kept, %d dropped' % (scene_path, kept, dropped))
    print('  models copied   %3d  %6.2f MB' % (len(os.listdir(os.path.join(arguments.out, 'models'))),
                                               model_bytes / 1e6))
    print('  textures packed %3d  %6.2f MB  (max %d px)' % (len(packed_textures),
                                                            texture_bytes / 1e6, max_size))
    print('  total           %6.2f MB' % ((texture_bytes + model_bytes) / 1e6))


if __name__ == '__main__':
    main()
