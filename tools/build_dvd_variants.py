"""Regenerate single-disc thick cases from the checked-in single case (Python 3, no dependencies)."""
import json
import math
from pathlib import Path
import struct

DVD = Path(__file__).resolve().parents[1] / 'libs/dvd'


class Glb:
    def __init__(self, stem):
        data = (DVD / (stem + '.glb')).read_bytes()
        end = 20 + struct.unpack_from('<I', data, 12)[0]
        self.doc = json.loads(data[20:end])
        self.binary = bytearray(data[end + 8:])

    def write(self, stem):
        self.doc['buffers'][0]['byteLength'] = len(self.binary)
        meta = json.dumps(self.doc, separators=(',', ':')).encode()
        meta += b' ' * (-len(meta) % 4)
        data = struct.pack('<I4s', len(meta), b'JSON') + meta
        data += struct.pack('<I4s', len(self.binary), b'BIN\0') + self.binary
        (DVD / (stem + '.glb')).write_bytes(struct.pack('<4sII', b'glTF', 2, len(data)+12) + data)

    def modify(self, index, fn):
        acc = self.doc['accessors'][index]
        view = self.doc['bufferViews'][acc['bufferView']]
        fmt = struct.Struct('<' + 'f' * int(acc['type'][-1]))
        assert acc['componentType'] == 5126 and 'byteStride' not in view
        points = []
        for i in range(acc['count']):
            offset = view.get('byteOffset', 0) + acc.get('byteOffset', 0) + i * fmt.size
            fmt.pack_into(self.binary, offset, *fn(*fmt.unpack_from(self.binary, offset)))
            points.append(fmt.unpack_from(self.binary, offset))
        if 'min' in acc:
            acc.update(min=list(map(min, zip(*points))), max=list(map(max, zip(*points))))


def build(lod, variant, extra, band):
    glb = Glb('dvd-' + lod)
    nodes = {n['name']: n for n in glb.doc['nodes']}
    if lod == 'detailed':
        span = nodes['front']['translation'][0] + extra
        nodes['front']['translation'][0] = span
        for name in ('back', 'disc'):
            nodes[name]['translation'][0] -= extra/2

    def uv(u, v):
        # Preserve the two hinge seams and the panel artwork independently.
        lo, hi = 0.476635, 0.525286
        left, right = (1-band)/2, (1+band)/2
        if u < lo:
            return u*left/lo, v
        if u > hi:
            return 1-(1-u)*left/(1-hi), v
        return left+(u-lo)*band/(hi-lo), v

    for name, node in nodes.items():
        for part in glb.doc['meshes'][node['mesh']]['primitives']:
            attrs = part['attributes']
            mat = glb.doc['materials'][part['material']]['name']
            if mat == 'pic':
                glb.modify(attrs['TEXCOORD_0'], uv)
            if name == 'spine':
                glb.modify(attrs['POSITION'], lambda x,y,z: (x+extra*min(1,max(0,(x-0.002)/0.0094142)),y,z))
            elif name in ('front', 'back') and mat == 'trans':
                # Extend the closing lips only, leaving the moulded disc seat intact.
                glb.modify(attrs['POSITION'], lambda x,y,z:
                           (x+math.copysign(extra/2,x) if abs(x)>0.00669 and
                            (abs(y)>0.088 or z < -0.129) else x,y,z))
            elif name == 'DVD_Shelf':
                glb.modify(attrs['POSITION'], lambda x,y,z: (x+extra/2*min(1,max(-1,x/0.0047071)),y,z))
    if lod == 'detailed':
        animation = glb.doc['animations'][0]
        for channel in animation['channels']:
            target = channel['target']
            if target['path']=='translation' and glb.doc['nodes'][target['node']]['name']=='front':
                glb.modify(animation['samplers'][channel['sampler']]['output'], lambda x,y,z: (span,y,z))
    glb.write(f'dvd-{lod}-{variant}')


if __name__ == '__main__':
    for level in ('detailed', 'shelf'):
        build(level, 'double', 0.013, 0.092)
        build(level, 'triple', 0.025, 0.152)
