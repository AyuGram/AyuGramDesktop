import json
import threading

import _compat
import _extera


# State

_ids = [0]
_bitmaps = [0]
_lock = threading.RLock()
_views = {}
_sheets = {}
_metrics = None
_metrics_lock = threading.Lock()


def _nid():
    with _lock:
        _ids[0] += 1
        return _ids[0]


def _native(name):
    return getattr(_extera, name, None)


def _send_update(op):
    native = _native("views_update")
    if native is None:
        return
    try:
        native(json.dumps(op, ensure_ascii=False))
    except Exception:
        pass


def _metrics_data():
    global _metrics
    with _metrics_lock:
        if _metrics is None:
            native = _native("ui_metrics")
            if native is None:
                _metrics = {"dp": 2.0, "width": 1080, "height": 1920}
            else:
                try:
                    _metrics = json.loads(native())
                except Exception:
                    _metrics = {"dp": 2.0, "width": 1080, "height": 1920}
        return _metrics


class _DisplaySize:
    @property
    def x(self):
        return int(_metrics_data().get("width", 1080))

    @property
    def y(self):
        return int(_metrics_data().get("height", 1920))


displaySize = _DisplaySize()


def dp(value):
    try:
        return int(round(float(value) * float(_metrics_data().get("dp", 2.0))))
    except Exception:
        return int(value)


def density():
    try:
        return float(_metrics_data().get("dp", 2.0))
    except Exception:
        return 2.0


def theme_color(name):
    native = _native("theme_color")
    if native is None:
        return 0
    try:
        return int(native(str(name)))
    except Exception:
        return 0


_owners = {}


def _scope(view_id):
    import extera_host
    return extera_host.owner_scope(_owners.get(view_id))


def _accepts(fn, count):
    import inspect
    try:
        params = list(inspect.signature(fn).parameters.values())
    except (TypeError, ValueError):
        return True
    if any(p.kind == p.VAR_POSITIONAL for p in params):
        return True
    required = [p for p in params if p.default is p.empty and p.kind in (p.POSITIONAL_ONLY, p.POSITIONAL_OR_KEYWORD)]
    return len(required) <= count <= len(params)


def call_listener(listener, method, *args):
    from android_utils import safe_call
    if listener is None:
        return None
    fn = getattr(listener, method, None)
    if not callable(fn):
        fn = listener if callable(listener) else None
    if fn is None:
        return None
    for count in range(len(args), -1, -1):
        if _accepts(fn, count):
            return safe_call(fn, *args[:count])
    return safe_call(fn)


def _fire_click(view):
    call_listener(view._click, "onClick", view)


def dispatch_click(view_id):
    with _lock:
        view = _views.get(view_id)
    if view is None:
        return False
    with _scope(view_id):
        _fire_click(view)
    return True


def dispatch_text_changed(view_id, text):
    with _lock:
        view = _views.get(view_id)
    if view is None:
        return False
    from android_utils import safe_call
    previous = str(view._props.get("text") or "")
    text = str(text)
    view._props["text"] = text
    with _scope(view_id):
        for watcher in getattr(view, "_watchers", []):
            safe_call(getattr(watcher, "beforeTextChanged", None), previous, 0, len(previous), len(text))
            safe_call(getattr(watcher, "onTextChanged", None), text, 0, len(previous), len(text))
            safe_call(getattr(watcher, "afterTextChanged", None), text)
    return True


def dispatch_checked(view_id, checked):
    with _lock:
        view = _views.get(view_id)
    if view is None:
        return False
    from android_utils import safe_call
    view._props["checked"] = bool(checked)
    listener = getattr(view, "_checked_listener", None)
    with _scope(view_id):
        safe_call(getattr(listener, "onCheckedChanged", listener), view, bool(checked))
        _fire_click(view)
    return True


def dispatch_progress(view_id, progress, phase="change"):
    with _lock:
        view = _views.get(view_id)
    if view is None:
        return False
    from android_utils import safe_call
    view._props["progress"] = int(progress)
    listener = getattr(view, "_seek_listener", None)
    if listener is None:
        return True
    with _scope(view_id):
        if phase == "start":
            safe_call(getattr(listener, "onStartTrackingTouch", None), view)
        elif phase == "stop":
            safe_call(getattr(listener, "onStopTrackingTouch", None), view)
        else:
            safe_call(getattr(listener, "onProgressChanged", None), view, int(progress), True)
    return True


def handle_sheet_closed(sheet_id):
    entry = _sheets.pop(sheet_id, None)
    if entry and entry.get("overlay") is not None:
        _overlays.pop(entry["overlay"], None)
    if entry and entry.get("dismiss") is not None:
        call_listener(entry["dismiss"], "onDismiss", entry.get("owner"))
    with _lock:
        for view in list(_views.values()):
            if view._sheet == sheet_id:
                view._sheet = None
                view._live = False
    return True


# Drawables

class GradientDrawable:
    RECTANGLE = 0
    OVAL = 1
    LINE = 2
    RING = 3
    LINEAR_GRADIENT = 0
    RADIAL_GRADIENT = 1
    SWEEP_GRADIENT = 2

    class Orientation:
        TOP_BOTTOM = "TOP_BOTTOM"
        TR_BL = "TR_BL"
        RIGHT_LEFT = "RIGHT_LEFT"
        BR_TL = "BR_TL"
        BOTTOM_TOP = "BOTTOM_TOP"
        BL_TR = "BL_TR"
        LEFT_RIGHT = "LEFT_RIGHT"
        TL_BR = "TL_BR"

    def __init__(self, orientation=None, colors=None):
        self.kind = "rounded"
        self.radius = 0
        self.color = None
        self.gradient = list(colors) if colors else None
        self.orientation = orientation
        self.stroke = None

    def setCornerRadius(self, radius):
        self.radius = float(radius)
        return self

    def setShape(self, shape):
        self.shape = shape
        return self

    def __getattr__(self, item):
        import _compat
        return _compat.bean(self, "android.graphics.drawable.GradientDrawable", item)

    def setColor(self, color):
        self.color = int(color) if color is not None else None
        return self

    def setColors(self, colors):
        self.gradient = list(colors) if colors else None
        return self

    def setOrientation(self, orientation):
        self.orientation = orientation
        return self

    def setStroke(self, width, color):
        self.stroke = [float(width), int(color)]
        return self

    def _data(self):
        data = {"kind": "rounded", "radius": self.radius}
        if self.color is not None:
            data["color"] = self.color
        if self.gradient:
            data["gradient"] = [int(c) for c in self.gradient]
        if self.stroke:
            data["stroke"] = self.stroke
        return data


class ColorDrawable:
    def __init__(self, color):
        self.color = int(color)

    def _data(self):
        return {"kind": "flat", "color": self.color}


class BitmapDrawable:
    def __init__(self, resources=None, bitmap=None):
        self.bitmap = bitmap

    def _data(self):
        if self.bitmap is not None:
            self.bitmap._render()
            return {"kind": "bitmap", "bitmap": self.bitmap._id}
        return {"kind": "flat", "color": 0}


class Drawable:
    pass


class LayerDrawable:
    def __init__(self, layers=None):
        self.layers = list(layers or [])
        self._insets = {}

    def setLayerInset(self, index, left, top, right, bottom):
        self._insets[int(index)] = (int(left), int(top), int(right), int(bottom))
        return self

    def getNumberOfLayers(self):
        return len(self.layers)

    def getDrawable(self, index):
        return self.layers[index]

    @staticmethod
    def _layer_color(data):
        colors = data.get("gradient") or []
        if colors:
            parts = [int(c) & 0xFFFFFFFF for c in colors]
            channel = lambda shift: sum((c >> shift) & 0xFF for c in parts) // len(parts)
            value = (channel(24) << 24) | (channel(16) << 16) | (channel(8) << 8) | channel(0)
            return value - (1 << 32) if value >= (1 << 31) else value
        return data.get("color")

    def _data(self):
        if not self.layers:
            return {"kind": "flat", "color": 0}
        datas = [layer._data() if hasattr(layer, "_data") else {} for layer in self.layers]
        top = len(datas) - 1
        base = dict(datas[top])
        inset = self._insets.get(top, (0, 0, 0, 0))
        border = max(inset) if inset else 0
        if top > 0 and border > 0 and "stroke" not in base:
            under = datas[top - 1]
            color = self._layer_color(under)
            if color is not None:
                base["stroke"] = [border, color]
            for key in ("radius", "radii"):
                if key in under and key not in base:
                    base[key] = under[key]
            if "radius" in under and "radius" in base:
                base["radius"] = under["radius"]
        return base


# Graphics

class Typeface(metaclass=_compat.ClassMeta):
    NORMAL = 0
    BOLD = 1
    ITALIC = 2
    BOLD_ITALIC = 3
    DEFAULT = 0
    DEFAULT_BOLD = 1
    MONOSPACE = 2
    SANS_SERIF = 3
    SERIF = 4


class RectF:
    def __init__(self, left=0, top=0, right=0, bottom=0):
        self.left = float(left)
        self.top = float(top)
        self.right = float(right)
        self.bottom = float(bottom)


class Paint(metaclass=_compat.ClassMeta):
    ANTI_ALIAS_FLAG = 1
    FILTER_BITMAP_FLAG = 2
    DITHER_FLAG = 4
    UNDERLINE_TEXT_FLAG = 8
    STRIKE_THRU_TEXT_FLAG = 16
    FAKE_BOLD_TEXT_FLAG = 32
    SUBPIXEL_TEXT_FLAG = 128

    def __getattr__(self, item):
        import _compat
        return _compat.bean(self, "android.graphics.Paint", item)

    class Style:
        FILL = 0
        STROKE = 1
        FILL_AND_STROKE = 2

    class Align:
        LEFT = 0
        CENTER = 1
        RIGHT = 2

    class Cap:
        BUTT = 0
        ROUND = 1
        SQUARE = 2

    class Join:
        MITER = 0
        ROUND = 1
        BEVEL = 2

    def setStrokeCap(self, cap):
        self.stroke_cap = cap
        return self

    def getStrokeCap(self):
        return getattr(self, "stroke_cap", Paint.Cap.BUTT)

    def setStrokeJoin(self, join):
        self.stroke_join = join
        return self

    def getStrokeJoin(self):
        return getattr(self, "stroke_join", Paint.Join.MITER)

    def __init__(self, flags=0):
        self.style = Paint.Style.FILL
        self.color = 0xFF000000
        self.stroke_width = 1.0
        self.text_size = 16.0
        self.text_align = Paint.Align.LEFT
        self.typeface = Typeface.DEFAULT

    def setStyle(self, style):
        self.style = style
        return self

    def setColor(self, color):
        self.color = int(color)
        return self

    def setStrokeWidth(self, width):
        self.stroke_width = float(width)
        return self

    def setTextSize(self, size):
        self.text_size = float(size)
        return self

    def setTextAlign(self, align):
        self.text_align = align
        return self

    def setTypeface(self, typeface):
        self.typeface = typeface if typeface is not None else Typeface.DEFAULT
        return self

    def measureText(self, text):
        native = _native("measure_text")
        if native is None:
            return float(len(str(text)) * self.text_size * 0.55)
        try:
            return float(native(str(text), int(self.text_size),
                                int(self.typeface) == Typeface.DEFAULT_BOLD))
        except Exception:
            return float(len(str(text)) * self.text_size * 0.55)

    def _data(self):
        return {
            "style": int(self.style),
            "color": int(self.color),
            "stroke_width": self.stroke_width,
            "text_size": self.text_size,
            "text_align": int(self.text_align),
            "bold": int(self.typeface) == Typeface.DEFAULT_BOLD,
        }


class Bitmap:
    class Config:
        ARGB_8888 = 0
        RGB_565 = 1
        ALPHA_8 = 2

    def __init__(self, width, height, config=None):
        self._id = None
        self.width = int(width)
        self.height = int(height)
        self.ops = []
        self._rendered = False

    @staticmethod
    def createBitmap(width, height, config=None):
        return Bitmap(width, height, config)

    def _render(self):
        if self._rendered:
            return
        self._rendered = True
        with _lock:
            _bitmaps[0] += 1
            self._id = _bitmaps[0]
        native = _native("views_render_canvas")
        if native is None:
            return
        try:
            native(self._id, self.width, self.height,
                   json.dumps(self.ops, ensure_ascii=False))
        except Exception:
            pass


class Canvas:
    def __init__(self, bitmap):
        self._bitmap = bitmap

    def _op(self, data):
        data["paint"] = self._paint._data() if getattr(self, "_paint", None) else None
        self._bitmap.ops.append(data)

    def _draw(self, paint):
        self._paint = paint

    def drawRoundRect(self, rect, rx, ry, paint):
        self._draw(paint)
        self._op({"op": "rrect", "rect": [rect.left, rect.top, rect.right, rect.bottom],
                  "rx": float(rx), "ry": float(ry)})

    def drawRect(self, rect, paint):
        self._draw(paint)
        self._op({"op": "rect", "rect": [rect.left, rect.top, rect.right, rect.bottom]})

    def drawCircle(self, cx, cy, radius, paint):
        self._draw(paint)
        self._op({"op": "circle", "cx": float(cx), "cy": float(cy), "radius": float(radius)})

    def drawLine(self, x1, y1, x2, y2, paint):
        self._draw(paint)
        self._op({"op": "line", "from": [float(x1), float(y1)], "to": [float(x2), float(y2)]})

    def drawArc(self, rect, start, sweep, use_center, paint):
        self._draw(paint)
        self._op({"op": "arc", "rect": [rect.left, rect.top, rect.right, rect.bottom],
                  "start": float(start), "sweep": float(sweep)})

    def drawText(self, text, x, y, paint):
        self._draw(paint)
        self._op({"op": "text", "text": str(text), "x": float(x), "y": float(y)})

    def drawBitmap(self, bitmap, left, top, paint=None):
        bitmap._render()
        self._op({"op": "bitmap", "bitmap": bitmap._id,
                  "x": float(left), "y": float(top)})


# Views

class _UiClassMeta(type):
    def __getattr__(cls, item):
        if item.startswith("_"):
            raise AttributeError(item)
        return _compat.member(cls.__dict__.get("_java_name") or cls.__name__, item)


class _ThemeMeta(type):
    def __getattr__(cls, item):
        if item.startswith("key_"):
            return "windowFg"
        if item.startswith("__"):
            raise AttributeError(item)
        raise _compat.absent("org.telegram.ui.ActionBar.Theme", item)


class Gravity:
    LEFT = 3
    TOP = 48
    RIGHT = 5
    BOTTOM = 80
    CENTER = 17
    CENTER_VERTICAL = 16
    CENTER_HORIZONTAL = 1
    NO_GRAVITY = 0
    START = 8388611
    END = 8388613
    FILL = 119
    FILL_HORIZONTAL = 7
    FILL_VERTICAL = 112


class LayoutParams:
    MATCH_PARENT = -1
    WRAP_CONTENT = -2

    def __init__(self, width=-2, height=-2, gravity=None):
        if isinstance(width, LayoutParams):
            source = width
            width, height, gravity = source.width, source.height, source.gravity
            self.weight = getattr(source, "weight", 0.0)
            self.margins = list(getattr(source, "margins", [0, 0, 0, 0]))
        else:
            self.weight = 0.0
            self.margins = [0, 0, 0, 0]
        self.width = width
        self.height = height
        self.gravity = gravity

    def setMargins(self, left, top, right, bottom):
        self.margins = [int(left), int(top), int(right), int(bottom)]
        return self


class LayoutHelper:
    MATCH_PARENT = -1
    WRAP_CONTENT = -2

    @staticmethod
    def _size(value):
        value = float(value or 0)
        return int(value) if value < 0 else int(dp(value))

    @staticmethod
    def _build(width, height, gravity, margins):
        params = LayoutParams(LayoutHelper._size(width), LayoutHelper._size(height), gravity)
        if margins:
            values = [int(dp(float(m or 0))) for m in (list(margins) + [0, 0, 0, 0])[:4]]
            params.setMargins(*values)
        return params

    @staticmethod
    def createLinear(width=-1, height=-2, *args):
        args = list(args)
        weight = 0.0
        gravity = None
        if args and isinstance(args[0], float):
            weight = args.pop(0)
        if len(args) in (1, 5):
            gravity = int(args.pop(0))
        params = LayoutHelper._build(width, height, gravity, args)
        params.weight = weight
        return params

    @staticmethod
    def createFrame(width=-1, height=-2, *args):
        args = list(args)
        gravity = None
        if len(args) in (1, 5):
            gravity = int(args.pop(0))
        return LayoutHelper._build(width, height, gravity, args)

    @staticmethod
    def createRelative(width=-1, height=-2, *args):
        return LayoutHelper._build(width, height, None, list(args)[:4])

    @staticmethod
    def createScroll(width=-1, height=-2, gravity=None, *args):
        return LayoutHelper._build(width, height, gravity, list(args)[:4])

    createLinearRelatively = createLinear
    createFrameRelatively = createFrame


class ViewPropertyAnimator:
    def __init__(self, view):
        self._view = view
        self._alpha = None
        self._tx = None
        self._ty = None
        self._duration = None
        self._delay = 0
        self._props = {}
        self._end = []
        self._begin = []
        self._listener = None

    def _prop(self, name, value):
        self._props[name] = float(value)
        return self

    def scaleX(self, value):
        return self._prop("ScaleX", value)

    def scaleY(self, value):
        return self._prop("ScaleY", value)

    def rotation(self, value):
        return self._prop("Rotation", value)

    def rotationX(self, value):
        return self._prop("RotationX", value)

    def rotationY(self, value):
        return self._prop("RotationY", value)

    def translationZ(self, value):
        return self._prop("TranslationZ", value)

    def x(self, value):
        return self._prop("X", value)

    def y(self, value):
        return self._prop("Y", value)

    def z(self, value):
        return self._prop("Z", value)

    def scaleXBy(self, value):
        return self._prop("ScaleX", self._current("ScaleX", 1.0) + float(value))

    def scaleYBy(self, value):
        return self._prop("ScaleY", self._current("ScaleY", 1.0) + float(value))

    def rotationBy(self, value):
        return self._prop("Rotation", self._current("Rotation", 0.0) + float(value))

    def alphaBy(self, value):
        return self.alpha(self._current("Alpha", 1.0) + float(value))

    def translationXBy(self, value):
        return self.translationX(self._current("TranslationX", 0.0) + float(value))

    def translationYBy(self, value):
        return self.translationY(self._current("TranslationY", 0.0) + float(value))

    def _current(self, name, default):
        getter = getattr(self._view, "get" + name, None)
        try:
            return float(getter()) if callable(getter) else default
        except Exception:
            return default

    def setStartDelay(self, ms):
        self._delay = max(0, int(ms))
        return self

    def getStartDelay(self):
        return self._delay

    def getDuration(self):
        return self._duration if self._duration is not None else 200

    def setListener(self, listener):
        self._listener = listener
        return self

    def setUpdateListener(self, listener):
        return self

    def withStartAction(self, action):
        self._begin.append(action)
        return self

    def withEndAction(self, action):
        self._end.append(action)
        return self

    def _call(self, target, name, *args):
        method = getattr(target, name, None)
        call = method if callable(method) else getattr(target, "run", None) or target
        try:
            call(*args) if callable(call) else None
        except Exception:
            import traceback
            traceback.print_exc()

    def alpha(self, value):
        self._alpha = float(value)
        return self

    def translationX(self, value):
        self._tx = float(value)
        return self

    def translationY(self, value):
        self._ty = float(value)
        return self

    def setDuration(self, ms):
        self._duration = int(ms)
        return self

    def setInterpolator(self, i):
        return self

    def withLayer(self):
        return self

    def start(self):
        import _extera
        duration = self._duration if self._duration is not None else 200
        listener = self._listener

        def run():
            for action in self._begin:
                self._call(action, "run")
            if listener is not None:
                self._call(listener, "onAnimationStart", self)
            self._view._apply({
                "op": "animate",
                "alpha": self._alpha,
                "tx": self._tx,
                "ty": self._ty,
                "duration": duration,
            })
            for name, value in self._props.items():
                setter = getattr(self._view, "set" + name, None)
                if callable(setter):
                    try:
                        setter(value)
                    except Exception:
                        pass
            if self._end or listener is not None:
                def finish():
                    for action in self._end:
                        self._call(action, "run")
                    if listener is not None:
                        self._call(listener, "onAnimationEnd", self)
                _extera.run_on_main(finish, int(duration))
        if self._delay:
            _extera.run_on_main(run, int(self._delay))
        else:
            run()

    def cancel(self):
        self._view._apply({"op": "animate_cancel"})


class View(metaclass=_UiClassMeta):
    FOCUS_BACKWARD = 1
    FOCUS_FORWARD = 2
    FOCUS_LEFT = 17
    FOCUS_UP = 33
    FOCUS_RIGHT = 66
    FOCUS_DOWN = 130
    SCROLLBARS_INSIDE_OVERLAY = 0
    SCROLLBARS_INSIDE_INSET = 0x01000000
    SCROLLBARS_OUTSIDE_OVERLAY = 0x02000000
    SCROLLBARS_OUTSIDE_INSET = 0x03000000
    SYSTEM_UI_FLAG_VISIBLE = 0
    SYSTEM_UI_FLAG_LOW_PROFILE = 1
    SYSTEM_UI_FLAG_HIDE_NAVIGATION = 2
    SYSTEM_UI_FLAG_FULLSCREEN = 4
    SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR = 16
    SYSTEM_UI_FLAG_LAYOUT_STABLE = 256
    SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION = 512
    SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN = 1024
    SYSTEM_UI_FLAG_IMMERSIVE = 2048
    SYSTEM_UI_FLAG_IMMERSIVE_STICKY = 4096
    SYSTEM_UI_FLAG_LIGHT_STATUS_BAR = 8192
    ALPHA = "alpha"
    TRANSLATION_X = "translationX"
    TRANSLATION_Y = "translationY"
    TRANSLATION_Z = "translationZ"
    SCALE_X = "scaleX"
    SCALE_Y = "scaleY"
    ROTATION = "rotation"
    ROTATION_X = "rotationX"
    ROTATION_Y = "rotationY"
    X = "x"
    Y = "y"
    VISIBLE = 0
    INVISIBLE = 4
    GONE = 8
    OVER_SCROLL_ALWAYS = 0
    OVER_SCROLL_IF_CONTENT_SCROLLS = 1
    OVER_SCROLL_NEVER = 2
    IMPORTANT_FOR_ACCESSIBILITY_AUTO = 0
    IMPORTANT_FOR_ACCESSIBILITY_YES = 1
    IMPORTANT_FOR_ACCESSIBILITY_NO = 2
    IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS = 4
    LAYER_TYPE_NONE = 0
    LAYER_TYPE_SOFTWARE = 1
    LAYER_TYPE_HARDWARE = 2
    TEXT_ALIGNMENT_CENTER = 4
    TEXT_ALIGNMENT_VIEW_START = 5
    TEXT_ALIGNMENT_VIEW_END = 6
    LAYOUT_DIRECTION_LTR = 0
    LAYOUT_DIRECTION_RTL = 1

    def __getattr__(self, item):
        if item.startswith("__") or item.startswith("_"):
            raise AttributeError(item)
        import exd_java
        raise _compat.absent(exd_java._java_name_of(self), item)

    class OnClickListener:
        def onClick(self, view):
            pass

    def __init__(self, context=None, attrs=None, defStyleAttr=0, defStyleRes=0):
        self._id = _nid()
        self._context = context
        try:
            import extera_host
            _owners[self._id] = extera_host.owner_now()
        except Exception:
            _owners[self._id] = "<unknown>"
        with _lock:
            _views[self._id] = self
        self._children = []
        self._parent = None
        self._click = None
        self._sheet = None
        self._live = False
        self._props = {
            "type": "view",
            "visible": True,
            "visibility": 0,
            "padding": None,
            "bg": None,
        }

    def _set_prop(self, key, value, op=None):
        self._props[key] = value
        if op:
            op["id"] = self._id
            self._apply(op)

    def _apply(self, op):
        if self._live:
            op["id"] = self._id
            _send_update(op)

    def _data(self):
        return dict(self._props)

    def setVisibility(self, visibility):
        visible = visibility == 0
        self._set_prop("visibility", int(visibility), {"op": "visibility", "value": int(visibility)})

    def setAlpha(self, alpha):
        self._apply({"op": "alpha", "value": float(alpha)})

    def setRenderEffect(self, effect=None):
        self._render_effect = effect
        self._apply({"op": "blur", "value": float(getattr(effect, "radius", 0.0) or 0.0)})

    def getRenderEffect(self):
        return getattr(self, "_render_effect", None)

    def setTranslationX(self, value):
        self._apply({"op": "translation_x", "value": float(value)})

    def setTranslationY(self, value):
        self._apply({"op": "translation_y", "value": float(value)})

    def setOnTouchListener(self, listener):
        self._touch = listener

    def setClipChildren(self, value):
        pass

    def setLayoutParams(self, params):
        if params is None:
            return
        gravity = getattr(params, "gravity", None)
        self._apply({"op": "params",
                     "w": int(getattr(params, "width", -2)),
                     "h": int(getattr(params, "height", -2)),
                     "gravity": int(gravity) if gravity is not None else None})

    def setBackgroundColor(self, color):
        self._props["bg"] = ColorDrawable(color)._data()
        self._apply({"op": "bg", "value": self._props["bg"]})

    def setBackground(self, drawable):
        data = drawable._data() if hasattr(drawable, "_data") else None
        self._props["bg"] = data
        self._apply({"op": "bg", "value": data})

    def setBackgroundDrawable(self, drawable):
        self.setBackground(drawable)

    def setPadding(self, left, top, right, bottom):
        self._props["padding"] = [int(left), int(top), int(right), int(bottom)]
        self._apply({"op": "padding", "value": self._props["padding"]})

    def setOnClickListener(self, listener):
        self._click = listener

    def setOnLongClickListener(self, listener):
        self._long_click = listener

    def performClick(self):
        _fire_click(self)
        return self._click is not None

    def callOnClick(self):
        return self.performClick()

    def hasOnClickListeners(self):
        return self._click is not None

    def animate(self):
        return ViewPropertyAnimator(self)

    def invalidate(self):
        pass

    def postInvalidate(self):
        pass

    def invalidateOutline(self):
        self.invalidate()

    def requestLayout(self):
        pass

    def forceLayout(self):
        pass

    def measure(self, width_spec, height_spec):
        pass

    def bringToFront(self):
        self._apply({"op": "bring_to_front"})

    def post(self, action, delay=0):
        from android_utils import run_on_ui_thread
        run_on_ui_thread(action, delay)
        return True

    def setTag(self, tag):
        self._tag = tag

    def getTag(self):
        return getattr(self, "_tag", None)

    def getId(self):
        return self.__dict__.get("_android_id", self._id)

    def setId(self, view_id):
        self._android_id = int(view_id)

    def findViewById(self, view_id):
        if view_id < 0:
            return None
        if self.getId() == view_id:
            return self
        for entry in self._children:
            result = entry["view"].findViewById(view_id)
            if result is not None:
                return result
        return None

    def setEnabled(self, enabled):
        self._props["enabled"] = bool(enabled)
        self._apply({"op": "enabled", "value": bool(enabled)})

    def getContext(self):
        if self._context is not None:
            return self._context
        from android_utils import get_context
        return get_context()

    def getParent(self):
        return self._parent


class ViewGroup(View):
    def __init__(self, context=None):
        View.__init__(self, context)
        self._props["type"] = "viewgroup"

    def setGravity(self, gravity):
        self._props["child_gravity"] = int(gravity)
        self._apply({"op": "child_gravity", "value": int(gravity)})

    def addView(self, child, params=None, index=None):
        if child is None:
            return
        if isinstance(params, int):
            index, params = params, None
        if not isinstance(child, View):
            _compat_log("addView: %s is not a view, a placeholder is used" % type(child).__name__)
            child = View(None)
        if child._parent is not None and child._parent is not self:
            child._parent.removeView(child)
        child._parent = self
        entry = {"view": child, "params": params}
        if index is None or index >= len(self._children):
            self._children.append(entry)
        else:
            self._children.insert(max(0, index), entry)
        if self._live:
            child._sheet = self._sheet
            child._live = True
            payload = {
                "op": "add_view",
                "parent": self._id,
                "index": self._children.index(entry),
                "view": _node(child, entry["params"]),
                "params": _params(entry["params"]),
            }
            _send_update(payload)

    def removeView(self, child):
        for entry in list(self._children):
            if entry["view"] is child:
                self._children.remove(entry)
                child._parent = None
                child._live = False
                child._sheet = None
                self._apply_children()

    def removeAllViews(self):
        for entry in self._children:
            entry["view"]._parent = None
            entry["view"]._live = False
            entry["view"]._sheet = None
        self._children = []
        self._apply_children()

    def _apply_children(self):
        if self._live:
            _send_update({"op": "children", "id": self._id,
                          "children": [_child(e) for e in self._children]})

    def getChildAt(self, index):
        if 0 <= index < len(self._children):
            return self._children[index]["view"]
        return None

    def getChildCount(self):
        return len(self._children)


class LinearLayout(ViewGroup):
    HORIZONTAL = 0
    VERTICAL = 1

    class LayoutParams(LayoutParams):
        def __init__(self, width=-2, height=-2, weight=0.0, *args):
            LayoutParams.__init__(self, width, height)
            if not isinstance(width, LayoutParams):
                try:
                    self.weight = float(weight or 0.0)
                except (TypeError, ValueError):
                    self.weight = 0.0

    def __init__(self, context=None):
        ViewGroup.__init__(self, context)
        self._props["type"] = "linearlayout"
        self._props["orientation"] = 0

    def setOrientation(self, orientation):
        self._set_prop("orientation", int(orientation), {"op": "orientation", "value": int(orientation)})


class FrameLayout(ViewGroup):
    class LayoutParams(LayoutParams):
        pass

    def __init__(self, context=None):
        ViewGroup.__init__(self, context)
        self._props["type"] = "framelayout"


class ScrollView(ViewGroup):
    def __init__(self, context=None):
        ViewGroup.__init__(self, context)
        self._props["type"] = "scrollview"

    def scrollTo(self, x, y):
        self._apply({"op": "scroll_to", "x": int(x), "y": int(y)})


class TextView(View):
    def __init__(self, context=None, text=None):
        View.__init__(self, context)
        self._props.update({
            "type": "textview",
            "text": text if text is not None else "",
            "color": None,
            "size": None,
            "bold": False,
            "gravity": None,
            "single_line": False,
            "max_lines": None,
        })

    def setText(self, text):
        self._set_prop("text", str(text if text is not None else ""),
                       {"op": "text", "value": str(text if text is not None else "")})

    def set_text(self, text):
        self.setText(text)

    def append(self, text):
        self.setText((self._props.get("text") or "") + str(text))

    def setTextColor(self, color):
        self._set_prop("color", int(color), {"op": "color", "value": int(color)})

    def setTextSize(self, unit_or_size, size=None):
        if size is None:
            size = unit_or_size
        elif int(unit_or_size or 0) == 0:
            self.setTextSizePx(size)
            return
        self._set_prop("size", dp(size), {"op": "size", "value": dp(size)})

    def setTextSizePx(self, px):
        self._set_prop("size", int(px), {"op": "size", "value": int(px)})

    def setTypeface(self, typeface, style=None):
        if style is not None:
            typeface = style
        try:
            bold = int(typeface) in (Typeface.DEFAULT_BOLD, Typeface.BOLD) if typeface is not None else False
        except Exception:
            bold = False
        self._set_prop("bold", bold, {"op": "bold", "value": bold})

    def setGravity(self, gravity):
        self._set_prop("gravity", int(gravity), {"op": "gravity", "value": int(gravity)})

    def setSingleLine(self, single=True):
        self._set_prop("single_line", bool(single), {"op": "single_line", "value": bool(single)})

    def setLines(self, lines):
        self._props["max_lines"] = int(lines)
        self._apply({"op": "max_lines", "value": int(lines)})

    def setMaxLines(self, lines):
        self.setLines(lines)

    def setLineSpacing(self, add, mult):
        self._apply({"op": "line_spacing", "add": float(add), "mult": float(mult)})

    def getText(self):
        return self._props.get("text", "")


class EditText(TextView):
    def __init__(self, context=None):
        TextView.__init__(self, context)
        self._props["type"] = "edittext"
        self._props["hint"] = ""
        self._watchers = []

    def setHint(self, hint):
        self._set_prop("hint", str(hint), {"op": "hint", "value": str(hint)})

    def addTextChangedListener(self, watcher):
        if watcher is not None:
            self._watchers.append(watcher)


class Button(TextView):
    def __init__(self, context=None, text=None):
        TextView.__init__(self, context, text)
        self._props["type"] = "button"


class CompoundButton(Button):
    def __init__(self, context=None, text=None):
        Button.__init__(self, context, text)
        self._props["type"] = "checkbox"
        self._props["checked"] = False
        self._checked_listener = None

    class OnCheckedChangeListener:
        def onCheckedChanged(self, button, checked):
            pass

    def setChecked(self, checked, *args):
        self._set_prop("checked", bool(checked), {"op": "checked", "value": bool(checked)})

    def isChecked(self):
        return bool(self._props.get("checked"))

    def toggle(self):
        self.setChecked(not self.isChecked())

    def setOnCheckedChangeListener(self, listener):
        self._checked_listener = listener


class CheckBox(CompoundButton):
    pass


class Switch(CompoundButton):
    def __init__(self, context=None, text=None):
        CompoundButton.__init__(self, context, text)
        self._props["type"] = "switch"


class SeekBar(View):
    def __init__(self, context=None, *args):
        View.__init__(self, context)
        self._props.update({"type": "seekbar", "max": 100, "min": 0, "progress": 0})
        self._seek_listener = None

    class OnSeekBarChangeListener:
        def onProgressChanged(self, seek_bar, progress, from_user):
            pass

        def onStartTrackingTouch(self, seek_bar):
            pass

        def onStopTrackingTouch(self, seek_bar):
            pass

    def setMax(self, value):
        self._set_prop("max", int(value), {"op": "max", "value": int(value)})

    def getMax(self):
        return int(self._props.get("max") or 0)

    def setMin(self, value):
        self._set_prop("min", int(value), {"op": "min", "value": int(value)})

    def getMin(self):
        return int(self._props.get("min") or 0)

    def setProgress(self, value, *args):
        self._set_prop("progress", int(value), {"op": "progress", "value": int(value)})

    def getProgress(self):
        return int(self._props.get("progress") or 0)

    def incrementProgressBy(self, diff):
        self.setProgress(self.getProgress() + int(diff))

    def setOnSeekBarChangeListener(self, listener):
        self._seek_listener = listener


class ProgressBar(SeekBar):
    def __init__(self, context=None, *args):
        SeekBar.__init__(self, context)
        self._props["type"] = "progressbar"
        self._props["indeterminate"] = False

    def setIndeterminate(self, value):
        self._set_prop("indeterminate", bool(value), {"op": "indeterminate", "value": bool(value)})

    def isIndeterminate(self):
        return bool(self._props.get("indeterminate"))


class ImageView(View):
    def __init__(self, context=None):
        View.__init__(self, context)
        self._props.update({"type": "imageview", "bitmap": None})

    def setImageBitmap(self, bitmap):
        if bitmap is None:
            return
        bitmap._render()
        self._set_prop("bitmap", bitmap._id, {"op": "bitmap", "value": bitmap._id})


class TextWatcher:
    def beforeTextChanged(self, s, start, before, count):
        pass

    def onTextChanged(self, s, start, before, count):
        pass

    def afterTextChanged(self, s):
        pass


class DecelerateInterpolator:
    def __init__(self, *args):
        pass


class OvershootInterpolator:
    def __init__(self, *args):
        pass


def _child(entry):
    return {
        "params": _params(entry["params"]),
        "view": _node(entry["view"], entry["params"]),
    }


def _params(params):
    if params is None:
        return {}
    gravity = getattr(params, "gravity", None)
    return {
        "w": int(getattr(params, "width", -2)),
        "h": int(getattr(params, "height", -2)),
        "gravity": int(gravity) if gravity is not None else None,
        "margins": [int(m) for m in getattr(params, "margins", [0, 0, 0, 0])],
        "weight": float(getattr(params, "weight", 0.0) or 0.0),
    }


def _node(view, params=None):
    data = view._data()
    data["id"] = view._id
    rows = getattr(view, "_exd_rows", None)
    if callable(rows):
        data["type"] = "linearlayout"
        data["orientation"] = 1
        data["children"] = []
        for index, row in enumerate(rows()):
            line = {"type": "linearlayout", "orientation": 0, "id": -(view._id * 1000 + index),
                    "visible": True, "visibility": 0, "padding": None, "bg": None,
                    "children": [_child(row[c]) for c in sorted(row)]}
            data["children"].append({"view": line, "params": {"w": -1, "h": -2}})
        return data
    data["children"] = [_child(e) for e in view._children]
    return data


# Sheets

class _SheetHandle:
    def __init__(self, sheet_id):
        self._sheet_id = sheet_id

    def setCanDismissWithSwipe(self, value):
        return self

    def setAllowNestedScroll(self, value):
        return self

    def setOnDismissListener(self, listener, owner=None):
        _sheets[self._sheet_id] = {"dismiss": listener, "owner": owner if owner is not None else self}
        return self

    def dismiss(self):
        native = _native("views_dismiss_sheet")
        if native is not None:
            try:
                native(self._sheet_id)
            except Exception:
                pass

    def onDismiss(self):
        handle_sheet_closed(self._sheet_id)


def _show_sheet(root, style, title=""):
    import exd_webview
    web = exd_webview.find_webview(root)
    if web is not None:
        return web.open(title)
    with _lock:
        _ids[0] += 1
        sheet_id = _ids[0]
    tree = _node(root)
    try:
        import extera_host
        owner = extera_host.current_plugin_id() or ""
    except Exception:
        owner = ""
    payload = {"id": sheet_id, "style": style, "root": tree, "title": str(title or ""), "plugin": owner}
    _mark_live(root, sheet_id)
    native = _native("views_show_sheet")
    if native is None:
        return None
    try:
        native(json.dumps(payload, ensure_ascii=False, default=lambda value: None))
    except Exception as e:
        _compat_log("sheet failed: %s" % e)
        return None
    return _SheetHandle(sheet_id)


def _compat_log(text):
    try:
        import _extera
        _extera.log("views: " + str(text))
    except Exception:
        pass


_overlays = {}


def _overlay_geometry(params):
    def number(name, default):
        try:
            return int(getattr(params, name, default))
        except Exception:
            return default
    return {"x": number("x", 0), "y": number("y", 0), "width": number("width", -2),
            "height": number("height", -2), "gravity": number("gravity", 0)}


def show_overlay(view, params=None):
    if view is None:
        return None
    key = id(view)
    if key in _overlays:
        return update_overlay(view, params)
    with _lock:
        _ids[0] += 1
        overlay_id = _ids[0]
    payload = {"id": overlay_id, "root": _node(view)}
    payload.update(_overlay_geometry(params))
    _mark_live(view, overlay_id)
    native = _native("views_show_overlay")
    if native is None:
        return None
    _overlays[key] = overlay_id
    _sheets[overlay_id] = {"dismiss": None, "owner": view, "overlay": key}
    try:
        native(json.dumps(payload, ensure_ascii=False))
    except Exception:
        _overlays.pop(key, None)
        return None
    return None


def update_overlay(view, params=None):
    overlay_id = _overlays.get(id(view))
    if overlay_id is None:
        return None
    payload = {"id": overlay_id}
    payload.update(_overlay_geometry(params))
    native = _native("views_update_overlay")
    if native is not None:
        try:
            native(json.dumps(payload))
        except Exception:
            pass
    return None


def remove_overlay(view):
    overlay_id = _overlays.pop(id(view), None)
    if overlay_id is None:
        return None
    native = _native("views_remove_overlay")
    if native is not None:
        try:
            native(int(overlay_id))
        except Exception:
            pass
    return None


def _mark_live(view, sheet_id):
    view._sheet = sheet_id
    view._live = True
    for entry in view._children:
        _mark_live(entry["view"], sheet_id)


class _SheetBuilder:
    def __init__(self, context=None, *args):
        self._context = context
        self._view = None
        self._title = None
        self._items = None
        self._icons = None
        self._listener = None
        self._dismiss = None

    def setCustomView(self, view, *args):
        self._view = view
        return self

    def setTitle(self, title, *args):
        self._title = None if title is None else str(title)
        return self

    def setItems(self, items, icons=None, listener=None, *args):
        if listener is None and icons is not None and not isinstance(icons, (list, tuple)) \
                and not hasattr(icons, "__len__"):
            icons, listener = None, icons
        self._items = [str(x) for x in (items or [])]
        self._icons = icons
        self._listener = listener
        return self

    def setOnDismissListener(self, listener):
        self._dismiss = listener
        return self

    def create(self):
        sheet = BottomSheet(self._context, False)
        if self._title:
            sheet.setTitle(self._title)
        if self._dismiss is not None:
            sheet.setOnDismissListener(self._dismiss)
        if self._items is not None and self._view is None:
            sheet._choice = (self._items, self._listener)
        elif self._items is not None:
            layout = LinearLayout(self._context)
            layout.setOrientation(LinearLayout.VERTICAL)
            for index, text in enumerate(self._items):
                row = TextView(self._context)
                row.setText(text)
                row.setPadding(24, 14, 24, 14)
                listener = self._listener

                def click(view, index=index, listener=listener):
                    sheet.dismiss()
                    call_listener(listener, "onClick", sheet, index)
                row.setOnClickListener(click)
                layout.addView(row)
            if self._view is not None:
                layout.addView(self._view)
            sheet.setCustomView(layout)
        elif self._view is not None:
            sheet.setCustomView(self._view)
        return sheet

    def show(self):
        sheet = self.create()
        sheet.show()
        return sheet

    def __getattr__(self, item):
        import _compat
        return _compat.bean(self, "org.telegram.ui.ActionBar.BottomSheet$Builder", item)


class BottomSheet(metaclass=_UiClassMeta):
    _java_name = "org.telegram.ui.ActionBar.BottomSheet"
    Builder = _SheetBuilder

    def __init__(self, context=None, need_focus=False, *args):
        self._context = context
        self._custom = None
        self._title = ""
        self._handle = None
        self._dismiss = None
        self._options = {"cancelable": True, "swipe": True, "outside": True}
        self._choice = None

    def getContext(self):
        return self._context

    def setCustomView(self, view, *args):
        self._custom = view

    setContentView = setCustomView

    def getCustomView(self):
        return self._custom

    getContentView = getCustomView

    def setTitle(self, title, *args):
        self._title = "" if title is None else str(title)

    def getTitleView(self):
        view = TextView(self._context)
        view.setText(self._title)
        return view

    def show(self):
        if self._handle is not None:
            return
        if self._choice is not None and self._custom is None:
            self._show_choice()
            return
        root = self._custom
        if root is None:
            root = LinearLayout(self._context)
        handle = _show_sheet(root, "sheet", self._title)
        if handle is None:
            return
        self._handle = handle
        if isinstance(handle, _SheetHandle):
            handle.setOnDismissListener(self._closed, self)

    def _show_choice(self):
        import ui.alert as alert
        items, listener = self._choice
        builder = alert.AlertDialogBuilder(None)
        if self._title:
            builder.set_title(self._title)

        def picked(dialog, which):
            call_listener(listener, "onClick", self, which)
        builder.set_items(list(items), picked)
        builder.set_cancelable(bool(self._options.get("cancelable", True)))
        builder.set_on_dismiss_listener(lambda *args: self._closed())
        self._handle = builder
        builder.show()

    def _closed(self, *args):
        self._handle = None
        if self._dismiss is not None:
            call_listener(self._dismiss, "onDismiss", self)

    def isShowing(self):
        return self._handle is not None

    def dismiss(self, *args):
        handle = self._handle
        if handle is not None:
            handle.dismiss() if hasattr(handle, "dismiss") else handle.close()

    close = dismiss
    dismissInternal = dismiss
    dismissWithButtonClick = dismiss

    def setOnDismissListener(self, listener):
        self._dismiss = listener

    def setOnHideListener(self, listener):
        self._dismiss = listener

    def setCancelable(self, value):
        self._options["cancelable"] = bool(value)

    def setCanceledOnTouchOutside(self, value):
        self._options["outside"] = bool(value)

    def setCanDismissWithSwipe(self, value):
        self._options["swipe"] = bool(value)

    def canDismissWithSwipe(self):
        return self._options["swipe"]

    def canDismissWithTouchOutside(self):
        return self._options["outside"]

    def setApplyTopPadding(self, value):
        pass

    def setApplyBottomPadding(self, value):
        pass

    def fixNavigationBar(self, *args):
        pass

    def setBackgroundColor(self, color):
        pass

    def getContainerView(self):
        return self._custom

    getContainer = getContainerView
    getSheetContainer = getContainerView

    def getWindow(self):
        import exd_context
        return exd_context.Window()

    def __getattr__(self, item):
        if item.startswith("__") or item.startswith("_"):
            raise AttributeError(item)
        raise _compat.absent("org.telegram.ui.ActionBar.BottomSheet", item)


def _android_listener(listener):
    if listener is None:
        return None
    on_click = getattr(listener, "onClick", None)
    if callable(on_click):
        return lambda dialog, which: on_click(dialog, which)
    if callable(listener):
        return lambda dialog, which: listener(dialog, which)
    return None


class AlertDialog(metaclass=_UiClassMeta):
    BUTTON_POSITIVE = -1
    BUTTON_NEGATIVE = -2
    BUTTON_NEUTRAL = -3

    class Builder:
        def __init__(self, context=None, *args):
            self._view = None
            self._title = ""
            self._message = None
            self._items = None
            self._items_listener = None
            self._buttons = []
            self._cancelable = True
            self._dismiss = None
            self._native = None

        def setView(self, view, *args):
            self._view = view
            return self

        def setTitle(self, title):
            self._title = str(title or "")
            return self

        def setMessage(self, message):
            self._message = str(message or "")
            return self

        def setItems(self, items, listener=None, *args):
            self._items = [str(x) for x in (items or [])]
            self._items_listener = listener
            return self

        def setPositiveButton(self, text, listener=None):
            self._buttons.append(("positive", str(text or ""), listener))
            return self

        def setNegativeButton(self, text, listener=None):
            self._buttons.append(("negative", str(text or ""), listener))
            return self

        def setNeutralButton(self, text, listener=None):
            self._buttons.append(("neutral", str(text or ""), listener))
            return self

        def setCancelable(self, value):
            self._cancelable = bool(value)
            return self

        def setOnDismissListener(self, listener):
            self._dismiss = listener
            return self

        def __getattr__(self, item):
            if item.startswith("_"):
                raise AttributeError(item)
            raise _compat.absent("org.telegram.ui.ActionBar.AlertDialog$Builder", item)

        def create(self):
            return self

        def getButton(self, which):
            getter = getattr(self._native, "get_button", None)
            return getter(which) if callable(getter) else None

        def dismiss(self):
            if self._native is not None:
                try:
                    self._native.dismiss()
                except Exception:
                    pass

        def show(self):
            if self._view is not None:
                return _show_sheet(self._view, "alert", self._title or "")
            import ui.alert as alert
            builder = alert.AlertDialogBuilder(None)
            if self._title:
                builder.set_title(self._title)
            if self._message:
                builder.set_message(self._message)
            if self._items:
                builder.set_items(self._items, _android_listener(self._items_listener))
            for kind, text, listener in self._buttons:
                wrapped = _android_listener(listener)
                if kind == "positive":
                    builder.set_positive_button(text, wrapped)
                elif kind == "negative":
                    builder.set_negative_button(text, wrapped)
                else:
                    builder.set_neutral_button(text, wrapped)
            builder.set_cancelable(self._cancelable)
            if self._dismiss is not None:
                on_dismiss = getattr(self._dismiss, "onDismiss", self._dismiss)
                builder.set_on_dismiss_listener(lambda *args: on_dismiss(self))
            self._native = builder
            builder.show()
            return self

    def __init__(self, *args):
        pass


class _Theme(metaclass=_ThemeMeta):
    key_windowBackgroundWhiteBlackText = "windowFg"
    key_windowBackgroundWhiteGrayText = "windowSubTextFg"
    key_windowBackgroundWhiteValueText = "windowActiveTextFg"
    key_windowBackgroundWhiteBlueText = "windowActiveTextFg"
    key_windowBackgroundWhiteBlueText4 = "windowActiveTextFg"
    key_featuredStickers_addButton = "activeButtonBg"
    key_chats_actionBackground = "activeButtonBg"
    key_windowBackgroundWhite = "windowBg"
    key_actionBarDefault = "windowBg"

    @staticmethod
    def getColor(key, resourcesProvider=None, *args):
        if resourcesProvider is not None:
            getter = getattr(type(resourcesProvider), "getColor", None)
            if callable(getter) and getter is not _Theme.getColor:
                color = resourcesProvider.getColor(key)
                if isinstance(color, int):
                    return color
        try:
            return theme_color(key)
        except Exception:
            return 0

    @staticmethod
    def getCurrentThemeName():
        return "desktop"

    def __getattr__(self, item):
        if item.startswith("key_"):
            return "windowFg"
        if item.startswith("__"):
            raise AttributeError(item)
        raise _compat.absent("org.telegram.ui.ActionBar.Theme", item)


Theme = _Theme()
