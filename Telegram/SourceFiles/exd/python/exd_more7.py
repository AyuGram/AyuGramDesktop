import json
import math
import os
import sys
import threading
import time
import traceback
import weakref

import _extera
import android_views as av
import exd_java
import exd_java_more2 as m2
import exd_java_more3 as m3
import exd_java_more4 as m4
import exd_java_more5 as m5
import exd_view_ext as vx
from exd_java import JavaObject

_TICK = 16


def _native(name):
    return getattr(_extera, name, None)


def _later(action, delay=0):
    _extera.run_on_main(action, int(delay))


def _notify(listener, name, *args):
    if listener is not None:
        av.call_listener(listener, name, *args)


def _signed(color):
    color = int(color) & 0xFFFFFFFF
    return color - (1 << 32) if color >= 1 << 31 else color


# Matrix

_ONE = [1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0]


def _mul(a, b):
    return [sum(a[r * 3 + k] * b[k * 3 + c] for k in range(3)) for r in range(3) for c in range(3)]


def _move(dx, dy):
    return [1.0, 0.0, float(dx), 0.0, 1.0, float(dy), 0.0, 0.0, 1.0]


def _around(matrix, px, py):
    return _mul(_move(px, py), _mul(matrix, _move(-px, -py))) if px or py else matrix


def _scale(sx, sy, px=0, py=0):
    return _around([float(sx), 0.0, 0.0, 0.0, float(sy), 0.0, 0.0, 0.0, 1.0], float(px), float(py))


def _rotate(angle, px=0, py=0):
    turn = math.radians(float(angle))
    c, s = math.cos(turn), math.sin(turn)
    return _around([c, -s, 0.0, s, c, 0.0, 0.0, 0.0, 1.0], float(px), float(py))


def _skew(kx, ky, px=0, py=0):
    return _around([1.0, float(kx), 0.0, float(ky), 1.0, 0.0, 0.0, 0.0, 1.0], float(px), float(py))


def _box(rect):
    return [float(rect.left), float(rect.top), float(rect.right), float(rect.bottom)]


class Matrix(m2.Matrix):
    _java_name = "android.graphics.Matrix"
    MSCALE_X, MSKEW_X, MTRANS_X, MSKEW_Y, MSCALE_Y, MTRANS_Y, MPERSP_0, MPERSP_1, MPERSP_2 = range(9)

    class ScaleToFit:
        FILL = "FILL"
        START = "START"
        CENTER = "CENTER"
        END = "END"

    def __init__(self, other=None):
        self._values = list(other._values) if other is not None else list(_ONE)

    def set(self, other=None):
        self._values = list(other._values) if other is not None else list(_ONE)

    def reset(self):
        self._values = list(_ONE)

    def isIdentity(self):
        return self._values == _ONE

    def getValues(self, out):
        out[:] = list(self._values)

    def setValues(self, values):
        self._values = [float(v) for v in values][:9]

    def mapPoints(self, points, source=None, *args):
        values = list(source if source is not None else points)
        m = self._values
        for i in range(0, len(values) - 1, 2):
            x, y = values[i], values[i + 1]
            w = m[6] * x + m[7] * y + m[8] or 1.0
            points[i] = (m[0] * x + m[1] * y + m[2]) / w
            points[i + 1] = (m[3] * x + m[4] * y + m[5]) / w

    def mapRect(self, target, source=None):
        left, top, right, bottom = _box(source if source is not None else target)
        points = [left, top, right, top, right, bottom, left, bottom]
        self.mapPoints(points)
        target.left, target.top = min(points[::2]), min(points[1::2])
        target.right, target.bottom = max(points[::2]), max(points[1::2])
        return self._values[1] == 0 and self._values[3] == 0

    def mapRadius(self, radius):
        m = self._values
        return float(radius) * math.sqrt(abs(m[0] * m[4] - m[1] * m[3]))

    def invert(self, target):
        a, b, c, d, e, f, g, h, i = self._values
        det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g)
        if abs(det) < 1e-12:
            return False
        target._values = [v / det for v in (e * i - f * h, c * h - b * i, b * f - c * e,
                                            f * g - d * i, a * i - c * g, c * d - a * f,
                                            d * h - e * g, b * g - a * h, a * e - b * d)]
        return True

    def setRectToRect(self, source, target, fit="FILL"):
        sl, st, sr, sb = _box(source)
        tl, tt, tr, tb = _box(target)
        if sr == sl or sb == st:
            self.reset()
            return False
        sx, sy = (tr - tl) / (sr - sl), (tb - tt) / (sb - st)
        if fit != "FILL":
            sx = sy = min(sx, sy)
        dx, dy = tl - sl * sx, tt - st * sy
        if fit in ("CENTER", "END"):
            part = 0.5 if fit == "CENTER" else 1.0
            dx += (tr - tl - (sr - sl) * sx) * part
            dy += (tb - tt - (sb - st) * sy) * part
        self._values = [sx, 0.0, dx, 0.0, sy, dy, 0.0, 0.0, 1.0]
        return True

    def equals(self, other):
        return isinstance(other, Matrix) and other._values == self._values


def _matrix_methods():
    makers = {"Translate": _move, "Scale": _scale, "Rotate": _rotate, "Skew": _skew,
              "Concat": lambda other: list(other._values)}
    for name, maker in makers.items():
        if name != "Concat":
            setattr(Matrix, "set" + name, lambda self, *a, _m=maker: setattr(self, "_values", _m(*a)))

        def pre(self, *a, _m=maker):
            self._values = _mul(self._values, _m(*a))
            return True

        def post(self, *a, _m=maker):
            self._values = _mul(_m(*a), self._values)
            return True
        setattr(Matrix, "pre" + name, pre)
        setattr(Matrix, "post" + name, post)

    def concat(self, a, b):
        self._values = _mul(a._values, b._values)
        return True
    Matrix.setConcat = concat


_matrix_methods()


# Path

class Path(JavaObject):
    _java_name = "android.graphics.Path"

    class Direction:
        CW = "CW"
        CCW = "CCW"

    class FillType:
        WINDING = "WINDING"
        EVEN_ODD = "EVEN_ODD"
        INVERSE_WINDING = "INVERSE_WINDING"
        INVERSE_EVEN_ODD = "INVERSE_EVEN_ODD"

    def __init__(self, other=None):
        self._parts = [list(row) for row in other._parts] if other is not None else []
        self._fill = other._fill if other is not None else Path.FillType.WINDING
        self._last = tuple(other._last) if other is not None else (0.0, 0.0)

    def _add(self, kind, *values):
        self._parts.append([kind] + [float(v) if not isinstance(v, bool) else v for v in values])

    def set(self, other):
        Path.__init__(self, other)

    def reset(self):
        self._parts = []
        self._last = (0.0, 0.0)

    rewind = reset

    def isEmpty(self):
        return not self._parts

    def setFillType(self, value):
        self._fill = value

    def getFillType(self):
        return self._fill

    def moveTo(self, x, y):
        self._add("M", x, y)
        self._last = (float(x), float(y))

    def lineTo(self, x, y):
        if not self._parts:
            self._add("M", 0, 0)
        self._add("L", x, y)
        self._last = (float(x), float(y))

    def quadTo(self, x1, y1, x2, y2):
        self._add("Q", x1, y1, x2, y2)
        self._last = (float(x2), float(y2))

    def cubicTo(self, x1, y1, x2, y2, x3, y3):
        self._add("C", x1, y1, x2, y2, x3, y3)
        self._last = (float(x3), float(y3))

    def _shifted(self, values):
        x, y = self._last
        return [float(v) + (y if i % 2 else x) for i, v in enumerate(values)]

    def rMoveTo(self, *values):
        self.moveTo(*self._shifted(values))

    def rLineTo(self, *values):
        self.lineTo(*self._shifted(values))

    def rQuadTo(self, *values):
        self.quadTo(*self._shifted(values))

    def rCubicTo(self, *values):
        self.cubicTo(*self._shifted(values))

    def close(self):
        self._add("Z")

    @staticmethod
    def _rect(args):
        if hasattr(args[0], "left"):
            return _box(args[0]), list(args[1:])
        return [float(v) for v in args[:4]], list(args[4:])

    def addRect(self, *args):
        self._add("R", *self._rect(args)[0])

    def addOval(self, *args):
        self._add("O", *self._rect(args)[0])

    def addCircle(self, x, y, radius, *args):
        self._add("O", x - radius, y - radius, x + radius, y + radius)

    def addRoundRect(self, *args):
        rect, rest = self._rect(args)
        if rest and isinstance(rest[0], (list, tuple)) or rest and hasattr(rest[0], "__len__"):
            self._corners(rect, [float(v) for v in rest[0]])
        else:
            self._add("RR", *rect, float(rest[0]), float(rest[1]))

    def _corners(self, rect, radii):
        left, top, right, bottom = rect
        a, b, c, d = [(radii[i * 2], radii[i * 2 + 1]) for i in range(4)]
        self.moveTo(left + a[0], top)
        self.lineTo(right - b[0], top)
        self.quadTo(right, top, right, top + b[1])
        self.lineTo(right, bottom - c[1])
        self.quadTo(right, bottom, right - c[0], bottom)
        self.lineTo(left + d[0], bottom)
        self.quadTo(left, bottom, left, bottom - d[1])
        self.lineTo(left, top + a[1])
        self.quadTo(left, top, left + a[0], top)
        self.close()

    def arcTo(self, *args):
        rect, rest = self._rect(args)
        self._add("A", *rect, rest[0], rest[1], bool(rest[2]) if len(rest) > 2 else not self._parts)
        turn = math.radians(float(rest[0]) + float(rest[1]))
        self._last = ((rect[0] + rect[2]) / 2 + (rect[2] - rect[0]) / 2 * math.cos(turn),
                      (rect[1] + rect[3]) / 2 + (rect[3] - rect[1]) / 2 * math.sin(turn))

    def addArc(self, *args):
        rect, rest = self._rect(args)
        self._add("A", *rect, rest[0], rest[1], True)

    def _points(self):
        points = []
        for row in self._parts:
            values = row[1:]
            if row[0] == "A" or row[0] == "RR":
                values = values[:4]
            points += [(values[i], values[i + 1]) for i in range(0, len(values) - 1, 2)]
        return points

    def computeBounds(self, bounds, *args):
        points = self._points() or [(0.0, 0.0)]
        bounds.left, bounds.top = min(p[0] for p in points), min(p[1] for p in points)
        bounds.right, bounds.bottom = max(p[0] for p in points), max(p[1] for p in points)

    def _flat(self):
        out = []
        for row in self._parts:
            kind, v = row[0], row[1:]
            if kind == "R":
                out += [["M", v[0], v[1]], ["L", v[2], v[1]], ["L", v[2], v[3]], ["L", v[0], v[3]], ["Z"]]
            elif kind in ("O", "A", "RR"):
                cx, cy, rx, ry = (v[0] + v[2]) / 2, (v[1] + v[3]) / 2, (v[2] - v[0]) / 2, (v[3] - v[1]) / 2
                if kind == "RR":
                    other = Path()
                    other._corners(v[:4], [v[4], v[5]] * 4)
                    out += other._parts
                    continue
                start, sweep = (0.0, 360.0) if kind == "O" else (v[4], v[5])
                steps = max(8, int(abs(sweep) / 6))
                for i in range(steps + 1):
                    turn = math.radians(start + sweep * i / steps)
                    first = i == 0 and (kind == "O" or v[6] or not out)
                    out.append(["M" if first else "L", cx + rx * math.cos(turn), cy + ry * math.sin(turn)])
                if kind == "O":
                    out.append(["Z"])
            else:
                out.append(list(row))
        return out

    def transform(self, matrix, target=None):
        rows = self._flat()
        for row in rows:
            points = row[1:]
            matrix.mapPoints(points)
            row[1:] = points
        target = self if target is None else target
        target._parts = rows
        if target is not self:
            target._fill = self._fill
        last = [row for row in rows if len(row) > 2]
        target._last = tuple(last[-1][-2:]) if last else (0.0, 0.0)

    def offset(self, dx, dy, target=None):
        matrix = Matrix()
        matrix.setTranslate(dx, dy)
        self.transform(matrix, target)

    def addPath(self, other, *args):
        source = Path(other)
        if args and isinstance(args[0], Matrix):
            source.transform(args[0])
        elif len(args) == 2:
            source.offset(*args)
        self._parts += source._parts
        self._last = source._last

    def _data(self):
        return {"parts": self._parts, "even_odd": self._fill == Path.FillType.EVEN_ODD}


def _svg_path(text):
    import re
    path = Path()
    tokens = re.findall(r"[MmLlHhVvCcSsQqTtAaZz]|[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?", str(text))
    need = {"M": 2, "L": 2, "H": 1, "V": 1, "C": 6, "S": 4, "Q": 4, "T": 2, "A": 7, "Z": 0}
    at, command, start, control = 0, None, (0.0, 0.0), None
    while at < len(tokens):
        if tokens[at].isalpha():
            command = tokens[at]
            at += 1
        kind = command.upper()
        values = [float(v) for v in tokens[at:at + need[kind]]]
        at += need[kind]
        x, y = path._last
        if command.islower() and kind not in "HVAZ":
            values = [v + (y if i % 2 else x) for i, v in enumerate(values)]
        previous, control = control, None
        if kind == "M":
            path.moveTo(*values)
            start = path._last
            command = "l" if command == "m" else "L"
        elif kind == "L":
            path.lineTo(*values)
        elif kind == "H":
            path.lineTo(values[0] + (x if command == "h" else 0), y)
        elif kind == "V":
            path.lineTo(x, values[0] + (y if command == "v" else 0))
        elif kind == "C":
            path.cubicTo(*values)
            control = values[2:4]
        elif kind == "S":
            first = (2 * x - previous[0], 2 * y - previous[1]) if previous else (x, y)
            path.cubicTo(*first, *values)
            control = values[:2]
        elif kind == "Q":
            path.quadTo(*values)
            control = values[:2]
        elif kind == "T":
            control = [2 * x - previous[0], 2 * y - previous[1]] if previous else [x, y]
            path.quadTo(*control, *values)
        elif kind == "A":
            end = [values[5] + (x if command == "a" else 0), values[6] + (y if command == "a" else 0)]
            _svg_arc(path, x, y, values[0], values[1], values[2], values[3], values[4], *end)
        elif kind == "Z":
            path.close()
            path._last = start
            if at < len(tokens) and not tokens[at].isalpha():
                break
    return path


def _svg_arc(path, x1, y1, rx, ry, angle, large, sweep, x2, y2):
    if not rx or not ry or (x1, y1) == (x2, y2):
        path.lineTo(x2, y2)
        return
    rx, ry, turn = abs(rx), abs(ry), math.radians(angle)
    c, s = math.cos(turn), math.sin(turn)
    dx, dy = (x1 - x2) / 2, (y1 - y2) / 2
    px, py = c * dx + s * dy, -s * dx + c * dy
    fit = px * px / (rx * rx) + py * py / (ry * ry)
    if fit > 1:
        rx, ry = rx * math.sqrt(fit), ry * math.sqrt(fit)
    top = rx * rx * ry * ry - rx * rx * py * py - ry * ry * px * px
    k = math.sqrt(max(0.0, top / (rx * rx * py * py + ry * ry * px * px))) * (-1 if bool(large) == bool(sweep) else 1)
    qx, qy = k * rx * py / ry, -k * ry * px / rx
    cx, cy = c * qx - s * qy + (x1 + x2) / 2, s * qx + c * qy + (y1 + y2) / 2
    first = math.atan2((py - qy) / ry, (px - qx) / rx)
    delta = math.atan2((-py - qy) / ry, (-px - qx) / rx) - first
    if sweep and delta < 0:
        delta += 2 * math.pi
    elif not sweep and delta > 0:
        delta -= 2 * math.pi
    steps = max(1, int(math.ceil(abs(delta) / (math.pi / 2))))
    part = delta / steps
    pull = 4 / 3 * math.tan(part / 4)
    for i in range(steps):
        a, b = first + part * i, first + part * (i + 1)
        points = ((math.cos(a) - pull * math.sin(a), math.sin(a) + pull * math.cos(a)),
                  (math.cos(b) + pull * math.sin(b), math.sin(b) - pull * math.cos(b)), (math.cos(b), math.sin(b)))
        flat = []
        for ux, uy in points:
            flat += [cx + c * rx * ux - s * ry * uy, cy + s * rx * ux + c * ry * uy]
        path.cubicTo(*flat)


# Shaders

class Shader(m2.Shader):
    _java_name = "android.graphics.Shader"

    def _setup(self, kind, coords, args):
        self._kind, self._coords, self._matrix = kind, [float(v) for v in coords], None
        colors, stops, tile = [], [], None
        numbers = []
        for value in args:
            if isinstance(value, str):
                tile = value if tile is None else tile
            elif isinstance(value, (int, float)):
                numbers.append(int(value))
            elif value is not None and hasattr(value, "__len__"):
                if not colors and not numbers:
                    colors = [int(v) for v in value]
                else:
                    stops = [float(v) for v in value]
            elif value is not None:
                tile = str(getattr(value, "name", value))
        self._colors, self._stops = colors or numbers, stops
        self._tile = {"REPEAT": 1, "MIRROR": 2}.get(str(tile).split(".")[-1], 0)

    def setLocalMatrix(self, matrix=None):
        self._matrix = list(matrix._values) if matrix is not None else None

    def getLocalMatrix(self, matrix):
        if self._matrix is None:
            return False
        matrix._values = list(self._matrix)
        return True

    def _data(self):
        data = {"kind": self._kind, "coords": self._coords, "colors": self._colors, "stops": self._stops,
                "tile": self._tile}
        if self._matrix is not None:
            data["matrix"] = self._matrix
        return data


class LinearGradient(Shader):
    _java_name = "android.graphics.LinearGradient"

    def __init__(self, x0, y0, x1, y1, *args):
        self._setup("linear", (x0, y0, x1, y1), args)


class RadialGradient(Shader):
    _java_name = "android.graphics.RadialGradient"

    def __init__(self, x, y, radius, *args):
        self._setup("radial", (x, y, radius), args)


class SweepGradient(Shader):
    _java_name = "android.graphics.SweepGradient"

    def __init__(self, x, y, *args):
        self._setup("sweep", (x, y), args)


class BitmapShader(Shader):
    _java_name = "android.graphics.BitmapShader"

    def __init__(self, bitmap, *args):
        self._setup("bitmap", (), ())
        self._bitmap = bitmap

    def _data(self):
        self._bitmap._render()
        data = Shader._data(self)
        data["bitmap"] = self._bitmap._id
        return data


# Paint

def _mode_name(value):
    mode = getattr(value, "mode", value)
    return str(getattr(mode, "name", mode) if not isinstance(mode, str) else mode).split(".")[-1]


class _PaintPart:
    def setShader(self, shader=None):
        self._shader = shader
        return shader

    def getShader(self):
        return self.__dict__.get("_shader")

    def setXfermode(self, mode=None):
        self._xfermode = mode
        return mode

    def getXfermode(self):
        return self.__dict__.get("_xfermode")

    def setColorFilter(self, value=None):
        self._filter = value
        return value

    def getColorFilter(self):
        return self.__dict__.get("_filter")

    def setPathEffect(self, value=None):
        self._effect = value
        return value

    def getPathEffect(self):
        return self.__dict__.get("_effect")

    def setMaskFilter(self, value=None):
        self._mask = value
        return value

    def getMaskFilter(self):
        return self.__dict__.get("_mask")

    def setShadowLayer(self, radius, dx, dy, color):
        self._shadow = [float(radius), float(dx), float(dy), int(color)]

    def clearShadowLayer(self):
        self._shadow = None

    def setAlpha(self, value):
        self.color = _signed((int(self.color) & 0xFFFFFF) | (max(0, min(255, int(value))) << 24))

    def getAlpha(self):
        return (int(self.color) >> 24) & 0xFF

    def getColor(self):
        return _signed(self.color)

    def setARGB(self, a, r, g, b):
        self.color = _signed((int(a) << 24) | (int(r) << 16) | (int(g) << 8) | int(b))

    def getStyle(self):
        return self.style

    def getStrokeWidth(self):
        return self.stroke_width

    def getTextSize(self):
        return self.text_size

    def getTextAlign(self):
        return self.text_align

    def getTypeface(self):
        return self.typeface

    def setLetterSpacing(self, value):
        self._spacing = float(value)

    def getLetterSpacing(self):
        return self.__dict__.get("_spacing", 0.0)

    def setUnderlineText(self, value):
        self._underline = bool(value)

    def setStrikeThruText(self, value):
        self._strike = bool(value)

    def setFakeBoldText(self, value):
        self._bold = bool(value)

    def setTextSkewX(self, value):
        self._slant = float(value)

    def set(self, other):
        self.__dict__.update(other.__dict__)

    def reset(self):
        self.__dict__.clear()
        av.Paint.__init__(self)

    def getFontMetrics(self, target=None):
        size = float(self.text_size)
        target = target if target is not None else JavaObject()
        target.top, target.ascent, target.descent = -1.06 * size, -0.93 * size, 0.24 * size
        target.bottom, target.leading = 0.27 * size, 0.0
        return target if not isinstance(target, float) else 0

    def getFontMetricsInt(self, target=None):
        target = self.getFontMetrics(target)
        for key in ("top", "ascent", "descent", "bottom", "leading"):
            setattr(target, key, int(round(getattr(target, key))))
        return target

    def ascent(self):
        return -0.93 * self.text_size

    def descent(self):
        return 0.24 * self.text_size

    def getTextBounds(self, text, start, end, bounds):
        part = str(text)[int(start):int(end)]
        bounds.left, bounds.top = 0, int(-0.72 * self.text_size)
        bounds.right, bounds.bottom = int(self.measureText(part)), int(0.2 * self.text_size)

    def _data(self):
        kind = self.typeface
        face = kind if isinstance(kind, int) else 0
        data = {"style": int(self.style), "color": int(self.color), "stroke_width": self.stroke_width,
                "text_size": self.text_size, "text_align": int(self.text_align),
                "bold": bool(self.__dict__.get("_bold")) or face == av.Typeface.DEFAULT_BOLD,
                "cap": int(self.getStrokeCap()), "join": int(self.getStrokeJoin())}
        if face == av.Typeface.MONOSPACE:
            data["family"] = "Consolas"
        elif face == av.Typeface.SERIF:
            data["family"] = "Georgia"
        shader = self.getShader()
        if shader is not None and hasattr(shader, "_data"):
            data["shader"] = shader._data()
            data["color"] = int(self.color)
        if self.getXfermode() is not None:
            data["mode"] = _mode_name(self.getXfermode())
        tint = self.getColorFilter()
        if tint is not None and hasattr(tint, "color"):
            data["filter"] = [int(tint.color), _mode_name(tint) if getattr(tint, "mode", None) else "SRC_ATOP"]
        effect = self.getPathEffect()
        if effect is not None and getattr(effect, "_intervals", None):
            data["dash"] = [float(v) for v in effect._intervals]
            data["dash_phase"] = float(effect._phase)
        for key, name in (("_shadow", "shadow"), ("_spacing", "spacing"), ("_underline", "underline"),
                          ("_strike", "strike")):
            if self.__dict__.get(key):
                data[name] = self.__dict__[key]
        if self.__dict__.get("_slant"):
            data["italic"] = True
        return data


class DashPathEffect(JavaObject):
    _java_name = "android.graphics.DashPathEffect"

    def __init__(self, intervals, phase=0):
        self._intervals, self._phase = list(intervals), float(phase)


# Canvas

class _CanvasPart:
    ALL_SAVE_FLAG = 31

    def _emit(self, op, paint=None, **data):
        data["op"] = op
        if paint is not None:
            data["paint"] = paint._data()
        self._bitmap._draw_op(data)

    def getWidth(self):
        return self._bitmap.width

    def getHeight(self):
        return self._bitmap.height

    def _stack(self):
        return self.__dict__.setdefault("_exd_stack", [list(_ONE)])

    def save(self, *args):
        stack = self._stack()
        stack.append(list(stack[-1]))
        self._emit("save")
        return len(stack) - 1

    def saveLayer(self, *args):
        paint = next((a for a in args if isinstance(a, av.Paint)), None)
        return self.saveLayerAlpha(paint.getAlpha() if paint is not None else 255)

    def saveLayerAlpha(self, *args):
        stack = self._stack()
        stack.append(list(stack[-1]))
        alpha = args[4] if len(args) > 4 else args[1] if len(args) > 1 else args[0] if args else 255
        self._emit("save", alpha=max(0, min(255, int(alpha))) / 255.0)
        return len(stack) - 1

    def restore(self):
        stack = self._stack()
        if len(stack) < 2:
            raise exd_java.lookup("java.lang.IllegalStateException")("Underflow in restore") \
                if exd_java.lookup("java.lang.IllegalStateException") else RuntimeError("Underflow in restore")
        stack.pop()
        self._emit("restore")

    def restoreToCount(self, count):
        while len(self._stack()) > max(1, int(count)):
            self.restore()

    def getSaveCount(self):
        return len(self._stack())

    def _apply_matrix(self, matrix):
        stack = self._stack()
        stack[-1] = _mul(stack[-1], matrix)
        self._emit("concat", matrix=matrix)

    def translate(self, dx, dy):
        self._apply_matrix(_move(dx, dy))

    def scale(self, sx, sy, px=0, py=0):
        self._apply_matrix(_scale(sx, sy, px, py))

    def rotate(self, angle, px=0, py=0):
        self._apply_matrix(_rotate(angle, px, py))

    def skew(self, kx, ky):
        self._apply_matrix(_skew(kx, ky))

    def concat(self, matrix):
        self._apply_matrix(list(matrix._values))

    def getMatrix(self, target=None):
        target = target if target is not None else Matrix()
        target._values = list(self._stack()[-1])
        return target

    def setMatrix(self, matrix=None):
        inverse, current = Matrix(), Matrix()
        current._values = list(self._stack()[-1])
        if current.invert(inverse):
            self._apply_matrix(_mul(inverse._values, matrix._values if matrix is not None else _ONE))

    def clipPath(self, path, *args):
        self._emit("clip", path=path._data(), out=bool(args) and _mode_name(args[0]) == "DIFFERENCE")
        return True

    def clipOutPath(self, path):
        self._emit("clip", path=path._data(), out=True)
        return True

    def clipRect(self, *args):
        path = Path()
        path.addRect(*(args[:1] if hasattr(args[0], "left") else args[:4]))
        self._emit("clip", path=path._data(), out=False)
        return True

    def clipOutRect(self, *args):
        path = Path()
        path.addRect(*(args[:1] if hasattr(args[0], "left") else args[:4]))
        self._emit("clip", path=path._data(), out=True)
        return True

    def drawColor(self, color, mode=None):
        self._emit("fill", color=int(color), mode=_mode_name(mode) if mode is not None else "SRC_OVER")

    def drawARGB(self, a, r, g, b):
        self.drawColor((int(a) << 24) | (int(r) << 16) | (int(g) << 8) | int(b))

    def drawRGB(self, r, g, b):
        self.drawARGB(255, r, g, b)

    def drawPaint(self, paint):
        self._emit("rect", paint, rect=[-1e5, -1e5, 1e5, 1e5])

    def drawRect(self, *args):
        rect, rest = Path._rect(args)
        self._emit("rect", rest[0], rect=rect)

    def drawRoundRect(self, *args):
        rect, rest = Path._rect(args)
        self._emit("rrect", rest[2], rect=rect, rx=float(rest[0]), ry=float(rest[1]))

    def drawOval(self, *args):
        rect, rest = Path._rect(args)
        self._emit("oval", rest[0], rect=rect)

    def drawCircle(self, x, y, radius, paint):
        self._emit("circle", paint, cx=float(x), cy=float(y), radius=float(radius))

    def drawLine(self, x1, y1, x2, y2, paint):
        self._emit("line", paint, **{"from": [float(x1), float(y1)], "to": [float(x2), float(y2)]})

    def drawLines(self, points, *args):
        paint = args[-1]
        if len(args) == 3:
            points = list(points)[int(args[0]):int(args[0]) + int(args[1])]
        for i in range(0, len(points) - 3, 4):
            self.drawLine(*points[i:i + 4], paint)

    def drawPoint(self, x, y, paint):
        self._emit("points", paint, points=[float(x), float(y)])

    def drawPoints(self, points, *args):
        self._emit("points", args[-1], points=[float(v) for v in points])

    def drawArc(self, *args):
        rect, rest = Path._rect(args)
        self._emit("arc", rest[3], rect=rect, start=float(rest[0]), sweep=float(rest[1]), center=bool(rest[2]))

    def drawPath(self, path, paint):
        self._emit("path", paint, path=path._data())

    def drawText(self, text, *args):
        paint = args[-1]
        if len(args) == 5:
            text, args = str(text)[int(args[0]):int(args[1])], args[2:]
        self._emit("text", paint, text=str(text), x=float(args[0]), y=float(args[1]))

    def drawBitmap(self, bitmap, *args):
        paint = args[-1] if args and isinstance(args[-1], av.Paint) else None
        args = [a for a in args if a is not paint] if paint is not None else [a for a in args if a is not None]
        bitmap._render()
        data = {"bitmap": bitmap._id}
        if args and isinstance(args[0], m2.Matrix):
            data["matrix"] = list(args[0]._values)
        elif args and hasattr(args[-1], "left"):
            data["target"] = _box(args[-1])
            if len(args) > 1 and hasattr(args[0], "left"):
                data["source"] = _box(args[0])
        else:
            data.update(x=float(args[0]) if args else 0.0, y=float(args[1]) if len(args) > 1 else 0.0)
        self._bitmap._used.append(bitmap)
        self._emit("bitmap", paint if paint is not None else av.Paint(), **data)

    def isHardwareAccelerated(self):
        return False

    def getDensity(self):
        return self._bitmap.getDensity() if hasattr(self._bitmap, "getDensity") else 0


def _bitmap_draw(self, data):
    self.ops.append(data)
    self._rendered = False


def _bitmap_used(self):
    return self.__dict__.setdefault("_exd_used", [])


def _release(ident):
    native = _native("views_release_canvas")
    if native is not None and ident:
        native(int(ident))


# Drawing

_DRAW_METHODS = ("onDraw", "dispatchDraw", "draw")


def _draws(view):
    cls = type(view)
    return any(getattr(cls, name, None) is not getattr(av.View, name, None) for name in _DRAW_METHODS)


def _redraw(view):
    view.__dict__.pop("_exd_draw_queued", None)
    found = vx._geometry(view)
    if not found or found[2] <= 0 or found[3] <= 0 or not view._live:
        return
    bitmap = av.Bitmap(found[2], found[3])
    canvas = av.Canvas(bitmap)
    from android_utils import safe_call
    safe_call(view.draw, canvas)
    bitmap._render()
    if bitmap._id:
        view._exd_canvas = bitmap
        vx._state(view, "canvas", bitmap._id)


def _invalidate(self, *args):
    if not self.__dict__.get("_exd_draws", None) and not _draws(self):
        return
    if not self.__dict__.get("_exd_draw_queued"):
        self._exd_draw_queued = True
        self.post(lambda: _redraw(self))


def _dispatch_draw(self, canvas):
    return None


def _request_layout(self):
    if vx._read(self, "layout_watch", False) and self._live:
        self.post(lambda: vx.dispatch_event({"id": self._id, "kind": "layout"}))


# Animators

def _curve(value, fraction):
    getter = getattr(value, "getInterpolation", None)
    if callable(getter):
        return float(getter(fraction))
    return float(value(fraction)) if callable(value) else fraction


def _smooth(value):
    return math.cos((value + 1) * math.pi) / 2 + 0.5


class DecelerateInterpolator(JavaObject):
    _java_name = "android.view.animation.DecelerateInterpolator"

    def __init__(self, factor=1.0, *args):
        self._factor = float(factor) if isinstance(factor, (int, float)) else 1.0

    def getInterpolation(self, value):
        return 1.0 - (1.0 - float(value)) ** (2 * self._factor)


class OvershootInterpolator(JavaObject):
    _java_name = "android.view.animation.OvershootInterpolator"

    def __init__(self, tension=2.0, *args):
        self._tension = float(tension) if isinstance(tension, (int, float)) else 2.0

    def getInterpolation(self, value):
        t = float(value) - 1.0
        return t * t * ((self._tension + 1) * t + self._tension) + 1.0


class AnticipateInterpolator(JavaObject):
    _java_name = "android.view.animation.AnticipateInterpolator"

    def __init__(self, tension=2.0, *args):
        self._tension = float(tension) if isinstance(tension, (int, float)) else 2.0

    def getInterpolation(self, value):
        t = float(value)
        return t * t * ((self._tension + 1) * t - self._tension)


class BounceInterpolator(JavaObject):
    _java_name = "android.view.animation.BounceInterpolator"

    def getInterpolation(self, value):
        t = float(value) * 1.1226
        for limit, shift, lift in ((0.3535, 0.0, 0.0), (0.7408, 0.54719, 0.7), (0.9644, 0.8526, 0.9)):
            if t < limit:
                return (t - shift) * (t - shift) * 8.0 + lift
        return (t - 1.0435) * (t - 1.0435) * 8.0 + 0.95


def _blend(a, b, part, kind):
    if kind == "argb":
        a, b = int(a) & 0xFFFFFFFF, int(b) & 0xFFFFFFFF
        out = 0
        for shift in (24, 16, 8, 0):
            x, y = (a >> shift) & 255, (b >> shift) & 255
            out |= max(0, min(255, int(round(x + (y - x) * part)))) << shift
        return _signed(out)
    value = a + (b - a) * part
    return int(value) if kind == "int" else float(value)


class Animator(m2.Animator):
    _java_name = "android.animation.Animator"
    INFINITE = -1
    RESTART = 1
    REVERSE = 2
    DURATION_INFINITE = -1

    def __init__(self, values=None, target=None, prop=None, kind="float"):
        self._values = list(values or [])
        self._target, self._prop, self._kind = target, prop, kind
        self._holders = []
        self._update, self._listeners, self._done = [], [], []
        self._duration, self._delay = 300, 0
        self._repeat, self._mode = 0, 1
        self._curve = None
        self._evaluator = None
        self._running = self._started = self._paused = False
        self._run = 0
        self._elapsed = 0.0
        self._fraction = 0.0
        self._animated = self._values[0] if self._values else 0

    def setDuration(self, duration):
        self._duration = max(0, int(duration))
        return self

    def getDuration(self):
        return self._duration

    def getTotalDuration(self):
        return -1 if self._repeat < 0 else self._delay + self._duration * (self._repeat + 1)

    def setInterpolator(self, value=None):
        self._curve = value

    def getInterpolator(self):
        return self._curve

    def setStartDelay(self, value):
        self._delay = max(0, int(value))

    def getStartDelay(self):
        return self._delay

    def setRepeatCount(self, value):
        self._repeat = int(value)

    def getRepeatCount(self):
        return self._repeat

    def setRepeatMode(self, value):
        self._mode = int(value)

    def getRepeatMode(self):
        return self._mode

    def setEvaluator(self, value):
        self._evaluator = value

    def setTarget(self, value):
        self._target = value

    def getTarget(self):
        return self._target

    def removeUpdateListener(self, listener):
        if listener in self._update:
            self._update.remove(listener)

    def getAnimatedValue(self, name=None):
        for holder, value in self._holders and zip(self._holders, self._parts) or ():
            if holder.name == name:
                return value
        return self._animated

    def getAnimatedFraction(self):
        return self._fraction

    def getCurrentPlayTime(self):
        return int(self._elapsed * 1000)

    def setCurrentPlayTime(self, value):
        self._elapsed = max(0.0, float(value) / 1000)
        self._show(min(1.0, self._elapsed * 1000 / self._duration if self._duration else 1.0))

    def setCurrentFraction(self, value):
        self.setCurrentPlayTime(float(value) * self._duration)

    def isRunning(self):
        return self._running

    def isStarted(self):
        return self._started

    def isPaused(self):
        return self._paused

    def _at(self, values, part, kind):
        if not values:
            return 0
        if len(values) == 1:
            return values[0]
        place = part * (len(values) - 1)
        index = max(0, min(len(values) - 2, int(math.floor(place))))
        if self._evaluator is not None and callable(getattr(self._evaluator, "evaluate", None)):
            return self._evaluator.evaluate(place - index, values[index], values[index + 1])
        return _blend(values[index], values[index + 1], place - index, kind)

    @staticmethod
    def _member(name, prefix):
        name = str(name)
        return prefix + name[:1].upper() + name[1:]

    def _write(self, prop, value):
        if self._target is None or not prop:
            return
        setter = getattr(prop, "set", None)
        if callable(setter) and not isinstance(prop, str):
            setter(self._target, value)
            return
        setter = getattr(self._target, self._member(getattr(prop, "_name", prop), "set"), None)
        if callable(setter):
            setter(value)

    def _first(self, prop, values):
        if len(values) != 1 or self._target is None or not prop:
            return values
        getter = getattr(self._target, self._member(getattr(prop, "_name", prop), "get"), None)
        try:
            return [getter(), values[0]] if callable(getter) else values
        except Exception:
            return values

    def _show(self, part):
        self._fraction = _curve(self._curve, part) if self._curve is not None else _smooth(part)
        if self._holders:
            self._parts = [self._at(h._live, self._fraction, h._kind) for h in self._holders]
            self._animated = self._parts[0]
            for holder, value in zip(self._holders, self._parts):
                self._write(holder.name, value)
        else:
            self._animated = self._at(self._live, self._fraction, self._kind)
            self._write(self._prop, self._animated)
        for listener in list(self._update):
            _notify(listener, "onAnimationUpdate", self)

    def _tell(self, name):
        for listener in list(self._listeners):
            if hasattr(listener, name):
                _notify(listener, name, self)

    _live = ()

    def _prepare(self):
        self._live = self._first(self._prop, self._values)
        for holder in self._holders:
            holder._live = self._first(holder.name, holder.values)

    def start(self):
        if threading.current_thread() is not threading.main_thread() and not _on_main():
            _later(self.start)
            return
        self._run += 1
        self._started, self._paused, self._elapsed = True, False, 0.0
        run = self._run
        if self._delay:
            _later(lambda: self._begin(run), self._delay)
        else:
            self._begin(run)

    def _begin(self, run):
        if run != self._run or not self._started:
            return
        self._running = True
        self._prepare()
        self._loop = 0
        self._tell("onAnimationStart")
        self._last = time.monotonic()
        if not self._duration:
            self._show(1.0)
            self._finish()
            return
        self._show(0.0)
        _later(lambda: self._step(run), _TICK)

    def _step(self, run):
        if run != self._run or not self._running:
            return
        now = time.monotonic()
        if not self._paused:
            self._elapsed += now - self._last
        self._last = now
        total = self._elapsed * 1000 / self._duration
        loop = int(total)
        if self._repeat >= 0 and loop > self._repeat:
            back = self._mode == 2 and self._repeat % 2
            self._show(0.0 if back else 1.0)
            if run == self._run and self._running:
                self._finish()
            return
        if not self._paused:
            if loop != self._loop:
                self._loop = loop
                self._tell("onAnimationRepeat")
            part = total - loop
            self._show(1.0 - part if self._mode == 2 and loop % 2 else part)
        if run == self._run and self._running:
            _later(lambda: self._step(run), _TICK)

    def _finish(self):
        self._running = self._started = False
        self._run += 1
        self._tell("onAnimationEnd")
        for action in list(self._done):
            action()

    def cancel(self):
        if self._started:
            self._started = self._running = False
            self._tell("onAnimationCancel")
            self._finish()

    def end(self):
        if not self._started:
            self._started = True
            self._prepare()
            self._tell("onAnimationStart")
        elif not self._running:
            self._prepare()
            self._tell("onAnimationStart")
        self._show(0.0 if self._mode == 2 and self._repeat % 2 else 1.0)
        self._finish()

    def pause(self):
        if self._started and not self._paused:
            self._paused = True

    def resume(self):
        if self._paused:
            self._paused = False

    def reverse(self):
        self._values.reverse()
        for holder in self._holders:
            holder.values.reverse()
        self.start()


def _on_main():
    import android_utils
    check = getattr(m2._AndroidUtilitiesExtras, "isOnUIThread", None)
    return bool(check()) if callable(check) else threading.current_thread() is threading.main_thread()


class PropertyValuesHolder(JavaObject):
    _java_name = "android.animation.PropertyValuesHolder"
    _live = ()

    def __init__(self, name=None, values=(), kind="float"):
        self.name, self.values, self._kind = name, list(values), kind

    @staticmethod
    def ofFloat(name, *values):
        return PropertyValuesHolder(name, _spread(values))

    @staticmethod
    def ofInt(name, *values):
        return PropertyValuesHolder(name, _spread(values), "int")

    @staticmethod
    def ofArgb(name, *values):
        return PropertyValuesHolder(name, _spread(values), "argb")

    def getPropertyName(self):
        return str(getattr(self.name, "_name", self.name))


def _spread(values):
    return list(values[0]) if len(values) == 1 and hasattr(values[0], "__len__") else list(values)


class ValueAnimator(Animator):
    _java_name = "android.animation.ValueAnimator"
    AnimatorUpdateListener = m2._AnimatorUpdateListener

    @staticmethod
    def ofFloat(*values):
        return ValueAnimator(_spread(values))

    @staticmethod
    def ofInt(*values):
        return ValueAnimator(_spread(values), kind="int")

    @staticmethod
    def ofArgb(*values):
        return ValueAnimator(_spread(values), kind="argb")

    @staticmethod
    def ofObject(evaluator, *values):
        result = ValueAnimator(_spread(values))
        result._evaluator = evaluator
        return result

    @staticmethod
    def ofPropertyValuesHolder(*holders):
        result = ValueAnimator()
        result._holders = _spread(holders)
        return result

    @staticmethod
    def areAnimatorsEnabled():
        return True

    def setFloatValues(self, *values):
        self._values, self._kind = _spread(values), "float"

    def setIntValues(self, *values):
        self._values, self._kind = _spread(values), "int"

    def clone(self):
        import copy
        result = copy.copy(self)
        result._listeners, result._update, result._done = list(self._listeners), list(self._update), []
        result._running = result._started = False
        return result


class ObjectAnimator(ValueAnimator):
    _java_name = "android.animation.ObjectAnimator"

    @staticmethod
    def ofFloat(target, prop, *values):
        return ObjectAnimator(_spread(values), target, prop)

    @staticmethod
    def ofInt(target, prop, *values):
        return ObjectAnimator(_spread(values), target, prop, "int")

    @staticmethod
    def ofArgb(target, prop, *values):
        return ObjectAnimator(_spread(values), target, prop, "argb")

    @staticmethod
    def ofPropertyValuesHolder(target, *holders):
        result = ObjectAnimator([], target)
        result._holders = _spread(holders)
        return result

    def setPropertyName(self, name):
        self._prop = name

    def getPropertyName(self):
        return str(getattr(self._prop, "_name", self._prop))


class _SetBuilder(JavaObject):
    _java_name = "android.animation.AnimatorSet$Builder"

    def __init__(self, owner, first):
        self._owner, self._first = owner, first

    def _group(self):
        return next(g for g in self._owner._groups if self._first in g)

    def with_(self, other):
        self._group().append(other)
        return self

    def before(self, other):
        groups = self._owner._groups
        groups.insert(groups.index(self._group()) + 1, [other])
        return self

    def after(self, other):
        groups = self._owner._groups
        if isinstance(other, (int, float)):
            self._first.setStartDelay(other)
        else:
            groups.insert(groups.index(self._group()), [other])
        return self


setattr(_SetBuilder, "with", _SetBuilder.with_)


class AnimatorSet(Animator):
    _java_name = "android.animation.AnimatorSet"

    def __init__(self, *args):
        Animator.__init__(self)
        self._groups = []
        self._duration = -1

    def playTogether(self, *animators):
        self._groups = [_spread(animators)]

    def playSequentially(self, *animators):
        self._groups = [[child] for child in _spread(animators)]

    def play(self, animator):
        self._groups.append([animator])
        return _SetBuilder(self, animator)

    def getChildAnimations(self):
        return exd_java.ArrayList([child for group in self._groups for child in group])

    def setTarget(self, value):
        for child in self.getChildAnimations():
            child.setTarget(value)

    def _begin(self, run):
        if run != self._run or not self._started:
            return
        self._running = True
        self._tell("onAnimationStart")
        self._play(run, 0)

    def _play(self, run, index):
        if run != self._run or not self._running:
            return
        if index >= len(self._groups):
            self._finish()
            return
        group = self._groups[index]
        left = [len(group)]

        def ready(child, action):
            if action in child._done:
                child._done.remove(action)
            left[0] -= 1
            if not left[0]:
                self._play(run, index + 1)
        for child in list(group):
            if self._duration >= 0:
                child.setDuration(self._duration)
            if self._curve is not None:
                child.setInterpolator(self._curve)
            box = []
            box.append(lambda c=child, b=box: ready(c, b[0]))
            child._done.append(box[0])
        for child in list(group):
            child.start()
        if not group:
            self._play(run, index + 1)

    def cancel(self):
        if self._started:
            self._run += 1
            for child in self.getChildAnimations():
                child._done = []
                child.cancel()
            self._running = self._started = False
            self._tell("onAnimationCancel")
            self._finish()

    def end(self):
        self._run += 1
        if not self._started:
            self._tell("onAnimationStart")
        for child in self.getChildAnimations():
            child._done = []
            child.end()
        self._finish()

    def pause(self):
        self._paused = True
        for child in self.getChildAnimations():
            child.pause()

    def resume(self):
        self._paused = False
        for child in self.getChildAnimations():
            child.resume()


class ViewPropertyAnimator(JavaObject):
    _java_name = "android.view.ViewPropertyAnimator"
    _NAMES = {"alpha": "Alpha", "translationX": "TranslationX", "translationY": "TranslationY",
              "translationZ": "TranslationZ", "scaleX": "ScaleX", "scaleY": "ScaleY", "rotation": "Rotation",
              "rotationX": "RotationX", "rotationY": "RotationY", "x": "X", "y": "Y", "z": "Z"}

    def __init__(self, view):
        self._view = view
        self._props, self._begin, self._end = {}, [], []
        self._duration, self._delay, self._curve = 300, 0, None
        self._listener = self._update = None
        self._running = []
        self._queued = False

    def _set(self, name, value):
        self._props[name] = float(value)
        if not self._queued:
            self._queued = True
            _later(lambda: self.start() if self._queued else None)
        return self

    def _current(self, name):
        getter = getattr(self._view, "get" + name, None)
        value = getter() if callable(getter) else None
        return float(value) if value is not None else 1.0 if name in ("Alpha", "ScaleX", "ScaleY") else 0.0

    def setDuration(self, value):
        self._duration = max(0, int(value))
        return self

    def getDuration(self):
        return self._duration

    def setStartDelay(self, value):
        self._delay = max(0, int(value))
        return self

    def getStartDelay(self):
        return self._delay

    def setInterpolator(self, value=None):
        self._curve = value
        return self

    def getInterpolator(self):
        return self._curve

    def setListener(self, value=None):
        self._listener = value
        return self

    def setUpdateListener(self, value=None):
        self._update = value
        return self

    def withStartAction(self, action):
        self._begin.append(action)
        return self

    def withEndAction(self, action):
        self._end.append(action)
        return self

    def withLayer(self):
        return self

    def start(self):
        self._queued = False
        props, begin, end = self._props, self._begin, self._end
        self._props, self._begin, self._end = {}, [], []
        view, listener = self._view, self._listener
        for old in list(self._running):
            old._targets = {k: v for k, v in old._targets.items() if k not in props}
        animator = ValueAnimator.ofFloat(0.0, 1.0)
        animator._targets = dict(props)
        animator.setDuration(self._duration)
        animator.setStartDelay(self._delay)
        animator.setInterpolator(self._curve)
        origin = {}
        owner = self

        class _Events:
            def onAnimationStart(self, value):
                origin.update({name: owner._current(name) for name in props})
                for action in begin:
                    _notify(action, "run")
                if hasattr(listener, "onAnimationStart"):
                    _notify(listener, "onAnimationStart", value)

            def onAnimationCancel(self, value):
                end.clear()
                if hasattr(listener, "onAnimationCancel"):
                    _notify(listener, "onAnimationCancel", value)

            def onAnimationEnd(self, value):
                if animator in owner._running:
                    owner._running.remove(animator)
                if hasattr(listener, "onAnimationEnd") or callable(listener):
                    _notify(listener, "onAnimationEnd", value)
                for action in end:
                    _notify(action, "run")

        def step(value):
            for name, target in animator._targets.items():
                first = origin.get(name, target)
                getattr(view, "set" + name)(first + (target - first) * animator.getAnimatedFraction())
            if owner._update is not None:
                _notify(owner._update, "onAnimationUpdate", animator)
        animator.addUpdateListener(step)
        animator.addListener(_Events())
        self._running.append(animator)
        animator.start()

    def cancel(self):
        self._queued = False
        self._props = {}
        for animator in list(self._running):
            animator.cancel()


def _property_methods():
    for name, prop in ViewPropertyAnimator._NAMES.items():
        setattr(ViewPropertyAnimator, name, lambda self, value, _p=prop: self._set(_p, value))
        setattr(ViewPropertyAnimator, name + "By", lambda self, value, _p=prop: self._set(
            _p, self._props.get(_p, self._current(_p)) + float(value)))


_property_methods()


def _animate(self):
    found = self.__dict__.get("_exd_animator")
    if found is None:
        found = self._exd_animator = ViewPropertyAnimator(self)
    return found


# Transitions

class _Transition(JavaObject):
    _kinds = ("move", "fade")

    def __init__(self, *args):
        self._listeners, self._parts, self._targets, self._excluded = [], [], [], []
        self._duration, self._delay, self._curve, self._ordering = -1, 0, None, 0

    def setDuration(self, value):
        self._duration = int(value)
        return self

    def getDuration(self):
        return self._duration

    def setInterpolator(self, value=None):
        self._curve = value
        return self

    def setStartDelay(self, value):
        self._delay = max(0, int(value))
        return self

    def addTarget(self, value):
        self._targets.append(value)
        return self

    def removeTarget(self, value):
        if value in self._targets:
            self._targets.remove(value)
        return self

    def excludeTarget(self, value, exclude=True):
        if exclude:
            self._excluded.append(value)
        elif value in self._excluded:
            self._excluded.remove(value)
        return self

    excludeChildren = excludeTarget

    def addListener(self, listener):
        self._listeners.append(listener)
        return self

    def removeListener(self, listener):
        if listener in self._listeners:
            self._listeners.remove(listener)
        return self

    def setOrdering(self, value):
        self._ordering = int(value)
        return self

    def getOrdering(self):
        return self._ordering

    def addTransition(self, value):
        self._parts.append(value)
        return self

    def getTransitionCount(self):
        return len(self._parts)

    def getTransitionAt(self, index):
        return self._parts[index] if 0 <= index < len(self._parts) else None

    def _fits(self, view):
        def match(value):
            if isinstance(value, type):
                return isinstance(view, value)
            return value is view or isinstance(value, int) and value == view.getId() \
                or isinstance(value, str) and value == view.getTag()
        return not any(match(v) for v in self._excluded) and (not self._targets or any(match(v) for v in self._targets))

    def _plan(self, start=0):
        length = self._duration if self._duration >= 0 else 300
        if not self._parts:
            return [(kind, self, start + self._delay, length) for kind in self._kinds]
        out, at = [], start + self._delay
        for part in self._parts:
            if self._duration >= 0:
                part._duration = self._duration
            if self._curve is not None:
                part._curve = self._curve
            rows = part._plan(at)
            out += rows
            if self._ordering == 1:
                at = max([at] + [row[2] + row[3] for row in rows])
        return out

    def _tell(self, name):
        for listener in list(self._listeners):
            if hasattr(listener, name):
                _notify(listener, name, self)


def _transition(name, kinds, ordering=0):
    return type(name, (_Transition,), {"_java_name": "android.transition." + name, "_kinds": kinds,
                                       "ORDERING_TOGETHER": 0, "ORDERING_SEQUENTIAL": 1, "IN": 1, "OUT": 2})


Transitions = {name: _transition(name, kinds) for name, kinds in (
    ("AutoTransition", ("move", "fade")), ("ChangeBounds", ("move",)), ("Fade", ("fade",)),
    ("Slide", ("slide",)), ("TransitionSet", ()), ("ChangeTransform", ("move",)))}


def _family(view):
    out = [view]
    for entry in getattr(view, "_children", ()) or ():
        out += _family(entry["view"])
    return out


def _snapshot(root):
    return {view: (vx._geometry(view), view.getVisibility() == 0) for view in _family(root) if view._live}


class TransitionManager(JavaObject):
    _java_name = "android.transition.TransitionManager"
    _active = {}

    @staticmethod
    def beginDelayedTransition(root, transition=None, *args):
        if root is None or id(root) in TransitionManager._active:
            return
        transition = transition if transition is not None else Transitions["AutoTransition"]()
        before = _snapshot(root)
        running = TransitionManager._active[id(root)] = []

        def run():
            after = _snapshot(root)
            transition._tell("onTransitionStart")
            longest = 0
            for kind, owner, delay, length in transition._plan():
                for view, (place, shown) in after.items():
                    if view is root or not place or not owner._fits(view):
                        continue
                    old = before.get(view)
                    fresh = shown and (old is None or not old[1] or not old[0])
                    animator = None
                    if kind == "fade" and fresh:
                        animator = ObjectAnimator.ofFloat(view, "alpha", 0.0, 1.0)
                    elif kind == "slide" and fresh:
                        animator = ObjectAnimator.ofFloat(view, "translationY", float(place[3]), 0.0)
                    elif kind == "move" and shown and old and old[1] and old[0] and old[0][:2] != place[:2]:
                        animator = AnimatorSet()
                        animator.playTogether(
                            ObjectAnimator.ofFloat(view, "translationX", float(old[0][0] - place[0]), 0.0),
                            ObjectAnimator.ofFloat(view, "translationY", float(old[0][1] - place[1]), 0.0))
                    if animator is not None:
                        animator.setDuration(length)
                        animator.setStartDelay(delay)
                        if owner._curve is not None:
                            animator.setInterpolator(owner._curve)
                        running.append(animator)
                        animator.start()
                longest = max(longest, delay + length)

            def finish():
                if TransitionManager._active.pop(id(root), None) is not None:
                    transition._tell("onTransitionEnd")
            _later(finish, longest if running else 0)
        _later(run, 32)

    @staticmethod
    def endTransitions(root=None):
        for animator in TransitionManager._active.get(id(root), ()):
            animator.end()

    @staticmethod
    def go(scene, transition=None):
        root = scene.getSceneRoot()
        TransitionManager.beginDelayedTransition(root, transition)
        scene.enter()


# Colors

def _tint_of(colors):
    getter = getattr(colors, "getDefaultColor", None)
    if callable(getter):
        return int(getter())
    return int(colors) if isinstance(colors, (int, float)) else None


def _color(value):
    if isinstance(value, str):
        return av.theme_color(value)
    return None if value is None or value in (0, -1) and isinstance(value, bool) else int(value)


def _accent(view, color, name="accent"):
    vx._state(view, name, _color(color))


def _progress_color(self, color):
    self._exd_color = int(color)
    _accent(self, color)


def _back_color(self, color):
    self._exd_back = int(color)
    _accent(self, color, "track")


# Images

def _corner_list(args):
    values = _spread(args)
    if len(values) == 1:
        values = values * 4
    elif len(values) == 8:
        values = values[::2]
    return [float(v) for v in values[:4]]


def _round_radius(self, *args):
    self._exd_radius = _corner_list(args)
    vx._state(self, "corners", self._exd_radius)


_photo_waiters = {}


def _peer_id(value):
    if isinstance(value, bool) or value is None:
        return 0
    if isinstance(value, int):
        return int(value)
    ident = int(getattr(value, "id", 0) or 0)
    name = type(value).__name__.lower()
    return -abs(ident) if "chat" in name or "channel" in name else ident


def peer_bitmap(peer, size, ready=None):
    ident = _peer_id(peer)
    native = _native("peer_photo")
    if not ident or native is None:
        return None
    bitmap = av.Bitmap(size, size)
    with av._lock:
        av._bitmaps[0] += 1
        bitmap._id = av._bitmaps[0]
    bitmap._rendered = True
    weakref.finalize(bitmap, _release, bitmap._id)
    _photo_waiters[bitmap._id] = (weakref.ref(bitmap), ready)
    native(ident, int(size), bitmap._id)
    return bitmap


def photo_ready(args):
    ident = int(args.get("id") or 0)
    entry = _photo_waiters.get(ident)
    if entry is None:
        return False
    bitmap = entry[0]()
    if bitmap is None:
        _photo_waiters.pop(ident, None)
        return False
    if entry[1] is not None:
        entry[1](bitmap)
    return True


def _set_peer(self, peer=None, drawable=None, *args):
    if peer is None:
        if drawable is not None:
            self.setImageDrawable(drawable)
        return
    params = vx._params_of(self)
    size = max(int(getattr(params, "width", 0) or 0), int(getattr(params, "height", 0) or 0), av.dp(48))
    self._exd_peer = peer
    self._exd_photo = peer_bitmap(peer, size, lambda bitmap: vx._Image.setImageBitmap(self, bitmap)
                                  if self.__dict__.get("_exd_peer") is peer else None)


def _clear_image(self, *args):
    self._exd_peer = None
    vx._state(self, "animation", {})
    self.setImageBitmap(None)


def _aspect_fit(self, value=True):
    self.setScaleType(av.ImageView.ScaleType.FIT_CENTER if value else av.ImageView.ScaleType.CENTER_CROP)


def _image_size(self, width, height=None, *args):
    params = vx._params_of(self)
    if params is not None:
        params.width, params.height = int(width), int(width if height is None else height)
        self.setLayoutParams(params)
    else:
        self.setMinimumWidth(int(width))
        self.setMinimumHeight(int(width if height is None else height))


def _blur_allowed(self, value=True):
    self._exd_blur_allowed = bool(value)


def _has_blur(self, value=True):
    self.setRenderEffect(m2.lookup_blur(8) if value and hasattr(m2, "lookup_blur") else _Blur(8.0 if value else 0.0))


class _Blur:
    def __init__(self, radius):
        self.radius = radius


# Animated images

_RAW = {"contact_check": "toast/contact_check", "chats_infotip": "toast/tagged", "copy": "toast/copy",
        "delete": "toast/delete", "ic_delete": "toast/delete", "forward": "toast/forward", "mute": "toast/mute",
        "ic_mute": "toast/mute", "unmute": "toast/unmute", "ic_unmute": "toast/unmute", "pin": "toast/pin",
        "ic_pin": "toast/pin", "unpin": "toast/unpin", "ic_unpin": "toast/unpin", "saved_messages": "toast/saved_messages",
        "ic_save_to_gallery": "toast/save_to_gallery", "ic_save_to_music": "toast/save_to_music",
        "ic_download": "toast/save_to_gallery", "chats_archived": "toast/chats_archived", "ic_ban": "ban",
        "error": "ban", "info": "toast/tagged", "voip_invite": "toast/voip_invite", "camera_flip": "camera_outline",
        "gift": "star_reaction/toast", "done": "toast/contact_check", "transcribe_loading": "transcribe_loading"}


def raw_name(value):
    name = str(getattr(value, "name", value) or "").split(".")[-1].split("/")[-1]
    return _RAW.get(name, name)


def animation_path(value):
    if value is None:
        return ""
    path = getattr(value, "getAbsolutePath", None)
    text = str(path() if callable(path) else value)
    if os.path.isfile(text):
        return text
    return ":/animations/%s.tgs" % raw_name(value)


def _frames(path):
    native = _native("frames_info")
    try:
        return json.loads(native(path) or "{}") if native is not None else {}
    except Exception:
        return {}


class RLottieDrawable(av.Drawable):
    _java_name = "org.telegram.ui.Components.RLottieDrawable"

    def __init__(self, source=None, *args):
        self._path = animation_path(source)
        numbers = [int(a) for a in args if isinstance(a, (int, float)) and not isinstance(a, bool)]
        self._size = (numbers[0], numbers[1]) if len(numbers) > 1 else (av.dp(48), av.dp(48))
        self._loop, self._frame, self._playing = False, 0, False
        self._views = weakref.WeakSet()
        found = _frames(self._path)
        self._count, self._rate = int(found.get("frames") or 0), float(found.get("rate") or 30)

    def getIntrinsicWidth(self):
        return self._size[0]

    def getIntrinsicHeight(self):
        return self._size[1]

    def getFramesCount(self):
        return self._count

    def getCurrentFrame(self):
        return self._frame

    def getDuration(self):
        return int(self._count * 1000 / self._rate) if self._rate else 0

    def getProgress(self):
        return self._frame / self._count if self._count else 0.0

    def setAutoRepeat(self, value):
        self._loop = bool(value)
        self._sync()

    def setCurrentFrame(self, frame, *args):
        self._frame = max(0, min(int(frame), max(0, self._count - 1)))
        for view in list(self._views):
            vx._state(view, "animation_frame", self._frame)

    def setProgress(self, value, *args):
        self.setCurrentFrame(float(value) * self._count)

    def isRunning(self):
        return self._playing

    def start(self):
        self._playing = True
        self._sync()

    def restart(self, *args):
        self._playing = True
        self._sync(True)
        return True

    def stop(self):
        self._playing = False
        self._sync()

    def _bind(self, view):
        self._views.add(view)
        vx._state(view, "animation", {"path": self._path, "loop": self._loop, "play": self._playing})

    def _sync(self, again=False):
        for view in list(self._views):
            if again:
                self._bind(view)
            else:
                state = view._props.get("state") or {}
                known = state.get("animation") or {}
                if known.get("loop") != self._loop:
                    self._bind(view)
                else:
                    vx._state(view, "animation_play", self._playing)

    def getBitmap(self):
        bitmap = av.Bitmap(*self._size)
        with av._lock:
            av._bitmaps[0] += 1
            bitmap._id = av._bitmaps[0]
        bitmap._rendered = True
        weakref.finalize(bitmap, _release, bitmap._id)
        native = _native("frames_render")
        return bitmap if native is not None and native(
            self._path, self._frame, bitmap.width, bitmap.height, bitmap._id) else None

    def draw(self, canvas):
        bitmap = self.getBitmap()
        if bitmap is not None:
            left, top = self.__dict__.get("_exd_bounds", (0, 0, 0, 0))[:2]
            canvas.drawBitmap(bitmap, left, top)


def _set_lottie(self, source, width=None, height=None, *args):
    drawable = source if isinstance(source, RLottieDrawable) else RLottieDrawable(
        source, *(int(v) for v in (width, height) if isinstance(v, (int, float))))
    drawable._loop = self.__dict__.get("_exd_loop", drawable._loop)
    self._exd_lottie = drawable
    self._exd_drawable = drawable
    drawable._bind(self)


def _play_lottie(self, *args):
    drawable = self.__dict__.get("_exd_lottie")
    if drawable is not None:
        drawable.start()


def _stop_lottie(self, *args):
    drawable = self.__dict__.get("_exd_lottie")
    if drawable is not None:
        drawable.stop()


def _repeat_lottie(self, value):
    self._exd_loop = bool(value)
    drawable = self.__dict__.get("_exd_lottie")
    if drawable is not None:
        drawable.setAutoRepeat(value)


def _image_drawable(original):
    def set_drawable(self, drawable=None):
        if isinstance(drawable, RLottieDrawable):
            _set_lottie(self, drawable)
            return
        if self.__dict__.pop("_exd_lottie", None) is not None:
            vx._state(self, "animation", {})
        original(self, drawable)
    return set_drawable


# Stickers

def _show_document(view, document):
    import exd_android
    loader = exd_android.FileLoader.getInstance(0)
    path = str(loader.getPathToAttach(document, True))
    mime = str(getattr(document, "mime_type", "") or "")

    def show():
        if mime in ("application/x-tgsticker", "video/webm"):
            view._exd_loop = True
            drawable = RLottieDrawable(path)
            drawable._loop = drawable._playing = True
            _set_lottie(view, drawable)
        else:
            m5._image_from_path(view, path)
    if os.path.isfile(path) and os.path.getsize(path):
        show()
        return
    loader.loadFile(document, None, 1, 0)

    def wait(left=120):
        if os.path.isfile(path) and os.path.getsize(path):
            show()
        elif left:
            _later(lambda: wait(left - 1), 500)
    _later(wait, 300)


def _sticker_update(self):
    name, number = self.__dict__.get("_exd_pack"), self.__dict__.get("_exd_number")
    if not name or number is None:
        return

    def load(left=20):
        found = m2.MediaDataController.getInstance(0).getStickerSetByName(name)
        documents = list(getattr(found, "documents", ()) or ())
        if documents:
            if 0 <= number < len(documents):
                _show_document(self, documents[number])
        elif left:
            _later(lambda: load(left - 1), 500)
    load()


def _sticker_number(self, value):
    self._exd_number = int(value)
    _sticker_update(self)


def _sticker_pack(self, value):
    self._exd_pack = str(value)
    _sticker_update(self)


# Controls

class RadialProgressView(av.View):
    _java_name = "org.telegram.ui.Components.RadialProgressView"

    def __init__(self, context=None, *args):
        av.View.__init__(self, context)
        self._exd_size_px, self._exd_line, self._exd_tint = av.dp(40), float(av.dp(3)), None
        self._exd_value = None
        self.setMinimumWidth(self._exd_size_px)
        self.setMinimumHeight(self._exd_size_px)
        self._exd_spin = ObjectAnimator.ofFloat(self, "rotation", 0.0, 360.0)
        self._exd_spin.setDuration(1100)
        self._exd_spin.setRepeatCount(-1)
        self._exd_spin.setInterpolator(m3.LinearInterpolator())

    def setProgressColor(self, color):
        self._exd_tint = int(color)
        self.invalidate()

    def setSize(self, value):
        self._exd_size_px = int(value)
        self.setMinimumWidth(self._exd_size_px)
        self.setMinimumHeight(self._exd_size_px)
        self.invalidate()

    def setStrokeWidth(self, value):
        self._exd_line = float(av.dp(value))
        self.invalidate()

    def setNoProgress(self, value):
        self._exd_value = None if value else 0.0
        self.invalidate()

    def setProgress(self, value):
        self._exd_value = float(value)
        self._exd_spin.cancel()
        self.setRotation(0)
        self.invalidate()

    def onDraw(self, canvas):
        paint = av.Paint(1)
        paint.setStyle(av.Paint.Style.STROKE)
        paint.setStrokeCap(av.Paint.Cap.ROUND)
        paint.setStrokeWidth(self._exd_line)
        paint.setColor(self._exd_tint if self._exd_tint is not None else av.theme_color("windowActiveTextFg"))
        side, line = min(self._exd_size_px, canvas.getWidth(), canvas.getHeight()), self._exd_line
        left, top = (canvas.getWidth() - side) / 2 + line, (canvas.getHeight() - side) / 2 + line
        sweep = 270.0 if self._exd_value is None else 360.0 * max(0.02, min(1.0, self._exd_value))
        canvas.drawArc(av.RectF(left, top, left + side - 2 * line, top + side - 2 * line), -90.0, sweep, False, paint)
        if self._exd_value is None and not self._exd_spin.isStarted():
            self._exd_spin.start()

    def onDetachedFromWindow(self):
        self._exd_spin.cancel()


class NumberPicker(av.LinearLayout):
    _java_name = "org.telegram.ui.Components.NumberPicker"

    def __init__(self, context=None, *args):
        av.LinearLayout.__init__(self, context)
        self.setOrientation(av.LinearLayout.HORIZONTAL)
        self._exd_min, self._exd_max, self._exd_number, self._exd_wrap = 0, 0, 0, None
        self._exd_format = self._exd_listener = self._exd_names = None
        self._exd_label = av.TextView(context)
        self._exd_label.setGravity(17)
        self._exd_label.setTextSize(18)
        self._exd_label.setMinWidth(av.dp(72))
        parts = [av.Button(context), self._exd_label, av.Button(context)]
        for button, text, step in ((parts[0], "-", -1), (parts[2], "+", 1)):
            button.setText(text)
            button.setOnClickListener(lambda view, step=step: self._step(step))
        for part in parts:
            self.addView(part)
        self._refresh()

    def _refresh(self):
        value, names = self._exd_number, self._exd_names
        if names and 0 <= value - self._exd_min < len(names):
            text = str(names[value - self._exd_min])
        elif self._exd_format is not None:
            text = av.call_listener(self._exd_format, "format", value)
        else:
            text = value
        self._exd_label.setText(str(text))

    def _step(self, step):
        old, value = self._exd_number, self._exd_number + step
        if value > self._exd_max or value < self._exd_min:
            if not self.getWrapSelectorWheel():
                return
            value = self._exd_min if step > 0 else self._exd_max
        self._exd_number = value
        self._refresh()
        if self._exd_listener is not None:
            _notify(self._exd_listener, "onValueChange", self, old, value)

    def setMinValue(self, value):
        self._exd_min = int(value)
        self.setValue(self._exd_number)

    def setMaxValue(self, value):
        self._exd_max = int(value)
        self.setValue(self._exd_number)

    def getMinValue(self):
        return self._exd_min

    def getMaxValue(self):
        return self._exd_max

    def setValue(self, value):
        self._exd_number = max(self._exd_min, min(int(value), max(self._exd_max, self._exd_min)))
        self._refresh()

    def getValue(self):
        return self._exd_number

    def setFormatter(self, value):
        self._exd_format = value
        self._refresh()

    def setDisplayedValues(self, values=None):
        self._exd_names = list(values) if values is not None else None
        self._refresh()

    def getDisplayedValues(self):
        return self._exd_names

    def setOnValueChangedListener(self, value):
        self._exd_listener = value

    def setWrapSelectorWheel(self, value):
        self._exd_wrap = bool(value)

    def getWrapSelectorWheel(self):
        return self._exd_wrap if self._exd_wrap is not None else self._exd_max - self._exd_min >= 3

    def setTextColor(self, color):
        self._exd_label.setTextColor(color)

    def setTextSize(self, value, *args):
        self._exd_label.setTextSize(value)


def _cell_colors(self, first, second=None, *args):
    self.textView.setTextColor(_color(first))
    if second is not None and getattr(self, "valueTextView", None) is not None:
        self.valueTextView.setTextColor(_color(second))


def _icon_cell(self, text, icon=None, divider=False, *args):
    self.setText(text, divider)
    if icon:
        self.imageView.setImageResource(icon) if isinstance(icon, (int, str)) else self.imageView.setImageDrawable(icon)
        if self.imageView.getParent() is None:
            self.addView(self.imageView, 0)


def _value_icon_cell(self, text, value, icon=None, divider=False, *args):
    self.setTextAndValue(text, value, divider)
    _icon_cell(self, text, icon, divider)


def _check_value(self, text, value, checked, multiline=False, divider=False, *args):
    self.setTextAndCheck(text, checked, divider)
    self.valueTextView.setText(value if value is not None else "")
    if self.valueTextView.getParent() is None:
        self.addView(self.valueTextView, 1)


def _cell_height(self, value):
    self.setMinimumHeight(av.dp(value))


def _multiline(self, value=True):
    self.valueTextView.setSingleLine(not value)


def _text_side(side):
    def set_side(self, drawable=None):
        current = list(self.getCompoundDrawables() or (None, None, None, None))
        current[side] = m2.drawable_by_name(drawable) if isinstance(drawable, str) and drawable else drawable or None
        self.setCompoundDrawables(*current)
    return set_side


class ScaleStateListAnimator(JavaObject):
    _java_name = "org.telegram.ui.Components.ScaleStateListAnimator"

    @staticmethod
    def apply(view, scale=0.1, tension=1.5):
        if view is None:
            return
        previous = view.__dict__.get("_touch")
        small = 1.0 - float(scale)

        def touch(target, event):
            action = event.getAction()
            if action == 0:
                view.animate().scaleX(small).scaleY(small).setDuration(80).start()
            elif action in (1, 3):
                view.animate().scaleX(1.0).scaleY(1.0).setInterpolator(
                    OvershootInterpolator(tension)).setDuration(350).start()
            return bool(_notify_result(previous, target, event))
        view._exd_press = previous
        view.setOnTouchListener(touch)

    @staticmethod
    def reset(view):
        if view is not None and "_exd_press" in view.__dict__:
            view.setOnTouchListener(view.__dict__.pop("_exd_press"))
            view.animate().scaleX(1.0).scaleY(1.0).setDuration(80).start()


def _notify_result(listener, *args):
    return av.call_listener(listener, "onTouch", *args) if listener is not None else False


class TransitionDrawable(av.LayerDrawable):
    _java_name = "android.graphics.drawable.TransitionDrawable"

    def __init__(self, layers=None):
        av.LayerDrawable.__init__(self, layers)
        self._part, self._views = 0.0, weakref.WeakSet()
        self._animator = None

    def _data(self):
        rows = [layer._data() for layer in self.layers[:2]]
        if len(rows) < 2:
            return rows[0] if rows else {"kind": "flat", "color": 0}
        data = dict(rows[1] if self._part > 0.5 else rows[0])
        if "color" in rows[0] and "color" in rows[1]:
            data["color"] = _blend(rows[0]["color"], rows[1]["color"], self._part, "argb")
        return data

    def _run(self, target, duration):
        if self._animator is not None:
            self._animator.cancel()
        self._animator = ValueAnimator.ofFloat(self._part, target)
        self._animator.setDuration(duration)

        def step(animator):
            self._part = float(animator.getAnimatedValue())
            for view in list(self._views):
                view._apply({"op": "bg", "value": self._data()})
        self._animator.addUpdateListener(step)
        self._animator.start()

    def startTransition(self, duration):
        self._part = 0.0
        self._run(1.0, duration)

    def reverseTransition(self, duration):
        self._run(0.0 if self._part > 0.5 else 1.0, duration)

    def resetTransition(self):
        self._part = 0.0


def _background(original):
    def set_background(self, drawable=None):
        if isinstance(drawable, TransitionDrawable):
            drawable._views.add(self)
        return original(self, drawable)
    return set_background


# Bulletins

_toasts = {}
_toast_ids = [0]


def show_toast(text, title="", button="", action=None, closed=None, icon="", duration=0):
    import extera_host
    native = _native("toast_show")
    if native is None:
        _extera.toast(str(text))
        return 0
    _toast_ids[0] += 1
    ident = _toast_ids[0]
    _toasts[ident] = [extera_host.owner_now(), action, closed, False]
    native(json.dumps({"id": ident, "text": str(text or ""), "title": str(title or ""), "button": str(button or ""),
                       "icon": raw_name(icon) if icon else "", "duration": int(duration or 0)}))
    return ident


def hide_toast(ident):
    native = _native("toast_hide")
    if native is not None and ident:
        native(int(ident))


def toast_event(args):
    import extera_host
    from android_utils import safe_call
    ident = int(args.get("id") or 0)
    entry = _toasts.get(ident)
    if entry is None:
        return False
    owner, action, closed, used = entry
    with extera_host._plugin_context(owner):
        if args.get("kind") == "action":
            entry[3] = True
            if action is not None:
                safe_call(getattr(action, "run", action))
        else:
            _toasts.pop(ident, None)
            if closed is not None and not used:
                safe_call(getattr(closed, "run", closed))
    return True


def _install_bulletins():
    from ui import bulletin
    helper = bulletin.BulletinHelper

    def put(name, function):
        setattr(helper, name, staticmethod(function))
    put("show_info", lambda message, fragment=None, *a, **k: show_toast(message, icon="info"))
    put("show_error", lambda message, fragment=None, *a, **k: show_toast(message, icon="error"))
    put("show_success", lambda message, fragment=None, *a, **k: show_toast(message, icon="contact_check"))
    put("show_simple", lambda text, icon=None, fragment=None, duration=None, *a, **k:
        show_toast(text, icon=icon, duration=duration))
    put("show_two_line", lambda title, subtitle, icon=None, fragment=None, duration=None, *a, **k:
        show_toast(subtitle, title=title, icon=icon, duration=duration))
    put("show_with_button", lambda text, icon=None, button_text="", on_click=None, fragment=None, duration=None, *a, **k:
        show_toast(text, button=button_text, action=on_click, icon=icon, duration=duration or 5000))
    put("show_undo", lambda text, on_undo=None, on_action=None, subtitle=None, fragment=None, *a, **k:
        show_toast(subtitle or text, title=text if subtitle else "", button=_word("Undo"), action=on_undo,
                   closed=on_action, icon="delete", duration=5000))
    put("show_copied_to_clipboard", lambda fragment=None, *a, **k:
        show_toast(_word("Copied to clipboard"), icon="copy"))
    put("show_link_copied", lambda fragment=None, *a, **k: show_toast(_word("Link copied to clipboard"), icon="copy"))
    put("show_file_saved_to_gallery", lambda fragment=None, *a, **k:
        show_toast(_word("Saved to gallery"), icon="ic_save_to_gallery"))
    put("show_file_saved_to_downloads", lambda file_type="DOCUMENT", amount=1, fragment=None, *a, **k:
        show_toast(_word("Saved to downloads"), icon="ic_download"))


_WORDS = {"Undo": "Отменить", "Copied to clipboard": "Скопировано", "Link copied to clipboard": "Ссылка скопирована",
          "Saved to gallery": "Сохранено в галерею", "Saved to downloads": "Сохранено в загрузки"}


def _word(text):
    try:
        import exd_java
        code = str(exd_java.LocaleController.getInstance().getCurrentLocale().getLanguage())
    except Exception:
        code = ""
    return _WORDS.get(text, text) if code == "ru" else text


def _bulletin_show(self, *args):
    icons = {"error": "error", "success": "contact_check"}
    self._exd_toast = show_toast(self._subtitle or self._text, title=self._text if self._subtitle else "",
                                 button=self._button or "", action=self._action,
                                 icon=self.__dict__.get("_exd_icon") or icons.get(self._kind, "info"),
                                 duration=self.__dict__.get("_exd_duration") or (5000 if self._button else 0),
                                 closed=self.__dict__.get("_exd_closed"))
    return self


def _bulletin_duration(self, value):
    self._exd_duration = int(value)
    return self


def _bulletin_hide(self, *args):
    hide_toast(self.__dict__.pop("_exd_toast", 0))


def _bulletin_hidden(self, action):
    self._exd_closed = action
    return self


def _undo_bulletin(self, *args):
    texts = m2._texts(args)
    actions = [a for a in args if callable(a) or hasattr(a, "run")]
    result = m2._Bulletin("info", texts[0] if texts else "", button=_word("Undo"),
                          action=actions[0] if actions else None)
    if len(actions) > 1:
        result._exd_closed = actions[1]
    return result


# Notifications

class NotificationManager(m2.NotificationManager):
    _java_name = "android.app.NotificationManager"
    _shown, _channels = {}, {}

    def notify(self, *args):
        notification = args[-1] if args else None
        title = getattr(notification, "_title", None) or getattr(notification, "title", None) or ""
        text = getattr(notification, "_text", None) or getattr(notification, "text", None) or ""
        key = args[:-1] if len(args) > 2 else (None,) + tuple(args[:-1])
        hide_toast(self._shown.pop(key, 0))
        if title or text:
            intent = getattr(notification, "_content_intent", None) or getattr(notification, "contentIntent", None)
            action = getattr(intent, "send", None)
            self._shown[key] = show_toast(text or title, title=title if text else "", duration=5000,
                                          button=_word("Open") if callable(action) else "", action=action)

    def cancel(self, *args):
        hide_toast(self._shown.pop(args if len(args) > 1 else (None,) + tuple(args), 0))

    def cancelAll(self):
        for key in list(self._shown):
            hide_toast(self._shown.pop(key))

    def createNotificationChannel(self, channel):
        self._channels[str(channel.getId() if hasattr(channel, "getId") else getattr(channel, "id", ""))] = channel

    def getNotificationChannel(self, ident):
        return self._channels.get(str(ident))

    def getNotificationChannels(self):
        return exd_java.ArrayList(list(self._channels.values()))

    def deleteNotificationChannel(self, ident):
        self._channels.pop(str(ident), None)

    def getActiveNotifications(self):
        return []


_WORDS["Open"] = "Открыть"


# Media

class MediaPlayer(m5.MediaPlayer):
    _java_name = "android.media.MediaPlayer"
    _start_at = 0
    _surface = None
    _size_listener = None
    _offset = 0

    def setOnVideoSizeChangedListener(self, listener):
        self._size_listener = listener

    def _info(self):
        if self.__dict__.get("_media") is None:
            try:
                self._media = json.loads(_extera.media_info(self._path, "") or "{}")
            except Exception:
                self._media = {}
        return self._media

    def setDataSource(self, *args):
        self._media = None
        m5.MediaPlayer.setDataSource(self, *args)

    def prepare(self):
        if not self._path or not os.path.isfile(self._path):
            raise exd_java.lookup("java.io.IOException")("Prepare failed.: status=0x1") \
                if exd_java.lookup("java.io.IOException") else IOError("Prepare failed.: status=0x1")
        self._prepared_once = True
        if self._size_listener is not None and self.getVideoWidth():
            _later(lambda: _notify(self._size_listener, "onVideoSizeChanged", self, self.getVideoWidth(),
                                   self.getVideoHeight()))
        if self._prepared is not None:
            _later(lambda: _notify(self._prepared, "onPrepared", self))

    def prepareAsync(self):
        try:
            self.prepare()
        except Exception:
            _later(self._fail)

    def getVideoWidth(self):
        return int(self._info().get("width") or 0) if self._path else 0

    def getVideoHeight(self):
        return int(self._info().get("height") or 0) if self._path else 0

    def setSurface(self, surface=None):
        self._surface = getattr(surface, "_exd_view", surface)

    def setDisplay(self, holder=None):
        self._surface = getattr(holder, "_exd_view", None)

    def _video(self, play):
        if self._surface is None or not self.getVideoWidth():
            return
        state = self._surface._props.get("state") or {}
        if (state.get("animation") or {}).get("path") != self._path:
            vx._state(self._surface, "animation", {"path": self._path, "loop": self._loop, "play": play})
        else:
            vx._state(self._surface, "animation_play", play)

    def start(self):
        if self._playing:
            return
        if not self._path or not os.path.isfile(self._path):
            self._fail()
            return
        self._video(True)
        self._offset = int(self._paused_at if self.__dict__.get("_paused_at") is not None else 0)
        silent = bool(self.getVideoWidth()) and not self._info().get("audio", True)
        if not silent and not _extera.audio_play(self._id, self._path, 1 if self._loop else 0, float(self._volume),
                                                 self._offset):
            self._fail()
            return
        self._playing = True
        self._started_at = time.monotonic() - self._offset / 1000.0
        self._start_watch()

    def pause(self):
        if self._playing:
            self._paused_at = self.getCurrentPosition()
            self._playing = False
            _extera.audio_stop(self._id)
            self._video(False)

    def stop(self):
        self._playing = False
        self._paused_at = 0
        _extera.audio_stop(self._id)
        self._video(False)

    def seekTo(self, position, *args):
        position = max(0, int(position))
        if self._playing:
            native = _native("audio_seek")
            if native is not None:
                native(self._id, position)
            self._started_at = time.monotonic() - position / 1000.0
        self._paused_at = position
        listener = self.__dict__.get("_seek_listener")
        if listener is not None:
            _later(lambda: _notify(listener, "onSeekComplete", self))

    def setOnSeekCompleteListener(self, listener):
        self._seek_listener = listener

    def getCurrentPosition(self):
        if not self._playing:
            return int(self.__dict__.get("_paused_at") or 0)
        elapsed, length = int((time.monotonic() - self._started_at) * 1000), self.getDuration()
        return elapsed if length <= 0 else elapsed % length if self._loop else min(elapsed, length)

    def getAudioSessionId(self):
        return self._id & 0x7FFFFFFF


class SurfaceHolder(JavaObject):
    _java_name = "android.view.SurfaceHolder"

    def __init__(self, view):
        self._exd_view = view
        self._callbacks = []

    def addCallback(self, callback):
        self._callbacks.append(callback)

    def removeCallback(self, callback):
        if callback in self._callbacks:
            self._callbacks.remove(callback)

    def getSurface(self):
        return Surface(self._exd_view)


class Surface(JavaObject):
    _java_name = "android.view.Surface"

    def __init__(self, source=None):
        self._exd_view = getattr(source, "_exd_view", source)

    def isValid(self):
        return self._exd_view is not None and self._exd_view._live

    def release(self):
        self._exd_view = None


class SurfaceTexture(Surface):
    _java_name = "android.graphics.SurfaceTexture"


class _VideoView(av.ImageView):
    def __init__(self, context=None, *args):
        av.ImageView.__init__(self, context)
        self._exd_known = None
        vx._state(self, "layout_watch", True)

    def onLayout(self, changed, left, top, right, bottom):
        size = (right - left, bottom - top)
        if size != self._exd_known and min(size) > 0:
            first, self._exd_known = self._exd_known is None, size
            self._sized(first, *size)


class TextureView(_VideoView):
    _java_name = "android.view.TextureView"
    _exd_texture = None
    _exd_texture_listener = None

    def setSurfaceTextureListener(self, listener):
        self._exd_texture_listener = listener

    def getSurfaceTexture(self):
        return self._exd_texture

    def isAvailable(self):
        return self._exd_texture is not None

    def _sized(self, first, width, height):
        if first:
            self._exd_texture = SurfaceTexture(self)
        _notify(self._exd_texture_listener,
                "onSurfaceTextureAvailable" if first else "onSurfaceTextureSizeChanged",
                self._exd_texture, width, height)


class SurfaceView(_VideoView):
    _java_name = "android.view.SurfaceView"

    def getHolder(self):
        found = self.__dict__.get("_exd_holder")
        if found is None:
            found = self._exd_holder = SurfaceHolder(self)
        return found

    def _sized(self, first, width, height):
        for callback in list(self.getHolder()._callbacks):
            if first and hasattr(callback, "surfaceCreated"):
                _notify(callback, "surfaceCreated", self.getHolder())
            if hasattr(callback, "surfaceChanged"):
                _notify(callback, "surfaceChanged", self.getHolder(), 1, width, height)


_MIMES = {"h264": "video/avc", "hevc": "video/hevc", "vp9": "video/x-vnd.on2.vp9", "vp8": "video/x-vnd.on2.vp8",
          "av1": "video/av01", "aac": "audio/mp4a-latm", "mp3": "audio/mpeg", "opus": "audio/opus",
          "vorbis": "audio/vorbis", "flac": "audio/flac", "pcm_s16le": "audio/raw", "mpeg4": "video/mp4v-es"}


class MediaExtractor(m5.MediaExtractor):
    _java_name = "android.media.MediaExtractor"
    SAMPLE_FLAG_SYNC = 1

    def __init__(self, *args):
        self._tracks, self._streams, self._packets, self._blob = [], [], [], b""
        self._chosen, self._at = set(), 0

    def setDataSource(self, *args):
        source = args[1] if len(args) >= 2 and not isinstance(args[0], str) else args[0] if args else None
        path = m5._path_from(source)
        data = bytes(_extera.media_packets(path)) if path and os.path.isfile(path) else b""
        if len(data) < 4:
            error = exd_java.lookup("java.io.IOException")
            raise (error if isinstance(error, type) and issubclass(error, Exception) else IOError)(
                "Failed to instantiate extractor.")
        size = int.from_bytes(data[:4], "little")
        header = json.loads(data[4:4 + size].decode("utf-8"))
        self._streams, self._packets, self._blob = header["streams"], header["packets"], data[4 + size:]
        self._tracks = []
        for stream in self._streams:
            values = {"mime": _MIMES.get(stream["codec"], "%s/%s" % (stream["kind"], stream["codec"])),
                      "durationUs": int(stream["duration"]), "bitrate": int(stream["bitrate"]), "_exd_stream": stream}
            if stream["kind"] == "video":
                values.update(width=stream["width"], height=stream["height"])
            elif stream["kind"] == "audio":
                values.update({"sample-rate": stream["rate"], "channel-count": stream["channels"]})
            self._tracks.append(m5.MediaFormat(values))
        self._at = 0

    def selectTrack(self, index):
        self._chosen.add(int(index))
        self._skip()

    def unselectTrack(self, index):
        self._chosen.discard(int(index))
        self._skip()

    def _skip(self):
        while self._at < len(self._packets) and self._packets[self._at][0] not in self._chosen:
            self._at += 1

    def _packet(self):
        return self._packets[self._at] if self._chosen and self._at < len(self._packets) else None

    def getSampleTrackIndex(self):
        packet = self._packet()
        return packet[0] if packet else -1

    def getSampleTime(self):
        packet = self._packet()
        return int(packet[1]) if packet else -1

    def getSampleSize(self):
        packet = self._packet()
        return packet[5] if packet else -1

    def getSampleFlags(self):
        packet = self._packet()
        return packet[3] if packet else -1

    def readSampleData(self, buffer, offset=0):
        packet = self._packet()
        if packet is None:
            return -1
        data = self._blob[packet[4]:packet[4] + packet[5]]
        put = getattr(buffer, "_exd_write", None)
        if callable(put):
            put(int(offset), data)
        else:
            _write_buffer(buffer, int(offset), data)
        return len(data)

    def advance(self):
        if self._packet() is None:
            return False
        self._at += 1
        self._skip()
        return self._packet() is not None

    def seekTo(self, position, mode=0):
        points = [i for i, p in enumerate(self._packets) if p[0] in self._chosen and p[3]]
        if not points:
            return
        before = [i for i in points if self._packets[i][1] <= position]
        after = [i for i in points if self._packets[i][1] >= position]
        if mode == 1:
            self._at = after[0] if after else len(self._packets)
        elif mode == 2:
            self._at = min(points, key=lambda i: abs(self._packets[i][1] - position))
        else:
            self._at = before[-1] if before else points[0]

    def release(self):
        self.__init__()


def _write_buffer(buffer, offset, data):
    if isinstance(buffer, (bytearray, memoryview)):
        buffer[offset:offset + len(data)] = data
        return
    store = next((v for v in vars(buffer).values() if isinstance(v, bytearray)), None)
    if store is None:
        raise TypeError("a writable buffer is required")
    if offset + len(data) > len(store):
        raise ValueError("buffer is too small")
    store[offset:offset + len(data)] = data


def _read_buffer(buffer, offset, size):
    if isinstance(buffer, (bytes, bytearray, memoryview)):
        return bytes(buffer[offset:offset + size])
    store = next((v for v in vars(buffer).values() if isinstance(v, (bytes, bytearray))), b"")
    return bytes(store[offset:offset + size])


class MediaMuxer(JavaObject):
    _java_name = "android.media.MediaMuxer"

    class OutputFormat:
        MUXER_OUTPUT_MPEG_4 = 0
        MUXER_OUTPUT_WEBM = 1
        MUXER_OUTPUT_3GPP = 2
        MUXER_OUTPUT_OGG = 4

    def __init__(self, path, kind=0):
        self._path = m5._path_from(path)
        self._kind = {1: "webm", 4: "opus"}.get(int(kind), "mp4")
        self._streams, self._packets, self._blob = [], [], bytearray()
        self._angle, self._active = 0, False

    def setOrientationHint(self, angle):
        self._angle = int(angle)

    def addTrack(self, value):
        stream = value._values.get("_exd_stream")
        if stream is None:
            codec = next((k for k, v in _MIMES.items() if v == value.getString("mime")), None)
            if codec is None:
                raise ValueError("Unsupported mime")
            stream = {"codec": codec, "width": value.getInteger("width"), "height": value.getInteger("height"),
                      "rate": value.getInteger("sample-rate"), "channels": value.getInteger("channel-count"),
                      "bitrate": value.getInteger("bitrate"), "extra": ""}
        self._streams.append(stream)
        return len(self._streams) - 1

    def start(self):
        self._active = True

    def writeSampleData(self, track, buffer, info):
        if not self._active:
            raise RuntimeError("Can't write, muxer is not started")
        data = _read_buffer(buffer, int(info.offset), int(info.size))
        moment = int(info.presentationTimeUs)
        self._packets.append([int(track), moment, moment, int(info.flags) & 1, len(self._blob), len(data)])
        self._blob += data

    def stop(self):
        if not self._active:
            return
        self._active = False
        error = _extera.media_mux(self._path, json.dumps({
            "format": self._kind, "streams": self._streams, "packets": self._packets, "rotation": self._angle}),
            bytes(self._blob))
        if error:
            raise RuntimeError("Failed to stop the muxer: " + error)

    def release(self):
        if self._active and self._packets:
            self.stop()


# Images in memory

class ImageLoader(m5.ImageLoader):
    _java_name = "org.telegram.messenger.ImageLoader"
    _cache = {}

    @staticmethod
    def getInstance():
        if not isinstance(m5.ImageLoader._instance, ImageLoader):
            m5.ImageLoader._instance = ImageLoader()
        return m5.ImageLoader._instance

    @staticmethod
    def _key(value):
        getter = getattr(value, "getKey", None)
        return str(getter() if callable(getter) else value)

    def getImageFromMemory(self, value, *args):
        return self._cache.get(self._key(value))

    def isInMemCache(self, value, *args):
        return self._key(value) in self._cache

    def putImageToCache(self, drawable, key, *args):
        self._cache[str(key)] = drawable
        while len(self._cache) > 128:
            self._cache.pop(next(iter(self._cache)))

    def removeImage(self, key, *args):
        self._cache.pop(str(key), None)

    def clearMemory(self):
        self._cache.clear()


# Drag

def _pill_config():
    import _compat
    return os.path.join(str(_compat._ApplicationLoader.getFilesDirFixed()), "pills.json")


def _save_pills(*args):
    with open(_pill_config(), "w", encoding="utf-8") as f:
        json.dump(list(m5.PillStackConfig.activePills), f)


def _load_pills(*args):
    try:
        with open(_pill_config(), encoding="utf-8") as f:
            saved = json.load(f)
    except (OSError, ValueError):
        return
    m5.PillStackConfig.activePills[:] = saved


def _sanitize_pills(*args):
    kept = [p for p in m5.PillStackConfig.activePills if str(p) in m5.PillRegistry._pills]
    m5.PillStackConfig.activePills[:] = list(dict.fromkeys(kept))


def _share_dismiss(self, *args):
    picker = self.__dict__.get("_picker")
    close = getattr(picker, "finishFragment", None)
    if callable(close):
        close()


def _transcribe_state(self):
    message = self.messageObject
    raw = getattr(getattr(message, "messageOwner", message), "_exd_data", None)
    return raw if isinstance(raw, dict) else {}


def _popup_update(self, *args):
    if not self._shown:
        return
    numbers = [int(a) for a in args if isinstance(a, (int, float))]
    x, y = self.__dict__.get("_place", (0, 0))
    if len(numbers) >= 4:
        x, y, self._width, self._height = numbers[:4]
    elif len(numbers) == 2:
        self._width, self._height = numbers
    self._show(x, y, self.__dict__.get("_gravity", 0x33))


def _popup_show(original):
    def show(self, x, y, gravity):
        self._place, self._gravity = (x, y), gravity
        original(self, x, y, gravity)
    return show


def _accent_boxes():
    def colors(self, background=None, unchecked=None, check=None, *args):
        if background is not None and _color(background) is not None:
            _accent(self, background)
        if unchecked is not None and _color(unchecked) is not None:
            _accent(self, unchecked, "track")
    return colors


def _tint_list(self, colors=None):
    value = _tint_of(colors)
    _accent(self, value)
    self._exd_tint = colors


def install():
    bitmap, canvas = av.Bitmap, av.Canvas
    bitmap._draw_op = _bitmap_draw
    bitmap._used = property(_bitmap_used)
    render = bitmap._render

    def fresh(self):
        old = self._id
        render(self)
        if self._id != old and self._id:
            if old:
                _release(old)
            weakref.finalize(self, _release, self._id)
    bitmap._render = fresh
    for part, target in ((_CanvasPart, canvas), (_PaintPart, av.Paint)):
        for name, value in vars(part).items():
            if not name.startswith("__"):
                setattr(target, name, value)

    watch = vx._watch_events

    def watch_events(view, send=True):
        watch(view, send)
        if _draws(view):
            view._exd_draws = True
            if not vx._read(view, "layout_watch", False):
                vx._state(view, "layout_watch", True, send)
    vx._watch_events = watch_events
    layout = vx._View.layout

    def laid(self, *args):
        layout(self, *args)
        if self.__dict__.get("_exd_draws"):
            _redraw(self)
    for target in (av.View,):
        target.layout = laid
        target.invalidate = target.postInvalidate = _invalidate
        target.requestLayout = target.forceLayout = _request_layout
        target.animate = _animate
        target.setBackground = _background(target.setBackground)
        if not hasattr(target, "dispatchDraw"):
            target.dispatchDraw = _dispatch_draw
    av.ViewPropertyAnimator = ViewPropertyAnimator
    av.DecelerateInterpolator, av.OvershootInterpolator = DecelerateInterpolator, OvershootInterpolator

    image = av.ImageView
    image.setImageDrawable = _image_drawable(image.setImageDrawable)
    for target in (av.ProgressBar, av.SeekBar):
        target.setProgressColor, target.setBackColor = _progress_color, _back_color
        target.setProgressTintList = target.setIndeterminateTintList = _tint_list
        target.setProgressBackgroundTintList = lambda self, colors=None: _accent(self, _tint_of(colors), "track")
    for target in (av.CheckBox, av.Switch):
        target.setButtonTintList = target.setThumbTintList = _tint_list
        target.setTrackTintList = lambda self, colors=None: _accent(self, _tint_of(colors), "track")

    backup = m2.BackupImageView
    backup.setRoundRadius, backup.setForUserOrChat = _round_radius, _set_peer
    backup.clearImage, backup.setAspectFit, backup.setSize = _clear_image, _aspect_fit, _image_size
    backup.setBlurAllowed, backup.setHasBlur = _blur_allowed, _has_blur
    lottie = m5.RLottieImageView
    lottie.setAnimation, lottie.playAnimation, lottie.stopAnimation = _set_lottie, _play_lottie, _stop_lottie
    lottie.setAutoRepeat = _repeat_lottie
    lottie.getAnimatedDrawable = lambda self: self.__dict__.get("_exd_lottie")
    m5.StickerImageView.setStickerNum, m5.StickerImageView.setStickerPackName = _sticker_number, _sticker_pack

    boxes = _accent_boxes()
    m5.CheckBox2.setColor = boxes
    m5.CheckBox2.setDrawBackgroundAsArc = lambda self, value=0: setattr(self, "_exd_arc", int(value))
    m5.RadioColorCell.setCheckColor = lambda self, first, second=None: boxes(self.radio, second, first)
    m5.TextCell.setColors = _cell_colors
    m5.TextCell.setTextAndIcon, m5.TextCell.setTextAndValueAndIcon = _icon_cell, _value_icon_cell
    m5.TextCheckCell.setColors = lambda self, first, *rest: _cell_colors(self, first)
    m5.TextCheckCell.setTypeface = lambda self, value: self.textView.setTypeface(value)
    m5.TextCheckCell.setTextAndValueAndCheck = _check_value
    m5.TextDetailSettingsCell.setMultilineDetail = _multiline
    m5.HeaderCell.setTextSize = lambda self, value: self.textView.setTextSize(value)
    m5.HeaderCell.setHeight = _cell_height
    m5.UserCell.update = lambda self, mask=0: self.setData(self.currentObject, None, self.statusTextView.getText())
    m5.EditTextCaption.setHintColor = lambda self, color: self.setHintTextColor(color)
    m5.EditTextCaption.setCursorColor = lambda self, color: vx._state(self, "cursor_color", int(color))
    m5.SimpleTextView.setLeftDrawable, m5.SimpleTextView.setRightDrawable = _text_side(0), _text_side(2)
    m5.PopupWindow._show = _popup_show(m5.PopupWindow._show)
    m5.PopupWindow.update = _popup_update
    m5.ShareAlert.dismiss = _share_dismiss
    config = m5.PillStackConfig
    config.savePillsLayout, config.loadConfig = staticmethod(_save_pills), staticmethod(_load_pills)
    config.sanitizePills = staticmethod(_sanitize_pills)

    import exd_player
    button = exd_player.TranscribeButton
    button.isOpen = lambda self: bool(self.__dict__.get("_open", _transcribe_state(self).get("transcription_open")))
    button.setOpen = lambda self, value, *a: setattr(self, "_open", bool(value))
    button.isLoading = lambda self: bool(self.__dict__.get("_loading", _transcribe_state(self).get("transcription_loading")))
    button.setLoading = lambda self, value, *a: setattr(self, "_loading", bool(value))
    exd_player.ActionBarMenuSubItem.setColors = lambda self, text, icon=None: self.setTextColor(text)

    toast = m2._Bulletin
    toast.show, toast.hide = _bulletin_show, _bulletin_hide
    toast.setDuration, toast.setOnHideListener = _bulletin_duration, _bulletin_hidden
    m2.BulletinFactory.createUndoBulletin = _undo_bulletin
    _install_bulletins()

    m2._AndroidUtilitiesExtras.isOnUIThread = staticmethod(_is_ui_thread)
    parser = exd_java.lookup("androidx.core.graphics.PathParser")
    parser.createPathFromPathData = staticmethod(_svg_path)
    classes = [Matrix, Path, Shader, LinearGradient, RadialGradient, SweepGradient, BitmapShader, DashPathEffect,
               DecelerateInterpolator, OvershootInterpolator, AnticipateInterpolator, BounceInterpolator, Animator,
               PropertyValuesHolder, ValueAnimator, ObjectAnimator, AnimatorSet, ViewPropertyAnimator,
               TransitionManager, RLottieDrawable, RadialProgressView, NumberPicker, ScaleStateListAnimator,
               TransitionDrawable, NotificationManager, MediaPlayer, SurfaceHolder, Surface, SurfaceTexture,
               TextureView, SurfaceView, MediaExtractor, MediaMuxer, ImageLoader] + list(Transitions.values())
    import _compat
    for cls in classes:
        names = [cls._java_name]
        if cls._java_name.startswith("android.transition."):
            names.append("androidx." + cls._java_name[len("android."):])
        if cls is NumberPicker:
            names.append("android.widget.NumberPicker")
        for name in names:
            exd_java._CLASSES[name] = cls
            package, _, short = name.rpartition(".")
            _compat.SHIMS.setdefault(package, {})[short] = cls
    for module in (m2, m3, m5, av):
        for cls in classes:
            if cls.__name__ in vars(module):
                setattr(module, cls.__name__, cls)


def _is_ui_thread():
    native = _native("is_main_thread")
    return bool(native()) if native is not None else threading.current_thread() is threading.main_thread()
