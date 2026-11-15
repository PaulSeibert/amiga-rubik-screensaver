#!/usr/bin/env python3
"""Reference model for the Amiga port: runs the REAL Cubie/rot90/_build_cube from rubik.py.

  ref_model.py RUBIK_PY gen N   -> N pseudo-random moves "axis layer dir" on stdout
  ref_model.py RUBIK_PY run     -> reads moves on stdin, prints the final state dump

rubik.py imports pygame/OpenGL at the top; they are stubbed so the file imports unchanged.
"""
import sys, types, argparse

FACE_IDX = {(1, 0, 0): 0, (-1, 0, 0): 1, (0, 1, 0): 2, (0, -1, 0): 3, (0, 0, 1): 4, (0, 0, -1): 5}


def load(path):
    for name in ("pygame", "pygame.locals", "OpenGL", "OpenGL.GL", "OpenGL.GLU"):
        sys.modules[name] = types.ModuleType(name)
    sys.modules["pygame.locals"].DOUBLEBUF = sys.modules["pygame.locals"].OPENGL = \
        sys.modules["pygame.locals"].RESIZABLE = 0
    mod = types.ModuleType("rubik_ref")
    mod.__dict__["__name__"] = "rubik_ref"
    exec(compile(open(path).read(), path, "exec"), mod.__dict__)
    return mod


def main():
    path, cmd = sys.argv[1], sys.argv[2]
    if cmd == "gen":
        n, s = int(sys.argv[3]), 12345
        for _ in range(n):
            s = (s * 1103515245 + 12345) & 0x7FFFFFFF
            axis = (s >> 8) % 3
            s = (s * 1103515245 + 12345) & 0x7FFFFFFF
            layer = (-2, 0, 2)[(s >> 8) % 3]
            s = (s * 1103515245 + 12345) & 0x7FFFFFFF
            d = (-1, 1)[(s >> 8) & 1]
            print(axis, layer, d)
        return
    m = load(path)
    r = m.Rubik(argparse.Namespace(size=3, speed=1.0, spin=True, wander=True))
    colour_idx = {v: FACE_IDX[k] for k, v in m.FACE_COLOR.items()}
    for line in sys.stdin:
        if not line.strip():
            continue
        axis, layer, d = map(int, line.split())
        r.move_axis, r.move_layer, r.move_dir = axis, layer, d
        r._finish_move()
    assert len(r.cubies) == 26
    for c in sorted(r.cubies, key=lambda c: c.pos):
        s = " ".join("%d=%d" % (FACE_IDX[k], colour_idx[v])
                     for k, v in sorted(c.stickers.items(), key=lambda kv: FACE_IDX[kv[0]]))
        print("%d %d %d: %s" % (c.pos + (s,)))


main()
