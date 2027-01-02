import json
import sys
import threading
import traceback

import android_views

_lock = threading.RLock()
_counter = [0]
_handlers = {}
_failures = {}
_FAILURE_LIMIT = 5


class UiError(Exception):
    pass


_ERRORS = {"gone": "the element no longer exists", "text": "this element has no replaceable text, use paint()",
           "protected": "this element is protected", "view": "cannot build the view", "button": "not a button",
           "timeout": "the client is busy", "owner": "the element belongs to another plugin",
           "save": "cannot save the image", "icon": "wrong icon data"}


def _owner():
    import extera_host
    owner = extera_host.owner_now()
    if not owner:
        raise UiError("no plugin context")
    return owner


def _command(op, **data):
    data["op"] = op
    data["owner"] = _owner()
    raw = sys.modules["_extera"].ui_command(json.dumps(data))
    result = json.loads(raw or "{}")
    if result.get("error") == "permission":
        raise PermissionError("permission %s is not granted" % result.get("key"))
    if result.get("error"):
        raise UiError(_ERRORS.get(result["error"], result["error"]))
    return result


def _token(owner, handler):
    with _lock:
        _counter[0] += 1
        _handlers[_counter[0]] = (owner, handler)
        return _counter[0]


def _query(cls=None, text=None, name=None, inside=None, visible=None, index=None, limit=None):
    data = {}
    if cls:
        data["class"] = cls
    if text is not None:
        data["text"] = text
    if name:
        data["name"] = name
    if inside:
        data["inside"] = [inside] if isinstance(inside, str) else list(inside)
    if visible not in (None, "any"):
        data["visible"] = bool(visible)
    if index is not None:
        data["index"] = int(index)
    if limit is not None:
        data["limit"] = int(limit)
    return data


# Painting

def _argb(color):
    if not isinstance(color, str):
        return int(color)
    if not color.startswith("#"):
        return android_views.theme_color(color)
    digits = color[1:]
    if len(digits) == 3:
        digits = "".join(digit * 2 for digit in digits)
    if len(digits) not in (6, 8):
        raise ValueError("color must be #RGB, #RRGGBB or #AARRGGBB")
    return int(digits, 16) | (0xFF000000 if len(digits) == 6 else 0)


class Painter:
    def __init__(self, width, height):
        self.width = width
        self.height = height
        self.ops = []
        self.canvas = android_views.Canvas(self)

    @staticmethod
    def _paint(color, size=None, bold=False, align="left", stroke=None):
        value = _argb(color)
        data = {"color": value & 0xFFFFFFFF, "style": 1 if stroke else 0}
        if stroke:
            data["stroke_width"] = float(stroke)
        if size:
            data.update(text_size=float(size), bold=bool(bold), text_align={"left": 0, "center": 1, "right": 2}[align])
        return data

    def _add(self, name, paint=None, **data):
        self.ops.append(dict(data, op=name, paint=paint or {}))
        return self

    def rect(self, x, y, width, height, color, radius=0, stroke=None):
        box = [float(x), float(y), float(x + width), float(y + height)]
        paint = self._paint(color, stroke=stroke)
        if radius:
            return self._add("rrect", paint, rect=box, rx=float(radius), ry=float(radius))
        return self._add("rect", paint, rect=box)

    def fill(self, color, radius=0):
        return self.rect(0, 0, self.width, self.height, color, radius)

    def circle(self, x, y, radius, color, stroke=None):
        return self._add("circle", self._paint(color, stroke=stroke), cx=float(x), cy=float(y), radius=float(radius))

    def line(self, x1, y1, x2, y2, color, width=1):
        return self._add("line", self._paint(color, stroke=width), **{"from": [float(x1), float(y1)],
                                                                    "to": [float(x2), float(y2)]})

    def text(self, value, x, y, color, size=14, bold=False, align="left"):
        return self._add("text", self._paint(color, size, bold, align), text=str(value), x=float(x), y=float(y))

    def image(self, bitmap, x=0, y=0):
        bitmap._render()
        return self._add("bitmap", bitmap=bitmap._id, x=float(x), y=float(y))


def _draw(handler, target, width, height):
    painter = Painter(int(width), int(height))
    handler(painter, target)
    return painter.ops


class Handle:
    def __init__(self, token):
        self.token = token

    def cancel(self):
        with _lock:
            _handlers.pop(self.token, None)
        _command("cancel", token=self.token)

    def update(self):
        _command("update", token=self.token)


# Element

def _family(view):
    out = [view]
    for entry in getattr(view, "_children", ()) or ():
        out += _family(entry["view"])
    return out


class Element:
    def __init__(self, data):
        self._data = data

    id = property(lambda self: int(self._data["id"]))
    cls = property(lambda self: self._data.get("class", ""))
    name = property(lambda self: self._data.get("name", ""))

    @property
    def text(self):
        if not self._data.get("private"):
            return self._data.get("text", "")
        return _command("text", id=self.id).get("text", "")

    x = property(lambda self: self._data.get("x", 0))
    y = property(lambda self: self._data.get("y", 0))
    width = property(lambda self: self._data.get("width", 0))
    height = property(lambda self: self._data.get("height", 0))
    visible = property(lambda self: bool(self._data.get("visible")))
    enabled = property(lambda self: bool(self._data.get("enabled")))

    def refresh(self):
        self._data = _command("describe", id=self.id)
        return self

    def exists(self):
        try:
            self.refresh()
            return True
        except UiError:
            return False

    def parent(self):
        ident = self._data.get("parent")
        return Element(_command("describe", id=int(ident))) if ident else None

    def children(self):
        tree = _command("tree", id=self.id, depth=1)["list"]
        return [Element(child) for child in tree[0].get("children", ())] if tree else []

    def find(self, cls=None, **query):
        query.setdefault("visible", True)
        found = self.find_all(cls, limit=1, **query)
        return found[0] if found else None

    def find_all(self, cls=None, **query):
        query.setdefault("visible", True)
        return [Element(row) for row in _command("find", id=self.id, query=_query(cls, **query))["list"]]

    def change(self, **props):
        _command("change", id=self.id, props=props)
        return self

    def hide(self):
        return self.change(visible=False)

    def show(self):
        return self.change(visible=True)

    def move(self, x=None, y=None):
        return self.change(**{key: int(value) for key, value in (("x", x), ("y", y)) if value is not None})

    def shift(self, dx=0, dy=0):
        return self.change(dx=int(dx), dy=int(dy))

    def resize(self, width=None, height=None):
        return self.change(**{key: int(value) for key, value in (("width", width), ("height", height))
                              if value is not None})

    def set_text(self, text):
        return self.change(text=str(text))

    def set_icon(self, svg, color, width=None, height=None):
        icon = {"svg": svg, "color": color if isinstance(color, str) else "#%08X" % (int(color) & 0xFFFFFFFF)}
        if width:
            icon.update(width=int(width), height=int(height or width))
        return self.change(icon=icon)

    def set_color(self, color):
        return self.change(color=color if isinstance(color, str) else "#%08X" % (int(color) & 0xFFFFFFFF))

    def set_opacity(self, value):
        return self.change(opacity=float(value))

    def reset(self):
        return self.change(**{key: None for key in ("visible", "x", "y", "dx", "dy", "width", "height", "text",
                                                    "opacity", "enabled", "tooltip", "icon", "color",
                                                    "placeholder")})

    def on(self, events, handler):
        events = [events] if isinstance(events, str) else list(events)
        token = _token(_owner(), lambda data: handler(self, data))
        _command("watch", id=self.id, token=token, events=events)
        return Handle(token)

    def paint(self, handler, mode="after", dynamic=False):
        if mode not in ("before", "after", "replace"):
            raise ValueError("mode must be before, after or replace")
        self.refresh()
        token = _token(_owner(), lambda data: _draw(handler, self, data["width"], data["height"]))
        ops = [] if dynamic else _draw(handler, self, self.width, self.height)
        _command("paint", id=self.id, token=token, mode=mode, dynamic=bool(dynamic), ops=ops)
        return Handle(token)

    def insert(self, view, x=0, y=0, width=0, height=0):
        result = Element(_command("insert", id=self.id, view=android_views._node(view), x=int(x), y=int(y),
                                  width=int(width), height=int(height)))
        android_views._mark_live(view, -result.id)
        for item in _family(view):
            for method in ("invalidate", "requestLayout"):
                getattr(item, method)()
        return result

    def insert_row(self, view, index=None, height=0):
        data = {"id": self.id, "view": android_views._node(view), "height": int(height)}
        if index is not None:
            data["index"] = int(index)
        return _placed(view, _command("insert_row", **data))

    def set_placeholder(self, text):
        return self.change(placeholder=str(text))

    def set_background(self, color, radius=0):
        return self.paint(lambda painter, element: painter.fill(color, radius), "before", dynamic=True)

    def remove(self):
        _command("remove", id=self.id)

    def click(self):
        _command("click", id=self.id)

    def focus(self):
        _command("focus", id=self.id)

    def grab(self, path):
        _command("grab", id=self.id, path=str(path))

    def color_at(self, x, y):
        return _command("pixel", id=self.id, x=int(x), y=int(y))["color"]

    def update(self):
        _command("update", id=self.id)

    def __repr__(self):
        return "<Element %d %s %r>" % (self.id, self.cls, self.text)


# Client

def find(cls=None, **query):
    found = find_all(cls, limit=1, **query)
    return found[0] if found else None


def find_all(cls=None, **query):
    query.setdefault("visible", True)
    return [Element(row) for row in _command("find", query=_query(cls, **query))["list"]]


def tree(depth=3):
    return _command("tree", depth=int(depth))["list"]


def windows():
    return [Element(row) for row in _command("tree", depth=0)["list"]]


def rule(cls=None, text=None, name=None, inside=None, index=None, **props):
    token = _token(_owner(), None)
    _command("rule", token=token, query=_query(cls, text, name, inside, None, index), props=props)
    return Handle(token)


def on_found(handler, cls=None, text=None, name=None, inside=None, index=None):
    token = _token(_owner(), lambda data: handler(Element(data)))
    _command("rule", token=token, query=_query(cls, text, name, inside, None, index), props={}, notify=True)
    return Handle(token)


def paint_row(kind, handler, mode="after", **match):
    token = _token(_owner(), lambda data: _draw(handler, data, data["width"], data["height"]))
    _command("row", token=token, kind=str(kind), match=match, mode=mode, dynamic=True)
    return Handle(token)


def update():
    _command("update")


# Parts

PARTS = ("message.tag", "message.name", "message.date", "message.unread_bar", "message.views", "message.button",
         "message.reaction", "message.poll_question", "message.poll_answer", "message.poll_votes",
         "dialog.name", "dialog.text", "dialog.counter", "list.status", "list.tag", "topic.name",
         "gift.card", "gift.number", "gift.price", "gift.text", "gift.sticker", "gift.sender", "gift.hidden_mark",
         "viewer.title", "viewer.name", "viewer.date")


class Part:
    def __init__(self, data):
        self.name = data.get("part")
        self.text = data.get("text")
        for key in ("dialog_id", "message_id", "user_id", "row", "column", "topic_id", "number", "gift_id",
                    "custom_id"):
            setattr(self, key, int(data.get(key) or 0))
        for key in ("slug", "title", "emoji"):
            setattr(self, key, str(data.get(key) or ""))
        for key in ("pinned", "hidden", "owned"):
            setattr(self, key, bool(data.get(key)))
        self.muted = bool(data.get("muted"))
        self.color = self.background = None
        self.visible = True

    def hide(self):
        self.visible = False

    def answer(self, before):
        props = {}
        if self.text is not None and self.text != before:
            props["text"] = str(self.text)
        for key in ("color", "background"):
            value = getattr(self, key)
            if value is not None:
                props[key] = _color(value)
        if not self.visible:
            props["visible"] = False
        return props


def _color(value):
    return value if isinstance(value, str) else "#%08X" % (int(value) & 0xFFFFFFFF)


def part(name, handler=None, text=None, color=None, background=None, visible=None, **match):
    if name not in PARTS:
        raise ValueError("unknown part %s, available: %s" % (name, ", ".join(PARTS)))
    if handler is not None and not callable(handler):
        raise TypeError("handler must be callable")
    if handler is None:
        props = {}
        if text is not None:
            props["text"] = str(text)
        if color is not None:
            props["color"] = _color(color)
        if background is not None:
            props["background"] = _color(background)
        if visible is not None:
            props["visible"] = bool(visible)
        token = _token(_owner(), None)
        _command("part", token=token, part=name, match=match, props=props)
        return Handle(token)

    def shown(data):
        item = Part(data)
        before = item.text
        result = handler(item)
        if isinstance(result, str):
            item.text = result
        elif result is False:
            item.hide()
        return item.answer(before)
    token = _token(_owner(), shown)
    _command("part", token=token, part=name, match=match, dynamic=True)
    return Handle(token)


# Texts

class Texts:
    def get(self, key):
        return _command("lang_get", key=str(key))["text"]

    def set(self, key, value):
        token = _token(_owner(), None)
        _command("lang", token=token, key=str(key), value=str(value))
        return Handle(token)

    def replace(self, find, value, regex=False, exact=False):
        token = _token(_owner(), None)
        _command("texts", token=token, find=str(find), value=str(value),
                 mode="regex" if regex else "equal" if exact else "contains")
        return Handle(token)


texts = Texts()


# Panels

def dock(view, side="right", size=280):
    if side not in ("left", "right", "top", "bottom"):
        raise ValueError("side must be left, right, top or bottom")
    return _placed(view, _command("dock", view=android_views._node(view), side=side, size=int(size)))


def _placed(view, data):
    result = Element(data)
    android_views._mark_live(view, -result.id)
    for item in _family(view):
        for method in ("invalidate", "requestLayout"):
            getattr(item, method)()
    return result


# Functions

_MISSING = object()


class FunctionCall:
    def __init__(self, data):
        self.name = data["function"]
        self.phase = data["phase"]
        self.this = self._wrap(data.get("this"))
        self.args = [self._wrap(value) for value in data.get("args", ())]
        self._before = list(self.args)
        self._result = self._wrap(data["result"]) if "result" in data else None
        self._answer = _MISSING

    @staticmethod
    def _wrap(value):
        if isinstance(value, dict) and "number" in value:
            return int(value["number"])
        if isinstance(value, dict):
            return ClientObject(value)
        return value

    @property
    def result(self):
        return self._result

    @result.setter
    def result(self, value):
        self._answer = self._result = value

    def answer(self):
        data = {}
        if any(new is not old for new, old in zip(self.args, self._before)) and self.phase != "after":
            data["args"] = [_plain(value) for value in self.args]
        if self._answer is not _MISSING:
            data["result"] = _plain(self._answer)
        return data


class ClientObject:
    def __init__(self, data):
        self._data = data

    cls = property(lambda self: self._data.get("class", ""))
    pointer = property(lambda self: self._data.get("pointer", "0"))
    message_id = property(lambda self: int(self._data["message"]) if "message" in self._data else None)
    peer_id = property(lambda self: int(self._data["peer"]) if "peer" in self._data else None)

    @property
    def element(self):
        ident = self._data.get("element")
        return Element({"id": ident}).refresh() if ident else None

    def __bool__(self):
        return self.pointer != "0"

    def __eq__(self, other):
        return isinstance(other, ClientObject) and other.pointer == self.pointer

    def __hash__(self):
        return hash(self.pointer)

    def __repr__(self):
        return "<ClientObject %s %s>" % (self.cls, self.pointer)


def _plain(value):
    if isinstance(value, ClientObject):
        return value._data
    if isinstance(value, Element):
        return {"element": value.id}
    if isinstance(value, int) and not isinstance(value, bool):
        return str(value)
    return value


class Functions:
    @staticmethod
    def _info(name, variant):
        return _command("function_info", function=str(name), variant=-1 if variant is None else int(variant))

    @staticmethod
    def _native(name):
        import extera_host
        if not extera_host._perm(_owner(), "native", True, "exd_ui.functions " + name):
            raise PermissionError("permission native is not granted")

    def find(self, part, limit=200):
        return _command("function_find", function=str(part), limit=int(limit))["list"]

    def signature(self, name, variant=None):
        return self._info(name, variant)["signature"]

    def audit(self):
        data = _command("function_audit")
        return data["available"], data["unavailable"]

    def available(self, name, variant=None):
        try:
            _command("function_check", function=str(name), variant=-1 if variant is None else int(variant))
            return True, ""
        except UiError as error:
            return False, str(error)

    def hook(self, name, before=None, after=None, replace=None, variant=None):
        if not (before or after or replace):
            raise ValueError("pass before, after or replace")
        if self._info(name, variant)["system"]:
            self._native(name)
        return self._attach(name, {"before": before, "after": after, "replace": replace},
                            -1 if variant is None else int(variant))

    @staticmethod
    def _attach(name, handlers, variant):
        def run(data):
            call = FunctionCall(data)
            handler = handlers.get(call.phase)
            if handler is None:
                return {}
            returned = handler(call)
            if call.phase == "replace" and call._answer is _MISSING:
                call.result = returned
            return call.answer()

        token = _token(_owner(), run)
        try:
            _command("function_hook", function=str(name), variant=variant, token=token, phases=[key for key, value in handlers.items() if value])
        except Exception:
            with _lock:
                _handlers.pop(token, None)
            raise
        return FunctionHandle(token)

    def call(self, name, *args, this=None, variant=None):
        info = self._info(name, variant)
        if info["system"] or not info["member"]:
            self._native(name)
        data = {"this": _plain(this)} if this is not None else {}
        result = _command("function_call", function=str(name), variant=-1 if variant is None else int(variant),
                          args=[_plain(value) for value in args], **data).get("result")
        return ClientObject(result) if isinstance(result, dict) else result


class FunctionHandle(Handle):
    def cancel(self):
        with _lock:
            _handlers.pop(self.token, None)
        _command("function_unhook", token=self.token)

    def update(self):
        raise UiError("a function has nothing to repaint")


functions = Functions()


# Host

def dispatch_function(args):
    import extera_host
    with _lock:
        entry = _handlers.get(int(args.get("token") or 0))
    if entry is None or entry[1] is None:
        return {}
    owner, handler = entry
    token = int(args["token"])
    try:
        with extera_host._plugin_context(owner):
            result = handler(args) or {}
        _failures.pop(token, None)
        return result
    except Exception:
        _failures[token] = _failures.get(token, 0) + 1
        extera_host.log("[%s] function handler failed:\n%s" % (owner, traceback.format_exc(limit=4)))
        if _failures[token] >= _FAILURE_LIMIT:
            _failures.pop(token)
            with _lock:
                _handlers.pop(token, None)
            extera_host.log("[%s] function handler is disabled after %d errors" % (owner, _FAILURE_LIMIT))
        return {}


def dispatch(args):
    import extera_host
    with _lock:
        entry = _handlers.get(int(args.get("token") or 0))
    if entry is None or entry[1] is None:
        return [] if args.get("type") == "widget_paint" else {} if args.get("type") == "widget_part" else False
    owner, handler = entry
    try:
        with extera_host._plugin_context(owner):
            result = handler(args)
    except Exception:
        extera_host.log("[%s] interface handler failed:\n%s" % (owner, traceback.format_exc(limit=4)))
        return [] if args.get("type") == "widget_paint" else {} if args.get("type") == "widget_part" else False
    if args.get("type") == "widget_part":
        return result or {}
    return (result or []) if args.get("type") == "widget_paint" else result is True


def forget(owner):
    views = sys.modules.get("exd_more8")
    if views is not None:
        views.forget(owner)
    with _lock:
        for token in [token for token, entry in _handlers.items() if entry[0] == owner]:
            del _handlers[token]
    native = getattr(sys.modules["_extera"], "ui_command", None)
    if native is not None:
        native(json.dumps({"op": "forget", "owner": owner}))


# Styles

class Styles:
    def list(self, prefix=""):
        return _command("style_list", path=str(prefix))["list"]

    def get(self, path):
        return _command("style_get", path=str(path))["value"]

    def kind(self, path):
        return _command("style_get", path=str(path))["kind"]

    @staticmethod
    def _value(value):
        if isinstance(value, int) and not isinstance(value, bool) and value > 0xFFFFFF:
            return "#%08X" % (value & 0xFFFFFFFF)
        return list(value) if isinstance(value, tuple) else value

    def set(self, path, value=None, **values):
        changes = dict(values)
        if isinstance(path, dict):
            changes.update(path)
        else:
            changes[path] = value
        for key, item in changes.items():
            kind = self.kind(key)
            if kind == "color" and isinstance(item, int):
                item = "#%08X" % (item & 0xFFFFFFFF)
            _command("style_set", path=str(key), value=self._value(item) if kind != "int" else int(item))
        self.apply()

    def by_color(self, color):
        value = color if isinstance(color, str) else "#%06X" % (int(color) & 0xFFFFFF)
        return _command("style_color", value=value)["list"]

    def reset(self, *paths):
        for path in paths:
            _command("style_reset", path=str(path))
        self.apply()

    def apply(self):
        _command("style_apply")


styles = Styles()


def __getattr__(name):
    if name == "md3":
        import exd_md3
        return exd_md3
    raise AttributeError(name)
