import math
import time

import _extera
import android_views as av


# Text

class JText(str):
    _java_name = "android.text.SpannableStringBuilder"

    def __new__(cls, value="", owner=None):
        obj = super().__new__(cls, value)
        obj._owner = owner
        return obj

    def toString(self):
        return str.__str__(self)

    def length(self):
        return len(self)

    def charAt(self, index):
        return self[int(index)]

    def subSequence(self, start, end):
        return JText(self[int(start):int(end)])

    substring = None

    def trim(self):
        return str.strip(self)

    def isEmpty(self):
        return not len(self)

    def equals(self, other):
        return str(self) == str(other)

    def clear(self):
        if self._owner is not None:
            self._owner.setText("")

    def _edit(self, text):
        if self._owner is not None:
            self._owner.setText(text)
        return JText(text, self._owner)

    def append(self, text, *args):
        return self._edit(str(self) + str(text))

    def insert(self, where, text, *args):
        where = int(where)
        return self._edit(self[:where] + str(text) + self[where:])

    def delete(self, start, end):
        return self._edit(self[:int(start)] + self[int(end):])

    def getSpans(self, *args):
        return []

    def setSpan(self, *args):
        return None


def _substring(self, start, end=None):
    return self[int(start):] if end is None else self[int(start):int(end)]


JText.substring = _substring


# State

def _state(view, name, value, send=True):
    state = view._props.get("state")
    if state is None:
        state = view._props["state"] = {}
    state[name] = value
    if send:
        view._apply({"op": name, "value": value})


def _read(view, name, default=0.0):
    return (view._props.get("state") or {}).get(name, default)


def _number(value, default=0.0):
    try:
        return float(value)
    except (TypeError, ValueError):
        return default


def _geometry(view):
    native = getattr(_extera, "view_geometry", None)
    if native is not None and view._live:
        try:
            text = native(int(view._id))
            if text:
                return [int(v) for v in text.split(",")]
        except Exception:
            pass
    bounds = view.__dict__.get("_exd_bounds")
    if bounds:
        left, top, right, bottom = bounds
        return [left, top, right - left, bottom - top, left, top]
    return None


def _params_of(view):
    return view.__dict__.get("_exd_params")


def _padding(view):
    return list(view._props.get("padding") or [0, 0, 0, 0])


def _measure(view, limit=None):
    if view._props.get("visibility") == 8:
        return 0, 0
    params = _params_of(view)
    width = getattr(params, "width", -2) if params is not None else -2
    height = getattr(params, "height", -2) if params is not None else -2
    pad = _padding(view)
    inner = [0, 0]
    if view._children:
        vertical = view._props.get("type") != "linearlayout" or view._props.get("orientation") == 1
        stacked = view._props.get("type") == "framelayout"
        for entry in view._children:
            child = entry["view"]
            w, h = _measure(child, limit)
            margins = getattr(entry["params"], "margins", None) or [0, 0, 0, 0]
            w, h = w + margins[0] + margins[2], h + margins[1] + margins[3]
            if stacked:
                inner = [max(inner[0], w), max(inner[1], h)]
            elif vertical:
                inner = [max(inner[0], w), inner[1] + h]
            else:
                inner = [inner[0] + w, max(inner[1], h)]
    elif "text" in view._props:
        size = int(view._props.get("size") or av.dp(14))
        text = str(view._props.get("text") or "")
        measure = getattr(_extera, "measure_text", None)
        lines = text.split("\n") or [""]
        try:
            widest = max(float(measure(line, size, bool(view._props.get("bold")))) for line in lines)
        except Exception:
            widest = max(len(line) for line in lines) * size * 0.55
        inner = [int(math.ceil(widest)), int(math.ceil(size * 1.2)) * len(lines)]
    else:
        bitmap = view.__dict__.get("_exd_bitmap")
        if bitmap is not None:
            inner = [int(getattr(bitmap, "width", 0) or 0), int(getattr(bitmap, "height", 0) or 0)]
    w = int(width) if width and width > 0 else int(limit) if width == -1 and limit else inner[0] + pad[0] + pad[2]
    h = int(height) if height and height > 0 else inner[1] + pad[1] + pad[3]
    state = view._props.get("state") or {}
    return max(w, int(state.get("min_width", 0) or 0)), max(h, int(state.get("min_height", 0) or 0))


class _Token:
    _java_name = "android.os.IBinder"


_TOKEN = _Token()


# View

_TOUCH_METHODS = ("dispatchTouchEvent", "onTouchEvent")
_LAYOUT_METHODS = ("layout", "onLayout", "onSizeChanged", "onMeasure")


def _watch_events(view, send=True):
    cls = type(view)
    def custom(methods):
        return any(getattr(cls, name) is not getattr(_View, name) for name in methods)
    touch = view.__dict__.get("_touch") is not None or custom(_TOUCH_METHODS)
    layout = bool(view.__dict__.get("_exd_layouts") or view.__dict__.get("_exd_observer")
                  or custom(_LAYOUT_METHODS))
    for key, value in (("touchable", touch), ("layout_watch", layout)):
        if _read(view, key, False) != value:
            _state(view, key, value, send)


def refresh_hooks(cls, method):
    if method not in _TOUCH_METHODS + _LAYOUT_METHODS or not issubclass(cls, av.View):
        return
    with av._lock:
        live = [v for v in av._views.values() if isinstance(v, cls) and v.__dict__.get("_live")]
    for view in live:
        _watch_events(view)


class _View:
    def setAlpha(self, alpha):
        _state(self, "alpha", _number(alpha, 1.0))

    def getAlpha(self):
        return float(_read(self, "alpha", 1.0))

    def _exd_scale(self):
        x = self.__dict__.get("_exd_sx", 1.0) * math.cos(math.radians(self.__dict__.get("_exd_ry", 0.0)))
        y = self.__dict__.get("_exd_sy", 1.0) * math.cos(math.radians(self.__dict__.get("_exd_rx", 0.0)))
        return x, y

    def setScaleX(self, value):
        self._exd_sx = _number(value, 1.0)
        _state(self, "scale_x", self._exd_scale()[0])

    def setScaleY(self, value):
        self._exd_sy = _number(value, 1.0)
        _state(self, "scale_y", self._exd_scale()[1])

    def getScaleX(self):
        return self.__dict__.get("_exd_sx", 1.0)

    def getScaleY(self):
        return self.__dict__.get("_exd_sy", 1.0)

    def setRotation(self, value):
        _state(self, "rotation", _number(value))

    def getRotation(self):
        return float(_read(self, "rotation"))

    def setRotationX(self, value):
        self._exd_rx = _number(value)
        _state(self, "scale_y", self._exd_scale()[1])

    def setRotationY(self, value):
        self._exd_ry = _number(value)
        _state(self, "scale_x", self._exd_scale()[0])

    def getRotationX(self):
        return self.__dict__.get("_exd_rx", 0.0)

    def getRotationY(self):
        return self.__dict__.get("_exd_ry", 0.0)

    def setTranslationX(self, value):
        _state(self, "translation_x", _number(value))

    def setTranslationY(self, value):
        _state(self, "translation_y", _number(value))

    def getTranslationX(self):
        return float(_read(self, "translation_x"))

    def getTranslationY(self):
        return float(_read(self, "translation_y"))

    def setElevation(self, value):
        _state(self, "shadow", max(0.0, min(_number(value), 24.0)))

    def getElevation(self):
        return float(_read(self, "shadow"))

    def setTranslationZ(self, value):
        self._exd_tz = _number(value)
        _state(self, "shadow", max(0.0, min(self._exd_tz, 24.0)))

    setZ = setTranslationZ

    def getTranslationZ(self):
        return self.__dict__.get("_exd_tz", 0.0)

    getZ = getTranslationZ

    def setRenderEffect(self, effect=None):
        self._render_effect = effect
        _state(self, "blur", float(getattr(effect, "radius", 0.0) or 0.0))

    def setPivotX(self, value):
        self._exd_pivot_x = _number(value)

    def setPivotY(self, value):
        self._exd_pivot_y = _number(value)

    def getPivotX(self):
        value = self.__dict__.get("_exd_pivot_x")
        return self.getWidth() / 2.0 if value is None else value

    def getPivotY(self):
        value = self.__dict__.get("_exd_pivot_y")
        return self.getHeight() / 2.0 if value is None else value

    def setCameraDistance(self, value):
        self._exd_camera = _number(value)

    def getCameraDistance(self):
        return self.__dict__.get("_exd_camera", 1280.0)

    def getWidth(self):
        found = _geometry(self)
        return found[2] if found else (_measure(self)[0] if self._live else 0)

    def getHeight(self):
        found = _geometry(self)
        return found[3] if found else (_measure(self)[1] if self._live else 0)

    def measure(self, width_spec=0, height_spec=0):
        self.onMeasure(width_spec, height_spec)

    def onMeasure(self, width_spec, height_spec):
        mode, size = int(width_spec) & (3 << 30), int(width_spec) & 0x3fffffff
        width, height = _measure(self, size or None)
        if mode == 1 << 30:
            width = size
        elif mode == 2 << 30:
            width = min(width, size)
        mode, size = int(height_spec) & (3 << 30), int(height_spec) & 0x3fffffff
        if mode == 1 << 30:
            height = size
        elif mode == 2 << 30:
            height = min(height, size)
        self._exd_measured = (width, height)

    def getMeasuredWidth(self):
        value = self.__dict__.get("_exd_measured")
        return value[0] if value else self.getWidth() or _measure(self)[0]

    def getMeasuredHeight(self):
        value = self.__dict__.get("_exd_measured")
        return value[1] if value else self.getHeight() or _measure(self)[1]

    def setMeasuredDimension(self, width, height):
        self._exd_measured = (int(width), int(height))

    def getLeft(self):
        found = _geometry(self)
        return found[0] if found else 0

    def getTop(self):
        found = _geometry(self)
        return found[1] if found else 0

    def getRight(self):
        return self.getLeft() + self.getWidth()

    def getBottom(self):
        return self.getTop() + self.getHeight()

    def getX(self):
        return float(self.getLeft())

    def getY(self):
        return float(self.getTop())

    def setX(self, value):
        self.setTranslationX(_number(value) - self.getLeft() + self.getTranslationX())

    def setY(self, value):
        self.setTranslationY(_number(value) - self.getTop() + self.getTranslationY())

    def getLocationInWindow(self, out=None):
        found = _geometry(self)
        x, y = (found[4], found[5]) if found else (0, 0)
        if out is not None:
            out[0], out[1] = x, y
            return None
        return [x, y]

    getLocationOnScreen = getLocationInWindow

    def getGlobalVisibleRect(self, rect=None, *args):
        x, y = self.getLocationInWindow()
        if rect is not None:
            rect.left, rect.top = x, y
            rect.right, rect.bottom = x + self.getWidth(), y + self.getHeight()
        return bool(self._live and self._props.get("visibility") == 0)

    getHitRect = getGlobalVisibleRect

    def getLocalVisibleRect(self, rect=None, *args):
        if rect is not None:
            rect.left, rect.top, rect.right, rect.bottom = 0, 0, self.getWidth(), self.getHeight()
        return bool(self._live and self._props.get("visibility") == 0)

    getDrawingRect = getLocalVisibleRect

    def getWindowVisibleDisplayFrame(self, rect=None):
        if rect is not None:
            rect.left, rect.top = 0, 0
            rect.right, rect.bottom = int(av.displaySize.x), int(av.displaySize.y)

    def getVisibility(self):
        return int(self._props.get("visibility") or 0)

    def isShown(self):
        view = self
        while view is not None:
            if view._props.get("visibility"):
                return False
            view = view._parent
        return bool(self._live)

    def isAttachedToWindow(self):
        return bool(self._live)

    def isLaidOut(self):
        return _geometry(self) is not None

    def isInLayout(self):
        return False

    def isLayoutRequested(self):
        return False

    def getWindowToken(self):
        return _TOKEN if self._live else None

    getApplicationWindowToken = getWindowToken

    def getLayoutParams(self):
        return _params_of(self)

    def setLayoutParams(self, params):
        if params is None:
            return
        self._exd_params = params
        if self._parent is not None:
            for entry in self._parent._children:
                if entry["view"] is self:
                    entry["params"] = params
        gravity = getattr(params, "gravity", None)
        self._apply({"op": "params", "w": int(getattr(params, "width", -2)),
                     "h": int(getattr(params, "height", -2)),
                     "gravity": int(gravity) if gravity is not None else None})

    def setMinimumWidth(self, value):
        _state(self, "min_width", int(_number(value)))

    def setMinimumHeight(self, value):
        _state(self, "min_height", int(_number(value)))

    def getMinimumWidth(self):
        return int(_read(self, "min_width", 0))

    def getMinimumHeight(self):
        return int(_read(self, "min_height", 0))

    def setOnClickListener(self, listener):
        self._click = listener
        self._exd_clickable = listener is not None
        _state(self, "clickable", listener is not None)

    def setClickable(self, value):
        self._exd_clickable = bool(value)
        _state(self, "clickable", bool(value) and self._click is not None)

    def isClickable(self):
        return bool(self.__dict__.get("_exd_clickable"))

    def setOnLongClickListener(self, listener):
        self._long_click = listener
        _state(self, "long_clickable", listener is not None)

    def setLongClickable(self, value):
        self._exd_long = bool(value)

    def isLongClickable(self):
        return bool(self.__dict__.get("_exd_long") or self.__dict__.get("_long_click"))

    def performLongClick(self, *args):
        listener = self.__dict__.get("_long_click")
        return bool(av.call_listener(listener, "onLongClick", self)) if listener is not None else False

    def setOnTouchListener(self, listener):
        self._touch = listener
        _watch_events(self)

    def dispatchTouchEvent(self, event):
        listener = self.__dict__.get("_touch")
        if listener is not None and av.call_listener(listener, "onTouch", self, event):
            return True
        return bool(self.onTouchEvent(event))

    def onTouchEvent(self, event):
        # Qt owns click, long press and release outside the widget for native input.
        if event.__dict__.get("_native_click"):
            return False
        if int(event.getActionMasked()) == 1 and self._click is not None:
            return self.performClick()
        return self._click is not None

    def setOnKeyListener(self, listener):
        self._exd_key_listener = listener
        _state(self, "editor_watch", listener is not None)

    def setOnHoverListener(self, listener):
        self._exd_hover = listener

    def setOnFocusChangeListener(self, listener):
        self._exd_focus_listener = listener
        _state(self, "focus_watch", listener is not None)

    def getOnFocusChangeListener(self):
        return self.__dict__.get("_exd_focus_listener")

    def setFocusable(self, value):
        self._exd_focusable = bool(value)

    def setFocusableInTouchMode(self, value):
        self._exd_focusable = bool(value)

    def isFocusable(self):
        return bool(self.__dict__.get("_exd_focusable", self._props.get("type") == "edittext"))

    def requestFocus(self, *args):
        self._exd_focused = True
        _state(self, "focus", True)
        return True

    def clearFocus(self):
        self._exd_focused = False
        (self._props.get("state") or {}).pop("focus", None)
        self._apply({"op": "focus", "value": False})

    def hasFocus(self):
        return bool(self.__dict__.get("_exd_focused"))

    isFocused = hasFocus

    def findFocus(self):
        if self.hasFocus():
            return self
        for entry in self._children:
            found = entry["view"].findFocus()
            if found is not None:
                return found
        return None

    def setSelected(self, value):
        self._exd_selected = bool(value)

    def isSelected(self):
        return bool(self.__dict__.get("_exd_selected"))

    def setPressed(self, value):
        self._exd_pressed = bool(value)

    def isPressed(self):
        return bool(self.__dict__.get("_exd_pressed"))

    def setActivated(self, value):
        self._exd_activated = bool(value)

    def isActivated(self):
        return bool(self.__dict__.get("_exd_activated"))

    def setEnabled(self, enabled):
        self._props["enabled"] = bool(enabled)
        _state(self, "enabled", bool(enabled))

    def isEnabled(self):
        return bool(self._props.get("enabled", True))

    def setContentDescription(self, text):
        self._exd_description = text
        _state(self, "tooltip", str(text) if text is not None else "")

    setTooltipText = setContentDescription

    def getContentDescription(self):
        return self.__dict__.get("_exd_description")

    def postDelayed(self, action, delay=0):
        return self.post(action, int(_number(delay)))

    def post(self, action, delay=0):
        token = object()
        pending = self.__dict__.setdefault("_exd_posts", {})
        pending.setdefault(id(action), []).append(token)

        def run():
            tokens = pending.get(id(action)) or []
            if token not in tokens:
                return
            tokens.remove(token)
            call = getattr(action, "run", None)
            (call if callable(call) else action)()
        from android_utils import run_on_ui_thread
        run_on_ui_thread(run, int(delay or 0))
        return True

    def removeCallbacks(self, action=None):
        return bool(self.__dict__.setdefault("_exd_posts", {}).pop(id(action), None))

    def postOnAnimation(self, action):
        return self.post(action, 16)

    def postOnAnimationDelayed(self, action, delay=0):
        return self.post(action, int(delay) + 16)

    def postInvalidateOnAnimation(self, *args):
        self.postInvalidate()

    def postInvalidateDelayed(self, delay=0, *args):
        self.post(self.invalidate, delay)

    def setForeground(self, drawable):
        self._exd_foreground = drawable

    def getForeground(self):
        return self.__dict__.get("_exd_foreground")

    def setBackground(self, drawable):
        self._exd_background = drawable
        data = drawable._data() if hasattr(drawable, "_data") else None
        self._props["bg"] = data
        self._apply({"op": "bg", "value": data or {}})

    setBackgroundDrawable = setBackground

    def setBackgroundColor(self, color):
        self.setBackground(av.ColorDrawable(color))

    def setBackgroundResource(self, value=0):
        if not value:
            self.setBackground(None)

    def getBackground(self):
        return self.__dict__.get("_exd_background")

    def setBackgroundTintList(self, colors=None):
        color = getattr(colors, "getDefaultColor", None)
        if callable(color) and self.getBackground() is not None:
            change = getattr(self.getBackground(), "setColor", None)
            if callable(change):
                change(color())
                self.setBackground(self.getBackground())

    def getPaddingLeft(self):
        return _padding(self)[0]

    def getPaddingTop(self):
        return _padding(self)[1]

    def getPaddingRight(self):
        return _padding(self)[2]

    def getPaddingBottom(self):
        return _padding(self)[3]

    getPaddingStart = getPaddingLeft
    getPaddingEnd = getPaddingRight

    def setPaddingRelative(self, left, top, right, bottom):
        self.setPadding(left, top, right, bottom)

    def setTag(self, key, value=None, *args):
        if value is None and not isinstance(key, int):
            self._tag = key
        elif value is None:
            self._tag = key
        else:
            self.__dict__.setdefault("_exd_tags", {})[key] = value

    def getTag(self, key=None):
        if key is None:
            return getattr(self, "_tag", None)
        return self.__dict__.get("_exd_tags", {}).get(key)

    def addOnAttachStateChangeListener(self, listener):
        self.__dict__.setdefault("_exd_attach", []).append(listener)

    def removeOnAttachStateChangeListener(self, listener):
        values = self.__dict__.get("_exd_attach") or []
        if listener in values:
            values.remove(listener)

    def addOnLayoutChangeListener(self, listener):
        self.__dict__.setdefault("_exd_layouts", []).append(listener)
        _state(self, "layout_watch", True)

    def removeOnLayoutChangeListener(self, listener):
        values = self.__dict__.get("_exd_layouts") or []
        if listener in values:
            values.remove(listener)

    def getRootView(self):
        view = self
        while view._parent is not None:
            view = view._parent
        return view

    def getResources(self):
        return self.getContext().getResources()

    def getHandler(self):
        import exd_java
        return exd_java.Handler(exd_java.Looper.getMainLooper())

    def getDrawingTime(self):
        return int(time.monotonic() * 1000)

    def layout(self, left=0, top=0, right=0, bottom=0):
        box = tuple(map(int, (left, top, right, bottom)))
        before = self.__dict__.get("_exd_box", (0, 0, 0, 0))
        self._exd_box = self._exd_bounds = box
        size = (box[2] - box[0], box[3] - box[1])
        old = (before[2] - before[0], before[3] - before[1])
        if size != old:
            self.onSizeChanged(*size, *old)
        self.onLayout(box != before, *box)
        if box != before:
            for listener in list(self.__dict__.get("_exd_layouts") or []):
                av.call_listener(listener, "onLayoutChange", self, *(box + before))

    def onSizeChanged(self, width, height, old_width, old_height):
        self._exd_measured = (width, height)

    def onLayout(self, changed, left, top, right, bottom):
        self._exd_bounds = (left, top, right, bottom)

    def resolveSize(self, size, spec):
        mode, limit = int(spec) & (3 << 30), int(spec) & 0x3fffffff
        return limit if mode == 1 << 30 else min(int(size), limit) if mode == 2 << 30 else int(size)

    def scrollTo(self, x, y):
        self._exd_scroll = (int(_number(x)), int(_number(y)))
        self._apply({"op": "scroll_to", "x": self._exd_scroll[0], "y": self._exd_scroll[1]})

    def scrollBy(self, x, y):
        now = self.__dict__.get("_exd_scroll", (0, 0))
        self.scrollTo(now[0] + _number(x), now[1] + _number(y))

    def getScrollX(self):
        return self.__dict__.get("_exd_scroll", (0, 0))[0]

    def getScrollY(self):
        return self.__dict__.get("_exd_scroll", (0, 0))[1]

    def draw(self, canvas):
        background = self.getBackground()
        if background is not None and hasattr(background, "draw"):
            background.draw(canvas)
        self.onDraw(canvas)

    def onDraw(self, canvas):
        return None

    def performHapticFeedback(self, *args):
        return False

    def getDisplay(self):
        import exd_context
        return exd_context.Display()


_FLAGS = {
    "ClipToPadding": True, "ClipChildren": True, "LayerType": 0, "ImportantForAccessibility": 0,
    "SoundEffectsEnabled": True, "HapticFeedbackEnabled": True, "KeepScreenOn": False,
    "SystemUiVisibility": 0, "FitsSystemWindows": False, "OverScrollMode": 0, "VerticalScrollBarEnabled": True,
    "HorizontalScrollBarEnabled": True, "NestedScrollingEnabled": False, "LayoutDirection": 0,
    "TransitionName": None, "AccessibilityDelegate": None, "StateListAnimator": None, "ScrollBarStyle": 0,
    "DuplicateParentStateEnabled": False, "SaveEnabled": True, "DrawingCacheEnabled": False,
    "FilterTouchesWhenObscured": False, "VerticalFadingEdgeEnabled": False, "FadingEdgeLength": 0,
    "HorizontalFadingEdgeEnabled": False, "ForceDarkAllowed": True, "AccessibilityLiveRegion": 0,
    "DefaultFocusHighlightEnabled": True, "ScrollbarFadingEnabled": True, "OutlineAmbientShadowColor": 0,
    "OutlineSpotShadowColor": 0, "LayoutTransition": None, "DescendantFocusability": 0,
    "MotionEventSplittingEnabled": True, "WeightSum": 0.0, "BaselineAligned": True, "DividerDrawable": None,
    "ShowDividers": 0, "DividerPadding": 0, "FillViewport": False, "SmoothScrollingEnabled": True,
    "IncludeFontPadding": True, "HorizontallyScrolling": False, "MarqueeRepeatLimit": 3,
    "HighlightColor": 0, "LinkTextColor": 0, "FontFeatureSettings": None, "AutoLinkMask": 0,
    "CompoundDrawablePadding": 0, "LinksClickable": True, "BreakStrategy": 0, "HyphenationFrequency": 0,
    "JustificationMode": 0, "ImeOptions": 0, "CursorVisible": True, "ShowSoftInputOnFocus": True,
    "PrivateImeOptions": None, "AdjustViewBounds": False, "CropToPadding": False, "BaselineAlignBottom": False,
}


def _install_flags():
    for name, default in _FLAGS.items():
        key = "_exd_flag_" + name

        def setter(self, value=None, *args, _key=key):
            self.__dict__[_key] = value

        def getter(self, _key=key, _default=default):
            return self.__dict__.get(_key, _default)
        names = [("set" + name, setter), ("get" + name, getter)]
        if isinstance(default, bool):
            names.append(("is" + name, getter))
        for attr, fn in names:
            if not any(attr in base.__dict__ for base in (av.View, av.ViewGroup, av.TextView, av.ImageView)):
                setattr(av.View, attr, fn)


# Group

class _Group:
    def addView(self, child, *args):
        index, params = None, None
        numbers = [a for a in args if isinstance(a, (int, float)) and not isinstance(a, bool)]
        others = [a for a in args if not isinstance(a, (int, float)) and a is not None]
        if others:
            params = others[0]
            index = int(numbers[0]) if numbers else None
        elif len(numbers) == 2:
            params = av.LayoutParams(int(numbers[0]), int(numbers[1]))
        elif numbers:
            index = int(numbers[0])
        if index is not None and index < 0:
            index = None
        if isinstance(child, av.View):
            if params is None:
                params = _params_of(child)
            else:
                child._exd_params = params
        _add_view(self, child, params, index)
        if self._live and isinstance(child, av.View):
            _attached(child, True)

    def addViewInLayout(self, child, index=None, params=None, *args):
        self.addView(child, params, index) if index is not None else self.addView(child, params)
        return True

    def removeView(self, child):
        live = isinstance(child, av.View) and child._live
        _remove_view(self, child)
        if live:
            _attached(child, False)

    def removeViewAt(self, index):
        child = self.getChildAt(int(index))
        if child is not None:
            self.removeView(child)

    def removeViews(self, start, count):
        for child in [self.getChildAt(i) for i in range(int(start), int(start) + int(count))]:
            if child is not None:
                self.removeView(child)

    removeViewInLayout = removeView

    def indexOfChild(self, child):
        for index, entry in enumerate(self._children):
            if entry["view"] is child:
                return index
        return -1

    def bringChildToFront(self, child):
        child.bringToFront()

    def updateViewLayout(self, child, params):
        child.setLayoutParams(params)

    def generateLayoutParams(self, params=None):
        return av.LayoutParams(params) if isinstance(params, av.LayoutParams) else av.LayoutParams()

    generateDefaultLayoutParams = generateLayoutParams

    def requestDisallowInterceptTouchEvent(self, value):
        return None

    def getOrientation(self):
        return int(self._props.get("orientation") or 0)

    def getGravity(self):
        return int(self._props.get("child_gravity") or 0)

    def setHorizontalGravity(self, gravity):
        self.setGravity((self.getGravity() & ~7) | (int(gravity) & 7))

    def setVerticalGravity(self, gravity):
        self.setGravity((self.getGravity() & ~112) | (int(gravity) & 112))


def _attached(view, value):
    for listener in list(view.__dict__.get("_exd_attach") or []):
        av.call_listener(listener, "onViewAttachedToWindow" if value else "onViewDetachedFromWindow", view)
    name = "onAttachedToWindow" if value else "onDetachedFromWindow"
    hook = next((vars(cls)[name] for cls in type(view).__mro__ if name in vars(cls)), None)
    if callable(hook):
        try:
            hook(view)
        except Exception:
            av._compat_log("attach failed for %s" % type(view).__name__)
    for entry in list(view._children):
        _attached(entry["view"], value)


class _Scroll:
    def smoothScrollTo(self, x, y, *args):
        self.scrollTo(x, y)

    def smoothScrollBy(self, x, y, *args):
        self.scrollBy(x, y)

    def fullScroll(self, direction):
        self.scrollTo(0, 0 if int(direction) == 33 else 1 << 24)
        return True

    def setOnScrollChangeListener(self, listener):
        self._exd_scroll_listener = listener

    def setOnScrollChangedListener(self, listener):
        self._exd_scroll_listener = listener


# Text view

def _mode(where):
    name = str(getattr(where, "name", lambda: where)() if callable(getattr(where, "name", None)) else where or "")
    return {"START": 1, "MIDDLE": 2, "END": 3, "MARQUEE": 3, "END_SMALL": 3}.get(name.split(".")[-1].upper(), 0)


class _Text:
    def setText(self, text=None, *args):
        if isinstance(text, (int, float)) and not isinstance(text, bool) and not args:
            text = self.getContext().getString(text)
        value = str(text if text is not None else "")
        previous = str(self._props.get("text") or "")
        self._exd_text = text
        self._set_prop("text", value, {"op": "text", "value": value})
        if value != previous and getattr(self, "_watchers", None):
            av.dispatch_watchers(self, previous, value)

    def getText(self):
        return JText(self._props.get("text", "") or "", self)

    def append(self, text, *args):
        self.setText(str(self._props.get("text") or "") + str(text))

    def length(self):
        return len(str(self._props.get("text") or ""))

    def setEllipsize(self, where=None):
        self._exd_ellipsize = where
        _state(self, "ellipsize", _mode(where))

    def getEllipsize(self):
        return self.__dict__.get("_exd_ellipsize")

    def setMaxWidth(self, value):
        _state(self, "max_width", int(_number(value)))

    def setMinWidth(self, value):
        self.setMinimumWidth(value)

    def setMinHeight(self, value):
        self.setMinimumHeight(value)

    def setWidth(self, value):
        _state(self, "min_width", int(_number(value)))
        _state(self, "max_width", int(_number(value)))

    def setMinLines(self, lines):
        size = int(self._props.get("size") or av.dp(14))
        self.setMinimumHeight(int(size * 1.25) * int(lines))

    def getMaxLines(self):
        return int(self._props.get("max_lines") or 0x7fffffff)

    def setLetterSpacing(self, value):
        _state(self, "letter_spacing", _number(value))

    def getLetterSpacing(self):
        return float(_read(self, "letter_spacing"))

    def setAllCaps(self, value=True):
        _state(self, "all_caps", bool(value))

    def isAllCaps(self):
        return bool(_read(self, "all_caps", False))

    def setTextIsSelectable(self, value=True):
        _state(self, "selectable", bool(value))

    def isTextSelectable(self):
        return bool(_read(self, "selectable", False))

    def setMovementMethod(self, method=None):
        self._exd_movement = method

    def getMovementMethod(self):
        return self.__dict__.get("_exd_movement")

    def setTypeface(self, typeface=None, style=None):
        self._exd_typeface = typeface
        values = [v for v in (typeface, style) if v is not None]
        bold = italic = False
        for value in values:
            try:
                number = int(value) if not hasattr(value, "isBold") else (1 if value.isBold() else 0)
            except Exception:
                number = 1 if "med" in str(value).lower() or "bold" in str(value).lower() else 0
            bold = bold or number in (1, 3)
            italic = italic or (value is style and number in (2, 3))
        self._set_prop("bold", bold, {"op": "bold", "value": bold})
        if italic or _read(self, "italic", False):
            _state(self, "italic", italic)

    def getTypeface(self):
        return self.__dict__.get("_exd_typeface")

    def setPaintFlags(self, flags):
        self._exd_paint_flags = int(flags)
        _state(self, "underline", bool(int(flags) & 8))
        _state(self, "strike", bool(int(flags) & 16))

    def getPaintFlags(self):
        return self.__dict__.get("_exd_paint_flags", 1)

    def getPaint(self):
        paint = av.Paint(1)
        paint.setTextSize(self.getTextSize())
        paint.setColor(self.getCurrentTextColor())
        return paint

    def getTextSize(self):
        return float(self._props.get("size") or av.dp(14))

    def getCurrentTextColor(self):
        color = self._props.get("color")
        return int(color) if color is not None else av.theme_color("windowFg")

    def getTextColors(self):
        import exd_java_more
        return exd_java_more.ColorStateList.valueOf(self.getCurrentTextColor())

    def setTextColor(self, color):
        getter = getattr(color, "getDefaultColor", None)
        value = int(getter() if callable(getter) else color)
        self._set_prop("color", value, {"op": "color", "value": value})

    def setHint(self, hint):
        self._props["hint"] = str(hint if hint is not None else "")
        self._apply({"op": "hint", "value": self._props["hint"]})

    def getHint(self):
        return self._props.get("hint") or ""

    def setHintTextColor(self, color):
        getter = getattr(color, "getDefaultColor", None)
        _state(self, "hint_color", int(getter() if callable(getter) else color))

    def setShadowLayer(self, radius=0, dx=0, dy=0, color=0):
        self._exd_shadow = (radius, dx, dy, color)

    def getLineHeight(self):
        return int(self.getTextSize() * 1.2)

    def getLineCount(self):
        text = str(self._props.get("text") or "")
        width = self.getWidth()
        if not width:
            return text.count("\n") + 1 if text else 0
        return max(1, int(round(_measure(self)[1] / float(self.getLineHeight()))) + sum(
            int(_extera.measure_text(line, int(self.getTextSize()), False) // max(width, 1))
            for line in text.split("\n")))

    def getGravity(self):
        return int(self._props.get("gravity") or 0)

    def setCompoundDrawables(self, *args):
        self._exd_compound = list(args[:4])

    setCompoundDrawablesWithIntrinsicBounds = setCompoundDrawables
    setCompoundDrawablesRelative = setCompoundDrawables
    setCompoundDrawablesRelativeWithIntrinsicBounds = setCompoundDrawables

    def getCompoundDrawables(self):
        return self.__dict__.get("_exd_compound") or [None] * 4

    def getLayout(self):
        import exd_java_more5
        return exd_java_more5.StaticLayout(str(self._props.get("text") or ""), self.getPaint(),
                                           self.getWidth() or _measure(self)[0], None, 1.0, 0.0, False)


class _Edit:
    def setSelection(self, start, end=None):
        start = int(_number(start))
        self._exd_selection = (start, start if end is None else int(_number(end)))
        _state(self, "selection", list(self._exd_selection))

    def selectAll(self):
        self.setSelection(0, len(str(self._props.get("text") or "")))

    def getSelectionStart(self):
        return self.__dict__.get("_exd_selection", (len(str(self._props.get("text") or "")),) * 2)[0]

    def getSelectionEnd(self):
        return self.__dict__.get("_exd_selection", (len(str(self._props.get("text") or "")),) * 2)[1]

    def setInputType(self, value):
        self._exd_input = int(value)
        variation = int(value) & 0xFF0
        hidden = (int(value) & 15) == 1 and variation in (0x80, 0xE0) or (int(value) & 15) == 2 and variation == 0x10
        if hidden or _read(self, "password", False):
            _state(self, "password", bool(hidden))
        if int(value) & 15 == 1:
            self.setSingleLine(not int(value) & 0x20000)

    setRawInputType = setInputType

    def getInputType(self):
        return self.__dict__.get("_exd_input", 1)

    def setTransformationMethod(self, method=None):
        _state(self, "password", type(method).__name__ == "PasswordTransformationMethod")

    def setFilters(self, filters):
        self._exd_filters = list(filters or [])
        for item in self._exd_filters:
            for name in ("getMax", "max", "mMax", "_max"):
                value = getattr(item, name, None)
                value = value() if callable(value) else value
                if isinstance(value, int):
                    _state(self, "max_length", value)
                    return

    def getFilters(self):
        return self.__dict__.get("_exd_filters", [])

    def setOnEditorActionListener(self, listener):
        self._exd_editor = listener
        _state(self, "editor_watch", listener is not None)

    def removeTextChangedListener(self, watcher):
        if watcher in self._watchers:
            self._watchers.remove(watcher)

    def setError(self, text=None, *args):
        self._exd_error = text
        _state(self, "tooltip", str(text) if text else "")
        if text:
            from ui.bulletin import BulletinHelper
            BulletinHelper.show_error(str(text))

    def getError(self):
        return self.__dict__.get("_exd_error")

    def setCursorColor(self, color):
        self._exd_cursor = int(color)

    def setCursorSize(self, size):
        self._exd_cursor_size = int(size)

    def setCursorWidth(self, width):
        self._exd_cursor_width = float(width)

    def setLineColors(self, *colors):
        self._exd_line_colors = colors

    def setHeaderHintColor(self, color):
        self._exd_header_color = color

    def setHandlesColor(self, color):
        self._exd_handles_color = color


class _Image:
    def setImageBitmap(self, bitmap):
        self._exd_bitmap = bitmap
        if bitmap is None:
            self._props["bitmap"] = None
            self._apply({"op": "bitmap", "value": -1})
            return
        bitmap._render()
        self._set_prop("bitmap", bitmap._id, {"op": "bitmap", "value": bitmap._id})

    def setImageDrawable(self, drawable=None):
        self._exd_drawable = drawable
        if drawable is None:
            self.setImageBitmap(None)
            return
        getter = getattr(drawable, "getBitmap", None)
        bitmap = getter() if callable(getter) else getattr(drawable, "bitmap", None)
        if bitmap is None and callable(getattr(drawable, "draw", None)):
            size = []
            for name in ("getIntrinsicWidth", "getIntrinsicHeight"):
                value = getattr(drawable, name, None)
                try:
                    size.append(int(value()) if callable(value) else 0)
                except Exception:
                    size.append(0)
            params = _params_of(self)
            width = size[0] if size[0] > 0 else max(int(getattr(params, "width", 0) or 0), 0) or av.dp(24)
            height = size[1] if size[1] > 0 else max(int(getattr(params, "height", 0) or 0), 0) or av.dp(24)
            try:
                bitmap = av.Bitmap.createBitmap(width, height)
                drawable.setBounds(0, 0, width, height)
                drawable.draw(av.Canvas(bitmap))
            except Exception:
                bitmap = None
        if bitmap is not None:
            self.setImageBitmap(bitmap)

    def getDrawable(self):
        return self.__dict__.get("_exd_drawable")

    def setImageResource(self, value=0):
        self._exd_resource = value
        try:
            drawable = self.getContext().getResources().getDrawable(value) if value else None
        except Exception:
            drawable = None
        self.setImageDrawable(drawable)

    def setColorFilter(self, color=None, mode=None):
        getter = getattr(color, "getColor", None)
        value = getter() if callable(getter) else getattr(color, "color", color)
        try:
            value = int(value) if value is not None else None
        except (TypeError, ValueError):
            value = None
        _state(self, "tint", value)

    def clearColorFilter(self):
        _state(self, "tint", None)

    def setImageTintList(self, colors=None):
        getter = getattr(colors, "getDefaultColor", None)
        self.setColorFilter(getter() if callable(getter) else None)

    def setImageAlpha(self, value):
        self.setAlpha(_number(value, 255) / 255.0)

    def setScaleType(self, value):
        self._exd_scale_type = value
        name = getattr(value, "name", None)
        _state(self, "scale_type", str(name() if callable(name) else value).split(".")[-1])

    def getScaleType(self):
        return self.__dict__.get("_exd_scale_type", av.ImageView.ScaleType.FIT_CENTER)


class _Progress:
    def setProgressColor(self, color):
        self._exd_color = int(color)

    def setBackColor(self, color):
        self._exd_back = int(color)

    def setProgressTintList(self, colors=None):
        getter = getattr(colors, "getDefaultColor", None)
        self._exd_color = getter() if callable(getter) else None

    setIndeterminateTintList = setProgressTintList
    setProgressBackgroundTintList = setProgressTintList

    def getIndeterminateDrawable(self):
        drawable = self.__dict__.get("_exd_drawable")
        if drawable is None:
            drawable = self._exd_drawable = _ProgressDrawable(self)
        return drawable

    getProgressDrawable = getIndeterminateDrawable


class _ProgressDrawable(av.ColorDrawable):
    def __init__(self, owner):
        av.ColorDrawable.__init__(self, 0)
        self._owner = owner

    def setColorFilter(self, color=None, mode=None):
        getter = getattr(color, "getColor", None)
        value = getter() if callable(getter) else getattr(color, "color", color)
        self._owner.setProgressColor(value or 0)

    def setTint(self, color):
        self._owner.setProgressColor(color)


# Events

def dispatch_watchers(view, previous, text):
    from android_utils import safe_call
    for watcher in list(getattr(view, "_watchers", [])):
        safe_call(getattr(watcher, "beforeTextChanged", None), previous, 0, len(previous), len(text))
        safe_call(getattr(watcher, "onTextChanged", None), JText(text, view), 0, len(previous), len(text))
        safe_call(getattr(watcher, "afterTextChanged", None), JText(text, view))


def dispatch_text_changed(view_id, text):
    with av._lock:
        view = av._views.get(view_id)
    if view is None:
        return False
    previous = str(view._props.get("text") or "")
    text = str(text)
    if previous == text:
        return True
    view._props["text"] = text
    view.__dict__.pop("_exd_selection", None)
    with av._scope(view_id):
        dispatch_watchers(view, previous, text)
    return True


def dispatch_event(args):
    view_id = args.get("id")
    with av._lock:
        view = av._views.get(view_id)
    if view is None:
        return False
    kind = str(args.get("kind") or "")
    with av._scope(view_id):
        if kind == "long_click":
            return view.performLongClick()
        if kind == "touch":
            import exd_java
            action = int(args.get("action") or 0)
            now = view.getDrawingTime()
            if action == exd_java.MotionEvent.ACTION_DOWN:
                view._exd_down = now
            event = exd_java.MotionEvent(action, args.get("x") or 0.0, args.get("y") or 0.0,
                                         view.__dict__.get("_exd_down", now), now)
            event._raw = (float(args.get("raw_x", event.getX())), float(args.get("raw_y", event.getY())))
            event._native_click = True
            try:
                return bool(view.dispatchTouchEvent(event))
            finally:
                if action in (exd_java.MotionEvent.ACTION_UP, exd_java.MotionEvent.ACTION_CANCEL):
                    view.__dict__.pop("_exd_down", None)
        if kind == "focus":
            view._exd_focused = bool(args.get("value"))
            av.call_listener(view.__dict__.get("_exd_focus_listener"), "onFocusChange", view, view._exd_focused)
            return True
        if kind == "editor":
            import exd_java
            listener = view.__dict__.get("_exd_editor")
            if listener is not None:
                return bool(av.call_listener(listener, "onEditorAction", view,
                                             int(view.getImeOptions() or 6) & 255, None))
            return bool(av.call_listener(view.__dict__.get("_exd_key_listener"), "onKey", view, 66, None))
        if kind == "layout":
            found = _geometry(view)
            if not found:
                return False
            x, y, width, height = found[:4]
            view.measure((1 << 30) | width, (1 << 30) | height)
            view.layout(x, y, x + width, y + height)
            observer = view.__dict__.get("_exd_observer")
            if observer is not None:
                observer._exd_layout()
            return True
    return False


class ViewTreeObserver:
    _java_name = "android.view.ViewTreeObserver"

    def __init__(self, view=None):
        self._view = view
        self._listeners = {"layout": [], "draw": [], "scroll": [], "focus": []}

    def _add(self, kind, listener):
        if listener is None or listener in self._listeners[kind]:
            return
        self._listeners[kind].append(listener)
        if self._view is not None:
            _state(self._view, "layout_watch", True)
            if _geometry(self._view):
                self._view.post(self._exd_layout)

    def _remove(self, kind, listener):
        if listener in self._listeners[kind]:
            self._listeners[kind].remove(listener)

    def _exd_layout(self):
        for listener in list(self._listeners["layout"]):
            av.call_listener(listener, "onGlobalLayout")
        for listener in list(self._listeners["draw"]):
            av.call_listener(listener, "onPreDraw" if hasattr(listener, "onPreDraw") else "onDraw")

    def addOnGlobalLayoutListener(self, listener):
        self._add("layout", listener)

    def removeOnGlobalLayoutListener(self, listener=None):
        self._remove("layout", listener)

    removeGlobalOnLayoutListener = removeOnGlobalLayoutListener

    def addOnPreDrawListener(self, listener):
        self._add("draw", listener)

    def removeOnPreDrawListener(self, listener=None):
        self._remove("draw", listener)

    addOnDrawListener = addOnPreDrawListener
    removeOnDrawListener = removeOnPreDrawListener

    def addOnScrollChangedListener(self, listener):
        self._add("scroll", listener)

    def removeOnScrollChangedListener(self, listener=None):
        self._remove("scroll", listener)

    def addOnGlobalFocusChangeListener(self, listener):
        self._add("focus", listener)

    def removeOnGlobalFocusChangeListener(self, listener=None):
        self._remove("focus", listener)

    def isAlive(self):
        return True

    class OnGlobalLayoutListener:
        _java_name = "android.view.ViewTreeObserver$OnGlobalLayoutListener"

        def onGlobalLayout(self):
            return None

    class OnPreDrawListener:
        _java_name = "android.view.ViewTreeObserver$OnPreDrawListener"

        def onPreDraw(self):
            return True

    class OnDrawListener:
        _java_name = "android.view.ViewTreeObserver$OnDrawListener"

        def onDraw(self):
            return None

    class OnScrollChangedListener:
        _java_name = "android.view.ViewTreeObserver$OnScrollChangedListener"

        def onScrollChanged(self):
            return None


def _wrap_lifecycle():
    mark, closed = av._mark_live, av.handle_sheet_closed
    node = av._node

    def watched_node(view, params=None):
        _watch_events(view, send=False)
        return node(view, params)

    av._node = watched_node

    def mark_live(view, sheet_id):
        mark(view, sheet_id)
        if view._parent is None:
            view.post(lambda: _attached(view, True))

    def sheet_closed(sheet_id):
        with av._lock:
            roots = [v for v in av._views.values() if v._sheet == sheet_id and v._parent is None]
        result = closed(sheet_id)
        for view in roots:
            with av._scope(view._id):
                _attached(view, False)
        return result

    av._mark_live = mark_live
    av.handle_sheet_closed = sheet_closed


def _observer(self):
    value = self.__dict__.get("_exd_observer")
    if value is None:
        value = self.__dict__["_exd_observer"] = ViewTreeObserver(self)
    return value


# Layout params

def _margin(index):
    def getter(self):
        return (self.__dict__.get("margins") or [0, 0, 0, 0])[index]

    def setter(self, value):
        margins = self.__dict__.setdefault("margins", [0, 0, 0, 0])
        margins[index] = int(_number(value))
    return property(getter, setter)


# Animator

def _animate_start(self):
    duration = self._duration if self._duration is not None else 200
    listener = self._listener
    view = self._view
    updates = self.__dict__.get("_update")

    def run():
        for action in self._begin:
            self._call(action, "run")
        if listener is not None:
            self._call(listener, "onAnimationStart", self)
        op = {"op": "animate", "alpha": self._alpha, "tx": self._tx, "ty": self._ty, "duration": duration}
        state = view._props.setdefault("state", {})
        for key, value in (("alpha", self._alpha), ("translation_x", self._tx), ("translation_y", self._ty)):
            if value is not None:
                state[key] = value
        live, view._live = view._live, False
        try:
            for name, value in self._props.items():
                setter = getattr(view, "set" + name, None)
                if callable(setter):
                    setter(value)
        finally:
            view._live = live
        if {"ScaleX", "RotationY"} & set(self._props):
            op["scale_x"] = state.get("scale_x", 1.0)
        if {"ScaleY", "RotationX"} & set(self._props):
            op["scale_y"] = state.get("scale_y", 1.0)
        if "Rotation" in self._props:
            op["rotation"] = state.get("rotation", 0.0)
        if "X" in self._props:
            op["tx"] = state.get("translation_x", 0.0)
        if "Y" in self._props:
            op["ty"] = state.get("translation_y", 0.0)
        view._apply(op)
        self._running = True

        def finish():
            if not self.__dict__.get("_running"):
                return
            self._running = False
            for action in self._end:
                self._call(action, "run")
            if listener is not None:
                self._call(listener, "onAnimationEnd", self)
            if updates is not None:
                self._call(updates, "onAnimationUpdate", self)
        _extera.run_on_main(finish, int(duration))

    _extera.run_on_main(run, int(self._delay or 0))


def _animate_cancel(self):
    running = self.__dict__.pop("_running", False)
    self._view._apply({"op": "animate_cancel"})
    if running and self._listener is not None:
        self._call(self._listener, "onAnimationCancel", self)


def _animate_update(self, listener):
    self._update = listener
    return self


def _animate(self):
    value = self.__dict__.get("_exd_animator")
    if value is None or value.__dict__.get("_started"):
        value = self.__dict__["_exd_animator"] = av.ViewPropertyAnimator(self)
        self.post(lambda: None if value.__dict__.get("_started") else value.start())
    return value


def _tracked_start(self):
    if self.__dict__.get("_started"):
        return
    self._started = True
    _animate_start(self)


# Drawables

class _DrawableBase:
    def setBounds(self, left=0, top=0, right=0, bottom=0):
        if hasattr(left, "left"):
            left, top, right, bottom = left.left, left.top, left.right, left.bottom
        self._exd_bounds = (int(left), int(top), int(right), int(bottom))

    def getBounds(self):
        return av.RectF(*self.__dict__.get("_exd_bounds", (0, 0, 0, 0)))

    def getIntrinsicWidth(self):
        return self.__dict__.get("_exd_size", (-1, -1))[0]

    def getIntrinsicHeight(self):
        return self.__dict__.get("_exd_size", (-1, -1))[1]

    def setSize(self, width, height):
        self._exd_size = (int(width), int(height))

    def setAlpha(self, value):
        self._exd_alpha = int(value)

    def getAlpha(self):
        return self.__dict__.get("_exd_alpha", 255)

    def setCallback(self, callback):
        self._exd_callback = callback

    def invalidateSelf(self):
        call = getattr(self.__dict__.get("_exd_callback"), "invalidateDrawable", None)
        if callable(call):
            call(self)

    def mutate(self):
        return self

    def getConstantState(self):
        return self

    def newDrawable(self, *args):
        import copy
        return copy.copy(self)


class _ShapeDraw(_DrawableBase):
    def setColorFilter(self, color=None, mode=None):
        getter = getattr(color, "getColor", None)
        value = getter() if callable(getter) else getattr(color, "color", color)
        if isinstance(value, int):
            self.color = value

    def setTint(self, color):
        self.color = int(color)

    def draw(self, canvas):
        left, top, right, bottom = self.__dict__.get("_exd_bounds", (0, 0, 0, 0))
        color = self.color if self.color is not None else (self.__dict__.get("gradient") or [0])[0]
        paint = av.Paint(1)
        paint.setColor(int(color))
        if "_exd_alpha" in self.__dict__:
            paint.setAlpha(self._exd_alpha)
        rect = av.RectF(left, top, right, bottom)
        if getattr(self, "shape", 0) == 1:
            radius_x, radius_y = (right - left) / 2.0, (bottom - top) / 2.0
        else:
            radius_x = radius_y = float(self.__dict__.get("radius", 0) or 0)
        canvas.drawRoundRect(rect, radius_x, radius_y, paint)


class _BitmapDraw(_DrawableBase):
    def getBitmap(self):
        return self.bitmap

    def getIntrinsicWidth(self):
        return int(getattr(self.bitmap, "width", -1) or -1)

    def getIntrinsicHeight(self):
        return int(getattr(self.bitmap, "height", -1) or -1)

    def draw(self, canvas):
        if self.bitmap is not None:
            bounds = self.__dict__.get("_exd_bounds", (0, 0, 0, 0))
            canvas.drawBitmap(self.bitmap, bounds[0], bounds[1], None)


def _extend(target, source):
    for base in reversed(source.__mro__[:-1]):
        for name, value in vars(base).items():
            if not name.startswith("__") and name not in target.__dict__:
                setattr(target, name, value)


# Install

def _apply_to(target, source):
    for name, value in vars(source).items():
        if not name.startswith("__"):
            setattr(target, name, value)


_add_view = av.ViewGroup.addView
_remove_view = av.ViewGroup.removeView


def _gradient_data(original):
    def data(self):
        result = original(self)
        radii = self.__dict__.get("_exd_radii")
        if radii:
            result["radii"] = radii
        if result.get("gradient"):
            orientation = getattr(self.orientation, "name", None)
            result["orientation"] = str(orientation() if callable(orientation) else self.orientation or "")
        if getattr(self, "shape", 0) == 1:
            result["radius"] = 4096
        return result
    return data


def _corner_radii(self, radii):
    values = [int(_number(v)) for v in list(radii or [])]
    self._exd_radii = [values[0], values[2], values[4], values[6]] if len(values) >= 8 else None
    return self


def install(shims):
    import exd_java
    import exd_java_more5
    _apply_to(av.View, _View)
    _apply_to(av.ViewGroup, _Group)
    _apply_to(av.ScrollView, _Scroll)
    _apply_to(av.TextView, _Text)
    _apply_to(av.EditText, _Edit)
    _apply_to(av.ImageView, _Image)
    _apply_to(av.ProgressBar, _Progress)
    _install_flags()
    _extend(av.Drawable, _DrawableBase)
    _extend(av.ColorDrawable, _ShapeDraw)
    _extend(av.GradientDrawable, _ShapeDraw)
    _extend(av.BitmapDrawable, _BitmapDraw)
    _extend(av.LayerDrawable, _DrawableBase)
    _wrap_lifecycle()
    av.View.getViewTreeObserver = _observer
    av.View.animate = _animate
    av.ViewPropertyAnimator.start = _tracked_start
    av.ViewPropertyAnimator.cancel = _animate_cancel
    av.ViewPropertyAnimator.setUpdateListener = _animate_update
    av.dispatch_watchers = dispatch_watchers
    av.dispatch_text_changed = dispatch_text_changed
    av.dispatch_event = dispatch_event
    for index, name in enumerate(("leftMargin", "topMargin", "rightMargin", "bottomMargin")):
        setattr(av.LayoutParams, name, _margin(index))
    av.LayoutParams.setMarginStart = lambda self, value: setattr(self, "leftMargin", value)
    av.LayoutParams.setMarginEnd = lambda self, value: setattr(self, "rightMargin", value)
    av.LayoutParams.getMarginStart = lambda self: self.leftMargin
    av.LayoutParams.getMarginEnd = lambda self: self.rightMargin
    av.GradientDrawable.setCornerRadii = _corner_radii
    av.GradientDrawable._data = _gradient_data(av.GradientDrawable._data)
    raw = lambda index: lambda self, *args: self.__dict__.get("_raw", (self._x, self._y))[index]
    exd_java.MotionEvent.getRawX = raw(0)
    exd_java.MotionEvent.getRawY = raw(1)
    exd_java_more5.ViewTreeObserver = ViewTreeObserver
    shims.setdefault("android.view", {})["ViewTreeObserver"] = ViewTreeObserver
    exd_java._CLASSES[ViewTreeObserver._java_name] = ViewTreeObserver
    for name in ("OnGlobalLayoutListener", "OnPreDrawListener", "OnDrawListener", "OnScrollChangedListener"):
        value = getattr(ViewTreeObserver, name)
        exd_java._CLASSES[value._java_name] = value
