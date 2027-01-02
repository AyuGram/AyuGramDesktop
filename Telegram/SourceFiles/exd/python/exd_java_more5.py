import os
import threading
import time
import wave

import _compat
import android_views
import exd_java
import tgnet_bridge
from exd_java import JavaObject


# Exceptions

class _JavaThrowable(Exception):
    _java_name = "java.lang.Throwable"

    def __init__(self, message=None, cause=None, *args):
        super().__init__(message)
        self._message = message
        self._cause = cause

    def getMessage(self):
        return None if self._message is None else str(self._message)

    def getLocalizedMessage(self):
        return self.getMessage()

    def getCause(self):
        return self._cause

    def printStackTrace(self, *args):
        import traceback
        traceback.print_exception(type(self), self, self.__traceback__)

    def toString(self):
        name = type(self)._java_name
        return name if self._message is None else "%s: %s" % (name, self._message)


def _exception(name, base):
    short = name.rsplit(".", 1)[-1]
    return type(short, (base,), {"_java_name": name})


Throwable = _JavaThrowable
JavaException = _exception("java.lang.Exception", Throwable)
RuntimeException = _exception("java.lang.RuntimeException", JavaException)
IllegalStateException = _exception("java.lang.IllegalStateException", RuntimeException)
IllegalArgumentException = _exception("java.lang.IllegalArgumentException", RuntimeException)
NullPointerException = _exception("java.lang.NullPointerException", RuntimeException)
IndexOutOfBoundsException = _exception("java.lang.IndexOutOfBoundsException", RuntimeException)
UnsupportedOperationException = _exception("java.lang.UnsupportedOperationException", RuntimeException)
NumberFormatException = _exception("java.lang.NumberFormatException", IllegalArgumentException)
InterruptedException = _exception("java.lang.InterruptedException", JavaException)
SecurityException = _exception("java.lang.SecurityException", RuntimeException)
ClassNotFoundException = _exception("java.lang.ClassNotFoundException", JavaException)
NoSuchMethodException = _exception("java.lang.NoSuchMethodException", JavaException)
NoSuchFieldException = _exception("java.lang.NoSuchFieldException", JavaException)
JSONException = _exception("org.json.JSONException", JavaException)


# Time

class TimeZone(JavaObject):
    _java_name = "java.util.TimeZone"

    def __init__(self, ident=None):
        self._id = ident

    @staticmethod
    def getDefault():
        return TimeZone(time.tzname[0] if time.tzname else "UTC")

    @staticmethod
    def getTimeZone(ident):
        return TimeZone(str(ident))

    def getID(self):
        return self._id or "UTC"

    def getDisplayName(self, *args):
        return self.getID()

    def getRawOffset(self):
        if self._id in (None, "UTC", "GMT"):
            return 0 if self._id else -time.timezone * 1000
        return -time.timezone * 1000

    def getOffset(self, *args):
        if self._id in ("UTC", "GMT"):
            return 0
        when = args[-1] / 1000.0 if args else time.time()
        local = time.localtime(when)
        return int(local.tm_gmtoff * 1000) if hasattr(local, "tm_gmtoff") else self.getRawOffset()

    def inDaylightTime(self, *args):
        return bool(time.localtime().tm_isdst)


# Content

class ContentValues(JavaObject):
    _java_name = "android.content.ContentValues"

    def __init__(self, other=None, *args):
        self._values = dict(getattr(other, "_values", {}) or {})

    def put(self, key, value):
        self._values[str(key)] = value

    def putNull(self, key):
        self._values[str(key)] = None

    def get(self, key):
        return self._values.get(str(key))

    def getAsString(self, key):
        value = self._values.get(str(key))
        return None if value is None else str(value)

    def getAsInteger(self, key):
        value = self._values.get(str(key))
        try:
            return None if value is None else int(value)
        except (TypeError, ValueError):
            return None

    getAsLong = getAsInteger

    def getAsBoolean(self, key):
        value = self._values.get(str(key))
        return None if value is None else bool(value)

    def containsKey(self, key):
        return str(key) in self._values

    def remove(self, key):
        self._values.pop(str(key), None)

    def clear(self):
        self._values.clear()

    def size(self):
        return len(self._values)

    def isEmpty(self):
        return not self._values

    def keySet(self):
        return exd_java.HashSet(list(self._values))

    def valueSet(self):
        return exd_java.HashSet(list(self._values.items()))


class OpenableColumns(JavaObject):
    _java_name = "android.provider.OpenableColumns"
    DISPLAY_NAME = "_display_name"
    SIZE = "_size"


class HandlerThread(exd_java.Thread):
    _java_name = "android.os.HandlerThread"

    def __init__(self, name="HandlerThread", *args):
        super().__init__(None, name)
        self._looper = None

    def run(self):
        return None

    def start(self):
        import exd_android
        self._looper = exd_android.Looper.getMainLooper() if hasattr(exd_android, "Looper") else None
        return None

    def getLooper(self):
        if self._looper is None:
            self.start()
        return self._looper

    def quit(self):
        return True

    def quitSafely(self):
        return True

    def getThreadId(self):
        return id(self)


class EditorInfo(JavaObject):
    _java_name = "android.view.inputmethod.EditorInfo"
    IME_NULL = 0
    IME_ACTION_UNSPECIFIED = 0
    IME_ACTION_NONE = 1
    IME_ACTION_GO = 2
    IME_ACTION_SEARCH = 3
    IME_ACTION_SEND = 4
    IME_ACTION_NEXT = 5
    IME_ACTION_DONE = 6
    IME_ACTION_PREVIOUS = 7
    IME_FLAG_NO_EXTRACT_UI = 0x10000000
    IME_FLAG_NO_FULLSCREEN = 0x2000000
    TYPE_CLASS_TEXT = 1
    TYPE_CLASS_NUMBER = 2
    TYPE_TEXT_FLAG_MULTI_LINE = 0x20000
    TYPE_TEXT_VARIATION_PASSWORD = 0x80


# Text layout

class _Alignment(JavaObject):
    _java_name = "android.text.Layout$Alignment"

    def __init__(self, name):
        self._name = name

    def name(self):
        return self._name

    def toString(self):
        return self._name


_Alignment.ALIGN_NORMAL = _Alignment("ALIGN_NORMAL")
_Alignment.ALIGN_OPPOSITE = _Alignment("ALIGN_OPPOSITE")
_Alignment.ALIGN_CENTER = _Alignment("ALIGN_CENTER")
_Alignment.ALIGN_LEFT = _Alignment("ALIGN_LEFT")
_Alignment.ALIGN_RIGHT = _Alignment("ALIGN_RIGHT")


class Layout(JavaObject):
    _java_name = "android.text.Layout"
    Alignment = _Alignment
    BREAK_STRATEGY_SIMPLE = 0
    BREAK_STRATEGY_HIGH_QUALITY = 1
    BREAK_STRATEGY_BALANCED = 2

    @staticmethod
    def getDesiredWidth(text, paint, *args):
        width = 0.0
        for line in str(text or "").split("\n"):
            width = max(width, float(paint.measureText(line)))
        return width


def _wrap_lines(text, paint, width):
    width = max(1, int(width))
    lines = []
    for paragraph in str(text or "").split("\n"):
        words = paragraph.split(" ")
        current = ""
        for word in words:
            candidate = word if not current else current + " " + word
            if current and paint.measureText(candidate) > width:
                lines.append(current)
                current = word
            else:
                current = candidate
        lines.append(current)
    return lines


class StaticLayout(Layout):
    _java_name = "android.text.StaticLayout"

    class Builder(JavaObject):
        _java_name = "android.text.StaticLayout$Builder"

        def __init__(self, text, start, end, paint, width):
            self._text = str(text or "")[int(start or 0):int(end) if end is not None else None]
            self._paint = paint
            self._width = width
            self._align = _Alignment.ALIGN_NORMAL
            self._mult = 1.0
            self._add = 0.0
            self._max = 0

        @staticmethod
        def obtain(text, start, end, paint, width):
            return StaticLayout.Builder(text, start, end, paint, width)

        def setAlignment(self, align):
            self._align = align
            return self

        def setLineSpacing(self, add, mult):
            self._add = float(add)
            self._mult = float(mult)
            return self

        def setMaxLines(self, lines):
            self._max = int(lines)
            return self

        def __getattr__(self, name):
            import _compat
            return _compat.bean(self, "android.text.StaticLayout$Builder", name)

        def build(self):
            layout = StaticLayout(self._text, self._paint, self._width, self._align, self._mult, self._add)
            if self._max and len(layout._lines) > self._max:
                layout._lines = layout._lines[:self._max]
            return layout

    def __init__(self, text, paint=None, width=0, align=None, spacingmult=1.0, spacingadd=0.0, *args):
        if isinstance(paint, int) and len(args) >= 2:
            text = str(text or "")[paint:width]
            paint, width = args[0], args[1]
        self._text = str(text or "")
        self._paint = paint if paint is not None else android_views.Paint()
        self._width = int(width or 0)
        self._align = align or _Alignment.ALIGN_NORMAL
        self._mult = float(spacingmult or 1.0)
        self._add = float(spacingadd or 0.0)
        self._lines = _wrap_lines(self._text, self._paint, self._width)

    def _line_height(self):
        return float(getattr(self._paint, "text_size", 14.0)) * 1.2 * self._mult + self._add

    def getText(self):
        return self._text

    def getWidth(self):
        return self._width

    def getHeight(self):
        return int(round(self._line_height() * len(self._lines)))

    def getLineCount(self):
        return len(self._lines)

    def getLineWidth(self, line):
        return float(self._paint.measureText(self._lines[int(line)]))

    def getLineMax(self, line):
        return self.getLineWidth(line)

    def getLineLeft(self, line):
        width = self.getLineWidth(line)
        if self._align is _Alignment.ALIGN_CENTER:
            return (self._width - width) / 2.0
        if self._align in (_Alignment.ALIGN_OPPOSITE, _Alignment.ALIGN_RIGHT):
            return float(self._width - width)
        return 0.0

    def getLineRight(self, line):
        return self.getLineLeft(line) + self.getLineWidth(line)

    def getLineTop(self, line):
        return int(round(self._line_height() * int(line)))

    def getLineBottom(self, line):
        return self.getLineTop(int(line) + 1)

    def getLineBaseline(self, line):
        return int(self.getLineTop(line) + float(getattr(self._paint, "text_size", 14.0)))

    def getLineStart(self, line):
        return sum(len(l) + 1 for l in self._lines[:int(line)])

    def getLineEnd(self, line):
        return self.getLineStart(line) + len(self._lines[int(line)])

    def getLineForOffset(self, offset):
        total = 0
        for index, line in enumerate(self._lines):
            total += len(line) + 1
            if offset < total:
                return index
        return max(0, len(self._lines) - 1)

    def getPaint(self):
        return self._paint

    def getAlignment(self):
        return self._align

    def draw(self, canvas, *args):
        for index, line in enumerate(self._lines):
            canvas.drawText(line, self.getLineLeft(index), self.getLineBaseline(index), self._paint)


class PasswordTransformationMethod(JavaObject):
    _java_name = "android.text.method.PasswordTransformationMethod"
    _instance = None

    @staticmethod
    def getInstance():
        if PasswordTransformationMethod._instance is None:
            PasswordTransformationMethod._instance = PasswordTransformationMethod()
        return PasswordTransformationMethod._instance


class CharacterStyle(JavaObject):
    _java_name = "android.text.style.CharacterStyle"

    def updateDrawState(self, paint):
        return None

    def getUnderlying(self):
        return self


# Transitions

class _Transition(JavaObject):
    def __init__(self, *args):
        self._listeners = []

    def setDuration(self, *args):
        return self

    def setInterpolator(self, *args):
        return self

    def setStartDelay(self, *args):
        return self

    def addTarget(self, *args):
        return self

    def excludeTarget(self, *args):
        return self

    def addListener(self, listener):
        self._listeners.append(listener)
        return self

    def removeListener(self, listener):
        if listener in self._listeners:
            self._listeners.remove(listener)
        return self

    def setOrdering(self, *args):
        return self

    def addTransition(self, *args):
        return self

    def _finish(self):
        for listener in list(self._listeners):
            for name in ("onTransitionStart", "onTransitionEnd"):
                callback = getattr(listener, name, None)
                if callable(callback):
                    try:
                        callback(self)
                    except Exception:
                        pass


class AutoTransition(_Transition):
    _java_name = "android.transition.AutoTransition"


class ChangeBounds(_Transition):
    _java_name = "android.transition.ChangeBounds"


class Fade(_Transition):
    _java_name = "android.transition.Fade"
    IN = 1
    OUT = 2


class TransitionSet(_Transition):
    _java_name = "android.transition.TransitionSet"
    ORDERING_TOGETHER = 0
    ORDERING_SEQUENTIAL = 1


class TransitionManager(JavaObject):
    _java_name = "android.transition.TransitionManager"

    @staticmethod
    def beginDelayedTransition(root, transition=None, *args):
        if transition is not None and hasattr(transition, "_finish"):
            transition._finish()
        return None

    @staticmethod
    def endTransitions(*args):
        return None

    @staticmethod
    def go(*args):
        return None


class LayoutTransition(JavaObject):
    _java_name = "android.animation.LayoutTransition"
    APPEARING = 2
    DISAPPEARING = 3
    CHANGE_APPEARING = 0
    CHANGE_DISAPPEARING = 1
    CHANGING = 4

    def __getattr__(self, name):
        import _compat
        return _compat.bean(self, "android.animation.LayoutTransition", name)


# Frames

class _FrameCallback(JavaObject):
    _java_name = "android.view.Choreographer$FrameCallback"

    def doFrame(self, frame_time_nanos):
        return None


class Choreographer(JavaObject):
    _java_name = "android.view.Choreographer"
    FrameCallback = _FrameCallback
    _instance = None

    def __init__(self):
        self._cancelled = set()

    @staticmethod
    def getInstance():
        if Choreographer._instance is None:
            Choreographer._instance = Choreographer()
        return Choreographer._instance

    def _post(self, callback, delay_ms):
        import _extera
        key = id(callback)
        self._cancelled.discard(key)

        def fire():
            if key in self._cancelled:
                return
            target = getattr(callback, "doFrame", callback)
            try:
                target(time.monotonic_ns())
            except Exception:
                import traceback
                traceback.print_exc()
        try:
            _extera.run_on_main(fire, max(16, int(delay_ms)))
        except Exception:
            threading.Timer(max(16, int(delay_ms)) / 1000.0, fire).start()

    def postFrameCallback(self, callback):
        self._post(callback, 16)

    def postFrameCallbackDelayed(self, callback, delay):
        self._post(callback, int(delay) + 16)

    def removeFrameCallback(self, callback):
        self._cancelled.add(id(callback))

    def getFrameTimeNanos(self):
        return time.monotonic_ns()


class StrictMode(JavaObject):
    _java_name = "android.os.StrictMode"

    class ThreadPolicy(JavaObject):
        _java_name = "android.os.StrictMode$ThreadPolicy"
        LAX = None

        class Builder(JavaObject):
            def __getattr__(self, name):
                if name == "build":
                    return lambda: StrictMode.ThreadPolicy()
                return lambda *a, **k: self

    class VmPolicy(JavaObject):
        _java_name = "android.os.StrictMode$VmPolicy"
        LAX = None

        class Builder(JavaObject):
            def __getattr__(self, name):
                if name == "build":
                    return lambda: StrictMode.VmPolicy()
                return lambda *a, **k: self

    @staticmethod
    def setThreadPolicy(*args):
        return None

    @staticmethod
    def setVmPolicy(*args):
        return None

    @staticmethod
    def getThreadPolicy():
        return StrictMode.ThreadPolicy()

    @staticmethod
    def allowThreadDiskReads():
        return StrictMode.ThreadPolicy()

    @staticmethod
    def allowThreadDiskWrites():
        return StrictMode.ThreadPolicy()


# Drawables

class InsetDrawable(android_views.Drawable):
    _java_name = "android.graphics.drawable.InsetDrawable"

    def __init__(self, drawable=None, *insets):
        self._inner = drawable
        self._insets = insets

    def getDrawable(self):
        return self._inner

    def _data(self):
        inner = getattr(self._inner, "_data", None)
        return inner() if callable(inner) else {"kind": "flat", "color": 0}

    def __getattr__(self, name):
        import _compat
        return _compat.bean(self, "android.graphics.drawable.InsetDrawable", name)


class PathShape(JavaObject):
    _java_name = "android.graphics.drawable.shapes.PathShape"

    def __init__(self, path=None, width=0, height=0):
        self.path = path
        self.width = width
        self.height = height


class ShapeDrawable(android_views.Drawable):
    _java_name = "android.graphics.drawable.ShapeDrawable"

    def __init__(self, shape=None):
        self._shape = shape
        self._paint = android_views.Paint()

    def getPaint(self):
        return self._paint

    def getShape(self):
        return self._shape

    def setShape(self, shape):
        self._shape = shape

    def _data(self):
        return {"kind": "flat", "color": int(getattr(self._paint, "color", 0) or 0)}

    def __getattr__(self, name):
        import _compat
        return _compat.bean(self, "android.graphics.drawable.ShapeDrawable", name)


class ClipDrawable(InsetDrawable):
    _java_name = "android.graphics.drawable.ClipDrawable"
    HORIZONTAL = 1
    VERTICAL = 2

    def __init__(self, drawable=None, gravity=0, orientation=1):
        super().__init__(drawable)
        self._level = 0

    def setLevel(self, level):
        self._level = int(level)
        return True

    def getLevel(self):
        return self._level


# System

class KeyguardManager(JavaObject):
    _java_name = "android.app.KeyguardManager"

    def isKeyguardLocked(self):
        return False

    def isDeviceLocked(self):
        return False

    def isKeyguardSecure(self):
        return False

    def isDeviceSecure(self):
        return False


class AudioFormat(JavaObject):
    _java_name = "android.media.AudioFormat"
    ENCODING_PCM_16BIT = 2
    ENCODING_PCM_8BIT = 3
    ENCODING_PCM_FLOAT = 4
    CHANNEL_OUT_MONO = 4
    CHANNEL_OUT_STEREO = 12
    CHANNEL_IN_MONO = 16
    CHANNEL_IN_STEREO = 12


# Telegram

class _BrowserProgress(JavaObject):
    _java_name = "org.telegram.messenger.browser.Browser$Progress"

    def __init__(self, on_init=None, on_end=None, *args):
        self._on_init = on_init
        self._on_end = on_end
        self._cancel = None
        self._cancelled = False

    def init(self):
        if callable(self._on_init):
            self._on_init()
        else:
            run = getattr(self._on_init, "run", None)
            if callable(run):
                run()

    def end(self, *args):
        if callable(self._on_end):
            self._on_end()
        else:
            run = getattr(self._on_end, "run", None)
            if callable(run):
                run()

    def onCancel(self, runnable):
        self._cancel = runnable

    def cancel(self):
        self._cancelled = True
        target = getattr(self._cancel, "run", self._cancel)
        if callable(target):
            target()

    def isCancelled(self):
        return self._cancelled


class AnimatedEmojiDrawable(android_views.Drawable):
    _java_name = "org.telegram.ui.Components.AnimatedEmojiDrawable"
    CACHE_TYPE_MESSAGES = 0
    CACHE_TYPE_MESSAGES_LARGE = 1
    CACHE_TYPE_KEYBOARD = 2
    CACHE_TYPE_ALERT_PREVIEW = 3
    CACHE_TYPE_EMOJI_STATUS = 7
    CACHE_TYPE_FORUM_TOPIC = 8
    CACHE_TYPE_TAB_STRIP = 13

    def __init__(self, cache_type=0, account=0, document=None, *args):
        self.cacheType = cache_type
        self.currentAccount = account
        ident = getattr(document, "id", document)
        try:
            self.documentId = int(ident or 0)
        except (TypeError, ValueError):
            self.documentId = 0
        self.document = document if hasattr(document, "id") else None

    @staticmethod
    def make(account, cache_type, document_or_id, *args):
        return AnimatedEmojiDrawable(cache_type, account, document_or_id)

    def getDocumentId(self):
        return self.documentId

    def getDocument(self):
        return self.document

    def _data(self):
        return {"kind": "flat", "color": 0}

    def __getattr__(self, name):
        import _compat
        return _compat.bean(self, "org.telegram.ui.Components.AnimatedEmojiDrawable", name)


def _row(context, vertical=False):
    layout = android_views.LinearLayout(context)
    layout.setOrientation(android_views.LinearLayout.VERTICAL if vertical else android_views.LinearLayout.HORIZONTAL)
    return layout


class _Cell(android_views.LinearLayout):
    def __init__(self, context=None, *args):
        super().__init__(context)
        self.setOrientation(android_views.LinearLayout.HORIZONTAL)
        self.textView = android_views.TextView(context)
        self.addView(self.textView)
        self._divider = False

    def setText(self, text, divider=False, *args):
        self.textView.setText(text)
        self._divider = bool(divider)

    def getTextView(self):
        return self.textView

    def setTextColor(self, color):
        self.textView.setTextColor(color)

    def setDivider(self, divider):
        self._divider = bool(divider)

    def needDivider(self):
        return self._divider

    def setEnabled(self, enabled, *args):
        try:
            super().setEnabled(enabled)
        except Exception:
            pass


class TextCell(_Cell):
    _java_name = "org.telegram.ui.Cells.TextCell"

    def __init__(self, context=None, *args):
        super().__init__(context)
        self.valueTextView = android_views.TextView(context)
        self.addView(self.valueTextView)
        self.imageView = android_views.ImageView(context)

    def setTextAndIcon(self, text, icon=None, divider=False, *args):
        self.setText(text, divider)
        try:
            self.imageView.setImageResource(icon)
        except Exception:
            pass

    def setTextAndValue(self, text, value, divider=False, *args):
        self.setText(text, divider)
        self.valueTextView.setText(value if value is not None else "")

    def setTextAndValueAndIcon(self, text, value, icon=None, divider=False, *args):
        self.setTextAndValue(text, value, divider)

    def setValue(self, value, *args):
        self.valueTextView.setText(value if value is not None else "")

    def getValueTextView(self):
        return self.valueTextView

    def getImageView(self):
        return self.imageView

    def setColors(self, *args):
        return None


class TextSettingsCell(TextCell):
    _java_name = "org.telegram.ui.Cells.TextSettingsCell"


class TextDetailSettingsCell(_Cell):
    _java_name = "org.telegram.ui.Cells.TextDetailSettingsCell"

    def __init__(self, context=None, *args):
        super().__init__(context)
        self.setOrientation(android_views.LinearLayout.VERTICAL)
        self.valueTextView = android_views.TextView(context)
        self.addView(self.valueTextView)

    def setTextAndValue(self, text, value, divider=False, *args):
        self.setText(text, divider)
        self.valueTextView.setText(value if value is not None else "")

    def setMultilineDetail(self, *args):
        return None

    def getValueTextView(self):
        return self.valueTextView


class TextCheckCell(_Cell):
    _java_name = "org.telegram.ui.Cells.TextCheckCell"

    def __init__(self, context=None, *args):
        super().__init__(context)
        self.checkBox = android_views.Switch(context)
        self.addView(self.checkBox)
        self.valueTextView = android_views.TextView(context)

    def setTextAndCheck(self, text, checked, divider=False, *args):
        self.setText(text, divider)
        self.checkBox.setChecked(bool(checked))

    def setTextAndValueAndCheck(self, text, value, checked, multiline=False, divider=False, *args):
        self.setTextAndCheck(text, checked, divider)
        self.valueTextView.setText(value if value is not None else "")

    def setChecked(self, checked, *args):
        self.checkBox.setChecked(bool(checked))

    def isChecked(self):
        return self.checkBox.isChecked()

    def getCheckBox(self):
        return self.checkBox

    def setColors(self, *args):
        return None

    def setTypeface(self, *args):
        return None


class EditTextCell(android_views.LinearLayout):
    _java_name = "org.telegram.ui.Cells.EditTextCell"

    def __init__(self, context=None, hint="", multiline=False, *args):
        super().__init__(context)
        self.editText = android_views.EditText(context)
        self.editText.setHint(hint or "")
        self.addView(self.editText)

    def setText(self, text, *args):
        self.editText.setText(text if text is not None else "")

    def getText(self):
        return self.editText.getText()

    def getEditText(self):
        return self.editText

    def setShowLimitWhenFocused(self, *args):
        return None

    def setShowLimitOnFocus(self, *args):
        return None


class UserCell(_Cell):
    _java_name = "org.telegram.ui.Cells.UserCell"

    def __init__(self, context=None, *args):
        super().__init__(context)
        self.statusTextView = android_views.TextView(context)
        self.addView(self.statusTextView)
        self.currentObject = None

    def setData(self, obj, name=None, status=None, resId=0, *args):
        self.currentObject = obj
        if name is None and obj is not None:
            first = getattr(obj, "first_name", None) or getattr(obj, "title", None) or ""
            last = getattr(obj, "last_name", None) or ""
            name = (first + " " + last).strip()
        self.setText(name or "")
        self.statusTextView.setText(status if status is not None else "")

    def getCurrentObject(self):
        return self.currentObject

    def update(self, *args):
        return None


class RadialProgressView(android_views.ProgressBar):
    _java_name = "org.telegram.ui.Components.RadialProgressView"

    def setProgressColor(self, *args):
        return None

    def setSize(self, *args):
        return None

    def setStrokeWidth(self, *args):
        return None


class AltSeekbar(android_views.SeekBar):
    _java_name = "com.exteragram.messenger.preferences.components.AltSeekbar"

    def __init__(self, context=None, callback=None, start=0, end=100, title="", left="", right="", *args):
        super().__init__(context)
        self.setMin(int(start or 0))
        self.setMax(int(end or 100))
        self._callback = callback

    def setValue(self, value, *args):
        self.setProgress(int(value))

    def getValue(self):
        return self.getProgress()


class NumberPicker(android_views.SeekBar):
    _java_name = "org.telegram.ui.Components.NumberPicker"

    def __init__(self, context=None, *args):
        super().__init__(context)
        self._formatter = None
        self._value_listener = None

    def setMinValue(self, value):
        self.setMin(int(value))

    def setMaxValue(self, value):
        self.setMax(int(value))

    def getMinValue(self):
        return self.getMin()

    def getMaxValue(self):
        return self.getMax()

    def setValue(self, value):
        self.setProgress(int(value))

    def getValue(self):
        return self.getProgress()

    def setFormatter(self, formatter):
        self._formatter = formatter

    def setOnValueChangedListener(self, listener):
        self._value_listener = listener

        class _Bridge:
            def onProgressChanged(bridge, bar, progress, from_user):
                callback = getattr(listener, "onValueChange", listener)
                if callable(callback):
                    callback(self, progress, progress)
        try:
            self.setOnSeekBarChangeListener(_Bridge())
        except Exception:
            pass

    def setWrapSelectorWheel(self, *args):
        return None

    def setTextColor(self, *args):
        return None


class ContactsController(JavaObject):
    @staticmethod
    def formatName(first=None, last=None, max_length=0, *args):
        if not isinstance(first, str) and first is not None and not isinstance(last, str):
            user = first
            first = getattr(user, "first_name", None) or (user.get("first_name") if isinstance(user, dict) else None)
            last = getattr(user, "last_name", None) or (user.get("last_name") if isinstance(user, dict) else None)
        text = " ".join(part.strip() for part in (str(first or ""), str(last or "")) if part and part.strip())
        if max_length and len(text) > int(max_length):
            text = text[:int(max_length)]
        return text

    _java_name = "org.telegram.messenger.ContactsController"
    _store = {}

    def __init__(self, account=0):
        self.currentAccount = int(account or 0)

    @classmethod
    def getInstance(cls, account=0):
        account = int(account or 0)
        if account not in cls._store:
            cls._store[account] = cls(account)
        return cls._store[account]

    def _users(self):
        result = []
        for dialog in tgnet_bridge._dialogs() if hasattr(tgnet_bridge, "_dialogs") else []:
            ident = int(dialog.get("id", 0) or 0)
            if ident > 0:
                info = tgnet_bridge.peer_info(ident)
                if info.get("contact"):
                    result.append(tgnet_bridge.get_user(ident))
        return [u for u in result if u is not None]

    @property
    def contacts(self):
        from org.telegram.tgnet import TLRPC
        return exd_java.ArrayList([TLRPC.TL_contact(user_id=int(u.id), mutual=False) for u in self._users()])

    @property
    def contactsDict(self):
        from org.telegram.tgnet import TLRPC
        return exd_java.HashMap({int(u.id): TLRPC.TL_contact(user_id=int(u.id)) for u in self._users()})

    def isContact(self, user_id):
        return bool(tgnet_bridge.peer_info(int(user_id or 0)).get("contact"))

    def isLoadingContacts(self):
        return False

    def checkContacts(self, *args):
        return None

    def loadContacts(self, *args):
        return None


class TranslateController(JavaObject):
    _java_name = "org.telegram.messenger.TranslateController"
    _store = {}

    def __init__(self, account=0):
        self.currentAccount = int(account or 0)
        self._translating = set()

    @classmethod
    def getInstance(cls, account=0):
        account = int(account or 0)
        if account not in cls._store:
            cls._store[account] = cls(account)
        return cls._store[account]

    def isFeatureAvailable(self, *args):
        return True

    def isTranslatingDialog(self, dialog_id):
        return int(dialog_id or 0) in self._translating

    def toggleTranslatingDialog(self, dialog_id, value=None):
        dialog_id = int(dialog_id or 0)
        enabled = (dialog_id not in self._translating) if value is None else bool(value)
        if enabled:
            self._translating.add(dialog_id)
        else:
            self._translating.discard(dialog_id)
        return enabled

    def getDialogTranslateTo(self, *args):
        import exd_java as java
        return java.LocaleController.getInstance().getCurrentLocaleInfo().pluralLangCode if hasattr(
            java.LocaleController, "getCurrentLocaleInfo") else "en"

    def isDialogTranslatable(self, *args):
        return True

    def isTranslatable(self, *args):
        return True


# Dialogs

def _listener_call(listener, *args):
    for name in ("onDismiss", "onShow", "onCancel", "onClick", "run"):
        target = getattr(listener, name, None)
        if callable(target):
            return target(*args)
    if callable(listener):
        return listener(*args)
    return None


class Dialog(JavaObject):
    _java_name = "android.app.Dialog"

    def __init__(self, context=None, *args):
        self._context = context
        self._view = None
        self._title = ""
        self._handle = None
        self._dismiss = None
        self._show = None
        self._cancelable = True
        self._cancel = None
        self._window = None
        self._no_title = False
        self._outside = True
        self._key_listener = None

    def requestWindowFeature(self, feature):
        if int(feature) != self.getWindow().FEATURE_NO_TITLE:
            return False
        self._no_title = True
        return True

    def setOnKeyListener(self, listener):
        self._key_listener = listener

    def dispatchKeyEvent(self, event):
        code = event.getKeyCode()
        if android_views.call_listener(self._key_listener, "onKey", self, code, event):
            return True
        if code == 4 and self._cancelable and event.getAction() == 1:
            self.cancel()
            return True
        return False

    def setContentView(self, view, *args):
        self._view = view
        root = self.getWindow().getDecorView()
        root.removeAllViews()
        if view is not None:
            root.addView(view, *args)

    def setTitle(self, title):
        self._title = str(title or "")

    def setCancelable(self, value):
        self._cancelable = bool(value)

    def setCanceledOnTouchOutside(self, value):
        self._outside = bool(value)
        if self._outside:
            self._cancelable = True

    def setOnDismissListener(self, listener):
        self._dismiss = listener

    def setOnCancelListener(self, listener):
        self._cancel = listener

    def setOnShowListener(self, listener):
        self._show = listener

    def getContext(self):
        return self._context

    def getWindow(self):
        if self._window is None:
            import exd_context
            self._window = exd_context.Window()
        return self._window

    def findViewById(self, view_id):
        return self.getWindow().getDecorView().findViewById(view_id)

    def show(self):
        if self._view is None or self._handle is not None:
            return None
        root = self.getWindow().getDecorView()
        if self._view.getParent() is not root:
            self.setContentView(self._view)
        handle = android_views._show_sheet(root, "alert", "" if self._no_title else self._title)
        if handle is not None:
            self._handle = handle
            if isinstance(handle, android_views._SheetHandle):
                handle.setOnDismissListener(lambda *_: self._closed(handle), self)
            android_views.call_listener(self._show, "onShow", self)
        return None

    def isShowing(self):
        return self._handle is not None

    def _closed(self, handle):
        if self._handle is handle:
            self._handle = None
            android_views.call_listener(self._dismiss, "onDismiss", self)

    def dismiss(self):
        handle = self._handle
        if handle is not None:
            self._closed(handle)
            handle.dismiss()

    def cancel(self):
        if self._handle is not None:
            android_views.call_listener(self._cancel, "onCancel", self)
            self.dismiss()

    hide = dismiss


class AndroidAlertDialog(Dialog):
    _java_name = "android.app.AlertDialog"
    Builder = android_views.AlertDialog.Builder
    BUTTON_POSITIVE = -1
    BUTTON_NEGATIVE = -2
    BUTTON_NEUTRAL = -3


class _AndroidAlertBuilder(android_views.AlertDialog.Builder):
    _java_name = "android.app.AlertDialog$Builder"


AndroidAlertDialog.Builder = _AndroidAlertBuilder


class ProgressDialog(Dialog):
    _java_name = "android.app.ProgressDialog"
    STYLE_SPINNER = 0
    STYLE_HORIZONTAL = 1

    def __init__(self, context=None, *args):
        super().__init__(context)
        self._message = ""
        self._progress = 0
        self._max = 100
        self._indeterminate = True
        self._bar = None
        self._label = None

    def setMessage(self, message):
        self._message = str(message or "")
        if self._label is not None:
            self._label.setText(self._message)

    def setProgress(self, value):
        self._progress = max(0, min(self._max, int(value)))
        if self._bar is not None:
            self._bar.setProgress(self._progress)

    def getProgress(self):
        return self._progress

    def incrementProgressBy(self, step):
        self.setProgress(self._progress + int(step))

    def setIndeterminate(self, value):
        self._indeterminate = bool(value)
        if self._bar is not None:
            self._bar.setIndeterminate(self._indeterminate)

    def isIndeterminate(self):
        return self._indeterminate

    def setProgressStyle(self, style):
        self.setIndeterminate(style == self.STYLE_SPINNER)

    def setMax(self, maximum):
        self._max = max(0, int(maximum))
        if self._bar is not None:
            self._bar.setMax(self._max)
        self.setProgress(self._progress)

    def getMax(self):
        return self._max

    def show(self):
        if self._view is None:
            layout = android_views.LinearLayout(self._context)
            layout.setOrientation(android_views.LinearLayout.VERTICAL)
            self._label = android_views.TextView(self._context)
            self._label.setText(self._message or self._title)
            layout.addView(self._label)
            self._bar = android_views.ProgressBar(self._context)
            self.setMax(self._max)
            self.setIndeterminate(self._indeterminate)
            layout.addView(self._bar)
            self.setContentView(layout)
        return super().show()

    @staticmethod
    def show_(context, title, message, *args):
        dialog = ProgressDialog(context)
        dialog.setTitle(title)
        dialog.setMessage(message)
        dialog.show()
        return dialog


class AlertsCreator(JavaObject):
    _java_name = "org.telegram.ui.Components.AlertsCreator"

    @staticmethod
    def createSimpleAlert(context, title, text=None, *args):
        builder = android_views.AlertDialog.Builder(context)
        builder.setTitle(title or "")
        if text is not None:
            builder.setMessage(text)
        builder.setPositiveButton("OK", None)
        return builder

    @staticmethod
    def showSimpleAlert(fragment, title, text=None, *args):
        if text is None:
            title, text = "", title
        return AlertsCreator.createSimpleAlert(None, title, text).show()

    @staticmethod
    def showSimpleToast(fragment, text, *args):
        import exd_android
        toast = getattr(exd_android, "Toast", None)
        if toast is not None:
            toast.makeText(None, text, 0).show()
        return None

    @staticmethod
    def processError(*args):
        return None


# Drawables

class AvatarDrawable(android_views.Drawable):
    _java_name = "org.telegram.ui.Components.AvatarDrawable"
    AVATAR_TYPE_NORMAL = 0
    AVATAR_TYPE_SAVED = 1
    AVATAR_TYPE_ARCHIVED = 2
    AVATAR_TYPE_SHARES = 3
    AVATAR_TYPE_REPLIES = 12
    _COLORS = (0xffe56555, 0xfff28c48, 0xff8e85ee, 0xff76c84d, 0xff5fbed5, 0xff549cdd, 0xfff2749a)

    def __init__(self, obj=None, *args):
        self._id = 0
        self._name = ""
        self._type = 0
        self._color = None
        if obj is not None and not isinstance(obj, (int, float)):
            self.setInfo(obj)

    def setInfo(self, *args):
        obj = args[-1] if args else None
        if isinstance(obj, (int, float)) and len(args) >= 2:
            obj = args[1]
        ident = getattr(obj, "id", 0) if obj is not None else 0
        try:
            self._id = int(ident or 0)
        except (TypeError, ValueError):
            self._id = 0
        first = getattr(obj, "first_name", None) or getattr(obj, "title", None) or ""
        last = getattr(obj, "last_name", None) or ""
        self._name = (str(first) + " " + str(last)).strip()

    def setAvatarType(self, value):
        self._type = int(value or 0)

    def getAvatarType(self):
        return self._type

    def setColor(self, color, *args):
        self._color = int(color)

    def getColor(self):
        if self._color is not None:
            return self._color
        return self._COLORS[abs(self._id) % len(self._COLORS)] - (1 << 32)

    def getInitials(self):
        parts = [p for p in self._name.split(" ") if p]
        return "".join(p[0] for p in parts[:2]).upper()

    def _data(self):
        return {"kind": "flat", "color": self.getColor()}

    def __getattr__(self, name):
        import _compat
        return _compat.bean(self, "org.telegram.ui.Components.AvatarDrawable", name)


class RippleDrawable(android_views.Drawable):
    _java_name = "android.graphics.drawable.RippleDrawable"

    def __init__(self, color=None, content=None, mask=None, *args):
        self._content = content
        self._mask = mask

    def _data(self):
        inner = getattr(self._content, "_data", None)
        return inner() if callable(inner) else {"kind": "flat", "color": 0}

    def __getattr__(self, name):
        import _compat
        return _compat.bean(self, "android.graphics.drawable.RippleDrawable", name)


# Views

class SimpleTextView(android_views.TextView):
    _java_name = "org.telegram.ui.ActionBar.SimpleTextView"

    def setText(self, text, *args):
        return super().setText(text)

    def setTextColor(self, color, *args):
        return super().setTextColor(color)

    def setRightDrawable(self, *args):
        return None

    def setLeftDrawable(self, *args):
        return None

    def getTextWidth(self):
        paint = android_views.Paint()
        return int(paint.measureText(str(self.getText() or "")))

    def setBuildFullLayout(self, *args):
        return None


class AnimatedTextView(SimpleTextView):
    _java_name = "org.telegram.ui.Components.AnimatedTextView"

    def setAnimationProperties(self, *args):
        return None

    def cancelAnimation(self):
        return None


class EditTextCaption(android_views.EditText):
    _java_name = "org.telegram.ui.Components.EditTextCaption"

    def setHintColor(self, *args):
        return None

    def setCursorColor(self, *args):
        return None


class CheckBox2(android_views.CheckBox):
    _java_name = "org.telegram.ui.Components.CheckBox2"

    def setChecked(self, checked, *args):
        return super().setChecked(bool(checked))

    def setColor(self, *args):
        return None

    def setDrawBackgroundAsArc(self, *args):
        return None


class CheckBoxCell(_Cell):
    _java_name = "org.telegram.ui.Cells.CheckBoxCell"

    def __init__(self, context=None, *args):
        super().__init__(context)
        self.checkBox = android_views.CheckBox(context)
        self.addView(self.checkBox)
        self.valueTextView = android_views.TextView(context)

    def setText(self, text, value=None, checked=False, divider=False, *args):
        super().setText(text, divider)
        self.valueTextView.setText(value or "")
        self.checkBox.setChecked(bool(checked))

    def setChecked(self, checked, *args):
        self.checkBox.setChecked(bool(checked))

    def isChecked(self):
        return self.checkBox.isChecked()

    def getCheckBox(self):
        return self.checkBox


class RadioColorCell(_Cell):
    _java_name = "org.telegram.ui.Cells.RadioColorCell"

    def __init__(self, context=None, *args):
        super().__init__(context)
        self.radio = android_views.CheckBox(context)
        self.addView(self.radio)

    def setTextAndValue(self, text, checked=False, *args):
        self.setText(text)
        self.radio.setChecked(bool(checked))

    def setChecked(self, checked, *args):
        self.radio.setChecked(bool(checked))

    def setCheckColor(self, *args):
        return None


class HeaderCell(_Cell):
    _java_name = "org.telegram.ui.Cells.HeaderCell"

    def setTextSize(self, *args):
        return None

    def setHeight(self, *args):
        return None


class StickerImageView(android_views.ImageView):
    _java_name = "org.telegram.ui.Components.StickerImageView"

    def setStickerNum(self, *args):
        return None

    def setStickerPackName(self, *args):
        return None


class RLottieImageView(android_views.ImageView):
    _java_name = "org.telegram.ui.Components.RLottieImageView"

    def setAnimation(self, *args):
        return None

    def playAnimation(self):
        return None

    def stopAnimation(self):
        return None

    def setAutoRepeat(self, *args):
        return None

    def getAnimatedDrawable(self):
        return None


class ButtonWithCounterView(android_views.Button):
    _java_name = "org.telegram.ui.Stories.recorder.ButtonWithCounterView"

    def __init__(self, context=None, *args):
        super().__init__(context)
        self._count = 0
        self._loading = False

    def setText(self, text, *args):
        return super().setText(text)

    def setCount(self, count, *args):
        self._count = int(count or 0)

    def setLoading(self, loading, *args):
        self._loading = bool(loading)

    def isLoading(self):
        return self._loading

    def setSubText(self, *args):
        return None

    def setRound(self, *args):
        return None


class ChatMessageCell(android_views.View):
    _java_name = "org.telegram.ui.Cells.ChatMessageCell"

    def __init__(self, context=None, *args):
        super().__init__(context)
        self.messageObject = None
        self.currentMessageObject = None

    def setMessageObject(self, message, *args):
        self.messageObject = message
        self.currentMessageObject = message

        self.measureTime(message)

    def measureTime(self, message):
        from base_plugin import _partial
        from exd_java import LocaleController
        method = "ChatMessageCell.measureTime"
        owner = getattr(message, "messageOwner", None)
        self.viewsText = ""
        self.viewsCount = 0
        self.viewsLayout = None
        if owner is None:
            return
        views = _partial(method, "read", "Message.views", self, owner, (),
                         lambda: getattr(owner, "views", 0))
        self.viewsCount = int(views or 0)
        if self.viewsCount or int(getattr(owner, "flags", 0) or 0) & 1024:
            self.viewsText = _partial(method, "call", "LocaleController.formatShortNumber",
                                      self, None, (max(1, self.viewsCount), None),
                                      LocaleController.formatShortNumber)
            self.viewsLayout = self.viewsText

    def getMessageObject(self):
        return self.messageObject

    def getPrimaryMessageObject(self):
        return self.messageObject

    def getCurrentUser(self):
        owner = getattr(self.messageObject, "messageOwner", None)
        peer = getattr(owner, "from_id", None)
        user_id = getattr(peer, "user_id", 0) if peer is not None else 0
        return tgnet_bridge.get_user(user_id) if user_id else None

    def getCurrentChat(self):
        owner = getattr(self.messageObject, "messageOwner", None)
        peer = getattr(owner, "peer_id", None)
        chat_id = getattr(peer, "channel_id", 0) or getattr(peer, "chat_id", 0) if peer is not None else 0
        return tgnet_bridge.get_chat(chat_id) if chat_id else None

    def isDrawingSelectionBackground(self):
        return False

    def getDelegate(self):
        import exd_hook_sites
        return exd_hook_sites.instance("ChatMessageCellDelegate")


# Popups

class _PopupParams:
    def __init__(self, x, y, width, height, gravity):
        self.x = x
        self.y = y
        self.width = width
        self.height = height
        self.gravity = gravity


class PopupWindow(JavaObject):
    _java_name = "android.widget.PopupWindow"

    def __init__(self, view=None, width=-2, height=-2, *args):
        if view is not None and not hasattr(view, "_ui_id") and not isinstance(view, android_views.View):
            view = None
        self._view = view
        self._width = int(width) if isinstance(width, (int, float)) else -2
        self._height = int(height) if isinstance(height, (int, float)) else -2
        self._shown = False
        self._dismiss = None

    def setContentView(self, view):
        self._view = view

    def getContentView(self):
        return self._view

    def setWidth(self, width):
        self._width = int(width)

    def setHeight(self, height):
        self._height = int(height)

    def setOnDismissListener(self, listener):
        self._dismiss = listener

    def _show(self, x, y, gravity):
        if self._view is None:
            return
        if self._shown:
            android_views.remove_overlay(self._view)
        android_views.show_overlay(self._view, _PopupParams(x, y, self._width, self._height, gravity))
        self._shown = True

    def showAtLocation(self, parent, gravity=0, x=0, y=0):
        self._show(int(x), int(y), int(gravity) or 0x33)

    def showAsDropDown(self, anchor=None, x=0, y=0, *args):
        left = 0
        top = 0
        try:
            location = [0, 0]
            anchor.getLocationInWindow(location)
            left, top = int(location[0]), int(location[1]) + int(anchor.getHeight())
        except Exception:
            pass
        self._show(left + int(x), top + int(y), 0x33)

    def update(self, *args):
        return None

    def isShowing(self):
        return self._shown

    def dismiss(self):
        if self._shown and self._view is not None:
            android_views.remove_overlay(self._view)
        self._shown = False
        if self._dismiss is not None:
            _listener_call(self._dismiss)

    def __getattr__(self, name):
        import _compat
        return _compat.bean(self, "android.widget.PopupWindow", name)


class ActionBarPopupWindow(PopupWindow):
    _java_name = "org.telegram.ui.ActionBar.ActionBarPopupWindow"

    def dismiss(self, *args):
        return super().dismiss()


class ViewTreeObserver(JavaObject):
    _java_name = "android.view.ViewTreeObserver"

    def __init__(self, view=None):
        self._view = view

    def _later(self, listener, method):
        import _extera

        def fire():
            target = getattr(listener, method, listener)
            if callable(target):
                try:
                    target()
                except Exception:
                    pass
        try:
            _extera.run_on_main(fire, 0)
        except Exception:
            fire()

    def addOnGlobalLayoutListener(self, listener):
        self._later(listener, "onGlobalLayout")

    def addOnPreDrawListener(self, listener):
        self._later(listener, "onPreDraw")

    def addOnDrawListener(self, listener):
        self._later(listener, "onDraw")

    def addOnScrollChangedListener(self, listener):
        return None

    def removeOnGlobalLayoutListener(self, *args):
        return None

    def removeGlobalOnLayoutListener(self, *args):
        return None

    def removeOnPreDrawListener(self, *args):
        return None

    def removeOnDrawListener(self, *args):
        return None

    def isAlive(self):
        return True


def _view_tree_observer(self):
    observer = self.__dict__.get("_exd_observer")
    if observer is None:
        observer = ViewTreeObserver(self)
        self.__dict__["_exd_observer"] = observer
    return observer


android_views.View.getViewTreeObserver = _view_tree_observer


# Fragments

class BaseFragment(JavaObject):
    _java_name = "org.telegram.ui.ActionBar.BaseFragment"

    def __init__(self, args=None, *rest):
        self.arguments = args
        self.fragmentView = None
        import exd_java_more2
        self.actionBar = exd_java_more2.ActionBar()
        self.currentAccount = 0
        self._handle = None

    def getArguments(self):
        return self.arguments

    def getCurrentAccount(self):
        return self.currentAccount

    def getContext(self):
        import _compat as compat
        return compat._Context() if hasattr(compat, "_Context") else None

    def getParentActivity(self):
        return self.getContext()

    def getFragmentView(self):
        return self.fragmentView

    def getActionBar(self):
        return self.actionBar

    def onFragmentCreate(self):
        return True

    def onFragmentDestroy(self):
        return None

    def onResume(self):
        return None

    def onPause(self):
        return None

    def createView(self, context):
        return self.fragmentView

    def _exd_present(self):
        view = self.createView(self.getContext())
        if view is None:
            view = self.fragmentView
        if view is None:
            return
        self.fragmentView = view
        self._handle = android_views._show_sheet(view, "fragment", self.actionBar.title)
        self.onResume()

    def presentFragment(self, fragment, *args):
        import exd_pickers
        return exd_pickers.present(fragment)

    def finishFragment(self, *args):
        handle, self._handle = self._handle, None
        if handle is not None:
            try:
                handle.dismiss()
            except Exception:
                pass
        self.onPause()
        self.onFragmentDestroy()

    def removeSelfFromStack(self, *args):
        self.finishFragment()

    def showDialog(self, dialog, *args):
        show = getattr(dialog, "show", None)
        if callable(show):
            show()
        return dialog

    def getMessagesController(self):
        return tgnet_bridge.MessagesController.getInstance(self.currentAccount)

    def getConnectionsManager(self):
        return tgnet_bridge.ConnectionsManager.getInstance(self.currentAccount)

    def getUserConfig(self):
        return tgnet_bridge.UserConfig.getInstance(self.currentAccount)

    def getNotificationCenter(self):
        import client_utils
        return client_utils.get_notification_center(self.currentAccount)

    def getResourceProvider(self):
        return None

    def isFinishing(self):
        return self._handle is None


# Images

class _ScaledSize(JavaObject):
    _java_name = "org.telegram.tgnet.TLRPC$TL_photoSize"

    def __init__(self):
        self.type = "x"
        self.w = 0
        self.h = 0
        self.size = 0
        self.location = None
        self._exd_path = None


class ImageLoader(JavaObject):
    _java_name = "org.telegram.messenger.ImageLoader"
    _instance = None

    @staticmethod
    def getInstance():
        if ImageLoader._instance is None:
            ImageLoader._instance = ImageLoader()
        return ImageLoader._instance

    @staticmethod
    def loadBitmap(path, uri=None, max_width=0, max_height=0, *args):
        import exd_android
        target = path if path else getattr(uri, "getPath", lambda: None)()
        if not target or not os.path.isfile(str(target)):
            return None
        bitmap = exd_android.BitmapFactory.decodeFile(str(target))
        if bitmap is None or not max_width or not max_height:
            return bitmap
        try:
            scale = min(float(max_width) / bitmap.getWidth(), float(max_height) / bitmap.getHeight(), 1.0)
            if scale < 1.0:
                return android_views.Bitmap.createScaledBitmap(
                    bitmap, int(bitmap.getWidth() * scale), int(bitmap.getHeight() * scale), True)
        except Exception:
            pass
        return bitmap

    _scaled = [0]

    @staticmethod
    def scaleAndSaveImage(bitmap, max_width, max_height, *args):
        image = getattr(bitmap, "image", None)
        if image is None:
            return None
        quality = args[0] if args and isinstance(args[0], int) and not isinstance(args[0], bool) else 80
        width, height = image.size
        scale = min(float(max_width or width) / max(1, width), float(max_height or height) / max(1, height), 1.0)
        target = image.resize((max(1, int(width * scale)), max(1, int(height * scale)))) if scale < 1.0 else image
        import _compat
        folder = str(_compat._ApplicationLoader.getCacheDirFixed())
        ImageLoader._scaled[0] += 1
        path = os.path.join(folder, "exd_scaled_%d_%d.jpg" % (os.getpid(), ImageLoader._scaled[0]))
        target.convert("RGB").save(path, "JPEG", quality=int(quality))
        size = _ScaledSize()
        size.type = "x" if max(target.size) >= 800 else "m"
        size.w, size.h = target.size
        size.size = os.path.getsize(path)
        size._exd_path = path
        return size

    def getImageFromMemory(self, location=None, object=None, filter=None):
        return self.__dict__.setdefault("_memory", {}).get(str(location if filter is None else filter))

    def isInMemCache(self, key=None, *args):
        return str(key) in self.__dict__.setdefault("_memory", {})

    def putImageToCache(self, drawable=None, key=None, *args):
        memory = self.__dict__.setdefault("_memory", {})
        memory.pop(str(key), None)
        memory[str(key)] = drawable
        while len(memory) > 64:
            memory.pop(next(iter(memory)))

    def removeImage(self, key=None):
        self.__dict__.setdefault("_memory", {}).pop(str(key), None)

    def clearMemory(self):
        self.__dict__.setdefault("_memory", {}).clear()


class ImageReceiver(JavaObject):
    _java_name = "org.telegram.messenger.ImageReceiver"

    def __init__(self, parent=None, *args):
        self._parent = parent
        self._bitmap = None

    def setImageBitmap(self, bitmap, *args):
        self._bitmap = bitmap

    def getBitmap(self):
        return self._bitmap

    def hasBitmapImage(self):
        return self._bitmap is not None

    def hasImageLoaded(self):
        return self._bitmap is not None

    def __getattr__(self, name):
        import _compat
        return _compat.bean(self, "org.telegram.messenger.ImageReceiver", name)


# Share

class ShareAlert(JavaObject):
    _java_name = "org.telegram.ui.Components.ShareAlert"

    def __init__(self, context=None, messages=None, text=None, channel=False, link=None, *args):
        self._text = text or link
        self._messages = messages

    @staticmethod
    def createShareAlert(context, message=None, text=None, channel=False, link=None, full=False, *args):
        alert = ShareAlert(context, message, text, channel, link)
        return alert

    def show(self):
        import exd_pickers
        text = self._text
        if not text:
            owner = getattr(self._messages, "messageOwner", None)
            text = getattr(owner, "message", None) or ""
        text = str(text or "")
        alert = self

        class _SharePicker:
            def _exd_done(picker, peers):
                import client_utils
                for peer in peers:
                    try:
                        client_utils.send_text(int(peer), text)
                    except Exception:
                        pass
                delegate = getattr(alert, "_delegate", None)
                callback = getattr(delegate, "didShare", None)
                if callable(callback):
                    callback()

            def onFragmentDestroy(picker):
                return None

        if text:
            exd_pickers._open(_SharePicker(), {"multiple": True, "users": True, "bots": True, "groups": True,
                                                "channels": True, "title": ""})
        return None

    def dismiss(self):
        return None

    def setDelegate(self, delegate=None, *args):
        self._delegate = delegate


# Audio

def _path_from(value):
    getter = getattr(value, "getPath", None) or getattr(value, "getAbsolutePath", None)
    if callable(getter):
        return str(getter())
    return str(value or "")


class _MediaListener(JavaObject):
    pass


class MediaPlayer(JavaObject):
    _java_name = "android.media.MediaPlayer"
    SEEK_PREVIOUS_SYNC = 0
    SEEK_NEXT_SYNC = 1
    SEEK_CLOSEST_SYNC = 2
    SEEK_CLOSEST = 3
    OnPreparedListener = type("OnPreparedListener", (_MediaListener,), {
        "_java_name": "android.media.MediaPlayer$OnPreparedListener"})
    OnCompletionListener = type("OnCompletionListener", (_MediaListener,), {
        "_java_name": "android.media.MediaPlayer$OnCompletionListener"})
    OnErrorListener = type("OnErrorListener", (_MediaListener,), {
        "_java_name": "android.media.MediaPlayer$OnErrorListener"})
    OnVideoSizeChangedListener = type("OnVideoSizeChangedListener", (_MediaListener,), {
        "_java_name": "android.media.MediaPlayer$OnVideoSizeChangedListener"})
    _ids = [0]

    def __init__(self, *args):
        MediaPlayer._ids[0] += 1
        self._id = MediaPlayer._ids[0] + (id(self) & 0xffff) * 100000
        self._path = None
        self._loop = False
        self._volume = -1.0
        self._prepared = None
        self._completion = None
        self._error = None
        self._playing = False
        self._watch = None

    @staticmethod
    def create(context=None, source=None, *args):
        player = MediaPlayer()
        if source is not None and not isinstance(source, int):
            player.setDataSource(source)
            player.prepare()
        return player

    def setDataSource(self, *args):
        source = args[-1] if args else None
        if len(args) >= 2 and not isinstance(args[0], str):
            source = args[1]
        self._path = _path_from(source)

    def setOnPreparedListener(self, listener):
        self._prepared = listener

    def setOnCompletionListener(self, listener):
        self._completion = listener

    def setOnErrorListener(self, listener):
        self._error = listener

    def setOnVideoSizeChangedListener(self, *args):
        return None

    def setLooping(self, value):
        self._loop = bool(value)

    def isLooping(self):
        return self._loop

    def setVolume(self, left=1.0, right=None):
        self._volume = max(0.0, min(1.0, float(left)))

    def setAudioStreamType(self, *args):
        return None

    def setAudioAttributes(self, *args):
        return None

    def setSurface(self, *args):
        return None

    def setDisplay(self, *args):
        return None

    def prepare(self):
        return None

    def prepareAsync(self):
        if self._prepared is not None:
            import _extera
            target = getattr(self._prepared, "onPrepared", self._prepared)
            try:
                _extera.run_on_main(lambda: target(self), 0)
            except Exception:
                target(self)

    def _state(self):
        import json
        import _extera
        try:
            return json.loads(_extera.audio_state(self._id) or "{}")
        except Exception:
            return {}

    def start(self):
        import _extera
        if not self._path or not os.path.isfile(self._path):
            self._fail()
            return
        try:
            ok = _extera.audio_play(self._id, self._path, 1 if self._loop else 0, float(self._volume))
        except Exception:
            ok = False
        if not ok:
            self._fail()
            return
        self._playing = True
        self._started_at = time.monotonic()
        self._start_watch()

    def _fail(self):
        if self._error is not None:
            target = getattr(self._error, "onError", self._error)
            try:
                target(self, 1, 0)
            except Exception:
                pass

    def _start_watch(self):
        if self._watch is not None and self._watch.is_alive():
            return
        player = self

        def watch():
            time.sleep(0.4)
            seen = False
            while player._playing:
                state = player._state()
                if state.get("active"):
                    seen = True
                elif seen or state.get("failed") or (state == {} and seen):
                    break
                time.sleep(0.25)
            if player._playing and not player._loop:
                player._playing = False
                if player._completion is not None:
                    target = getattr(player._completion, "onCompletion", player._completion)
                    try:
                        import _extera
                        _extera.run_on_main(lambda: target(player), 0)
                    except Exception:
                        pass
        self._watch = threading.Thread(target=watch, daemon=True)
        self._watch.start()

    def pause(self):
        self.stop()

    def stop(self):
        import _extera
        if self._playing and getattr(self, "_started_at", None) is not None:
            self._paused_at = int((time.monotonic() - self._started_at) * 1000)
        self._playing = False
        try:
            _extera.audio_stop(self._id)
        except Exception:
            pass

    def release(self):
        self.stop()

    def reset(self):
        self.stop()
        self._path = None

    def isPlaying(self):
        return self._playing and bool(self._state().get("active", True))

    def getDuration(self):
        length = self._state().get("length_ms")
        if length and int(length) > 0:
            return int(length)
        if self._path and self._path.lower().endswith(".wav"):
            try:
                with wave.open(self._path, "rb") as handle:
                    return int(handle.getnframes() * 1000 / max(1, handle.getframerate()))
            except Exception:
                pass
        if self._path:
            import json
            import _extera
            try:
                return int(json.loads(_extera.media_info(self._path, "") or "{}").get("duration_ms") or 0)
            except Exception:
                return 0
        return 0

    def getCurrentPosition(self):
        started = getattr(self, "_started_at", None)
        if not self._playing or started is None:
            return int(getattr(self, "_paused_at", 0) or 0)
        elapsed = int((time.monotonic() - started) * 1000)
        duration = self.getDuration()
        if duration > 0 and not self._loop:
            return min(elapsed, duration)
        return elapsed % duration if duration > 0 else elapsed

    def seekTo(self, *args):
        return None

    def getVideoWidth(self):
        return 0

    def getVideoHeight(self):
        return 0


# Plugin models

class HeaderSetting(JavaObject):
    _java_name = "com.exteragram.messenger.plugins.models.HeaderSetting"

    def __init__(self, key=None, text=None, *args):
        self.key = key
        self.text = text if text is not None else key

    def getKey(self):
        return self.key

    def getText(self):
        return self.text


class _UniversalFragmentDelegate(JavaObject):
    _java_name = "com.exteragram.messenger.plugins.ui.components.templates.UniversalFragment$UniversalFragmentDelegate"

    def getTitle(self):
        return ""

    def fillItems(self, items, adapter):
        return None

    def onClick(self, item, view, position, x, y):
        return None

    def onLongClick(self, item, view, position, x, y):
        return False


class _UniversalAdapter(JavaObject):
    _java_name = "org.telegram.ui.Components.UniversalAdapter"
    VIEW_TYPE_SPACE = 0

    def __init__(self, fragment=None, *args):
        self._fragment = fragment

    def update(self, *args):
        if self._fragment is not None:
            self._fragment._fill()

    updateInternal = update

    def notifyDataSetChanged(self):
        self.update()

    def getItem(self, position):
        items = getattr(self._fragment, "_items", None) or []
        return items[position] if 0 <= position < len(items) else None

    def getItemCount(self):
        return len(getattr(self._fragment, "_items", None) or [])


class UniversalFragment(BaseFragment):
    _java_name = "com.exteragram.messenger.plugins.ui.components.templates.UniversalFragment"
    UniversalFragmentDelegate = _UniversalFragmentDelegate

    def __init__(self, delegate=None, *args):
        super().__init__(None)
        self.delegate = delegate
        self.adapter = _UniversalAdapter(self)
        self._items = []
        self._list = None
        self._context = None

    def _click(self, item, view, position):
        handler = getattr(self.delegate, "onClick", None)
        if callable(handler):
            try:
                handler(item, view, position, 0, 0)
            except Exception:
                import traceback
                traceback.print_exc()

    def _make(self, item, position):
        context = self._context
        kind = str(getattr(item, "viewType", "custom") or "custom")
        view = getattr(item, "view", None)
        text = getattr(item, "text", None)
        if view is not None:
            return view
        if kind in ("shadow", "largeshadow", "space"):
            spacer = android_views.View(context)
            return spacer
        if kind == "header":
            label = android_views.TextView(context)
            label.setText(text or "")
            label.setTypeface(android_views.Typeface.DEFAULT_BOLD)
            return label
        if kind in ("check", "switch", "buttoncheck", "roundcheckbox", "radio", "radiobutton",
                    "exteraexpandableswitch"):
            toggle = android_views.Switch(context, text or "")
            toggle.setChecked(bool(getattr(item, "checked", False)))
            fragment = self

            class _Toggle:
                def onCheckedChanged(listener, button, checked):
                    item.checked = bool(checked)
                    fragment._click(item, toggle, position)
            toggle.setOnCheckedChangeListener(_Toggle())
            return toggle
        if text is None:
            return None
        button = android_views.Button(context, text)
        fragment = self

        class _Click:
            def onClick(listener, clicked):
                fragment._click(item, button, position)
        button.setOnClickListener(_Click())
        return button

    def _fill(self):
        if self._list is None:
            return
        try:
            self._list.removeAllViews()
        except Exception:
            pass
        items = exd_java.ArrayList([])
        filler = getattr(self.delegate, "fillItems", None)
        if callable(filler):
            try:
                filler(items, self.adapter)
            except Exception:
                import traceback
                traceback.print_exc()
        self._items = list(items)
        for position, item in enumerate(self._items):
            view = self._make(item, position)
            if view is not None:
                self._list.addView(view)

    def createView(self, context):
        self._context = context
        title = getattr(self.delegate, "getTitle", None)
        if callable(title):
            try:
                self.actionBar.setTitle(title())
            except Exception:
                pass
        scroll = android_views.ScrollView(context)
        self._list = android_views.LinearLayout(context)
        self._list.setOrientation(android_views.LinearLayout.VERTICAL)
        scroll.addView(self._list)
        self._fill()
        self.fragmentView = scroll
        return scroll

    def getAdapter(self):
        return self.adapter

    def getListView(self):
        return self._list


# Lists

class _ViewHolder(JavaObject):
    _java_name = "androidx.recyclerview.widget.RecyclerView$ViewHolder"

    def __init__(self, item_view=None, *args):
        self.itemView = item_view
        self._position = -1

    def getAdapterPosition(self):
        return self._position

    getBindingAdapterPosition = getAdapterPosition
    getAbsoluteAdapterPosition = getAdapterPosition
    getLayoutPosition = getAdapterPosition

    def getItemViewType(self):
        return getattr(self, "_type", 0)


class _RecyclerLayoutParams(JavaObject):
    _java_name = "androidx.recyclerview.widget.RecyclerView$LayoutParams"

    def __init__(self, width=-1, height=-2, *args):
        self.width = width
        self.height = height


class _RecyclerAdapter(JavaObject):
    _java_name = "androidx.recyclerview.widget.RecyclerView$Adapter"

    def __init__(self, *args):
        self._recycler = None

    def notifyDataSetChanged(self):
        if self._recycler is not None:
            self._recycler._fill()

    def notifyItemChanged(self, *args):
        self.notifyDataSetChanged()

    notifyItemInserted = notifyItemChanged
    notifyItemRemoved = notifyItemChanged
    notifyItemRangeChanged = notifyItemChanged
    notifyItemRangeInserted = notifyItemChanged
    notifyItemRangeRemoved = notifyItemChanged
    notifyItemMoved = notifyItemChanged

    def getItemViewType(self, position):
        return 0

    def getItemCount(self):
        return 0


class _LayoutManager(JavaObject):
    _java_name = "androidx.recyclerview.widget.LinearLayoutManager"
    VERTICAL = 1
    HORIZONTAL = 0

    def __init__(self, context=None, orientation=1, *args):
        self.orientation = orientation

    def __getattr__(self, name):
        import _compat
        return _compat.bean(self, "androidx.recyclerview.widget.LinearLayoutManager", name)


class _GridLayoutManager(_LayoutManager):
    _java_name = "androidx.recyclerview.widget.GridLayoutManager"

    def __init__(self, context=None, span=1, *args):
        super().__init__(context, 1)
        self.span = span


class RecyclerView(android_views.ScrollView):
    _java_name = "androidx.recyclerview.widget.RecyclerView"
    ViewHolder = _ViewHolder
    LayoutParams = _RecyclerLayoutParams
    Adapter = _RecyclerAdapter

    def __init__(self, context=None, *args):
        super().__init__(context)
        self._context = context
        self._adapter = None
        self._list = android_views.LinearLayout(context)
        self._list.setOrientation(android_views.LinearLayout.VERTICAL)
        android_views.ScrollView.addView(self, self._list)
        self._item_click = None

    def setLayoutManager(self, manager):
        self._manager = manager
        if getattr(manager, "orientation", 1) == 0:
            self._list.setOrientation(android_views.LinearLayout.HORIZONTAL)

    def getLayoutManager(self):
        return getattr(self, "_manager", None)

    def setAdapter(self, adapter):
        self._adapter = adapter
        try:
            adapter._recycler = self
        except Exception:
            pass
        self._fill()

    def getAdapter(self):
        return self._adapter

    def setOnItemClickListener(self, listener):
        self._item_click = listener
        self._fill()

    def _fill(self):
        adapter = self._adapter
        if adapter is None:
            return
        try:
            self._list.removeAllViews()
        except Exception:
            pass
        try:
            count = int(adapter.getItemCount() or 0)
        except Exception:
            count = 0
        for position in range(count):
            try:
                kind = adapter.getItemViewType(position)
            except Exception:
                kind = 0
            try:
                holder = adapter.onCreateViewHolder(self, kind)
                holder._position = position
                holder._type = kind
                adapter.onBindViewHolder(holder, position)
            except Exception:
                import traceback
                traceback.print_exc()
                continue
            view = getattr(holder, "itemView", None)
            if view is None:
                continue
            if self._item_click is not None:
                listener = self._item_click

                class _Click:
                    def onClick(click, clicked, pos=position, item=view):
                        target = getattr(listener, "onItemClick", listener)
                        if callable(target):
                            target(item, pos)
                view.setOnClickListener(_Click())
            self._list.addView(view)

    def __getattr__(self, name):
        import _compat
        return _compat.bean(self, "androidx.recyclerview.widget.RecyclerView", name)


# Web and text helpers

class MimeTypeMap(JavaObject):
    _java_name = "android.webkit.MimeTypeMap"
    _instance = None

    @staticmethod
    def getSingleton():
        if MimeTypeMap._instance is None:
            MimeTypeMap._instance = MimeTypeMap()
        return MimeTypeMap._instance

    @staticmethod
    def getFileExtensionFromUrl(url):
        tail = str(url or "").split("?")[0].split("#")[0]
        name = tail.rsplit("/", 1)[-1]
        return name.rsplit(".", 1)[-1].lower() if "." in name else ""

    def getMimeTypeFromExtension(self, extension):
        import mimetypes
        return mimetypes.types_map.get("." + str(extension or "").lower().lstrip("."))

    def getExtensionFromMimeType(self, mime):
        import mimetypes
        found = mimetypes.guess_extension(str(mime or ""))
        return found.lstrip(".") if found else None

    def hasExtension(self, extension):
        return self.getMimeTypeFromExtension(extension) is not None

    def hasMimeType(self, mime):
        return self.getExtensionFromMimeType(mime) is not None


class CookieManager(JavaObject):
    _java_name = "android.webkit.CookieManager"
    _instance = None

    def __init__(self):
        self._cookies = {}

    @staticmethod
    def getInstance():
        if CookieManager._instance is None:
            CookieManager._instance = CookieManager()
        return CookieManager._instance

    def setCookie(self, url, value, *args):
        self._cookies.setdefault(str(url), []).append(str(value))

    def getCookie(self, url):
        values = self._cookies.get(str(url))
        return "; ".join(values) if values else None

    def removeAllCookies(self, *args):
        self._cookies.clear()

    def flush(self):
        return None

    def setAcceptCookie(self, *args):
        return None

    def setAcceptThirdPartyCookies(self, *args):
        return None


class WebStorage(JavaObject):
    _java_name = "android.webkit.WebStorage"
    _instance = None

    @staticmethod
    def getInstance():
        if WebStorage._instance is None:
            WebStorage._instance = WebStorage()
        return WebStorage._instance

    def deleteAllData(self):
        return None


class URLEncoder(JavaObject):
    _java_name = "java.net.URLEncoder"

    @staticmethod
    def encode(text, charset="UTF-8", *args):
        import urllib.parse
        return urllib.parse.quote_plus(str(text), encoding=str(getattr(charset, "name", lambda: charset)()
                                                               if callable(getattr(charset, "name", None))
                                                               else charset or "utf-8"))


class URLDecoder(JavaObject):
    _java_name = "java.net.URLDecoder"

    @staticmethod
    def decode(text, charset="UTF-8", *args):
        import urllib.parse
        return urllib.parse.unquote_plus(str(text))


class Scanner(JavaObject):
    _java_name = "java.util.Scanner"

    def __init__(self, source=None, *args):
        if hasattr(source, "read"):
            data = source.read()
            data = data.decode("utf-8", "replace") if isinstance(data, (bytes, bytearray)) else str(data)
        elif hasattr(source, "getAbsolutePath"):
            with open(source.getAbsolutePath(), encoding="utf-8", errors="replace") as handle:
                data = handle.read()
        else:
            data = str(source or "")
        self._lines = data.split("\n")
        self._delimiter = None
        self._rest = data

    def useDelimiter(self, delimiter):
        self._delimiter = str(delimiter)
        return self

    def hasNext(self):
        return bool(self._rest)

    def next(self):
        if self._delimiter in ("\\A", "\\Z"):
            value, self._rest = self._rest, ""
            return value
        parts = self._rest.split(None, 1)
        value = parts[0] if parts else ""
        self._rest = parts[1] if len(parts) > 1 else ""
        return value

    def hasNextLine(self):
        return bool(self._rest)

    def nextLine(self):
        line, _, self._rest = self._rest.partition("\n")
        return line

    def nextInt(self):
        return int(self.next())

    def close(self):
        return None


class Files(JavaObject):
    _java_name = "java.nio.file.Files"

    @staticmethod
    def readAllBytes(path):
        with open(_path_from(path), "rb") as handle:
            return handle.read()

    @staticmethod
    def readAllLines(path, *args):
        with open(_path_from(path), encoding="utf-8", errors="replace") as handle:
            return exd_java.ArrayList(handle.read().splitlines())

    @staticmethod
    def write(path, data, *args):
        mode = "wb" if isinstance(data, (bytes, bytearray)) else "w"
        with open(_path_from(path), mode) as handle:
            handle.write(data if mode == "wb" else str(data))
        return path

    @staticmethod
    def exists(path, *args):
        return os.path.exists(_path_from(path))

    @staticmethod
    def delete(path):
        os.remove(_path_from(path))

    @staticmethod
    def size(path):
        return os.path.getsize(_path_from(path))

    @staticmethod
    def createDirectories(path, *args):
        os.makedirs(_path_from(path), exist_ok=True)
        return path


class Html(JavaObject):
    _java_name = "android.text.Html"
    FROM_HTML_MODE_LEGACY = 0
    FROM_HTML_MODE_COMPACT = 63
    TO_HTML_PARAGRAPH_LINES_CONSECUTIVE = 0

    @staticmethod
    def fromHtml(source, *args):
        import html
        import re
        text = re.sub(r"<br\s*/?>", "\n", str(source or ""), flags=re.I)
        text = re.sub(r"</p\s*>", "\n", text, flags=re.I)
        text = re.sub(r"<[^>]+>", "", text)
        return html.unescape(text)

    @staticmethod
    def escapeHtml(text):
        import html
        return html.escape(str(text or ""))

    @staticmethod
    def toHtml(text, *args):
        import html
        return html.escape(str(text or "")).replace("\n", "<br>")


class Linkify(JavaObject):
    _java_name = "android.text.util.Linkify"
    WEB_URLS = 1
    EMAIL_ADDRESSES = 2
    PHONE_NUMBERS = 4
    ALL = 15

    @staticmethod
    def addLinks(*args):
        return True


class DigitsKeyListener(JavaObject):
    _java_name = "android.text.method.DigitsKeyListener"

    def __init__(self, *args):
        self.args = args

    @staticmethod
    def getInstance(*args):
        return DigitsKeyListener(*args)


def _span(name):
    import exd_java_more
    short = name.rsplit(".", 1)[-1]
    return type(short, (exd_java_more._Span,), {"_java_name": name})


URLSpanNoUnderline = _span("org.telegram.ui.Components.URLSpanNoUnderline")
URLSpanNoUnderline.getURL = lambda self: str(self._args[0]) if self._args else ""
URLSpanUserMention = _span("org.telegram.ui.Components.URLSpanUserMention")
URLSpanUserMention.getURL = lambda self: str(self._args[0]) if self._args else ""
TextStyleSpan = _span("org.telegram.ui.Components.TextStyleSpan")
QuoteSpan = _span("org.telegram.ui.Components.QuoteSpan")
ColoredImageSpan = _span("org.telegram.ui.Components.ColoredImageSpan")
ClickableSpan = _span("android.text.style.ClickableSpan")


# Widgets

class RelativeLayout(android_views.FrameLayout):
    _java_name = "android.widget.RelativeLayout"
    ALIGN_PARENT_TOP = 10
    ALIGN_PARENT_BOTTOM = 12
    ALIGN_PARENT_START = 20
    ALIGN_PARENT_END = 21
    ALIGN_PARENT_LEFT = 9
    ALIGN_PARENT_RIGHT = 11
    CENTER_IN_PARENT = 13
    CENTER_VERTICAL = 15
    CENTER_HORIZONTAL = 14
    BELOW = 3
    ABOVE = 2
    RIGHT_OF = 1
    LEFT_OF = 0
    TRUE = -1

    class LayoutParams(JavaObject):
        _java_name = "android.widget.RelativeLayout$LayoutParams"

        def __init__(self, width=-2, height=-2, *args):
            self.width = width
            self.height = height
            self.rules = {}

        def addRule(self, verb, subject=-1):
            self.rules[int(verb)] = subject

        def removeRule(self, verb):
            self.rules.pop(int(verb), None)

        def setMargins(self, *args):
            return None


class ImageButton(android_views.ImageView):
    _java_name = "android.widget.ImageButton"


class AppCompatImageView(android_views.ImageView):
    _java_name = "androidx.appcompat.widget.AppCompatImageView"


class AndroidNumberPicker(NumberPicker):
    _java_name = "android.widget.NumberPicker"


class _Animation(JavaObject):
    _java_name = "android.view.animation.Animation"
    INFINITE = -1
    RESTART = 1
    REVERSE = 2
    ABSOLUTE = 0
    RELATIVE_TO_SELF = 1
    RELATIVE_TO_PARENT = 2

    def __init__(self, *args):
        self._listener = None

    def setAnimationListener(self, listener):
        self._listener = listener

    def start(self):
        listener = self._listener
        if listener is None:
            return
        for name in ("onAnimationStart", "onAnimationEnd"):
            target = getattr(listener, name, None)
            if callable(target):
                try:
                    target(self)
                except Exception:
                    pass

    def __getattr__(self, name):
        import _compat
        return _compat.bean(self, "android.view.animation.Animation", name)


AlphaAnimation = type("AlphaAnimation", (_Animation,), {"_java_name": "android.view.animation.AlphaAnimation"})
TranslateAnimation = type("TranslateAnimation", (_Animation,), {
    "_java_name": "android.view.animation.TranslateAnimation"})
ScaleAnimation = type("ScaleAnimation", (_Animation,), {"_java_name": "android.view.animation.ScaleAnimation"})
RotateAnimation = type("RotateAnimation", (_Animation,), {"_java_name": "android.view.animation.RotateAnimation"})


def _start_animation(self, animation, *args):
    starter = getattr(animation, "start", None)
    if callable(starter):
        starter()


android_views.View.startAnimation = _start_animation
android_views.View.clearAnimation = lambda self, *args: None


class ScaleStateListAnimator(JavaObject):
    _java_name = "org.telegram.ui.Components.ScaleStateListAnimator"

    @staticmethod
    def apply(*args):
        return None

    @staticmethod
    def reset(*args):
        return None


class PointF(JavaObject):
    _java_name = "android.graphics.PointF"

    def __init__(self, x=0.0, y=0.0):
        self.x = float(x)
        self.y = float(y)

    def set(self, x, y):
        self.x = float(x)
        self.y = float(y)

    def length(self):
        return (self.x ** 2 + self.y ** 2) ** 0.5


class DashPathEffect(JavaObject):
    _java_name = "android.graphics.DashPathEffect"

    def __init__(self, intervals=None, phase=0.0):
        self.intervals = list(intervals or [])
        self.phase = phase


class PropertyValuesHolder(JavaObject):
    _java_name = "android.animation.PropertyValuesHolder"

    def __init__(self, name=None, values=()):
        self.name = name
        self.values = list(values)

    @staticmethod
    def ofFloat(name, *values):
        return PropertyValuesHolder(name, values)

    @staticmethod
    def ofInt(name, *values):
        return PropertyValuesHolder(name, values)


class TransitionDrawable(InsetDrawable):
    _java_name = "android.graphics.drawable.TransitionDrawable"

    def __init__(self, layers=None, *args):
        items = list(layers or [])
        super().__init__(items[-1] if items else None)

    def startTransition(self, *args):
        return None

    def reverseTransition(self, *args):
        return None


class ThumbnailUtils(JavaObject):
    _java_name = "android.media.ThumbnailUtils"

    @staticmethod
    def createVideoThumbnail(path, *args):
        import exd_java_more3
        retriever = exd_java_more3.MediaMetadataRetriever()
        retriever.setDataSource(_path_from(path))
        return retriever.getFrameAtTime()

    @staticmethod
    def extractThumbnail(bitmap, width, height, *args):
        try:
            return android_views.Bitmap.createScaledBitmap(bitmap, int(width), int(height), True)
        except Exception:
            return bitmap


class _TimeSetListener(JavaObject):
    _java_name = "android.app.TimePickerDialog$OnTimeSetListener"


class TimePickerDialog(Dialog):
    _java_name = "android.app.TimePickerDialog"
    OnTimeSetListener = _TimeSetListener

    def __init__(self, context=None, listener=None, hour=0, minute=0, is24=True, *args):
        super().__init__(context)
        self._listener = listener
        self._hour = int(hour)
        self._minute = int(minute)

    def updateTime(self, hour, minute):
        self._hour = int(hour)
        self._minute = int(minute)

    def show(self):
        layout = android_views.LinearLayout(self._context)
        field = android_views.EditText(self._context)
        field.setText("%02d:%02d" % (self._hour, self._minute))
        layout.addView(field)
        dialog = self
        builder = android_views.AlertDialog.Builder(self._context)
        builder.setTitle(self._title or "")
        builder.setView(layout)

        class _Ok:
            def onClick(listener, *args):
                text = str(field.getText() or "")
                try:
                    hour, minute = [int(x) for x in text.replace(".", ":").split(":")[:2]]
                except Exception:
                    return
                target = getattr(dialog._listener, "onTimeSet", dialog._listener)
                if callable(target):
                    target(None, hour % 24, minute % 60)
        builder.setPositiveButton("OK", _Ok())
        builder.setNegativeButton("Cancel", None)
        builder.show()


class ClipDescription(JavaObject):
    _java_name = "android.content.ClipDescription"
    MIMETYPE_TEXT_PLAIN = "text/plain"
    MIMETYPE_TEXT_HTML = "text/html"
    MIMETYPE_TEXT_URILIST = "text/uri-list"

    def __init__(self, label="", mimes=()):
        self.label = label
        self.mimes = list(mimes)

    def hasMimeType(self, mime):
        return mime in self.mimes

    def getMimeType(self, index):
        return self.mimes[index]

    def getMimeTypeCount(self):
        return len(self.mimes)


class AlarmManager(JavaObject):
    _java_name = "android.app.AlarmManager"
    RTC = 1
    RTC_WAKEUP = 0
    ELAPSED_REALTIME = 3
    ELAPSED_REALTIME_WAKEUP = 2
    INTERVAL_DAY = 86400000
    INTERVAL_HOUR = 3600000
    INTERVAL_FIFTEEN_MINUTES = 900000

    def __init__(self):
        self._timers = {}

    def _schedule(self, kind, when, operation, repeat=0):
        now_ms = time.time() * 1000.0 if int(kind) in (0, 1) else time.monotonic() * 1000.0
        delay = max(0.0, (float(when) - now_ms) / 1000.0)
        key = id(operation)
        self.cancel(operation)

        def fire():
            target = getattr(operation, "send", None) or getattr(operation, "run", None) or operation
            if callable(target):
                try:
                    target()
                except Exception:
                    pass
            if repeat:
                self._schedule(kind, float(when) + repeat, operation, repeat)
        timer = threading.Timer(delay, fire)
        timer.daemon = True
        self._timers[key] = timer
        timer.start()

    def set(self, kind, when, operation, *args):
        self._schedule(kind, when, operation)

    setExact = set
    setExactAndAllowWhileIdle = set
    setAndAllowWhileIdle = set

    def setRepeating(self, kind, when, interval, operation):
        self._schedule(kind, when, operation, int(interval))

    setInexactRepeating = setRepeating

    def cancel(self, operation):
        timer = self._timers.pop(id(operation), None)
        if timer is not None:
            timer.cancel()

    def canScheduleExactAlarms(self):
        return True


# Client screens

def _open_link(url):
    import _compat
    try:
        _compat._open_url(url)
    except Exception:
        pass


class _LinkFragment(BaseFragment):
    _link = ""

    def _exd_present(self):
        _open_link(self._link)


class SessionsActivity(_LinkFragment):
    _java_name = "org.telegram.ui.SessionsActivity"
    _link = "tg://settings/devices"


class CacheControlActivity(_LinkFragment):
    _java_name = "org.telegram.ui.CacheControlActivity"
    _link = "tg://settings/advanced"


class TopicsFragment(BaseFragment):
    _java_name = "org.telegram.ui.TopicsFragment"

    def _exd_present(self):
        args = self.arguments
        chat_id = 0
        for key in ("chat_id", "chatId"):
            getter = getattr(args, "getLong", None)
            if callable(getter):
                try:
                    chat_id = int(getter(key, 0) or 0)
                except Exception:
                    chat_id = 0
            if chat_id:
                break
        if chat_id:
            _open_link("tg://openmessage?chat_id=%d" % abs(chat_id))


class ProxyController(JavaObject):
    _java_name = "com.exteragram.messenger.proxy.ProxyController"
    _instance = None

    @staticmethod
    def getInstance():
        if ProxyController._instance is None:
            ProxyController._instance = ProxyController()
        return ProxyController._instance

    def openSettings(self, *args):
        _open_link("tg://settings/advanced")

    def addProxy(self, address, port, user="", password="", secret="", *args):
        if secret:
            _open_link("tg://proxy?server=%s&port=%s&secret=%s" % (address, port, secret))
        else:
            _open_link("tg://socks?server=%s&port=%s&user=%s&pass=%s" % (address, port, user or "", password or ""))

    def __getattr__(self, name):
        import _compat
        return _compat.bean(self, "com.exteragram.messenger.proxy.ProxyController", name)


class StickersAlert(Dialog):
    _java_name = "org.telegram.ui.Components.StickersAlert"

    def __init__(self, context=None, fragment=None, sticker_set=None, *args):
        super().__init__(context)
        name = getattr(sticker_set, "short_name", None)
        inner = getattr(sticker_set, "set", None)
        if not name and inner is not None:
            name = getattr(inner, "short_name", None)
        self._name = name if isinstance(name, str) else (sticker_set if isinstance(sticker_set, str) else None)

    def show(self):
        if self._name:
            _open_link("tg://addstickers?set=" + self._name)

    def setOnDismissListener(self, *args):
        return None


class ArticleViewer(JavaObject):
    _java_name = "org.telegram.ui.ArticleViewer"
    _instance = None

    @staticmethod
    def getInstance():
        if ArticleViewer._instance is None:
            ArticleViewer._instance = ArticleViewer()
        return ArticleViewer._instance

    def setParentActivity(self, *args):
        return None

    def open(self, value, *args):
        url = value if isinstance(value, str) else None
        if url is None:
            owner = getattr(value, "messageOwner", value)
            media = getattr(owner, "media", None)
            page = getattr(media, "webpage", None)
            url = getattr(page, "url", None)
        if url:
            _open_link(str(url))
        return True

    def isVisible(self):
        return False

    def close(self, *args):
        return None


class TranslateAlert2(Dialog):
    _java_name = "org.telegram.ui.Components.TranslateAlert2"

    @staticmethod
    def showAlert(context=None, fragment=None, account=0, from_lang=None, to_lang=None, text=None, *args):
        dialog = TranslateAlert2(context)
        dialog._text = str(getattr(text, "toString", lambda: text)() if text is not None else "")
        dialog._to = str(to_lang or "en")
        dialog._account = int(account or 0)
        dialog._translate()
        return dialog

    @staticmethod
    def getToLanguage():
        try:
            return str(exd_java.LocaleController.getInstance().getCurrentLocale().getLanguage())
        except Exception:
            return "en"

    @staticmethod
    def setToLanguage(*args):
        return None

    def _show_result(self, text):
        builder = android_views.AlertDialog.Builder(self._context)
        builder.setMessage(text)
        builder.setPositiveButton("OK", None)
        builder.show()

    def _translate(self):
        import client_utils
        from org.telegram.tgnet import TLRPC
        request = TLRPC.TL_messages_translateText()
        request.flags = 2
        request.text = exd_java.ArrayList([TLRPC.TL_textWithEntities(text=self._text, entities=exd_java.ArrayList([]))])
        request.to_lang = self._to
        alert = self

        def done(response, error=None, *args):
            if error is not None or response is None:
                return
            result = getattr(response, "result", None)
            items = list(result) if result is not None else []
            text = "\n".join(str(getattr(item, "text", "") or "") for item in items)
            if text:
                import _extera
                try:
                    _extera.run_on_main(lambda: alert._show_result(text), 0)
                except Exception:
                    alert._show_result(text)
        client_utils.send_request(request, done, self._account)


class Iterable(JavaObject):
    _java_name = "java.lang.Iterable"


class Application(JavaObject):
    _java_name = "android.app.Application"

    def getApplicationContext(self):
        import _compat
        return _compat._Context() if hasattr(_compat, "_Context") else None


# Views

def _set_view_id(self, view_id):
    self.__dict__["_exd_view_id"] = int(view_id)


def _get_view_id(self):
    value = self.__dict__.get("_exd_view_id")
    return value if value is not None else -1


def _find_view(self, view_id):
    view_id = int(view_id)
    if self.__dict__.get("_exd_view_id") == view_id:
        return self
    for entry in list(self.__dict__.get("_children") or []):
        child = entry.get("view") if isinstance(entry, dict) else entry
        if child is None:
            continue
        found = _find_view(child, view_id)
        if found is not None:
            return found
    return None


def _find_view_with_tag(self, tag):
    if getattr(self, "_tag", None) == tag:
        return self
    for entry in list(self.__dict__.get("_children") or []):
        child = entry.get("view") if isinstance(entry, dict) else entry
        if child is not None:
            found = _find_view_with_tag(child, tag)
            if found is not None:
                return found
    return None


android_views.View.setId = _set_view_id
android_views.View.getId = _get_view_id
android_views.View.findViewById = _find_view
android_views.View.findViewWithTag = _find_view_with_tag
android_views.View.generateViewId = staticmethod(lambda: int(time.monotonic_ns() & 0x7fffffff))


class _MeasureSpec(JavaObject):
    _java_name = "android.view.View$MeasureSpec"
    UNSPECIFIED = 0
    EXACTLY = 1 << 30
    AT_MOST = 2 << 30

    @staticmethod
    def makeMeasureSpec(size, mode):
        return (int(size) & 0x3fffffff) | int(mode)

    @staticmethod
    def getSize(spec):
        return int(spec) & 0x3fffffff

    @staticmethod
    def getMode(spec):
        return int(spec) & (3 << 30)


android_views.View.MeasureSpec = _MeasureSpec


class _ScaleType(JavaObject):
    _java_name = "android.widget.ImageView$ScaleType"

    def __init__(self, name):
        self._name = name

    def name(self):
        return self._name

    def toString(self):
        return self._name


for _name in ("CENTER", "CENTER_CROP", "CENTER_INSIDE", "FIT_CENTER", "FIT_END", "FIT_START", "FIT_XY", "MATRIX"):
    setattr(_ScaleType, _name, _ScaleType(_name))
android_views.ImageView.ScaleType = _ScaleType
android_views.ImageView.setScaleType = lambda self, value: self.__dict__.__setitem__("_exd_scale", value)
android_views.ImageView.getScaleType = lambda self: self.__dict__.get("_exd_scale", _ScaleType.FIT_CENTER)


def _image_from_path(view, path):
    import exd_android
    if path and os.path.isfile(str(path)):
        bitmap = exd_android.BitmapFactory.decodeFile(str(path))
        if bitmap is not None:
            view.setImageBitmap(bitmap)
            return True
    return False


def _image_drawable(self, drawable):
    bitmap = getattr(drawable, "getBitmap", None)
    if callable(bitmap):
        value = bitmap()
        if value is not None:
            self.setImageBitmap(value)


def _image_uri(self, uri):
    _image_from_path(self, _path_from(uri))


android_views.ImageView.setImageDrawable = _image_drawable
android_views.ImageView.setImageURI = _image_uri


def _backup_set_image(self, *args):
    import exd_android
    for value in args:
        if value is None:
            continue
        if isinstance(value, str):
            if _image_from_path(self, value):
                return
            continue
        if hasattr(value, "_render") and hasattr(value, "getWidth"):
            self.setImageBitmap(value)
            return
        location = getattr(value, "location", None) or getattr(value, "document", None) or getattr(value, "photo", None)
        target = location if location is not None and getattr(location, "id", None) else value
        if getattr(target, "id", None) and (hasattr(target, "mime_type") or hasattr(target, "sizes")):
            loader = exd_android.FileLoader.getInstance(0)
            path = str(loader.getPathToAttach(target, True))
            if _image_from_path(self, path):
                return
            loader.loadFile(target, None, 1, 0)
            view = self

            def wait():
                for _ in range(60):
                    if os.path.isfile(path) and os.path.getsize(path) > 0:
                        import _extera
                        try:
                            _extera.run_on_main(lambda: _image_from_path(view, path), 0)
                        except Exception:
                            _image_from_path(view, path)
                        return
                    time.sleep(0.5)
            threading.Thread(target=wait, daemon=True).start()
            return


def _backup_noop(self, *args):
    return None


import exd_java_more2
for _cls in (exd_java_more2.BackupImageView,):
    _cls.setImage = _backup_set_image
    _cls.setImageBitmap = android_views.ImageView.setImageBitmap
    for _name in ("setRoundRadius", "setForUserOrChat", "setAspectFit", "setLayerNum", "setSize",
                  "setBlurAllowed", "setHasBlur", "setImageMedia", "clearImage"):
        if _name == "setImageMedia":
            setattr(_cls, _name, _backup_set_image)
        else:
            setattr(_cls, _name, _backup_noop)
    _cls.getImageReceiver = lambda self: ImageReceiver(self)


class _MentionsAdapter(JavaObject):
    _java_name = "org.telegram.ui.Adapters.MentionsAdapter"

    def __init__(self, dialog_id=0, *args):
        from exd_java_more4 import AndroidLongSparseArray
        self.dialog_id = int(dialog_id or 0)
        self.currentAccount = tgnet_bridge.current_account()
        self.searchResultUsernames = exd_java.ArrayList()
        self.searchResultUsernamesMap = AndroidLongSparseArray()
        self.searchingMentions = False
        self.searchInDialogs = False
        self.resultStartPosition = 0
        self.resultLength = 0
        self.lastText = ""
        self.delegate = self
        self._token = ""
        self._building = False
        self._visible = True
        self._pending = False
        self._sent = None
        self.searchResultCommands = None
        self.searchResultCommandsHelp = None
        self.searchResultCommandsUsers = None
        self.searchResultCommandsEphemeral = None
        self.searchResultBotContext = None
        self.searchResultHashtags = None
        self.searchResultSuggestions = None
        self.stickers = None
        self._query = ""

    def setDelegate(self, delegate):
        self.delegate = delegate

    def getDialogId(self):
        return self.dialog_id

    def setSearchingMentions(self, enabled):
        self.searchingMentions = bool(enabled)
        if not enabled:
            self._clearResults()

    def _clearResults(self):
        from exd_java_more4 import AndroidLongSparseArray
        self.searchResultUsernames = exd_java.ArrayList()
        self.searchResultUsernamesMap = AndroidLongSparseArray()
        self.searchResultCommands = self.searchResultCommandsHelp = None
        self.searchResultCommandsUsers = self.searchResultCommandsEphemeral = None

    def setSearchInDialogs(self, enabled):
        self.searchInDialogs = bool(enabled)

    def getResultLength(self):
        return self.resultLength

    def getResultStartPosition(self):
        return self.resultStartPosition

    def _items(self):
        return (self.stickers or self.searchResultBotContext or self.searchResultUsernames
                or self.searchResultHashtags or self.searchResultCommands or self.searchResultSuggestions or ())

    def getItemCount(self):
        return len(self._items())

    def getItem(self, index):
        items = self._items()
        return items[index] if 0 <= index < len(items) else None

    def getSearchResultUsernames(self):
        return self.searchResultUsernames

    def setSearchResultUsernames(self, results, *args):
        from exd_java_more4 import AndroidLongSparseArray
        values = exd_java.ArrayList(results or ())
        mapping = AndroidLongSparseArray()
        for item in values:
            mapping.put(item.id, item)
        self.showUsersResult(values, mapping, True)

    def searchUsernameOrHashtag(self, text, position, messages=None, username=False, hashtag=False):
        import re
        self.lastText = str(text or "")
        prefix = self.lastText.encode("utf-16-le")[:2 * max(0, int(position))].decode("utf-16-le", "ignore")
        match = re.search(r"(?:^|\s)([@#/.][^\s]*)$", prefix)
        self.resultLength = len(match.group(1).encode("utf-16-le")) // 2 if match else 0
        self.resultStartPosition = len(prefix.encode("utf-16-le")) // 2 - self.resultLength

    def showUsersResult(self, values, mapping, notify):
        self.searchResultUsernames = values
        self.searchResultUsernamesMap = mapping
        if notify:
            self.notifyDataSetChanged()

    def needChangePanelVisibility(self, visible):
        self._visible = bool(visible)
        self.notifyDataSetChanged()

    def _ids(self):
        result = []
        seen = set()
        if self._visible:
            for user in self.searchResultUsernames or ():
                ident = int(getattr(user, "id", 0) or 0)
                if ident > 0 and ident not in seen:
                    result.append(ident)
                    seen.add(ident)
        return result

    def _commands(self):
        result = []
        if not self._visible:
            return result
        descriptions = self.searchResultCommandsHelp or ()
        for i, raw in enumerate(self.searchResultCommands or ()):
            command = str(raw or "").strip()
            if not command.startswith(".") or not command.casefold().startswith(self._query.casefold()):
                continue
            if len(command) > 128 or any(ch.isspace() for ch in command):
                continue
            helpText = str(descriptions[i] or "") if i < len(descriptions) else ""
            result.append({"text": command, "help": helpText[:256]})
            if len(result) >= 100:
                break
        return result

    def notifyDataSetChanged(self):
        if self._building or not self._token or self._pending:
            return
        import _extera
        token = self._token
        self._pending = True
        def apply():
            self._pending = False
            if self._token != token:
                return
            commands = self._query.startswith(".")
            if not commands and not self.searchingMentions:
                return
            values = self._commands() if commands else self._ids()
            if values != self._sent:
                import json
                key = "commands" if commands else "ids"
                _extera.mention_results(json.dumps({"token": token, key: values}))
                self._sent = values
        _extera.run_on_main(apply, 0)


class _DialogsSearchAdapter(JavaObject):
    _java_name = "org.telegram.ui.Adapters.DialogsSearchAdapter"

    def __init__(self, *args):
        self.currentAccount = 0
        self.folderId = 0
        self.clearSearch()

    def clearSearch(self):
        self.lastSearchText = ""
        self.searchResult = exd_java.ArrayList()
        self.searchResultNames = exd_java.ArrayList()
        self.searching = False
        self.totalCount = 0
        self.searchCountText = ""

    def searchDialogs(self, query, folderId=0, force=False):
        value = str(query or "")
        if not value.strip():
            self.clearSearch()
            return
        if not force and self.lastSearchText == value and self.folderId == folderId:
            return
        self.clearSearch()
        self.folderId = int(folderId)
        self.lastSearchText = value
        self.searching = True
        words = value.casefold().split()
        controller = tgnet_bridge.MessagesController.getInstance(self.currentAccount)
        for dialog in controller.getDialogs(self.folderId):
            title = str(dialog.title or "")
            if not all(word in title.casefold() for word in words):
                continue
            peer = controller.getUser(dialog.id) if dialog.id > 0 else controller.getChat(-dialog.id)
            if peer is not None:
                self.searchResult.add(peer)
                self.searchResultNames.add(exd_java.String(title))
        self.totalCount = self.searchResult.size()
        self.updateSearchCountText()

    def getItemCount(self):
        return self.searchResult.size()

    def getItem(self, position):
        return self.searchResult[position] if 0 <= position < self.getItemCount() else None

    def isSearching(self):
        return self.searching

    def getLastSearchString(self):
        return self.lastSearchText

    def updateSearchCountText(self):
        self.searchCountText = str(self.totalCount) if self.lastSearchText else ""


# Pills

class BasePill(android_views.FrameLayout):
    _java_name = "com.exteragram.messenger.pillstack.ui.pills.BasePill"

    def __init__(self, context=None, provider=None, *args):
        super().__init__(context)
        self._data = None
        self._text = ""
        self.textView = android_views.TextView(context)
        self.iconView = android_views.ImageView(context)
        self.addView(self.iconView)
        self.addView(self.textView)
        self._tags = {}

    def setTag(self, key, value=None):
        self._tags[key if value is not None else None] = key if value is None else value

    def getTag(self, key=None):
        return self._tags.get(key)

    def displayText(self):
        return str(self.textView.getText() or "") or self._text

    def getPillId(self):
        return type(self).__name__.lower()

    def onPillClicked(self, *args):
        return None

    def onPillLongClicked(self, *args):
        return False

    def onUpdateData(self, *args):
        return None

    def setData(self, data, *args):
        self._data = data

    def getData(self):
        return self._data

    def setText(self, text, *args):
        self._text = str(text or "")
        self.textView.setText(self._text)

    def getText(self):
        return self._text


class WeatherPill(BasePill):
    _java_name = "com.exteragram.messenger.pillstack.ui.pills.weather.WeatherPill"

    def getPillId(self):
        return 1

    def onUpdateData(self, *args):
        self.setData(self._data, False)

    def setData(self, state, *args):
        self._data = state
        if state is not None:
            self.setText("%s %s" % (getattr(state, "emoji", ""), getattr(state, "temperature", "")))

    def updateColors(self, *args):
        return None


class _PillCreator(JavaObject):
    _java_name = "com.exteragram.messenger.pillstack.core.PillRegistry$PillCreator"

    def create(self, context, provider=None, *args):
        return None


class _PillInfo(JavaObject):
    _java_name = "com.exteragram.messenger.pillstack.core.PillRegistry$PillInfo"

    def __init__(self, *args):
        self.args = args
        texts = [str(a) for a in args if isinstance(a, str)]
        first = args[0] if args else "pill"
        self.id = str(int(first)) if isinstance(first, int) else str(first)
        names = texts[1:] if isinstance(first, str) else texts
        self.name = names[0] if names else self.id
        self.creator = next((a for a in args if hasattr(a, "create")), None)


class PillStackConfig(JavaObject):
    _java_name = "com.exteragram.messenger.pillstack.core.PillStackConfig"
    activePills = exd_java.ArrayList([])

    @staticmethod
    def savePillsLayout(*args):
        return None

    @staticmethod
    def notifySettingsChanged(*args):
        PillRegistry._refresh()

    @staticmethod
    def loadConfig(*args):
        return None

    @staticmethod
    def getActivePills():
        return PillStackConfig.activePills

    @staticmethod
    def shouldUpdatePill(*args):
        return True

    @staticmethod
    def sanitizePills(*args):
        return None

    @staticmethod
    def checkAndClearPendingUpdate(*args):
        return False


class PillRegistry(JavaObject):
    _java_name = "com.exteragram.messenger.pillstack.core.PillRegistry"
    PillInfo = _PillInfo
    PillCreator = _PillCreator
    _pills = {}

    @staticmethod
    def _owner():
        try:
            import extera_host
            owner = extera_host.current_plugin_id()
            record = extera_host._records.get(owner)
            return record.instance if record is not None else None
        except Exception:
            return None

    @staticmethod
    def register(info):
        import base_plugin
        pill_id = str(getattr(info, "id", "pill"))
        creator = getattr(info, "creator", None)
        pill = None
        if creator is not None:
            try:
                import _compat
                pill = creator.create(_compat._LaunchActivity.instance, None)
            except Exception:
                pill = None
        if pill is None:
            pill = BasePill(None)
        owner = PillRegistry._owner()
        entry = {"info": info, "pill": pill, "owner": owner, "menu": None}
        PillRegistry._pills[pill_id] = entry
        PillRegistry._sync()
        if pill_id not in list(PillStackConfig.activePills):
            PillStackConfig.activePills.add(pill_id)
        try:
            pill.onUpdateData()
        except Exception:
            pass
        if owner is not None:
            def click(context=None, *args):
                try:
                    pill.onPillClicked()
                except Exception:
                    import traceback
                    traceback.print_exc()
            try:
                entry["menu"] = owner.add_menu_item(base_plugin.MenuItemData(
                    menu_type=base_plugin.MenuItemType.DRAWER_MENU,
                    text=str(getattr(info, "name", pill_id) or pill_id),
                    on_click=click,
                    item_id="pill_" + pill_id))
            except Exception:
                entry["menu"] = None
        return True

    @staticmethod
    def _sync():
        try:
            import extera_host
            extera_host.sync_ui_hooks()
        except Exception:
            pass

    @staticmethod
    def _alive(entry):
        owner = entry.get("owner")
        if owner is None:
            return True
        import extera_host
        return any(r.instance is owner for r in list(extera_host._records.values()))

    @staticmethod
    def unregister(pill_id, *args):
        entry = PillRegistry._pills.pop(str(pill_id), None)
        PillRegistry._sync()
        if entry and entry.get("owner") is not None and entry.get("menu"):
            try:
                entry["owner"].remove_menu_item(entry["menu"])
            except Exception:
                pass
        try:
            PillStackConfig.activePills.remove(str(pill_id))
        except Exception:
            pass
        return entry is not None

    @staticmethod
    def activatePill(pill_id, *args):
        pill_id = str(pill_id)
        if pill_id not in list(PillStackConfig.activePills):
            PillStackConfig.activePills.add(pill_id)
        return True

    @staticmethod
    def isRegistered(pill_id):
        return str(pill_id) in PillRegistry._pills

    @staticmethod
    def getPill(pill_id):
        entry = PillRegistry._pills.get(str(pill_id))
        return entry["pill"] if entry else None

    @staticmethod
    def _refresh():
        for entry in list(PillRegistry._pills.values()):
            try:
                entry["pill"].onUpdateData()
            except Exception:
                pass


# Members

def _install_members():
    import _compat
    import exd_java

    def find(name):
        found = exd_java.lookup(name)
        return found._class if isinstance(found, exd_java.JavaClassInfo) else found

    launch = getattr(_compat, "_LaunchActivity", None)
    if isinstance(launch, type):
        def last_fragment(*args):
            return tgnet_bridge.current_fragment()
        launch.getLastFragment = staticmethod(last_fragment)
        launch.getSafeLastFragment = staticmethod(last_fragment)
    utils = getattr(_compat, "_AndroidUtilities", None) or find("org.telegram.messenger.AndroidUtilities")
    if isinstance(utils, type):
        utils.dpf2 = staticmethod(lambda value: float(value) * float(getattr(android_views, "density", 1.0) or 1.0))
    text_utils = find("android.text.TextUtils")
    if isinstance(text_utils, type):
        def ellipsize(text, paint, avail, where=None, *args):
            value = str(text or "")
            try:
                if paint.measureText(value) <= float(avail):
                    return value
                while value and paint.measureText(value + "\u2026") > float(avail):
                    value = value[:-1]
            except Exception:
                return value
            return value + "\u2026"
        text_utils.ellipsize = staticmethod(ellipsize)
        text_utils.TruncateAt = getattr(text_utils, "TruncateAt", None)
    message = find("org.telegram.messenger.MessageObject")
    if isinstance(message, type):
        def peer_id(self):
            owner = getattr(self, "messageOwner", None)
            peer = getattr(owner, "peer_id", None)
            if peer is None:
                return 0
            for attr, sign in (("user_id", 1), ("chat_id", -1), ("channel_id", -1)):
                value = int(getattr(peer, attr, 0) or 0)
                if value:
                    return value * sign
            return 0
        message.getPeerId = peer_id
    application = find("org.telegram.messenger.ApplicationLoader")
    if isinstance(application, type):
        application.getMapsProvider = staticmethod(lambda *args: None)
    connections = getattr(tgnet_bridge, "ConnectionsManager", None)
    if isinstance(connections, type):
        connections.setAppPaused = lambda self, paused=False, *args: None


_install_members()


# exteraGram screens

class AppUtils(JavaObject):
    _java_name = "com.exteragram.messenger.utils.AppUtils"

    @staticmethod
    def logInternal(*args):
        return None

    @staticmethod
    def getClass(*args):
        return None

    @staticmethod
    def getGson():
        import json

        class _Gson:
            def toJson(self, value, *args):
                return json.dumps(value, default=lambda o: getattr(o, "__dict__", str(o)))

            def fromJson(self, text, *args):
                return json.loads(str(text))
        return _Gson()


class _SettingCellFactory(JavaObject):
    _java_name = "org.telegram.ui.SettingsActivity$SettingCell$Factory"

    @staticmethod
    def of(id: int, color: int, color2: int, icon: int, title, *args):
        import exd_java_more2
        item = exd_java_more2.UItem("settingscell", int(id), int(icon), str(title or ""))
        item.iconResId = int(icon)
        item.color = int(color)
        item.color2 = int(color2)
        if args and args[0] is not None:
            item.subtext = str(args[0])
        return item


class _SettingCell(android_views.FrameLayout):
    _java_name = "org.telegram.ui.SettingsActivity$SettingCell"
    Factory = _SettingCellFactory


class SettingsActivity(_LinkFragment):
    _java_name = "org.telegram.ui.SettingsActivity"
    _link = "tg://settings"
    SettingCell = _SettingCell


class _ColorPickerDelegate(JavaObject):
    _java_name = "org.telegram.ui.Components.ColorPicker$ColorPickerDelegate"

    def setColor(self, color, *args):
        return None


class ColorPicker(android_views.LinearLayout):
    _java_name = "org.telegram.ui.Components.ColorPicker"
    ColorPickerDelegate = _ColorPickerDelegate

    def __init__(self, context=None, has_menu=False, delegate=None, *args):
        super().__init__(context)
        self._delegate = delegate
        self._color = 0xff2196f3 - (1 << 32)
        self._field = android_views.EditText(context)
        self._field.setHint("#RRGGBB")
        self.addView(self._field)
        picker = self

        class _Watch(android_views.TextWatcher):
            def afterTextChanged(watch, text):
                value = str(text or "").strip().lstrip("#")
                if len(value) in (6, 8):
                    try:
                        number = int(value, 16)
                    except ValueError:
                        return
                    if len(value) == 6:
                        number |= 0xff000000
                    if number >= 1 << 31:
                        number -= 1 << 32
                    picker._color = number
                    target = getattr(picker._delegate, "setColor", None)
                    if callable(target):
                        try:
                            target(number, 0, True)
                        except TypeError:
                            target(number)
        try:
            self._field.addTextChangedListener(_Watch())
        except Exception:
            pass

    def setColor(self, color, *args):
        self._color = int(color)
        self._field.setText("#%06X" % (int(color) & 0xffffff))

    def getColor(self):
        return self._color

    def setType(self, *args):
        return None


class UniversalRecyclerView(RecyclerView):
    _java_name = "org.telegram.ui.Components.UniversalRecyclerView"

    def __init__(self, context=None, account=0, classGuid=0, fill=None, on_click=None, on_long_click=None, *args):
        super().__init__(context)
        self._fill_items = fill
        self._on_click = on_click
        self._items = []
        self.adapter = _UniversalAdapter(self)
        self._populate()

    def _populate(self):
        items = exd_java.ArrayList([])
        fill = self._fill_items
        callback = getattr(fill, "accept", fill)
        if callable(callback):
            try:
                callback(items, self.adapter)
            except TypeError:
                callback(items)
            except Exception:
                import traceback
                traceback.print_exc()
        self._items = list(items)
        try:
            self._list.removeAllViews()
        except Exception:
            pass
        holder = UniversalFragment(None)
        holder._context = None
        holder._list = self._list
        holder._click = lambda item, view, position: self._clicked(item, view, position)
        for position, item in enumerate(self._items):
            view = holder._make(item, position)
            if view is not None:
                self._list.addView(view)

    def _fill(self):
        self._populate()

    def _clicked(self, item, view, position):
        target = self._on_click
        call = getattr(target, "run", None) or getattr(target, "accept", None) or target
        if callable(call):
            try:
                call(item, view, position, 0, 0)
            except TypeError:
                call(item)

    def getAdapter(self):
        return self.adapter


# Media formats

class MediaFormat(JavaObject):
    _java_name = "android.media.MediaFormat"
    KEY_MIME = "mime"
    KEY_DURATION = "durationUs"
    KEY_WIDTH = "width"
    KEY_HEIGHT = "height"
    KEY_SAMPLE_RATE = "sample-rate"
    KEY_CHANNEL_COUNT = "channel-count"
    KEY_BIT_RATE = "bitrate"
    KEY_FRAME_RATE = "frame-rate"
    KEY_ROTATION = "rotation-degrees"
    MIMETYPE_AUDIO_AAC = "audio/mp4a-latm"
    MIMETYPE_VIDEO_AVC = "video/avc"

    def __init__(self, values=None):
        self._values = dict(values or {})

    @staticmethod
    def createAudioFormat(mime, rate, channels):
        return MediaFormat({"mime": mime, "sample-rate": int(rate), "channel-count": int(channels)})

    @staticmethod
    def createVideoFormat(mime, width, height):
        return MediaFormat({"mime": mime, "width": int(width), "height": int(height)})

    def containsKey(self, key):
        return key in self._values

    def getString(self, key, default=None):
        value = self._values.get(key, default)
        return None if value is None else str(value)

    def getInteger(self, key, default=0):
        return int(self._values.get(key, default) or 0)

    def getLong(self, key, default=0):
        return int(self._values.get(key, default) or 0)

    def getFloat(self, key, default=0.0):
        return float(self._values.get(key, default) or 0.0)

    def setString(self, key, value):
        self._values[key] = value

    setInteger = setString
    setLong = setString
    setFloat = setString

    def toString(self):
        return str(self._values)


class MediaExtractor(JavaObject):
    _java_name = "android.media.MediaExtractor"
    SEEK_TO_CLOSEST_SYNC = 2
    SEEK_TO_NEXT_SYNC = 1
    SEEK_TO_PREVIOUS_SYNC = 0

    def __init__(self, *args):
        self._tracks = []
        self._selected = -1

    def setDataSource(self, *args):
        import json
        import _extera
        source = args[-1] if args else None
        if len(args) >= 2 and not isinstance(args[0], str):
            source = args[1]
        path = _path_from(source)
        try:
            info = json.loads(_extera.media_info(path, "") or "{}")
        except Exception:
            info = {}
        duration = int(float(info.get("duration_ms") or 0) * 1000)
        mime = str(info.get("mime") or "")
        tracks = []
        if info.get("type") == "video":
            tracks.append(MediaFormat({"mime": "video/avc" if "mp4" in mime else mime, "durationUs": duration,
                                       "width": int(info.get("width") or 0), "height": int(info.get("height") or 0)}))
            if info.get("audio"):
                tracks.append(MediaFormat({"mime": "audio/mp4a-latm", "durationUs": duration}))
        elif info.get("type") == "audio" or mime.startswith("audio/"):
            tracks.append(MediaFormat({"mime": mime or "audio/mpeg", "durationUs": duration}))
        elif info.get("type") == "image":
            tracks.append(MediaFormat({"mime": mime, "width": int(info.get("width") or 0),
                                       "height": int(info.get("height") or 0)}))
        self._tracks = tracks

    def getTrackCount(self):
        return len(self._tracks)

    def getTrackFormat(self, index):
        return self._tracks[int(index)]

    def selectTrack(self, index):
        self._selected = int(index)

    def unselectTrack(self, index):
        self._selected = -1

    def getSampleTrackIndex(self):
        return self._selected

    def readSampleData(self, *args):
        return -1

    def advance(self):
        return False

    def getSampleTime(self):
        return -1

    def seekTo(self, *args):
        return None

    def release(self):
        self._tracks = []


class AudioTrack(JavaObject):
    _java_name = "android.media.AudioTrack"
    MODE_STATIC = 0
    MODE_STREAM = 1
    PLAYSTATE_STOPPED = 1
    PLAYSTATE_PAUSED = 2
    PLAYSTATE_PLAYING = 3
    STATE_INITIALIZED = 1
    WRITE_BLOCKING = 0
    _ids = [0]

    def __init__(self, stream=3, rate=44100, channels=4, encoding=2, buffer=0, mode=1, *args):
        if not isinstance(rate, (int, float)):
            rate = 44100
        self._rate = int(rate)
        self._channels = 2 if int(channels or 0) == 12 else 1
        self._width = 1 if int(encoding or 2) == 3 else 2
        self._data = bytearray()
        self._state = AudioTrack.PLAYSTATE_STOPPED
        AudioTrack._ids[0] += 1
        self._player = None

    @staticmethod
    def getMinBufferSize(rate, channels, encoding):
        return 4096

    def write(self, data, offset=0, size=None, *args):
        chunk = bytes(data or b"")
        if size is not None:
            chunk = chunk[int(offset):int(offset) + int(size)]
        self._data.extend(chunk)
        if self._state == AudioTrack.PLAYSTATE_PLAYING:
            self._flush()
        return len(chunk)

    def _flush(self):
        if not self._data:
            return
        import tempfile
        path = os.path.join(tempfile.gettempdir(), "exd_audiotrack_%d_%d.wav" % (id(self), len(self._data)))
        with wave.open(path, "wb") as handle:
            handle.setnchannels(self._channels)
            handle.setsampwidth(self._width)
            handle.setframerate(self._rate)
            handle.writeframes(bytes(self._data))
        self._data = bytearray()
        self._player = MediaPlayer()
        self._player.setDataSource(path)
        self._player.start()

    def play(self):
        self._state = AudioTrack.PLAYSTATE_PLAYING
        self._flush()

    def pause(self):
        self._state = AudioTrack.PLAYSTATE_PAUSED
        if self._player is not None:
            self._player.pause()

    def stop(self):
        self._state = AudioTrack.PLAYSTATE_STOPPED
        if self._player is not None:
            self._player.stop()

    def flush(self):
        self._data = bytearray()

    def release(self):
        self.stop()

    def getPlayState(self):
        return self._state

    def getState(self):
        return AudioTrack.STATE_INITIALIZED

    def getSampleRate(self):
        return self._rate

    def setVolume(self, value):
        if self._player is not None:
            self._player.setVolume(value)
        return 0


_register = [
    Throwable, JavaException, RuntimeException, IllegalStateException, IllegalArgumentException,
    NullPointerException, IndexOutOfBoundsException, UnsupportedOperationException, NumberFormatException,
    InterruptedException, SecurityException, ClassNotFoundException, NoSuchMethodException,
    NoSuchFieldException, JSONException, TimeZone, ContentValues, OpenableColumns, HandlerThread,
    EditorInfo, _Alignment, Layout, StaticLayout, StaticLayout.Builder, PasswordTransformationMethod,
    CharacterStyle, AutoTransition, ChangeBounds, Fade, TransitionSet, TransitionManager, LayoutTransition,
    _FrameCallback, Choreographer, StrictMode, StrictMode.ThreadPolicy, StrictMode.VmPolicy, InsetDrawable,
    PathShape, ShapeDrawable, ClipDrawable, KeyguardManager, AudioFormat, _BrowserProgress,
    AnimatedEmojiDrawable, TextCell, TextSettingsCell, TextDetailSettingsCell, TextCheckCell, EditTextCell,
    UserCell, RadialProgressView, AltSeekbar, NumberPicker, ContactsController, TranslateController,
    Dialog, AndroidAlertDialog, _AndroidAlertBuilder, ProgressDialog, AlertsCreator, AvatarDrawable,
    RippleDrawable, SimpleTextView, AnimatedTextView, EditTextCaption, CheckBox2, CheckBoxCell, RadioColorCell,
    HeaderCell, StickerImageView, RLottieImageView, ButtonWithCounterView, ChatMessageCell, PopupWindow,
    ActionBarPopupWindow, ViewTreeObserver, BaseFragment, ImageLoader, ImageReceiver, ShareAlert,
    MediaPlayer, MediaPlayer.OnPreparedListener, MediaPlayer.OnCompletionListener, MediaPlayer.OnErrorListener,
    MediaPlayer.OnVideoSizeChangedListener, HeaderSetting, _UniversalFragmentDelegate, _UniversalAdapter,
    UniversalFragment, _ViewHolder, _RecyclerLayoutParams, _RecyclerAdapter, _LayoutManager, _GridLayoutManager,
    RecyclerView, MimeTypeMap, CookieManager, WebStorage, URLEncoder, URLDecoder, Scanner, Files, Html, Linkify,
    DigitsKeyListener, URLSpanNoUnderline, URLSpanUserMention, TextStyleSpan, QuoteSpan, ColoredImageSpan,
    ClickableSpan, RelativeLayout, RelativeLayout.LayoutParams, ImageButton, AppCompatImageView,
    AndroidNumberPicker, _Animation, AlphaAnimation, TranslateAnimation, ScaleAnimation, RotateAnimation,
    ScaleStateListAnimator, PointF, DashPathEffect, PropertyValuesHolder, TransitionDrawable, ThumbnailUtils,
    _TimeSetListener, TimePickerDialog, ClipDescription, AlarmManager, SessionsActivity, CacheControlActivity,
    TopicsFragment, ProxyController, StickersAlert, ArticleViewer, TranslateAlert2, Iterable, Application,
    _MeasureSpec, _ScaleType, _MentionsAdapter, _DialogsSearchAdapter, BasePill, WeatherPill, _PillCreator,
    _PillInfo, PillStackConfig, PillRegistry, AppUtils, SettingsActivity, _SettingCell, _SettingCellFactory, _ColorPickerDelegate, ColorPicker,
    UniversalRecyclerView, MediaFormat, MediaExtractor, AudioTrack,
]
exd_java._register(*_register)
for _alias, _target in (("org.telegram.messenger.Browser", getattr(_compat, "_Browser", None)),
                       ("org.telegram.messenger.LaunchActivity", getattr(_compat, "_LaunchActivity", None)),
                       ("android.text.Spannable", exd_java.String), ("android.text.Editable", exd_java.String)):
    if isinstance(_target, type):
        exd_java._CLASSES[_alias] = _target
