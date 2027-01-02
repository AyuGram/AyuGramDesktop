import threading
import time

import _extera
import _compat
import android_views as av
import exd_java
import exd_java_more2 as m2
import exd_java_more5 as m5
import exd_more7
import exd_ui
import exd_view_ext as vx
import tgnet_bridge
from exd_java import JavaObject


# Client views

class ClientView(av.LinearLayout):
    _java_name = "android.view.ViewGroup"

    def __init__(self, element):
        av.LinearLayout.__init__(self, None)
        self._exd_element = element
        self._exd_tokens = {}
        self._live = True

    def _apply(self, op):
        element, name, value = self._exd_element, op.get("op"), op.get("value")
        if name == "visibility":
            element.change(visible=value == 0)
        elif name == "alpha":
            element.set_opacity(value)
        elif name in ("translation_x", "translation_y"):
            state = self.__dict__.setdefault("_exd_shift", {"dx": 0, "dy": 0})
            state["dx" if name.endswith("x") else "dy"] = int(value)
            element.shift(**state)
        elif name == "text":
            element.set_text(value)
        elif name == "enabled":
            element.change(enabled=bool(value))
        elif name == "text_color":
            element.set_color(value)
        elif name == "tooltip":
            element.change(tooltip=str(value or ""))
        elif name == "params":
            size = {key: op[short] for key, short in (("width", "w"), ("height", "h")) if (op.get(short) or 0) > 0}
            if size:
                element.resize(**size)
        elif name == "bg":
            self._paint_background(value)
        elif name in ("touchable", "clickable", "long_clickable"):
            self._watch(name, bool(value))
        elif name in ("layout_watch", "focus_watch", "bring_to_front", "canvas"):
            return
        else:
            raise _compat.UnsupportedOperationException("%s of a client element" % name)

    def _paint_background(self, data):
        old = self._exd_tokens.pop("bg", None)
        if old is not None:
            old.cancel()
        if not data or "color" not in data:
            return
        color, radius = int(data["color"]), float(data.get("radius") or 0)
        self._exd_tokens["bg"] = self._exd_element.paint(lambda p, e: p.fill(color, radius), "before")

    def _watch(self, name, value):
        old = self._exd_tokens.pop(name, None)
        if old is not None:
            old.cancel()
        if value and name != "touchable":
            event = "press"
            method = self.performClick if name == "clickable" else self.performLongClick
            self._exd_tokens[name] = self._exd_element.on(event, lambda element, data: bool(method()))

    def _size(self):
        try:
            return self._exd_element.refresh()
        except exd_ui.UiError:
            return None

    def getWidth(self):
        found = self._size()
        return found.width if found else 0

    def getHeight(self):
        found = self._size()
        return found.height if found else 0

    getMeasuredWidth, getMeasuredHeight = getWidth, getHeight

    def getX(self):
        found = self._size()
        return float(found.x) if found else 0.0

    def getY(self):
        found = self._size()
        return float(found.y) if found else 0.0

    def getLeft(self):
        return int(self.getX())

    def getTop(self):
        return int(self.getY())

    def getText(self):
        found = self._size()
        return vx.JText(found.text if found else "", self)

    def getVisibility(self):
        found = self._size()
        return 0 if found is not None and found.visible else 8

    def getParent(self):
        try:
            parent = self._exd_element.parent()
        except exd_ui.UiError:
            return None
        return client_view(parent) if parent is not None else None

    def _inserted(self):
        return [entry["view"] for entry in self._children]

    def getChildCount(self):
        return len(self._natives()) + len(self._children)

    def _natives(self):
        try:
            return self._exd_element.children()
        except exd_ui.UiError:
            return []

    def getChildAt(self, index):
        found = self._natives()
        if 0 <= index < len(found):
            return client_view(found[index])
        own = self._inserted()
        index -= len(found)
        return own[index] if 0 <= index < len(own) else None

    def addView(self, child, *args):
        params = next((a for a in args if not isinstance(a, int)), None) or vx._params_of(child)
        width, height = vx._measure(child)
        outer = self._exd_element.refresh()
        if getattr(params, "width", -2) == -1:
            width = outer.width
        if getattr(params, "height", -2) == -1:
            height = outer.height
        gravity = int(getattr(params, "gravity", 0) or 0)
        margins = getattr(params, "margins", None) or [0, 0, 0, 0]
        x, y = margins[0], margins[1]
        if gravity & 7 == 5:
            x = outer.width - width - margins[2]
        elif gravity & 7 == 1:
            x = (outer.width - width) // 2
        if gravity & 0x70 == 0x50:
            y = outer.height - height - margins[3]
        elif gravity & 0x70 == 0x10:
            y = (outer.height - height) // 2
        child._exd_client = self._exd_element.insert(child, x, y, width, height)
        self._children.append({"view": child, "params": params})
        child._parent = self

    def removeView(self, child):
        for entry in list(self._children):
            if entry["view"] is child:
                self._children.remove(entry)
                child._parent = None
                child._exd_client.remove()
                return
        if isinstance(child, ClientView):
            child.setVisibility(8)

    def performClick(self):
        if self._click is not None:
            av._fire_click(self)
            return True
        self._exd_element.click()
        return True

    def invalidate(self, *args):
        self._exd_element.update()

    postInvalidate = requestLayout = invalidate

    def __repr__(self):
        return "<ClientView %r>" % self._exd_element


_views = {}


def client_view(element):
    if element is None:
        return None
    key = (exd_ui._owner(), element.id)
    found = _views.get(key)
    if found is None:
        found = _views[key] = ClientView(element)
    return found


def forget(owner):
    for key in [key for key in _views if key[0] == owner]:
        del _views[key]


def _on_main():
    native = getattr(_extera, "is_main_thread", None)
    return native is None or bool(native())


class ClientField:
    def __init__(self, *queries):
        self.queries = queries

    def find(self):
        import extera_host
        if not extera_host.owner_now():
            return None
        for query in self.queries:
            query = dict(query) if isinstance(query, dict) else {"cls": query}
            try:
                found = exd_ui.find(query.pop("cls"), **query)
            except (exd_ui.UiError, PermissionError):
                return None
            if found is not None:
                return client_view(found)
        return None

    def __get__(self, instance, owner=None):
        return self if instance is None else self.find()


def _getter(field):
    return lambda self, *args: field.find()


_CHAT_LIST, _DIALOG_LIST = ClientField("HistoryView::ListWidget"), ClientField("Dialogs::InnerWidget")
_BACK = ClientField({"cls": "IconButton", "text": "Go back"}, {"cls": "IconButton", "text": "Назад"})
_FIELDS = {
    "org.telegram.ui.ActionBar.ActionBar": {
        "backButtonImageView": _BACK, "getBackButton": _BACK,
        "titleTextView": ClientField("Info::Profile::TopBar", "HistoryView::TopBarWidget"),
        "getTitleTextView": ClientField("Info::Profile::TopBar", "HistoryView::TopBarWidget")},
    "org.telegram.ui.MainTabsActivity": {
        "tabsView": ClientField("Window::TabListLayout"), "tabs": ClientField("Window::TabListLayout"),
        "contentView": ClientField("MainWidget"), "viewPager": ClientField("MainWidget"), "fadeView": ClientField()},
    "org.telegram.ui.ChatActivity": {
        "topPanelLayout": ClientField("Ui::PinnedBar", "Ui::MessageBar"),
        "chatListView": _CHAT_LIST, "contentView": ClientField("HistoryView::ChatWidget"),
        "chatAttachAlert": ClientField(), "emojiStatusSpamHint": ClientField(),
        "getContentView": ClientField("HistoryView::ChatWidget")},
    "org.telegram.ui.DialogsActivity": {
        "passcodeItem": ClientField(), "filterTabsView": ClientField("Window::TabListLayout"),
        "contentView": ClientField("Dialogs::Widget"), "topPanelLayout": ClientField("Dialogs::TopBarSuggestion")},
    "org.telegram.ui.ProfileActivity": {
        "actionsView": ClientField("Ui::HorizontalFitContainer"), "topView": ClientField("Info::Profile::TopBar"),
        "nameTextView": ClientField("Ui::MarqueeLabel"), "chatRow": -1},
    "org.telegram.ui.ActionBar.BaseFragment": {
        "fragmentView": ClientField("MainWidget"), "getFragmentView": ClientField("MainWidget"),
        "listView": ClientField("Ui::ScrollArea")},
    "com.exteragram.messenger.plugins.ui.PluginsActivity": {"actionBar": ClientField(), "listView": ClientField()},
    "com.exteragram.messenger.plugins.ui.PluginSettingsActivity": {
        "fragmentView": ClientField("Ui::GenericBox"), "getFragmentView": ClientField("Ui::GenericBox"),
        "listView": ClientField("Ui::GenericBox"), "createSubFragmentCallback": None},
    "org.telegram.ui.Components.ChatActivityEnterView": {
        "attachLayout": ClientField({"cls": "IconButton", "text": "Add attachment"}),
        "getAttachButton": ClientField({"cls": "IconButton", "text": "Add attachment"}),
        "sendButtonContainer": ClientField("Ui::SendButton"), "audioVideoButtonContainer": ClientField("Ui::SendButton"),
        "textFieldContainer": ClientField("Ui::InputField"), "messageEditTextContainer": ClientField("Ui::InputField"),
        "emojiView": ClientField("ChatHelpers::TabbedPanel"), "botKeyboardView": ClientField("BotKeyboard"),
        "topView": ClientField("HistoryView::FieldHeader")},
}


def _fields():
    for name, members in _FIELDS.items():
        cls = exd_java.lookup(name)
        if not isinstance(cls, type):
            continue
        for member, value in members.items():
            existing = next((b.__dict__[member] for b in cls.__mro__ if member in b.__dict__), None)
            if existing is not None and not isinstance(existing, ClientField):
                continue
            setattr(cls, member, _getter(value) if member.startswith("get") and isinstance(value, ClientField) else value)


# Theme

_ALIASES = {"dialogBackground": "boxBg", "windowBackgroundWhite": "windowBg", "windowBackgroundGray": "windowBgOver",
            "windowBackgroundWhiteBlackText": "windowFg", "windowBackgroundWhiteGrayText": "windowSubTextFg"}


def _set_color(key, color, *args):
    name = str(key)
    name = _ALIASES.get(name, name)
    if not name or isinstance(key, int):
        raise _compat.UnsupportedOperationException("unknown theme color")
    exd_ui.styles.set("palette." + name, int(color))


class ResourcesProvider(JavaObject):
    _java_name = "org.telegram.ui.ActionBar.Theme$ResourcesProvider"

    def getColor(self, key):
        return m2.Theme.getColor(key) if hasattr(m2, "Theme") else av.theme_color(key)

    def getColorOrDefault(self, key):
        return self.getColor(key)

    def isDark(self):
        return bool(av._Theme.isCurrentThemeDark())


# Small classes

class PathInterpolator(JavaObject):
    _java_name = "android.view.animation.PathInterpolator"

    def __init__(self, *args):
        import exd_java_more4
        numbers = [float(v) for v in args]
        if len(numbers) not in (2, 4):
            raise _compat.UnsupportedOperationException("PathInterpolator(Path)")
        points = numbers if len(numbers) == 4 else [numbers[0] * 2 / 3, numbers[1] * 2 / 3,
                                                     (1 + 2 * numbers[0]) / 3, (1 + 2 * numbers[1]) / 3]
        self._curve = exd_java_more4.CubicBezierInterpolator(*points)

    def getInterpolation(self, value):
        return self._curve.getInterpolation(value)


class ActivityThread(JavaObject):
    _java_name = "android.app.ActivityThread"

    @staticmethod
    def currentApplication():
        return _compat._ApplicationLoader.applicationContext

    @staticmethod
    def currentPackageName():
        return "com.exteragram.messenger"


_scale = [1.0]


def _set_scale(value):
    _scale[0] = max(0.0, float(value))


def _scaled(original):
    def begin(self, run):
        length = self._duration
        if length > 0 and _scale[0] != 1.0:
            self._duration = int(length * _scale[0])
        try:
            return original(self, run)
        finally:
            if length > 0 and _scale[0] == 0.0:
                self._duration = length
    return begin


def _stacks():
    import sys
    import traceback
    names = {t.ident: t for t in threading.enumerate()}
    return exd_java.HashMap({names.get(k, k): traceback.extract_stack(v) for k, v in sys._current_frames().items()})


def _peer_dialog(peer):
    return tgnet_bridge._dialog_of(peer)


def _fragment_title(self):
    ident = getattr(self, "_dialog_id", 0)
    if ident:
        import json
        return str(json.loads(_extera.peer_info(int(ident)) or "{}").get("name") or "")
    return ""


def _traffic():
    import exd_system
    reader = getattr(exd_system, "traffic", None)
    return reader() if reader is not None else None


def _drawable(view, side, value):
    current = list(view.getCompoundDrawables() or (None, None, None, None))
    current[side] = m2.drawable_by_name(value) if isinstance(value, str) and value else value or None
    view.setCompoundDrawables(*current)


def _shown(state, convert):
    def apply(self, value, *args):
        vx._state(self, state, convert(value))
    return apply


def _elide(view, value=True):
    view.setEllipsize(None if value else "END")


def _extension(value, *args):
    import os
    name = str(getattr(value, "file_name_fixed", None) or getattr(value, "file_name", None) or "")
    if not name:
        for item in getattr(value, "attributes", ()) or ():
            name = str(getattr(item, "file_name", "") or name)
    text = os.path.splitext(name)[1].lstrip(".").lower()
    return text or str(getattr(value, "mime_type", "") or "").split("/")[-1].lower()


def _is_gif(message):
    media = getattr(getattr(message, "messageOwner", message), "media", None)
    document = getattr(media, "document", None)
    return bool(document is not None and str(getattr(document, "mime_type", "")) == "video/mp4" and any(
        type(a).__name__ == "TL_documentAttributeAnimated" for a in getattr(document, "attributes", ()) or ()))


@staticmethod
def _engine_path(plugin, *args):
    import extera_host
    ident = str(getattr(plugin, "id", plugin))
    record = extera_host._records.get(ident)
    return str(getattr(record, "path", "") or "") if record is not None else None


def _engine_setting(self, plugin, key, value, *args):
    import extera_host
    import plugin_settings
    ident = str(getattr(plugin, "id", plugin))
    if ident != extera_host.owner_now():
        raise PermissionError("settings of another plugin are not available")
    plugin_settings.set_setting(ident, str(key), value)


def _install_names():
    import android_utils
    import hook_utils
    if not hasattr(hook_utils, "log"):
        hook_utils.log = android_utils.log
    if not hasattr(android_utils, "jclass"):
        android_utils.jclass = _compat.java_class


def install():
    _install_names()
    _fields()
    av.GradientDrawable.shape = 0
    av.Paint.stroke_cap, av.Paint.stroke_join = av.Paint.Cap.BUTT, av.Paint.Join.MITER
    m2.UItem.iconColor = 0
    for theme in (av._Theme, m2.Theme if hasattr(m2, "Theme") else av._Theme):
        theme.setColor = staticmethod(_set_color)
        theme.ResourcesProvider = ResourcesProvider
    animator = exd_more7.ValueAnimator
    animator.setDurationScale = staticmethod(_set_scale)
    animator.getDurationScale = staticmethod(lambda: _scale[0])
    animator.sDurationScale = 1.0
    exd_more7.Animator._begin = _scaled(exd_more7.Animator._begin)
    thread = exd_java.lookup("java.lang.Thread")
    thread.getAllStackTraces = staticmethod(_stacks)
    messages = tgnet_bridge.MessagesController
    messages.getPeerDialogId = staticmethod(_peer_dialog)
    messages.promoDialogType, messages.promoDialogId, messages.promoDialog = 0, 0, None
    exd_java.MessageObject.isNewGif = _is_gif
    import exd_android
    exd_android.FileLoader.getDocumentExtension = staticmethod(_extension)
    text = av.TextView
    text.setLeftDrawable = lambda self, value=None: _drawable(self, 0, value)
    text.setRightDrawable = lambda self, value=None: _drawable(self, 2, value)
    text.setScrollNonFitText = _elide
    for name, state, convert in (("VerticalScrollBarEnabled", "scroll_v", bool), ("HorizontalScrollBarEnabled", "scroll_h", bool),
                                 ("LinkTextColor", "link_color", int), ("HighlightColor", "highlight_color", int)):
        setattr(av.View, "set" + name, _shown(state, convert))
    text.getDrawablePadding = lambda self: self.getCompoundDrawablePadding()
    text.getRightDrawable2 = lambda self: None
    simple = m5.SimpleTextView
    simple.leftDrawable = property(lambda self: (self.getCompoundDrawables() or (None,))[0])
    simple.rightDrawable = property(lambda self: (self.getCompoundDrawables() or (None,) * 3)[2])
    simple.rightDrawable2 = None
    simple.drawablePadding = property(lambda self: self.getCompoundDrawablePadding())
    options = exd_java.lookup("org.telegram.ui.Components.ItemOptions")
    if isinstance(options, type):
        for name in ("fragment", "scrimView"):
            if not hasattr(options, name):
                setattr(options, name, None)
    lists = exd_java.lookup("org.telegram.ui.Components.RecyclerListView")
    if not hasattr(lists, "onMultiSelectionChanged"):
        lists.onMultiSelectionChanged = _compat.java_class("org.telegram.ui.Components.RecyclerListView$onMultiSelectionChanged")
    engine = exd_android.PythonPluginsEngine
    for name, value in (("getPluginPath", _engine_path), ("setPluginSetting", _engine_setting)):
        if name not in vars(engine):
            setattr(engine, name, value)
    for cls in (tgnet_bridge.ChatActivity, exd_java.lookup("org.telegram.ui.ActionBar.BaseFragment")):
        if "getTitle" not in vars(cls):
            cls.getTitle = _fragment_title
        if not any('isFinished' in vars(base) for base in cls.__mro__):
            cls.isFinished = lambda self: bool(self.__dict__.get('_exd_finished'))
    for cls in (PathInterpolator, ActivityThread, ResourcesProvider):
        exd_java._CLASSES[cls._java_name] = cls
        package, _, short = cls._java_name.rpartition(".")
        if "$" not in short:
            _compat.SHIMS.setdefault(package, {})[short] = cls
