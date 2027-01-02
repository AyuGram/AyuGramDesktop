import json

import _extera
import _compat
import android_views as av
import exd_android
import exd_context
import exd_java
import exd_java_more2 as m2
import exd_java_more4 as m4
import exd_java_more5 as m5
import exd_view_ext as vx


# Layout

_RULES = {10: 0x30, 12: 0x50, 20: 0x03, 9: 0x03, 21: 0x05, 11: 0x05, 13: 0x11, 15: 0x10, 14: 0x01}


class RelativeParams(av.FrameLayout.LayoutParams if hasattr(av.FrameLayout, "LayoutParams") else av.LayoutParams):
    _java_name = "android.widget.RelativeLayout$LayoutParams"

    def __init__(self, width=-2, height=-2, *args):
        av.LayoutParams.__init__(self, width, height)
        self.rules = {}

    def addRule(self, verb, subject=-1):
        self.rules[int(verb)] = subject
        self.gravity = 0
        for rule in self.rules:
            self.gravity |= _RULES.get(rule, 0)

    def removeRule(self, verb):
        rest = dict(self.rules)
        rest.pop(int(verb), None)
        self.rules, self.gravity = {}, None
        for rule, subject in rest.items():
            self.addRule(rule, subject)

    def getRule(self, verb):
        return self.rules.get(int(verb), 0)

    def getRules(self):
        return [self.rules.get(i, 0) for i in range(22)]


def _relative_add(original):
    def add(self, child, *args):
        params = next((a for a in args if isinstance(a, RelativeParams)), None) or getattr(child, "_exd_params", None)
        if isinstance(params, RelativeParams):
            for verb, side, size in ((3, 1, 1), (1, 0, 0), (17, 0, 0)):
                subject = params.rules.get(verb)
                other = self.findViewById(subject) if isinstance(subject, int) and subject > 0 else None
                if other is not None:
                    base = getattr(vx._params_of(other), "margins", [0, 0, 0, 0])
                    params.margins[side] += int(vx._measure(other)[size] + base[side])
        return original(self, child, *args)
    return add


# Sheets

def _sheet_background(self, color):
    self._exd_back = int(color)
    if self._custom is not None and self._custom.getBackground() is None:
        self._custom.setBackgroundColor(self._exd_back)


def _sheet_view(original):
    def set_view(self, view, *args):
        original(self, view, *args)
        color = self.__dict__.get("_exd_back")
        if color is not None and view is not None and view.getBackground() is None:
            view.setBackgroundColor(color)
    return set_view


def _sheet_padding(side):
    def apply(self, value):
        self.__dict__.setdefault("_exd_edges", {})[side] = bool(value)
    return apply


def _sheet_show(original):
    def show(self, *args):
        view, edges = self._custom, self.__dict__.get("_exd_edges") or {}
        if view is not None and not self.__dict__.get("_exd_edged"):
            self._exd_edged = True
            pad = vx._padding(view)
            top = av.dp(8) if edges.get("top") else 0
            bottom = av.dp(8) if edges.get("bottom") else 0
            if top or bottom:
                view.setPadding(pad[0], pad[1] + top, pad[2], pad[3] + bottom)
        return original(self, *args)
    return show


# Text drawables

def _compound(self, *args):
    drawables = list(args[:4]) + [None] * (4 - len(args[:4]))
    self._exd_compound = [m2.drawable_by_name(d) if isinstance(d, str) and d else d or None for d in drawables]
    _compound_show(self)


def _compound_show(self):
    images = []
    for drawable in self.__dict__.get("_exd_compound") or ():
        if drawable is None:
            images.append(0)
            continue
        getter = getattr(drawable, "getBitmap", None)
        bitmap = getter() if callable(getter) else getattr(drawable, "bitmap", None)
        if bitmap is None and callable(getattr(drawable, "draw", None)):
            size = [int(getattr(drawable, n, lambda: 0)() or 0) for n in ("getIntrinsicWidth", "getIntrinsicHeight")]
            width, height = (v if v > 0 else av.dp(20) for v in size)
            bitmap = av.Bitmap(width, height)
            drawable.setBounds(0, 0, width, height)
            drawable.draw(av.Canvas(bitmap))
        if bitmap is None:
            images.append(0)
            continue
        bitmap._render()
        images.append(int(bitmap._id or 0))
        self.__dict__.setdefault("_exd_compound_bitmaps", []).append(bitmap)
    vx._state(self, "compound", images + [int(self.__dict__.get("_exd_compound_padding", 0))])


def _compound_padding(self, value):
    self._exd_compound_padding = int(value)
    if self.__dict__.get("_exd_compound"):
        _compound_show(self)


# Web

class _Results:
    def __init__(self, view):
        self.view, self.waiting, self.next = view, {}, 0

    def done(self, ident, value):
        callback = self.waiting.pop(int(ident), None)
        run = getattr(callback, "onReceiveValue", callback)
        if callable(run):
            from android_utils import safe_call
            safe_call(run, value)


_EVAL = """(function(){var r;try{r=(0,eval)(%s);r=r===undefined?"null":JSON.stringify(r)}catch(e){r="null"}
exdResults.done(%d,r===undefined?"null":r)})()"""


def _evaluate(self, script, callback=None):
    if callback is None:
        if self._app is not None:
            self._app.eval(str(script))
        return
    results = self.__dict__.get("_exd_results")
    if results is None:
        results = self._exd_results = _Results(self)
        self.addJavascriptInterface(results, "exdResults")
    if self._app is None:
        run = getattr(callback, "onReceiveValue", callback)
        run("null") if callable(run) else None
        return
    results.next += 1
    results.waiting[results.next] = callback
    self._app.eval(_EVAL % (json.dumps(str(script)), results.next))


def _load(original):
    def load(self, url, *args):
        if not str(url or "").startswith("javascript:"):
            history = self.__dict__.setdefault("_exd_history", [])
            del history[self.__dict__.get("_exd_place", -1) + 1:]
            history.append(str(url))
            self._exd_place = len(history) - 1
        return original(self, url, *args)
    return load


def _travel(step):
    def go(self):
        place, history = self.__dict__.get("_exd_place", -1), self.__dict__.get("_exd_history") or []
        if 0 <= place + step < len(history):
            self._exd_place = place + step
            self._url, self._html = history[self._exd_place], None
            self._refresh()
    return go


def _can(step):
    return lambda self: 0 <= self.__dict__.get("_exd_place", -1) + step < len(self.__dict__.get("_exd_history") or ())


def _clear_history(self):
    history = self.__dict__.get("_exd_history") or []
    if history:
        self._exd_history, self._exd_place = [history[self._exd_place]], 0


def _clear_cache(self, *args):
    _evaluate(self, "caches.keys().then(function(k){k.forEach(function(n){caches.delete(n)})})")


# Intents

class CanceledException(Exception):
    _java_name = "android.app.PendingIntent$CanceledException"


def _pending_cancel(self):
    self._exd_canceled = True


def _pending_send(original):
    def send(self, *args):
        if self.__dict__.get("_exd_canceled"):
            raise CanceledException()
        return original(self, *args)
    return send


# System

def _kill(*args):
    import exd_more7
    exd_more7.show_toast(exd_more7._WORDS["restart"] if exd_more7._word("Undo") != "Undo"
                         else "Restart exDesktop to apply the changes", icon="info", duration=5000)


def _log_internal(*args):
    import android_utils
    android_utils.log(" ".join(str(a) for a in args))


def _app_class(name, *args):
    return _compat.java_class(str(name))


_clip_listeners = []


def _clip_set(original):
    def set_clip(self, clip):
        original(self, clip)
        for listener in list(_clip_listeners):
            av.call_listener(listener, "onPrimaryClipChanged")
    return set_clip


def _linkify(view, mask=1, *args):
    import re
    text = str(view.getText() if hasattr(view, "getText") else view)
    found = re.search(r"(https?://|t\.me/|www\.)\S+|[\w.]+@[\w.]+\.\w+", text)
    if found is None or not hasattr(view, "setOnClickListener"):
        return found is not None
    link = found.group(0)
    if "@" in link and "/" not in link:
        link = "mailto:" + link
    elif not link.startswith("http"):
        link = "https://" + link
    view.setTextColor(av.theme_color("windowActiveTextFg"))
    view.setOnClickListener(lambda *a: _extera.open_url(link))
    return True


# Stickers

def _document_input(document):
    return exd_java._tl("TL_inputDocument", id=document.id, access_hash=document.access_hash,
                        file_reference=getattr(document, "file_reference", b"") or b"")


def _save_recent(name):
    def save(self, *args):
        document = next((a for a in args if hasattr(a, "access_hash") and hasattr(a, "mime_type")), None)
        unsave = next((a for a in reversed(args) if isinstance(a, bool)), False)
        if document is None:
            return
        import client_utils
        request = exd_java._tl(name, id=_document_input(document), unsave=unsave)
        if request is not None:
            client_utils.send_request(request, lambda *a: None)
    return save


def _load_stickers(self, *args):
    import threading
    threading.Thread(target=self.getStickerSets, daemon=True).start()


# Buttons

def _sub_text(self, text, *args):
    main = self.__dict__.setdefault("_exd_main", str(self.getText() or ""))
    m5.android_views.Button.setText(self, main + ("\n" + str(text) if text else ""))


def _main_text(self, text, *args):
    self._exd_main = str(text or "")
    m5.android_views.Button.setText(self, self._exd_main)


def _round(self, value=True):
    drawable = av.GradientDrawable()
    drawable.setColor(av.theme_color("activeButtonBg"))
    drawable.setCornerRadius(av.dp(24 if value else 8))
    self.setBackground(drawable)


def _color(context, value, *args):
    return exd_context.Resources().getColor(value)


def _drawable(context, value, *args):
    return m2.drawable_by_name(exd_context._resolve_res(value))


def _follow(self, value):
    self._exd_follow = bool(value)


def install():
    m5.RelativeLayout.LayoutParams = RelativeParams
    exd_java._CLASSES[RelativeParams._java_name] = RelativeParams
    m5.RelativeLayout.addView = _relative_add(m5.RelativeLayout.addView)
    sheet = av.BottomSheet
    sheet.setBackgroundColor = _sheet_background
    sheet.setCustomView = sheet.setContentView = _sheet_view(sheet.setCustomView)
    sheet.setApplyTopPadding, sheet.setApplyBottomPadding = _sheet_padding("top"), _sheet_padding("bottom")
    sheet.show = _sheet_show(sheet.show)
    text = av.TextView
    for name in ("setCompoundDrawables", "setCompoundDrawablesWithIntrinsicBounds", "setCompoundDrawablesRelative",
                 "setCompoundDrawablesRelativeWithIntrinsicBounds"):
        setattr(text, name, _compound)
    text.setCompoundDrawablePadding = _compound_padding
    text.getCompoundDrawablePadding = lambda self: self.__dict__.get("_exd_compound_padding", 0)

    import exd_webview
    web = exd_webview.WebView
    web.evaluateJavascript, web.loadUrl = _evaluate, _load(web.loadUrl)
    web.goBack, web.goForward, web.canGoBack, web.canGoForward = _travel(-1), _travel(1), _can(-1), _can(1)
    web.clearHistory, web.clearCache = _clear_history, _clear_cache
    m2.PendingIntent.cancel, m2.PendingIntent.send = _pending_cancel, _pending_send(m2.PendingIntent.send)
    exd_java._CLASSES[CanceledException._java_name] = CanceledException

    import exd_more7
    exd_more7._WORDS["restart"] = "Для применения изменений требуется перезапуск exDesktop"
    process = exd_java.lookup("android.os.Process")
    process.killProcess = process.sendSignal = staticmethod(_kill)
    for utils in (m5.AppUtils, m2.AppUtils):
        utils.logInternal = staticmethod(_log_internal)
        utils.getClass = staticmethod(_app_class)
    board = exd_android.ClipboardManager
    board.setPrimaryClip = _clip_set(board.setPrimaryClip)
    board.addPrimaryClipChangedListener = lambda self, value: _clip_listeners.append(value)
    board.removePrimaryClipChangedListener = lambda self, value: value in _clip_listeners and _clip_listeners.remove(value)
    linkify = exd_java.lookup("android.text.util.Linkify")
    linkify.addLinks = staticmethod(_linkify)
    media = m2.MediaDataController
    media.addRecentSticker = _save_recent("TL_messages_saveRecentSticker")
    media.addRecentGif = _save_recent("TL_messages_saveGif")
    media.loadStickers = _load_stickers
    button = m5.ButtonWithCounterView
    button.setText, button.setSubText, button.setRound = _main_text, _sub_text, _round
    compat = m2.ContextCompat
    compat.getColor, compat.getDrawable = staticmethod(_color), staticmethod(_drawable)
    install_rest()


# Rest

def _cover_file(self):
    import os
    path = self._file()
    if not path or not os.path.isfile(path):
        return None
    target = os.path.join(str(_compat._ApplicationLoader.getCacheDirFixed()),
                          "exd_cover_%x.png" % (hash(path) & 0xFFFFFFFF))
    if not os.path.isfile(target):
        _extera.media_info(path, target)
    return exd_java.File(target) if os.path.isfile(target) else None


def _cover(self):
    file = _cover_file(self)
    return exd_android.BitmapFactory.decodeFile(str(file.getAbsolutePath())) if file is not None else None


def _by_tag(self, tag):
    import exd_more8
    root = exd_more8._FIELDS["org.telegram.ui.ActionBar.ActionBar"]["titleTextView"].find()
    return root.findViewWithTag(tag) if root is not None else None


def _document(self):
    media = getattr(getattr(self.message, "messageOwner", None), "media", None)
    return getattr(media, "document", None)


def _menu_view(self, view, *args):
    self._extra = self.__dict__.get("_extra", [])
    self._extra.append(view)
    import exd_more8
    header = exd_more8._FIELDS["org.telegram.ui.ActionBar.ActionBar"]["titleTextView"].find()
    if header is not None:
        params = av.FrameLayout.LayoutParams(-2, -2, 0x15) if hasattr(av.FrameLayout, "LayoutParams") \
            else av.LayoutParams(-2, -2, 0x15)
        params.setMargins(0, 0, av.dp(230), 0)
        header.addView(view, params)


def install_rest():
    import exd_more6
    import exd_more8
    import exd_player
    import extera_host
    exd_more6.AudioInfo.getCoverFile, exd_more6.AudioInfo.getCover = _cover_file, _cover
    exd_more6.AudioInfo.getSmallCover = _cover
    bar = m2.ActionBar
    bar.findViewWithTag = _by_tag
    bar.subtitleTextView = exd_more8.ClientField()
    bar.getSubtitleTextView = lambda self: None
    exd_player.ActionBarMenuItem.addView = _menu_view
    header = exd_player.ChatAvatarContainer
    for name in ("timeItem", "titleTextLargerCopyView", "subtitleTextLargerCopyView"):
        if not hasattr(header, name):
            setattr(header, name, None)
    extera_host._ChatMessageCell.documentAttach = property(_document)
    notes = m2.NotificationsController
    notes.pushMessages = property(lambda self: exd_java.ArrayList())
    settings = exd_java.lookup("com.exteragram.messenger.ExteraConfig")
    if isinstance(settings, type):
        for name in ("getNewNavigationBarStyle", "getNewSwitchStyle", "getNewSliderStyle", "getNewLoadingStyle",
                     "getNewChatHeaderStyle", "getForceSnow"):
            if name not in vars(settings):
                setattr(settings, name, staticmethod(lambda *args: False))
    pages = exd_java.lookup("com.exteragram.messenger.plugins.ui.PluginsActivity")
    if isinstance(pages, type):
        pages.actionBar = property(lambda self: self.__dict__.setdefault("_exd_bar", m2.ActionBar()))
        pages.getActionBar = lambda self: self.actionBar


# Smooth values

class AnimatedFloat(exd_java.JavaObject):
    _java_name = "org.telegram.ui.Components.AnimatedFloat"
    _kind = "float"

    def __init__(self, *args):
        numbers = [a for a in args if isinstance(a, (int, float)) and not isinstance(a, bool)]
        self._parent = next((a for a in args if hasattr(a, "invalidate")), None)
        self._curve = next((a for a in args if hasattr(a, "getInterpolation")), None)
        self._duration = int(numbers[-1]) if numbers else 200
        self._value = self._target = numbers[0] if len(numbers) > 1 else 0
        self._from, self._start, self._first = self._value, 0.0, True

    def setDuration(self, value):
        self._duration = int(value)
        return self

    def getDuration(self):
        return self._duration

    def set(self, value, force=False):
        import time
        import exd_more7
        value = (1.0 if value else 0.0) if isinstance(value, bool) else value
        now = time.monotonic()
        if force or self._first or self._duration <= 0:
            self._first, self._value, self._target = False, value, value
            return value
        if value != self._target:
            self._from, self._target, self._start = self._value, value, now
        part = min(1.0, (now - self._start) * 1000 / self._duration)
        if part < 1.0:
            eased = exd_more7._curve(self._curve, part) if self._curve is not None else exd_more7._smooth(part)
            self._value = exd_more7._blend(self._from, self._target, eased, self._kind)
            if self._parent is not None:
                self._parent.invalidate()
        else:
            self._value = self._target
        return self._value

    force = lambda self, value: self.set(value, True)

    def get(self):
        return self._value

    def getTargetValue(self):
        return self._target

    def isInProgress(self):
        return self._value != self._target

    def setParent(self, view):
        self._parent = view


class AnimatedColor(AnimatedFloat):
    _java_name = "org.telegram.ui.Components.AnimatedColor"
    _kind = "argb"


for _cls in (AnimatedFloat, AnimatedColor):
    exd_java._CLASSES[_cls._java_name] = _cls


# Small gaps

def _avatar_draw(self, canvas):
    left, top, right, bottom = self.__dict__.get("_exd_bounds", (0, 0, 0, 0))
    width, height = (right - left) or canvas.getWidth(), (bottom - top) or canvas.getHeight()
    side = min(width, height)
    paint = av.Paint(1)
    paint.setColor(self.getColor())
    canvas.drawCircle(left + width / 2, top + height / 2, side / 2, paint)
    paint.setColor(-1)
    paint.setTextSize(side * 0.4)
    paint.setTextAlign(av.Paint.Align.CENTER)
    canvas.drawText(self.getInitials(), left + width / 2, top + height / 2 + side * 0.14, paint)


def _bar_view(self, view, *args):
    import exd_more8
    header = exd_more8._FIELDS["org.telegram.ui.ActionBar.ActionBar"]["titleTextView"].find()
    if header is not None:
        header.addView(view, *args)


def _install_gaps():
    import exd_player
    import tgnet_bridge
    m5.AvatarDrawable.draw = _avatar_draw
    m2.ActionBar.addView = _bar_view
    m2.ActionBar.getOccupyStatusBar = lambda self: False
    exd_java.MotionEvent.getPressure = lambda self, *args: 1.0
    options = exd_java.lookup("org.telegram.ui.Components.ItemOptions")
    if isinstance(options, type) and "addGap" not in vars(options):
        options.addGap = lambda self, *args: self
    for cls in (tgnet_bridge.ChatActivity, exd_java.lookup("org.telegram.ui.ActionBar.BaseFragment")):
        cls.getThemedColor = lambda self, key: av.theme_color(m2.Theme.__dict__.get(key, key)
                                                              if hasattr(m2, "Theme") else key)
    av._Theme.isCurrentThemeMonet = staticmethod(lambda: False)
    exd_player.ActionBarMenuItem.setText = lambda self, text: self.setContentDescription(text)


_rest = install_rest


def install_rest():
    _rest()
    _install_gaps()
