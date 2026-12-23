#!/usr/bin/env python3
"""Write a rigged person: scenes/player/person-<name>.glb.

The engine could read a skeleton and a clip before it could draw one; this file
is the other half. It builds a body - a head on a neck, a chest that narrows to a
waist, arms and legs that taper, hands and feet - one part per bone, with every
vertex bound to that one bone, and four clips: walk, idle, talk and smoke.

Rigid weights on purpose: a low-poly body has no skin to bend at the joint, so a
vertex belonging to one bone is exactly right, and a limb that overlaps its
neighbour at the joint leaves no gap when it swings.

Three materials - skin, cloth and shoe - so the figure reads as a person at
twenty metres and not as one grey block. The cigarette is a two-centimetre box
weighted to the right forearm, so it is in the hand in every clip.

  tools/make-person-glb.py                       # writes the three default people
  tools/make-person-glb.py --out scenes/player/person-a.glb --shirt 0.24 0.31 0.52
"""
import argparse
import json
import math
import os
import struct

# ---- the skeleton -----------------------------------------------------------
# (name, parent, world position in the bind pose). The bind pose is a person
# standing with their arms down, facing +z, which is the way this engine's camera
# looks down a street.
BONES = [
    ("hips",      -1, (0.00, 0.95, 0.0)),
    ("spine",      0, (0.00, 1.10, 0.0)),
    ("chest",      1, (0.00, 1.28, 0.0)),
    ("head",       2, (0.00, 1.50, 0.0)),
    ("upperArm.L", 2, (0.21, 1.40, 0.0)),
    ("lowerArm.L", 4, (0.24, 1.10, 0.0)),
    ("upperArm.R", 2, (-0.21, 1.40, 0.0)),
    ("lowerArm.R", 6, (-0.24, 1.10, 0.0)),
    ("upperLeg.L", 0, (0.10, 0.92, 0.0)),
    ("lowerLeg.L", 8, (0.10, 0.52, 0.0)),
    ("upperLeg.R", 0, (-0.10, 0.92, 0.0)),
    ("lowerLeg.R", 10, (-0.10, 0.52, 0.0)),
    # An ankle each. Without one the foot is welded to the shin, and a foot that
    # cannot roll can only slide: heel strike and toe-off are the ankle's job.
    ("foot.L", 9, (0.10, 0.09, 0.0)),
    ("foot.R", 11, (-0.10, 0.09, 0.0)),
]
BONE_INDEX = {name: index for index, (name, _, _) in enumerate(BONES)}

SKIN, CLOTH, TROUSER, SHOE, PAPER = 0, 1, 2, 3, 4


def taper(bottom, bottom_half, top, top_half):
    """A box whose top face is a different size from its bottom face: a chest
    that narrows to a waist, a thigh that narrows to a knee."""
    (bx, by, bz), (bhx, bhz) = bottom, bottom_half
    (tx, ty, tz), (thx, thz) = top, top_half
    low = [(bx - bhx, by, bz - bhz), (bx + bhx, by, bz - bhz), (bx + bhx, by, bz + bhz), (bx - bhx, by, bz + bhz)]
    high = [(tx - thx, ty, tz - thz), (tx + thx, ty, tz - thz), (tx + thx, ty, tz + thz), (tx - thx, ty, tz + thz)]
    return [
        ((0.0, 0.0, 1.0), [low[3], low[2], high[2], high[3]]),
        ((0.0, 0.0, -1.0), [low[1], low[0], high[0], high[1]]),
        ((1.0, 0.0, 0.0), [low[2], low[1], high[1], high[2]]),
        ((-1.0, 0.0, 0.0), [low[0], low[3], high[3], high[0]]),
        ((0.0, 1.0, 0.0), [high[3], high[2], high[1], high[0]]),
        ((0.0, -1.0, 0.0), [low[0], low[1], low[2], low[3]]),
    ]


def box(centre, half):
    return taper((centre[0], centre[1] - half[1], centre[2]), (half[0], half[2]),
                 (centre[0], centre[1] + half[1], centre[2]), (half[0], half[2]))


def limb(bottom, top, bottom_radius, top_radius, sides=8):
    """A tapered tube between two points, used for arms and legs."""
    (bx, by, bz), (tx, ty, tz) = bottom, top
    dx, dy, dz = tx - bx, ty - by, tz - bz
    length = math.sqrt(dx * dx + dy * dy + dz * dz)
    if length <= 0.0:
        return []
    # Any pair of axes across the limb will do; the vertical one is the common case.
    if abs(dy) > 0.9 * length:
        ux, uy, uz = 1.0, 0.0, 0.0
    else:
        ux, uy, uz = 0.0, 1.0, 0.0
    # v = normalise(cross(direction, u))
    vx = dy * uz - dz * uy
    vy = dz * ux - dx * uz
    vz = dx * uy - dy * ux
    vlen = math.sqrt(vx * vx + vy * vy + vz * vz)
    vx, vy, vz = vx / vlen, vy / vlen, vz / vlen
    # u = cross(v, direction)
    ux = vy * dz - vz * dy
    uy = vz * dx - vx * dz
    uz = vx * dy - vy * dx
    ulen = math.sqrt(ux * ux + uy * uy + uz * uz)
    ux, uy, uz = ux / ulen, uy / ulen, uz / ulen

    quads = []
    for i in range(sides):
        a0 = 2.0 * math.pi * i / sides
        a1 = 2.0 * math.pi * (i + 1) / sides
        def ring_point(cx, cy, cz, radius, angle):
            ca, sa = math.cos(angle), math.sin(angle)
            return (cx + (ux * ca + vx * sa) * radius,
                    cy + (uy * ca + vy * sa) * radius,
                    cz + (uz * ca + vz * sa) * radius)
        b0 = ring_point(bx, by, bz, bottom_radius, a0)
        b1 = ring_point(bx, by, bz, bottom_radius, a1)
        t0 = ring_point(tx, ty, tz, top_radius, a0)
        t1 = ring_point(tx, ty, tz, top_radius, a1)
        mid = (a0 + a1) * 0.5
        ca, sa = math.cos(mid), math.sin(mid)
        normal = (ux * ca + vx * sa, uy * ca + vy * sa, uz * ca + vz * sa)
        quads.append((normal, [b0, b1, t1, t0]))
    return quads


def sphere(centre, radius, segments=10, rings=7, phi_max=math.pi):
    quads = []
    for r in range(rings):
        phi0 = phi_max * r / rings
        phi1 = phi_max * (r + 1) / rings
        for s in range(segments):
            theta0 = 2.0 * math.pi * s / segments
            theta1 = 2.0 * math.pi * (s + 1) / segments

            def point(phi, theta):
                return (centre[0] + radius * math.sin(phi) * math.sin(theta),
                        centre[1] + radius * math.cos(phi),
                        centre[2] + radius * math.sin(phi) * math.cos(theta))
            p0 = point(phi0, theta0)
            p1 = point(phi0, theta1)
            p2 = point(phi1, theta1)
            p3 = point(phi1, theta0)
            mid = ((phi0 + phi1) * 0.5, (theta0 + theta1) * 0.5)
            n = (math.sin(mid[0]) * math.sin(mid[1]), math.cos(mid[0]), math.sin(mid[0]) * math.cos(mid[1]))
            quads.append((n, [p0, p1, p2, p3]))
    return quads


def parts():
    """(bone, material, quads) for every piece of the body."""
    out = []
    # Head and neck.
    out.append(("head", SKIN, sphere((0.0, 1.60, 0.0), 0.105, 12, 8)))
    # A small jaw, not a second sphere on the face: at this size a nose is a
    # lump that reads as a hole, and the silhouette of the head is what carries.
    out.append(("head", SKIN, sphere((0.0, 1.565, 0.035), 0.072, 10, 5)))
    out.append(("head", TROUSER, sphere((0.0, 1.60, -0.006), 0.118, 12, 4, math.pi * 0.46)))  # hair
    out.append(("chest", SKIN, limb((0.0, 1.47, 0.0), (0.0, 1.53, 0.0), 0.048, 0.042, 8)))
    # Torso: three tapered segments, waist to shoulders.
    out.append(("hips", CLOTH, taper((0.0, 0.88, 0.0), (0.145, 0.095), (0.0, 1.08, 0.0), (0.145, 0.098))))
    out.append(("spine", CLOTH, taper((0.0, 1.08, 0.0), (0.145, 0.098), (0.0, 1.28, 0.0), (0.175, 0.105))))
    out.append(("chest", CLOTH, taper((0.0, 1.28, 0.0), (0.175, 0.105), (0.0, 1.45, 0.0), (0.195, 0.105))))
    # Shoulders, arms, hands.
    for side, sign in (("L", 1.0), ("R", -1.0)):
        out.append(("upperArm." + side, CLOTH, sphere((sign * 0.195, 1.40, 0.0), 0.062, 8, 5)))
        out.append(("upperArm." + side, CLOTH,
                    limb((sign * 0.21, 1.40, 0.0), (sign * 0.235, 1.11, 0.0), 0.055, 0.043)))
        out.append(("lowerArm." + side, SKIN,
                    limb((sign * 0.235, 1.11, 0.0), (sign * 0.245, 0.84, 0.0), 0.043, 0.033)))
        out.append(("lowerArm." + side, SKIN, box((sign * 0.245, 0.795, 0.01), (0.037, 0.055, 0.028))))
        # Thigh, shin, foot.
        out.append(("upperLeg." + side, TROUSER,
                    limb((sign * 0.10, 0.94, 0.0), (sign * 0.10, 0.54, 0.0), 0.088, 0.062)))
        out.append(("lowerLeg." + side, TROUSER,
                    limb((sign * 0.10, 0.54, 0.0), (sign * 0.10, 0.09, 0.0), 0.060, 0.043)))
        out.append(("foot." + side, SHOE, box((sign * 0.10, 0.045, 0.045), (0.052, 0.045, 0.115))))
    # The cigarette: a two-centimetre box in the right hand, held in every clip.
    out.append(("lowerArm.R", PAPER, box((-0.245, 0.755, 0.075), (0.008, 0.008, 0.042))))
    return out


def build():
    positions, normals, uvs = [], [], []
    indices = {SKIN: [], CLOTH: [], TROUSER: [], SHOE: [], PAPER: []}
    joints, weights = [], []
    for bone, material, quads in parts():
        joint = BONE_INDEX[bone]
        for normal, corners in quads:
            base = len(positions) // 3
            for k, corner in enumerate(corners):
                positions.extend(corner)
                normals.extend(normal)
                uvs.extend([(0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)][k])
                joints.extend([joint, 0, 0, 0])
                weights.extend([1.0, 0.0, 0.0, 0.0])
            indices[material].extend([base, base + 1, base + 2, base, base + 2, base + 3])
    return positions, normals, uvs, joints, weights, indices


def quat_x(degrees):
    half = math.radians(degrees) * 0.5
    return (math.sin(half), 0.0, 0.0, math.cos(half))


def quat_y(degrees):
    half = math.radians(degrees) * 0.5
    return (0.0, math.sin(half), 0.0, math.cos(half))


def quat_z(degrees):
    half = math.radians(degrees) * 0.5
    return (0.0, 0.0, math.sin(half), math.cos(half))


def qmul(a, b):
    """a then b, both (x, y, z, w)."""
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by,
            aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw,
            aw * bw - ax * bx - ay * by - az * bz)


def quat_xy(x_degrees, y_degrees):
    return qmul(quat_y(y_degrees), quat_x(x_degrees))


# The pose the idle clip stands in at its first frame. Every talking and listening
# clip starts and ends here, and animates every bone this list names, because a
# clip that leaves a bone alone leaves it at the bind pose: switching from idle to
# talk would snap the arms and the soft knee back to the file's own pose. Starting
# and ending on the same numbers is what makes the change of clip invisible.
STANDING = {
    "hips": (0.0, 0.0, 3.5),
    "spine": (2.0, 0.0, 0.0),
    "chest": (1.5, 0.0, 0.0),
    "head": (0.0, 9.0, 0.0),
    "upperArm.L": (-3.0, 0.0, 0.0),
    "lowerArm.L": (-10.0, 0.0, 0.0),
    "upperArm.R": (3.0, 0.0, 0.0),
    "lowerArm.R": (-8.0, 0.0, 0.0),
    "upperLeg.L": (-2.0, 0.0, 0.0),
    "lowerLeg.L": (-2.0, 0.0, 0.0),
    "upperLeg.R": (3.0, 0.0, 0.0),
    "lowerLeg.R": (-8.0, 0.0, 0.0),
}
STANDING_HIPS_Y = 0.935


def pose(name, duration, moves):
    """A clip that leaves and returns to the standing pose.

    moves maps a bone to [(seconds, (x, y, z) degrees)], the middle of the
    gesture. The first and last key of every bone are the standing pose, so a
    switch to or from idle has nothing to pop.
    """
    rotations = []
    for bone, base in STANDING.items():
        keys = [(0.0, base)] + list(moves.get(bone, [])) + [(duration, base)]
        rotations.append((bone, [(t, qmul(qmul(quat_z(z), quat_y(y)), quat_x(x)))
                                 for t, (x, y, z) in keys], "rotation"))
    translations = [("hips", [(0.0, (0.0, STANDING_HIPS_Y, 0.0)),
                              (duration, (0.0, STANDING_HIPS_Y, 0.0))], "translation")]
    return clip(name, duration, rotations, translations)


def clip(name, duration, rotation_tracks, translation_tracks=None):
    samplers, channels = [], []

    def add(track, components):
        times = [round(key[0], 4) for key in track[1]]
        values = []
        for _, value in track[1]:
            values.extend(value)
        samplers.append({"times": times, "values": values, "components": components})
        channels.append({"node": BONE_INDEX[track[0]], "path": track[2], "sampler": len(samplers) - 1})

    for track in rotation_tracks:
        add(track, 4)
    for track in (translation_tracks or []):
        add(track, 3)
    return {"name": name, "duration": duration, "samplers": samplers, "channels": channels}


HIP_LIFT = float(os.environ.get("HIP_LIFT", "0.22"))


def walk_clip():
    """A walk cycle solved from the foot, not posed by eye.

    The problem with posing a walk out of angles is that the foot goes wherever
    the angles put it, and the ground does not care: a planted foot that drifts
    is a skate, and no amount of tweaking hides it. So the foot is the input.
    During stance it travels backwards at a constant rate - exactly the ground
    the body covers - and during swing it arcs forward. The hip and the knee are
    then solved from where the foot has to be, which is a two-bone problem with
    one answer.

    Stance is 60% of the cycle, which is what a walk is: two feet on the ground
    for part of it, one foot for the rest.
    """
    L1, L2 = 0.40, 0.43          # thigh, shin, from the skeleton
    HIP_Y, ANKLE_Y = 0.92, 0.09
    STEP = 0.30                  # half the ground a foot covers while planted
    STANCE = 0.60

    def solve(z_target, lift, ankle_offset, hip_y):
        dz = z_target
        # The swing foot has to leave the ground, or it slides forward through
        # the pavement on its way back to the front - the skate the eye catches
        # long before it can name it.
        dy = (ANKLE_Y + lift) - hip_y
        distance = math.sqrt(dz * dz + dy * dy)
        distance = max(0.08, min(distance, L1 + L2 - 0.002))
        cos_hip = (L1 * L1 + distance * distance - L2 * L2) / (2.0 * L1 * distance)
        cos_hip = max(-1.0, min(1.0, cos_hip))
        hip_offset = math.acos(cos_hip)
        cos_knee = (L1 * L1 + L2 * L2 - distance * distance) / (2.0 * L1 * L2)
        cos_knee = max(-1.0, min(1.0, cos_knee))
        knee = math.pi - math.acos(cos_knee)
        # Two solutions put the ankle where it is asked for: knee forward or knee
        # back. A person's knee goes forward, which is the one where the thigh is
        # rotated *towards* the target rather than past it.
        line = math.atan2(dz, -dy)
        hip = line - hip_offset
        # Mat4::RotationX turns a downward limb towards -z, so a leg swung
        # forward is a negative angle here. The knee bends the other way, and the
        # ankle points the toe down on a positive angle.
        return -math.degrees(hip), math.degrees(knee), -ankle_offset

    def foot_path(phase):
        """Where the ankle is, and what the ankle is doing, at this phase."""
        if phase < STANCE:
            blend = phase / STANCE
            z = STEP * (1.0 - 2.0 * blend)
            if blend < 0.12:
                ankle = 8.0 - 30.0 * (blend / 0.12)
            elif blend > 0.80:
                ankle = -18.0 * ((blend - 0.80) / 0.20)
            else:
                ankle = 0.0
            return z, 0.0, ankle
        blend = (phase - STANCE) / (1.0 - STANCE)
        z = -STEP + 2.0 * STEP * blend
        lift = math.sin(math.pi * blend) * 0.11
        return z, lift, -6.0 + 14.0 * blend

    def hip_height(phase):
        # The same curve the hips translation uses below: the leg can only reach
        # the ground from the height the hips are actually at.
        HL = float(os.environ.get("HIP_LIFT", "0.22"))
        table = [(0.0, 0.80 + HL), (0.15, 0.79 + HL), (0.30, 0.833 + HL), (0.5, 0.80 + HL),
                 (0.65, 0.79 + HL), (0.80, 0.833 + HL), (1.0, 0.80 + HL)]
        for i in range(len(table) - 1):
            t0, y0 = table[i]
            t1, y1 = table[i + 1]
            if t0 <= phase <= t1:
                blend = 0.0 if t1 == t0 else (phase - t0) / (t1 - t0)
                return y0 + (y1 - y0) * blend
        return table[-1][1]

    keys = []
    steps = 12
    for i in range(steps + 1):
        phase = i / steps
        z, lift, ankle = foot_path(phase % 1.0)
        hip, knee, ankle_angle = solve(z, lift, ankle, hip_height(phase % 1.0))
        keys.append((round(phase, 4), hip, knee, ankle_angle))

    rotations, translations = [], []
    for side, offset in (("L", 0.0), ("R", 0.5)):
        shifted = []
        for phase, hip, knee, ankle_angle in keys:
            if phase >= 1.0:
                continue
            shifted.append(((phase + offset) % 1.0, hip, knee, ankle_angle))
        shifted.sort()
        shifted.append((1.0, shifted[0][1], shifted[0][2], shifted[0][3]))
        rotations.append(("upperLeg." + side, [(p, quat_x(hip)) for p, hip, _, _ in shifted], "rotation"))
        rotations.append(("lowerLeg." + side, [(p, quat_x(knee)) for p, _, knee, _ in shifted], "rotation"))
        rotations.append(("foot." + side, [(p, quat_x(ankle)) for p, _, _, ankle in shifted], "rotation"))

    rotations += [
        ("upperArm.L", [(0.0, quat_x(22.0)), (0.5, quat_x(-22.0)), (1.0, quat_x(22.0))], "rotation"),
        ("upperArm.R", [(0.0, quat_x(-22.0)), (0.5, quat_x(22.0)), (1.0, quat_x(-22.0))], "rotation"),
        ("lowerArm.L", [(0.0, quat_x(16.0)), (0.5, quat_x(30.0)), (1.0, quat_x(16.0))], "rotation"),
        ("lowerArm.R", [(0.0, quat_x(30.0)), (0.5, quat_x(16.0)), (1.0, quat_x(30.0))], "rotation"),
        ("chest", [(0.0, quat_y(7.0)), (0.5, quat_y(-7.0)), (1.0, quat_y(7.0))], "rotation"),
        ("head", [(0.0, quat_y(-5.0)), (0.5, quat_y(5.0)), (1.0, quat_y(-5.0))], "rotation"),
        ("hips", [(0.0, quat_z(3.0)), (0.5, quat_z(-3.0)), (1.0, quat_z(3.0))], "rotation"),
        ("spine", [(0.0, quat_x(-4.0)), (1.0, quat_x(-4.0))], "rotation"),
    ]
    translations = [
        # The hips dip where the foot lands, because that is the only way the
        # leg reaches the ground out in front of it: at contact the hip is 0.78 m
        # over the ankle and the leg is 0.83 m long, so 0.30 m of step is what
        # the geometry allows.
        ("hips", [(0.0, (0.0, 0.80 + HIP_LIFT, 0.0)), (0.15, (0.0, 0.79 + HIP_LIFT, 0.0)),
                  (0.30, (0.0, 0.833 + HIP_LIFT, 0.0)), (0.5, (0.0, 0.80 + HIP_LIFT, 0.0)),
                  (0.65, (0.0, 0.79 + HIP_LIFT, 0.0)), (0.80, (0.0, 0.833 + HIP_LIFT, 0.0)),
                  (1.0, (0.0, 0.80 + HIP_LIFT, 0.0))],
         "translation"),
    ]
    return clip("walk", 1.0, rotations, translations)


def idle_clip():
    # Standing is not standing to attention: the weight is on one leg, the hip
    # drops on the other side, one knee is soft, the head drifts and the arms hang
    # a little away from the body.
    rotations = [
        ("hips", [(0.0, quat_z(3.5)), (3.0, quat_z(3.5))], "rotation"),
        ("spine", [(0.0, quat_x(2.0)), (1.5, quat_x(0.5)), (3.0, quat_x(2.0))], "rotation"),
        ("chest", [(0.0, quat_x(1.5)), (1.5, quat_x(-1.0)), (3.0, quat_x(1.5))], "rotation"),
        ("head", [(0.0, quat_y(9.0)), (1.0, quat_y(-5.0)), (2.0, quat_y(8.0)), (3.0, quat_y(9.0))], "rotation"),
        ("upperArm.L", [(0.0, quat_x(-3.0)), (1.5, quat_x(1.0)), (3.0, quat_x(-3.0))], "rotation"),
        ("upperArm.R", [(0.0, quat_x(3.0)), (1.5, quat_x(-1.0)), (3.0, quat_x(3.0))], "rotation"),
        ("lowerArm.L", [(0.0, quat_x(-10.0)), (3.0, quat_x(-10.0))], "rotation"),
        ("lowerArm.R", [(0.0, quat_x(-8.0)), (3.0, quat_x(-8.0))], "rotation"),
        ("upperLeg.L", [(0.0, quat_x(-2.0)), (3.0, quat_x(-2.0))], "rotation"),
        ("upperLeg.R", [(0.0, quat_x(3.0)), (3.0, quat_x(3.0))], "rotation"),
        ("lowerLeg.R", [(0.0, quat_x(-8.0)), (1.5, quat_x(-11.0)), (3.0, quat_x(-8.0))], "rotation"),
        ("lowerLeg.L", [(0.0, quat_x(-2.0)), (3.0, quat_x(-2.0))], "rotation"),
    ]
    translations = [
        ("hips", [(0.0, (0.0, 0.935, 0.0)), (3.0, (0.0, 0.935, 0.0))], "translation"),
    ]
    return clip("idle", 3.0, rotations, translations)


def talk_clip(variant="a"):
    """Talking, three ways, so two people in one conversation are not one motion.

    a: one hand, small and quick, the head nodding with the hand.
    b: both hands, faster nods, the chest turning with the words.
    c: slower and wider, one long sweep of the left arm, weight moving across.
    """
    if variant == "b":
        moves = {
            "head": [(0.3, (4.0, 9.0, 0.0)), (0.7, (-3.0, 6.0, 0.0)), (1.1, (6.0, 10.0, 0.0)),
                     (1.6, (0.0, 8.0, 0.0)), (2.1, (5.0, 11.0, 0.0)), (2.5, (-1.0, 7.0, 0.0))],
            "chest": [(0.3, (1.5, -3.0, 0.0)), (1.1, (1.5, 2.0, 0.0)), (2.1, (1.5, -2.0, 0.0))],
            "upperArm.L": [(0.3, (-24.0, 0.0, -10.0)), (1.1, (-30.0, 0.0, -12.0)), (1.6, (-12.0, 0.0, -5.0)), (2.1, (-22.0, 0.0, -9.0))],
            "lowerArm.L": [(0.3, (-92.0, 0.0, 0.0)), (1.1, (-108.0, 0.0, 0.0)), (1.6, (-52.0, 0.0, 0.0)), (2.1, (-86.0, 0.0, 0.0))],
            "upperArm.R": [(0.3, (-20.0, 0.0, 9.0)), (1.1, (-27.0, 0.0, 11.0)), (1.6, (-10.0, 0.0, 4.0)), (2.1, (-21.0, 0.0, 8.0))],
            "lowerArm.R": [(0.3, (-84.0, 0.0, 0.0)), (1.1, (-102.0, 0.0, 0.0)), (1.6, (-46.0, 0.0, 0.0)), (2.1, (-80.0, 0.0, 0.0))],
        }
        return pose("talk", 2.8, moves)
    if variant == "c":
        moves = {
            "head": [(0.6, (3.0, 7.0, 0.0)), (1.4, (-2.0, 5.0, 0.0)), (2.2, (4.0, 8.0, 0.0))],
            "chest": [(0.6, (1.5, 4.0, 0.0)), (1.4, (1.5, -3.0, 0.0)), (2.2, (1.5, 2.0, 0.0))],
            "hips": [(0.6, (0.0, 0.0, 5.0)), (1.4, (0.0, 0.0, 2.0)), (2.2, (0.0, 0.0, 4.5))],
            "upperArm.L": [(0.6, (-30.0, 0.0, -22.0)), (1.4, (-38.0, 0.0, -30.0)), (2.2, (-16.0, 0.0, -14.0))],
            "lowerArm.L": [(0.6, (-108.0, 0.0, 0.0)), (1.4, (-126.0, 0.0, 0.0)), (2.2, (-80.0, 0.0, 0.0))],
        }
        return pose("talk", 3.2, moves)
    moves = {
        "head": [(0.35, (6.0, 9.0, 0.0)), (0.9, (-2.0, 7.0, 0.0)), (1.5, (5.0, 10.0, 0.0)), (2.0, (0.0, 8.0, 0.0))],
        "chest": [(0.35, (1.5, 2.0, 0.0)), (1.5, (1.5, -2.0, 0.0))],
        "upperArm.R": [(0.35, (-26.0, 0.0, 10.0)), (0.9, (-14.0, 0.0, 6.0)), (1.5, (-32.0, 0.0, 13.0)), (2.0, (-8.0, 0.0, 3.0))],
        "lowerArm.R": [(0.35, (-104.0, 0.0, 0.0)), (0.9, (-74.0, 0.0, 0.0)), (1.5, (-120.0, 0.0, 0.0)), (2.0, (-40.0, 0.0, 0.0))],
        "upperArm.L": [(0.9, (-10.0, 0.0, -4.0)), (1.5, (2.0, 0.0, 0.0))],
    }
    return pose("talk", 2.4, moves)


def listen_clip(variant="a"):
    """Listening: the head does the work, the body only shifts its weight.

    a: two short nods.
    b: one slow nod, the weight moving from one leg to the other.
    c: a nod, a glance away and back.
    """
    if variant == "b":
        moves = {
            "head": [(0.8, (7.0, 9.0, 0.0)), (1.6, (1.0, 7.0, 0.0)), (2.2, (4.0, 9.0, 0.0))],
            "hips": [(0.8, (0.0, 0.0, 4.5)), (1.6, (0.0, 0.0, 2.5)), (2.2, (0.0, 0.0, 4.0))],
            "chest": [(0.8, (2.5, 0.0, 0.0)), (1.6, (1.0, 0.0, 0.0))],
        }
        return pose("listen", 3.0, moves)
    if variant == "c":
        moves = {
            "head": [(0.4, (6.0, 9.0, 0.0)), (0.8, (1.0, 0.0, 0.0)), (1.4, (5.0, 3.0, 0.0))],
            "chest": [(0.4, (2.0, 0.0, 0.0)), (1.4, (1.0, -1.0, 0.0))],
            "upperArm.L": [(1.0, (-4.0, 0.0, 0.0))],
        }
        return pose("listen", 2.2, moves)
    moves = {
        "head": [(0.5, (5.0, 9.0, 0.0)), (0.9, (0.0, 7.0, 0.0)), (1.3, (6.0, 8.0, 0.0)),
                 (1.7, (0.0, 6.0, 0.0)), (2.1, (3.0, 8.0, 0.0))],
        "chest": [(0.5, (2.0, 0.0, 0.0)), (1.7, (1.0, 0.0, 0.0))],
    }
    return pose("listen", 2.6, moves)


def smoke_clip():
    # Standing, right hand up at the face, the cigarette going to the mouth and
    # back down. The left arm hangs. Nothing else moves but the head.
    rotations = [
        ("upperArm.R", [(0.0, quat_x(-62.0)), (1.2, quat_x(-72.0)), (2.4, quat_x(-58.0)),
                        (3.6, quat_x(-70.0)), (4.8, quat_x(-62.0))], "rotation"),
        ("lowerArm.R", [(0.0, quat_x(-96.0)), (1.2, quat_x(-112.0)), (2.4, quat_x(-88.0)),
                        (3.6, quat_x(-108.0)), (4.8, quat_x(-96.0))], "rotation"),
        ("head", [(0.0, quat_x(4.0)), (1.2, quat_x(10.0)), (2.4, quat_x(2.0)),
                  (3.6, quat_x(9.0)), (4.8, quat_x(4.0))], "rotation"),
        ("chest", [(0.0, quat_y(-4.0)), (2.4, quat_y(-6.0)), (4.8, quat_y(-4.0))], "rotation"),
        ("upperArm.L", [(0.0, quat_x(-4.0)), (2.4, quat_x(2.0)), (4.8, quat_x(-4.0))], "rotation"),
    ]
    return clip("smoke", 4.8, rotations)


class Blob:
    def __init__(self):
        self.data = bytearray()
        self.views = []

    def add(self, payload, target=None):
        while len(self.data) % 4:
            self.data.append(0)
        offset = len(self.data)
        self.data.extend(payload)
        view = {"buffer": 0, "byteOffset": offset, "byteLength": len(payload)}
        if target is not None:
            view["target"] = target
        self.views.append(view)
        return len(self.views) - 1


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="")
    parser.add_argument("--shirt", nargs=3, type=float, default=[0.24, 0.31, 0.52])
    parser.add_argument("--trousers", nargs=3, type=float, default=[0.16, 0.17, 0.21])
    parser.add_argument("--skin", nargs=3, type=float, default=[0.62, 0.46, 0.36])
    # Which talking and listening style this body gets. The clip inside the file is
    # still called "talk" and "listen", so the engine asks for it by name and
    # every body answers with its own motion.
    parser.add_argument("--talk", choices=["a", "b", "c"], default="a")
    parser.add_argument("--listen", choices=["a", "b", "c"], default="a")
    args = parser.parse_args()

    positions, normals, uvs, joints, weights, indices = build()
    blob = Blob()
    accessors = []

    def add_accessor(payload, component_type, count, kind, target=34962, minimum=None, maximum=None):
        view = blob.add(payload, target)
        accessor = {"bufferView": view, "componentType": component_type, "count": count, "type": kind}
        if minimum is not None:
            accessor["min"] = minimum
            accessor["max"] = maximum
        accessors.append(accessor)
        return len(accessors) - 1

    vertex_count = len(positions) // 3
    a_pos = add_accessor(struct.pack("<%df" % len(positions), *positions), 5126, vertex_count, "VEC3",
                         minimum=[min(positions[0::3]), min(positions[1::3]), min(positions[2::3])],
                         maximum=[max(positions[0::3]), max(positions[1::3]), max(positions[2::3])])
    a_nrm = add_accessor(struct.pack("<%df" % len(normals), *normals), 5126, vertex_count, "VEC3")
    a_uv = add_accessor(struct.pack("<%df" % len(uvs), *uvs), 5126, vertex_count, "VEC2")
    a_joints = add_accessor(struct.pack("<%dB" % len(joints), *joints), 5121, vertex_count, "VEC4")
    a_weights = add_accessor(struct.pack("<%df" % len(weights), *weights), 5126, vertex_count, "VEC4")

    materials = [
        {"name": "skin", "pbrMetallicRoughness": {
            "baseColorFactor": [args.skin[0], args.skin[1], args.skin[2], 1.0],
            "metallicFactor": 0.0, "roughnessFactor": 0.65}},
        {"name": "cloth", "pbrMetallicRoughness": {
            "baseColorFactor": [args.shirt[0], args.shirt[1], args.shirt[2], 1.0],
            "metallicFactor": 0.0, "roughnessFactor": 0.8}},
        {"name": "trousers", "pbrMetallicRoughness": {
            "baseColorFactor": [args.trousers[0], args.trousers[1], args.trousers[2], 1.0],
            "metallicFactor": 0.0, "roughnessFactor": 0.85}},
        {"name": "shoe", "pbrMetallicRoughness": {
            "baseColorFactor": [0.07, 0.07, 0.08, 1.0], "metallicFactor": 0.0, "roughnessFactor": 0.5}},
        {"name": "paper", "pbrMetallicRoughness": {
            "baseColorFactor": [0.92, 0.90, 0.86, 1.0], "metallicFactor": 0.0, "roughnessFactor": 0.9}},
    ]
    primitives = []
    for material, group in indices.items():
        if not group:
            continue
        a_index = add_accessor(struct.pack("<%dH" % len(group), *group), 5123, len(group), "SCALAR",
                               target=34963)
        primitives.append({"attributes": {"POSITION": a_pos, "NORMAL": a_nrm, "TEXCOORD_0": a_uv,
                                          "JOINTS_0": a_joints, "WEIGHTS_0": a_weights},
                           "indices": a_index, "material": material})

    # The matrices that undo the bind pose: every joint is a translation in the
    # bind pose, so its inverse is the same translation negated.
    inverse_bind = []
    for _, _, position in BONES:
        inverse_bind.extend([1.0, 0.0, 0.0, 0.0,
                             0.0, 1.0, 0.0, 0.0,
                             0.0, 0.0, 1.0, 0.0,
                             -position[0], -position[1], -position[2], 1.0])
    a_inverse = add_accessor(struct.pack("<%df" % len(inverse_bind), *inverse_bind), 5126, len(BONES), "MAT4")

    nodes = []
    for index, (name, parent, position) in enumerate(BONES):
        local = list(position)
        if parent >= 0:
            base = BONES[parent][2]
            local = [position[0] - base[0], position[1] - base[1], position[2] - base[2]]
        nodes.append({"name": name, "translation": local})
    children = {index: [] for index in range(len(BONES))}
    for index, (_, parent, _) in enumerate(BONES):
        if parent >= 0:
            children[parent].append(index)
    for index, kids in children.items():
        if kids:
            nodes[index]["children"] = kids
    mesh_node = len(nodes)
    nodes.append({"name": "body", "mesh": 0, "skin": 0})

    gltf_animations = []
    for animation in [walk_clip(), idle_clip(), talk_clip(args.talk), listen_clip(args.listen), smoke_clip()]:
        samplers = []
        for sampler in animation["samplers"]:
            times = sampler["times"]
            values = sampler["values"]
            a_time = add_accessor(struct.pack("<%df" % len(times), *times), 5126, len(times), "SCALAR",
                                  minimum=[min(times)], maximum=[max(times)])
            kind = "VEC4" if sampler["components"] == 4 else "VEC3"
            a_value = add_accessor(struct.pack("<%df" % len(values), *values), 5126,
                                   len(values) // sampler["components"], kind)
            samplers.append({"input": a_time, "output": a_value, "interpolation": "LINEAR"})
        gltf_animations.append({"name": animation["name"], "samplers": samplers,
                                "channels": [{"sampler": channel["sampler"],
                                              "target": {"node": channel["node"], "path": channel["path"]}}
                                             for channel in animation["channels"]]})

    gltf = {
        "asset": {"version": "2.0", "generator": "tools/make-person-glb.py"},
        "scene": 0,
        "scenes": [{"nodes": [0, mesh_node]}],
        "nodes": nodes,
        "meshes": [{"name": "body", "primitives": primitives}],
        "skins": [{"name": "rig", "joints": list(range(len(BONES))), "inverseBindMatrices": a_inverse,
                   "skeleton": 0}],
        "animations": gltf_animations,
        "materials": materials,
        "buffers": [{"byteLength": len(blob.data)}],
        "bufferViews": blob.views,
        "accessors": accessors,
    }

    document = json.dumps(gltf, separators=(",", ":")).encode()
    while len(document) % 4:
        document += b" "
    binary = bytes(blob.data)
    while len(binary) % 4:
        binary += b"\0"
    out = struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(document) + 8 + len(binary))
    out += struct.pack("<II", len(document), 0x4E4F534A) + document
    out += struct.pack("<II", len(binary), 0x004E4942) + binary

    path = args.out or "scenes/player/person.glb"
    open(path, "wb").write(out)
    print("%s %d bytes, %d vertices, %d triangles, %d joints, %d clips" %
          (path, len(out), vertex_count, len(positions) // 9, len(BONES), len(gltf_animations)))


if __name__ == "__main__":
    main()
