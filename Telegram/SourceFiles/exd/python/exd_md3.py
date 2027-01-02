import android_views as _views
import exd_view_ext as _extra

MATCH, WRAP = -1, -2


def _put(parent, view, width=MATCH, height=WRAP, margins=None, weight=0):
    params = _views.LinearLayout.LayoutParams(width, height)
    params.weight = float(weight)
    if margins:
        params.setMargins(*[_views.dp(value) for value in margins])
    parent.addView(view, params)
    return view


# Items

class _Part(_views.View):
    _kind = ""

    def __init__(self, **props):
        _views.View.__init__(self, None)
        self._props["type"] = self._kind
        self._props.update(props)

    def set(self, **props):
        allowed = {key: value for key, value in props.items() if key in self._props}
        unknown = set(props) - set(allowed)
        if unknown:
            raise TypeError("unknown properties: %s" % ", ".join(sorted(unknown)))
        self._props.update(allowed)
        self._apply(dict(allowed, op="md3"))
        return self


class Header(_Part):
    _kind = "md3_header"

    def __init__(self, text):
        _Part.__init__(self, text=str(text))


class Row(_Part):
    _kind = "md3_row"

    def __init__(self, title, subtitle="", icon="", value="", on_click=None, danger=False):
        _Part.__init__(self, title=str(title), subtitle=str(subtitle or ""), icon=str(icon or ""),
                       value=str(value or ""), danger=bool(danger), link=on_click is not None)
        self._click = on_click


class SwitchRow(_Part):
    _kind = "md3_row"

    def __init__(self, title, checked=False, on_change=None, subtitle="", icon=""):
        _Part.__init__(self, title=str(title), subtitle=str(subtitle or ""), icon=str(icon or ""),
                       checked=bool(checked))
        self._checked_listener = None if on_change is None else lambda view, value: on_change(value)

    @property
    def checked(self):
        return bool(self._props["checked"])

    @checked.setter
    def checked(self, value):
        self.set(checked=bool(value))


class Chips(_Part):
    _kind = "md3_chips"

    def __init__(self, items, selected=0, on_change=None, multiple=False):
        chosen = selected if isinstance(selected, (list, tuple, set)) else [] if selected is None else [selected]
        _Part.__init__(self, items=[str(item) for item in items], selected=[int(index) for index in chosen])
        self._multiple = bool(multiple)
        self._on_change = on_change
        self._seek_listener = _Listener(self._picked)

    @property
    def selected(self):
        chosen = list(self._props["selected"])
        return chosen if self._multiple else chosen[0] if chosen else None

    def _picked(self, index):
        chosen = list(self._props["selected"])
        if not self._multiple:
            chosen = [index]
        elif index in chosen:
            chosen.remove(index)
        else:
            chosen = sorted(chosen + [index])
        self.set(selected=chosen)
        if self._on_change is not None:
            self._on_change(self.selected)


class _Listener:
    def __init__(self, change=None, stop=None):
        self._change, self._stop = change, stop

    def onStartTrackingTouch(self, view):
        pass

    def onProgressChanged(self, view, value, from_user):
        if self._change is not None:
            self._change(value)

    def onStopTrackingTouch(self, view):
        if self._stop is not None:
            self._stop(view.getProgress())


# Groups

class Column(_views.LinearLayout):
    def __init__(self, *items):
        _views.LinearLayout.__init__(self, None)
        self.setOrientation(1)
        for item in items:
            self.add(item)

    def add(self, item, margins=None):
        return _put(self, item, margins=margins)


class Card(Column):
    def __init__(self, *items):
        Column.__init__(self)
        self._props["card"] = True
        self.setPadding(_views.dp(24), _views.dp(12), _views.dp(24), _views.dp(12))
        for item in items:
            self.add(item)


class Slider(Card):
    def __init__(self, title, value=0, minimum=0, maximum=100, on_change=None, on_release=None, format=str):
        Card.__init__(self)
        self._format = format
        self._on_change = on_change
        line = _views.LinearLayout(None)
        line.setOrientation(0)
        self._title = _views.TextView(None)
        self._title.setText(str(title))
        self._title.setTextSize(14)
        self._label = _views.TextView(None)
        self._label.setTextSize(14)
        self._label.setTextColor(_views.theme_color("windowActiveTextFg"))
        self._label.setText(str(format(int(value))))
        _put(line, self._title, 0, weight=1)
        _put(line, self._label, WRAP)
        self.add(line)
        self._bar = _views.SeekBar(None)
        self._bar.setMin(minimum)
        self._bar.setMax(maximum)
        self._bar.setProgress(value)
        self._bar.setOnSeekBarChangeListener(_Listener(self._moved, on_release))
        self.add(self._bar, margins=(0, 6, 0, 0))

    @property
    def value(self):
        return self._bar.getProgress()

    @value.setter
    def value(self, value):
        self._bar.setProgress(value)
        self._label.setText(str(self._format(int(value))))

    def _moved(self, value):
        self._label.setText(str(self._format(value)))
        if self._on_change is not None:
            self._on_change(value)


class _Watcher:
    def __init__(self, changed):
        self._changed = changed

    def beforeTextChanged(self, *args):
        pass

    def onTextChanged(self, *args):
        pass

    def afterTextChanged(self, text):
        self._changed(str(text))


class Field(_views.EditText):
    def __init__(self, text="", hint="", on_change=None, lines=6, max_length=0, password=False):
        _views.EditText.__init__(self, None)
        self._props["hint"] = str(hint or "")
        self._props["text"] = str(text or "")
        self.setSingleLine(int(lines) <= 1 or bool(password))
        self.setMaxLines(max(int(lines), 1))
        if password:
            self.setInputType(0x81)
        if max_length:
            _extra._state(self, "max_length", int(max_length))
        if on_change is not None:
            self.addTextChangedListener(_Watcher(on_change))

    @property
    def text(self):
        return str(self.getText())

    @text.setter
    def text(self, value):
        self.setText(str(value))


# Buttons

class Button(_views.Button):
    LOOKS = ("filled", "tonal", "text", "danger")

    def __init__(self, text, on_click=None, look="filled", icon=""):
        if look not in self.LOOKS:
            raise ValueError("look must be one of: %s" % ", ".join(self.LOOKS))
        _views.Button.__init__(self, None, str(text))
        self._props.update(look=look, icon=str(icon or ""))
        self._click = on_click


class Buttons(_views.LinearLayout):
    def __init__(self, *buttons):
        _views.LinearLayout.__init__(self, None)
        self.setOrientation(0)
        for index, button in enumerate(buttons):
            _put(self, button, 0, weight=1,
                 margins=(10 if index == 0 else 4, 10, 10 if index == len(buttons) - 1 else 4, 10))


# Windows

def show(title, *items):
    sheet = _views.BottomSheet(None)
    sheet.setTitle(title)
    sheet.setCustomView(items[0] if len(items) == 1 and isinstance(items[0], Column) else Column(*items))
    sheet.show()
    return sheet
