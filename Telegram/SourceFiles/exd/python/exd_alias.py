import collections
import json

import _extera
import exd_java
import exd_ui


# Objects

def _user(value):
    import tgnet_bridge
    return tgnet_bridge.get_user(value.peer_id) if getattr(value, "peer_id", None) else None


def _chat(value):
    import tgnet_bridge
    ident = getattr(value, "peer_id", None)
    return tgnet_bridge.get_chat(abs(ident)) if ident else None


def _peer(value):
    ident = getattr(value, "peer_id", None)
    return _user(value) if ident and ident > 0 else _chat(value)


def _view(call):
    import exd_more8
    element = call.this.element if call.this else None
    return exd_more8.client_view(element)


def _cell(call):
    import extera_host
    this = call.this
    if not this or this.message_id is None:
        return None
    raw = _raw_message(this.peer_id, this.message_id)
    if not raw:
        return None
    return extera_host._ChatMessageCell(exd_java.message_object(raw, 0))


def _message(call):
    cell = _cell(call)
    return cell.getMessageObject() if cell is not None else None


def _enter(call):
    import extera_host
    dialog = int(_extera.current_peer() or 0)
    chat = extera_host._chat_for_event(dialog) if dialog else None
    return chat.getChatActivityEnterView() if chat else None


def _controller(name):
    def build(call):
        import extera_host
        return extera_host._controller(name, 0)
    return build


def _none(call):
    return None


class Alias:
    def __init__(self, function, this=_none, args=None, read=None, write=None, match=None, only=None,
                 change=None, late=False, back=None, default=None, early=False):
        self.function, self.this, self.args = function, this, args or (lambda call: [])
        self.read, self.write = read or (lambda value: value), write or (lambda value: value)
        self.match, self.only, self.change, self.late = match, only, change, late
        self.back, self.default, self.early = back, default, early


def _flip(value):
    return not value


# Rows

class _OpsBitmap:
    def __init__(self, width, height):
        self.width, self.height, self.ops, self._used = int(width), int(height), [], []

    def _draw_op(self, data):
        self.ops.append(data)


def _sized(cell, data):
    width, height = int(data["width"]), int(data["height"])
    cell.getMeasuredWidth = cell.getWidth = lambda: width
    cell.getMeasuredHeight = cell.getHeight = lambda: height
    refresh = lambda *args: exd_ui._command("update")
    cell.invalidate = cell.postInvalidate = cell.postInvalidateOnAnimation = refresh
    return cell


def _dialog_row(data):
    import exd_player
    import tgnet_bridge
    ident = int(data["dialog_id"])
    cell = exd_player.DialogCell(None)
    cell.currentDialogId = ident
    dialog = next((d for d in tgnet_bridge.MessagesController.getInstance(0).getAllDialogs() if int(d.id) == ident), None)
    pinned = bool(getattr(dialog, "pinned", False))
    cell.getDialogId = lambda: ident
    cell.getIsPinned = lambda: pinned
    return _sized(cell, data)


def _raw_message(dialog, ident):
    import extera_host
    if extera_host._perm(extera_host.owner_now(), "messages.read"):
        return json.loads(_extera.message_info(int(dialog), int(ident)) or "{}")
    return {"id": int(ident), "dialog_id": int(dialog), "text": ""}


def _message_row(data):
    import extera_host
    raw = _raw_message(data["dialog_id"], data["message_id"])
    return _sized(extera_host._ChatMessageCell(exd_java.message_object(raw, 0)), data) if raw else None


class Row:
    def __init__(self, kind, build, service=None):
        self.kind, self.build, self.service = kind, build, service

    def available(self):
        return ""

    def attach(self, plugin, target, handler):
        import android_views
        import base_plugin
        state = {}

        def before(data):
            state.pop("param", None)
            if self.service is not None and bool(data.get("service")) != self.service:
                return []
            cell = self.build(data)
            if cell is None:
                return []
            bitmap = _OpsBitmap(data["width"], data["height"])
            param = base_plugin.VirtualParam([android_views.Canvas(bitmap)], cell, target)
            state.update(param=param, bitmap=bitmap, shown=0)
            _call(handler, "before_hooked_method", param)
            state["shown"] = len(bitmap.ops)
            state["keep"] = list(bitmap._used)
            return list(bitmap.ops)

        def after(data):
            if not both:
                before(data)
            param = state.pop("param", None)
            if param is None:
                return []
            _call(handler, "after_hooked_method", param)
            return state["bitmap"].ops[state["shown"]:]
        tokens = []
        both = _wants(handler, "before_hooked_method")
        for mode, action in (("before", before), ("after", after)) if both else (("after", after),):
            token = exd_ui._token(exd_ui._owner(), action)
            exd_ui._command("row", token=token, kind=self.kind, match={}, mode=mode, dynamic=True)
            tokens.append(exd_ui.Handle(token))
        return _Group(tokens)


_JAVA = {"before_hooked_method": "beforeHookedMethod", "after_hooked_method": "afterHookedMethod"}


def _wants(handler, name):
    import base_plugin
    inner = getattr(handler, "handler", None) or handler
    if isinstance(inner, base_plugin.MethodReplacement):
        return True
    for item in (name, _JAVA[name]):
        if item in getattr(inner, "__dict__", {}):
            return True
        found = getattr(type(inner), item, None)
        owner = str(getattr(found, "__qualname__", "")).partition(".")[0]
        if found is not None and owner not in ("MethodHook", "XposedHook", "XC_MethodHook", "_FunctionalHook"):
            return True
    return False


def _call(handler, name, *args):
    method = getattr(handler, name, None)
    if callable(method):
        method(*args)


class _Group:
    def __init__(self, handles):
        self.handles = handles
        self.token = handles[0].token

    def cancel(self):
        for handle in self.handles:
            handle.cancel()


# Windows

class Found:
    def __init__(self, cls, build):
        self.cls, self.build = cls, build

    def attach(self, plugin, target, handler):
        import base_plugin

        def shown(element):
            built = self.build(element)
            if built is None:
                return
            this, args = built
            param = base_plugin.VirtualParam(list(args), this, target)
            _call(handler, "before_hooked_method", param)
            if param.returnEarly:
                element.hide()
                return
            _call(handler, "after_hooked_method", param)
        return exd_ui.on_found(shown, self.cls)


def _sheet(element):
    import android_views
    import exd_more8
    sheet = android_views.BottomSheet()
    view = exd_more8.client_view(element)
    sheet.setCustomView(view)
    sheet.containerView = sheet.container = view
    sheet._handle = view
    sheet.isShowing = lambda: element.exists()
    sheet.dismiss = lambda *args: _close(element)
    return sheet


def _named(name):
    def build(call):
        import exd_hook_sites
        return exd_hook_sites.instance(name)
    return build


def _text_of(value):
    return value._data.get("text", "") if isinstance(value, exd_ui.ClientObject) else str(value or "")


def _avatar_box(element=None):
    dialog = int(_extera.current_peer() or 0)
    import extera_host
    chat = extera_host._chat_for_event(dialog) if dialog else None
    return getattr(chat, "avatarContainer", None)


def _composer(element=None):
    return _enter(None)


def _list_view(element):
    import exd_more8
    return exd_more8.client_view(element)


def _field(call):
    enter = _enter(call)
    return enter.getEditField() if enter is not None else None


# Drawing

class Drawn:
    def __init__(self, cls, build, up=0):
        self.classes = (cls,) if isinstance(cls, str) else cls
        self.build, self.up = build, up

    def attach(self, plugin, target, handler):
        import android_views
        import base_plugin
        handles, seen = [], set()

        def shown(element):
            for _ in range(self.up):
                element = element.parent() or element
            if element.id in seen:
                return
            seen.add(element.id)
            state = {}

            def draw(name):
                def run(painter, found):
                    if name == first:
                        this = self.build(element)
                        state.clear()
                        if this is None:
                            return
                        bitmap = _OpsBitmap(element.width, element.height)
                        state.update(param=base_plugin.VirtualParam([android_views.Canvas(bitmap)], this, target),
                                     bitmap=bitmap)
                    if "param" not in state:
                        return
                    count = len(state["bitmap"].ops)
                    _call(handler, name, state["param"])
                    painter.ops.extend(state["bitmap"].ops[count:])
                return run
            modes = [(mode, name) for mode, name in (("before", "before_hooked_method"), ("after", "after_hooked_method"))
                     if _wants(handler, name)] or [("after", "after_hooked_method")]
            first = modes[0][1]
            for mode, name in modes:
                handles.append(element.paint(draw(name), mode, dynamic=True))
        for cls in self.classes:
            handles.append(exd_ui.on_found(shown, cls))
        return _Group(handles)


class Touched:
    ACTIONS = {"press": 0, "release": 1, "move": 2}

    def __init__(self, cls, build):
        self.classes = (cls,) if isinstance(cls, str) else cls
        self.build = build

    def attach(self, plugin, target, handler):
        import base_plugin
        handles, seen = [], set()

        def event(element, data):
            this = self.build(element)
            if this is None:
                return False
            motion = exd_java.MotionEvent(self.ACTIONS.get(data.get("event"), 2), float(data.get("x") or 0),
                                          float(data.get("y") or 0))
            param = base_plugin.VirtualParam([motion], this, target)
            _call(handler, "before_hooked_method", param)
            if param.returnEarly:
                return bool(param.getResult())
            param.setResult(False)
            _call(handler, "after_hooked_method", param)
            return param.getResult() is True

        def shown(element):
            if element.id not in seen:
                seen.add(element.id)
                handles.append(element.on(["press", "release", "move"], event))
        for cls in self.classes:
            handles.append(exd_ui.on_found(shown, cls))
        return _Group(handles)


class SendKind:
    RECORDS = (4, 5)

    def __init__(self, args, index, wanted):
        self.args, self.index, self.wanted = args, index, wanted

    def attach(self, plugin, target, handler):
        import base_plugin

        def typed(call):
            kind = call.result if isinstance(call.result, int) else 0
            values = self.args(kind in self.RECORDS)
            param = base_plugin.VirtualParam(list(values), _enter(call), target)
            _call(handler, "before_hooked_method", param)
            if not param.returnEarly:
                _call(handler, "after_hooked_method", param)
            if kind in self.RECORDS and values[self.index] != self.wanted and param.args[self.index] == self.wanted:
                call.result = 0
        return _Group([exd_ui.functions._attach(name, {"after": typed}, -1) for name in (
            "HistoryView::ComposeControls::computeSendButtonType", "HistoryWidget::computeSendButtonType")])


# Settings rows

class Cell:
    def __init__(self, cls, args, only=None):
        self.cls, self.args, self.only = cls, args, only

    def attach(self, plugin, target, handler):
        import base_plugin
        import exd_more8

        def shown(element):
            if not element.text or (self.only is not None and not self.only(element)):
                return
            param = base_plugin.VirtualParam(self.args(element), exd_more8.client_view(element), target)
            _call(handler, "before_hooked_method", param)
            if not param.returnEarly:
                text = str(param.args[0] if param.args[0] is not None else "")
                if text != element.text:
                    element.set_text(text)
            _call(handler, "after_hooked_method", param)
        return exd_ui.on_found(shown, self.cls)


# Profile colors

class _Key(int):
    name = ""

    def __str__(self):
        return self.name


class Colors:
    KEYS = ("profile_title", "avatar_subtitleInProfileBlue")

    def attach(self, plugin, target, handler):
        import android_views
        import base_plugin

        def painted(call):
            element = call.this.element if call.this else None
            if element is None:
                return
            labels = [item for item in element.find_all("Ui::FlatLabel") if item.text]
            for index, name in enumerate(self.KEYS):
                key = _Key(index + 1)
                key.name = name
                param = base_plugin.VirtualParam([key, None], None, target)
                _call(handler, "before_hooked_method", param)
                first = None
                if not param.returnEarly:
                    first = android_views.theme_color("windowFg")
                    param.setResult(first)
                    _call(handler, "after_hooked_method", param)
                color = param.getResult()
                if isinstance(color, int) and color != first:
                    for label in labels[:1] if index == 0 else labels[1:]:
                        label.set_color(color)
        return exd_ui.functions._attach("Info::Profile::TopBar::adjustColors", {"after": painted}, -1)


def _close(element):
    for text in ("Close", "Cancel", "OK", "Back", "Закрыть", "Отмена", "Назад"):
        button = element.find("RoundButton", text=text) or element.find("IconButton", text=text)
        if button is not None:
            button.click()
            return
    element.hide()


def _popup(element):
    import exd_java_more5
    import exd_more8
    popup = exd_java_more5.PopupWindow(None)
    popup._view, popup._shown = exd_more8.client_view(element), True
    popup.dismiss = lambda: element.hide()
    return popup


def _fragment():
    import tgnet_bridge
    return tgnet_bridge.navigation.getLastFragment()


def _is_header(element):
    parent = element.parent()
    return parent is not None and parent.cls in ("Ui::VerticalLayout", "Ui::PaddingWrap") and len(element.text) < 60


def _bounds(call):
    element = call.this.element if call.this else None
    return [element.x, element.y, element.x + element.width, element.y + element.height] if element else [0, 0, 0, 0]


def _composer_size():
    field = exd_ui.find("Ui::InputField", inside="HistoryView::ChatWidget")
    box = field.parent() if field is not None else None
    return [box.width, box.height] if box is not None else [0, 0]


def _open_fragment():
    import extera_host
    dialog = int(_extera.current_peer() or 0)
    return extera_host._chat_for_event(dialog) if dialog else None


def _open_chat():
    fragment = _open_fragment()
    return fragment.getCurrentChat() if fragment is not None else None


def _player_alert():
    import exd_player
    return exd_player.current() or exd_player.AudioPlayerAlert()


def _peer_of(call):
    return int(getattr(call.args[0], "peer_id", None) or 0)


def _dialog_of(call):
    import tgnet_bridge
    return tgnet_bridge.MessagesController.getInstance(0).dialogs_dict.get(_peer_of(call))


def _is_chat(call):
    ident = getattr(call.args[0], "peer_id", None)
    return bool(ident) and ident < 0


def _is_composer(call):
    element = call.this.element if call.this else None
    for _ in range(5):
        if element is None:
            return False
        if element.cls in ("HistoryWidget", "HistoryView::ChatWidget"):
            return True
        element = element.parent()
    return False


def _has_text(call):
    return bool(_text_of(call.args[0]))


def _options(call):
    import exd_hook_sites
    return exd_hook_sites.instance("ItemOptions")


def _web(call):
    import exd_hook_sites
    return exd_hook_sites.instance("WebView")


def _choice(element):
    rows = [item.text for item in element.find_all("Ui::Radio(button|enum).*", visible="any") if item.text]
    return (_sheet(element), [rows, None]) if rows else None


def _bag(**fields):
    value = type("Bag", (exd_java.JavaObject,), {})()
    value.__dict__.update(fields)
    return value


def _within(element, prefix, depth=8):
    for _ in range(depth):
        element = element.parent() if element is not None else None
        if element is None:
            return False
        if element.cls.startswith(prefix):
            return True
    return False


def _root(call):
    import tgnet_bridge
    return tgnet_bridge.navigation.root()


def _gift_button(call):
    import android_views
    button = android_views.ImageView(None)
    button.setContentDescription("Gift")
    return [button, None]


def _seek(action):
    def build(call):
        point = getattr(call.args[1], "_data", {}) if len(call.args) > 1 else {}
        return [exd_java.MotionEvent(action, float(point.get("x") or 0), float(point.get("y") or 0))]
    return build


def _kicked(call):
    chat = _chat(call.args[0])
    return bool(getattr(chat, "kicked", False))


def _extra_width(call, param):
    try:
        extra = int(param.getResult() or 0)
    except (TypeError, ValueError):
        return None
    return int(call.result) + extra if extra else None


_closed = collections.OrderedDict()


def _box(call):
    element = call.this.element if call.this else None
    if element is None:
        return None
    _closed[element.id] = True
    while len(_closed) > 64:
        _closed.popitem(last=False)
    return _sheet(element)


def _left(call):
    element = call.this.element if call.this else None
    return element is not None and element.id not in _closed


def _with_gifts(call):
    element = call.this.element if call.this else None
    return element is not None and bool(element.find("Info::PeerGifts::GiftButton", visible="any"))


def _left_sheet(call):
    return _sheet(call.this.element)


def _full_name(call):
    return " ".join(_text_of(value) for value in call.args[:2] if _text_of(value))


def _renamed(call, param, first):
    name = param.getResult()
    if name is None or str(name) == first:
        return None
    return [str(name), "", *call.args[2:]]


FLAG_SECURE = 8192


def _secure(call, param, first):
    kept = not param.returnEarly and bool(int(param.args[0] or 0) & FLAG_SECURE)
    return [call.args[0], kept] if kept != bool(call.args[1]) else None


def _window(call):
    import exd_hook_sites
    return exd_hook_sites.instance("Window")


def _plain_owner():
    owner = exd_java._MessageOwner({})
    owner.flags2 = 0
    return owner


def _topic(call):
    return _bag(id=0, title="", unread_count=0)


def _own_account(call):
    return _open_fragment() or _fragment()


_LISTS = ("Dialogs::InnerWidget", "HistoryInner", "HistoryView::ListWidget")


# Table

TABLE = {
    ("DialogCell", "onDraw"): Row("dialog", _dialog_row),
    ("ChatMessageCell", "onDraw"): Row("message", _message_row, False),
    ("ChatActionCell", "onDraw"): Row("message", _message_row, True),
    ("BottomSheet", "show"): Found("Ui::BoxLayerWidget", lambda e: (_sheet(e), [])),
    ("Dialog", "show"): Found("Ui::BoxLayerWidget", lambda e: (_sheet(e), [])),
    ("AlertDialog", "show"): Found("Ui::BoxLayerWidget", lambda e: (_sheet(e), [])),
    ("BaseFragment", "showDialog"): Found("Ui::BoxLayerWidget", lambda e: (_fragment(), [_sheet(e)])),
    ("Builder", "show"): Found("Ui::BoxLayerWidget", lambda e: (_sheet(e), [])),
    ("Theme", "getColor"): Colors(),
    ("Theme", "getColorOrDefault"): Colors(),
    ("TextCell", "setText"): Cell("Ui::SettingsButton", lambda e: [e.text, True]),
    ("TextCell", "setTextAndValue"): Cell("Ui::SettingsButton", lambda e: [e.text, "", True]),
    ("TextSettingsCell", "setText"): Cell("Ui::SettingsButton", lambda e: [e.text, True]),
    ("TextSettingsCell", "setTextAndValue"): Cell("Ui::SettingsButton", lambda e: [e.text, "", True]),
    ("TextCheckCell", "setTextAndCheck"): Cell("Ui::SettingsButton", lambda e: [e.text, False, True]),
    ("TextCheckCell", "setTextAndValueAndCheck"): Cell(
        ".*DetailedSettingsButton", lambda e: [e.text, "", False, True, True]),
    ("HeaderCell", "setText"): Cell("Ui::FlatLabel", lambda e: [e.text], lambda e: _is_header(e)),
    ("ChatActivityEnterView", "dispatchDraw"): Drawn(("HistoryWidget", "HistoryView::ChatWidget"), _composer),
    ("ChatAvatarContainer", "dispatchDraw"): Drawn("HistoryView::TopBarWidget", _avatar_box),
    ("RecyclerListView", "dispatchDraw"): Drawn(_LISTS, _list_view),
    ("FilterTabsView", "dispatchDraw"): (
        Drawn("Ui::ChatsFiltersTabs", _list_view), Drawn("Ui::SideBarButton", _list_view, up=2)),
    ("ChatAvatarContainer", "dispatchTouchEvent"): Touched("HistoryView::TopBarWidget", _avatar_box),
    ("RecyclerListView", "dispatchTouchEvent"): Touched(_LISTS, _list_view),
    ("MusicPlayerSheet", "dispatchTouchEvent"): Touched("Media::Player::Widget", _list_view),
    ("ChatActivityEnterView", "onLayout"): (
        Alias("HistoryWidget::updateControlsGeometry", _enter, lambda c: [True, *_bounds(c)]),
        Alias("HistoryView::ComposeControls::updateControlsGeometry", _enter, lambda c: [True, 0, 0, *_composer_size()])),
    ("ChatActivityEnterView", "onSizeChanged"): (
        Alias("HistoryWidget::updateFieldSize", _enter, lambda c: [*_bounds(c)[2:], *_bounds(c)[2:]]),
        Alias("HistoryView::ComposeControls::updateHeight", _enter, lambda c: [*_composer_size(), *_composer_size()])),
    ("ChatActionCell", "setMessage"): Alias(
        "HistoryView::Service::performCountOptimalSize", _cell,
        lambda c: [_cell(c).getMessageObject() if _cell(c) else None]),
    ("ChatMessageCell", "onLayout"): Alias(
        "HistoryView::Message::resizeContentGetHeight", _cell, lambda c: [True, 0, 0, int(c.args[0]), 0]),
    ("MessageObject", "updateTranslation"): Alias("HistoryItem::translationToggle", _message, lambda c: [True]),
    ("ChatObject", "canSendMessages"): Alias(
        "Data::CanSendAnyOf", args=lambda c: [_chat(c.args[0])], match="PeerData", only=_is_chat),
    ("EditTextCaption", "setText"): Alias(
        "Ui::InputField::setTextWithTags", _field, lambda c: [_text_of(c.args[0]), None], only=_is_composer),
    ("EditTextCaption", "setMaxLines"): Alias(
        "Ui::InputField::setMaxHeight", _field, lambda c: [max(int(c.args[0]) // 20, 1)], only=_is_composer,
        change=lambda c, p: [int(p.args[0]) * 20 + 10]),
    ("FilterTabsView", "setIsEditing"): Alias("Ui::ChatsFiltersTabs::setReordering", _view, lambda c: [bool(c.args[0])]),
    ("ItemOptions", "add"): Alias("Ui::PopupMenu::addAction", _options, lambda c: [0, _text_of(c.args[0]), None],
                                  match="QString", only=_has_text,
                                  change=lambda c, p: [str(p.args[1]), *c.args[1:]]),
    ("ItemOptions", "addIf"): Alias("Ui::PopupMenu::addAction", _options,
                                    lambda c: [True, 0, _text_of(c.args[0]), None], match="QString", only=_has_text),
    ("ItemOptions", "makeOptions"): Alias("Ui::PopupMenu::popup", _none, lambda c: [_fragment(), _view(c)],
                                         match="TriggeredSource"),
    ("MediaController", "playMessageAtIndex"): Alias(
        "Media::Player::Instance::moveInPlaylist", _controller("MediaController"), lambda c: [int(c.args[1])]),
    ("MediaDataController", "addRecentGif"): Alias(
        "Data::Stickers::addSavedGif", _controller("MediaDataController"), lambda c: [None, 0, True]),
    ("WebView", "loadUrl"): Alias("Webview::Window::navigate", _web, lambda c: [_text_of(c.args[0])],
                              change=lambda c, p: [str(p.args[0])]),
    ("WebView", "loadDataWithBaseURL"): Alias(
        "Webview::Window::loadHtml", _web, lambda c: [_text_of(c.args[1]), _text_of(c.args[0]), "text/html", "utf-8", None]),
    ("WebView", "evaluateJavascript"): Alias("Webview::Window::eval", _web, lambda c: [_text_of(c.args[0]), None]),
    ("View", "performClick"): Alias("Ui::AbstractButton::clicked", _view, lambda c: []),
    ("MessagesController", "putUsers"): Alias(
        "Data::Session::processUser", _controller("MessagesController"),
        lambda c: [exd_java.ArrayList([_user(c.result)]), False], late=True),
    ("MessagesController", "putChats"): Alias(
        "Data::Session::processChat", _controller("MessagesController"),
        lambda c: [exd_java.ArrayList([_chat(c.result)]), False], late=True),
    ("TextInfoPrivacyCell", "setText"): Cell(
        "Ui::FlatLabel", lambda e: [e.text], lambda e: "DividerLabel" in getattr(e.parent(), "cls", "")),
    ("StickersGridAdapter", "updateItems"): Alias(
        "ChatHelpers::StickersListWidget::refreshStickers", _named("StickersGridAdapter")),
    ("ReactionsEffectOverlay", "show"): Alias(
        "HistoryView::Message::animateReaction",
        args=lambda c: [_fragment(), None, _cell(c), None, 0.0, 0.0, None, 0, 0]),
    ("DownloadController", "canDownloadMedia"): Alias(
        "Data::AutoDownload::Should", _controller("DownloadController"), lambda c: [_plain_owner()],
        lambda v: int(bool(v)), bool, match="PhotoData"),
    ("PopupWindow", "showAtLocation"): Found("Ui::PopupMenu", lambda e: (_popup(e), [None, 51, e.x, e.y])),
    ("PopupWindow", "showAsDropDown"): Found("Ui::PopupMenu", lambda e: (_popup(e), [None, e.x, e.y])),
    ("ActionBarPopupWindow", "showAtLocation"): Found("Ui::PopupMenu", lambda e: (_popup(e), [None, 51, e.x, e.y])),
    ("ActionBarPopupWindow", "showAsDropDown"): Found("Ui::PopupMenu", lambda e: (_popup(e), [None, e.x, e.y])),
    ("BotKeyboardView", "setButtons"): Alias("BotKeyboard::updateMarkup", _view, lambda c: [None]),
    ("MediaController", "startRecord"): Alias(
        "HistoryView::Controls::VoiceRecordBar::startRecording", _controller("MediaController"),
        lambda c: [0, int(_extera.current_peer() or 0), None, None, None, 0]),
    ("MediaController", "stopRecord"): Alias(
        "HistoryView::Controls::VoiceRecordBar::stopRecording", _controller("MediaController"), lambda c: [1, True, 0]),
    ("ChatActivityEnterView", "showPopup"): Alias("ChatHelpers::TabbedPanel::startShowAnimation", _enter, lambda c: [1, 0]),
    ("ChatActivityEnterView", "createEmojiView"): Alias("ChatHelpers::TabbedPanel::startShowAnimation", _enter),
    ("ChatActivityEnterView", "showAiButton"): Alias(
        "HistoryView::ComposeControls::updateAiButtonVisibility", _enter, lambda c: [True]),
    ("ChatMessageCell", "drawTime"): Alias("HistoryView::Message::drawInfo", _cell, lambda c: [None, 1.0, False]),
    ("ChatActionCell", "drawBackground"): Row("message", _message_row, True),
    ("ChatActionCell", "drawOutboundsContent"): Row("message", _message_row, True),
    ("UserObject", "getLastSeenString"): Alias(
        "Data::OnlineText", args=lambda c: [_user(c.args[0]), None], match="UserData"),
    ("ChatObject", "isLeftFromChat"): Alias("HistoryView::BottomControls::isJoinChannel", args=lambda c: [_open_chat()]),
    ("ChatObject", "isNotInChat"): Alias("HistoryView::BottomControls::isJoinChannel", args=lambda c: [_open_chat()]),
    ("ChatMessageCell", "drawAvatarWithOnlineStatus"): Alias(
        "HistoryView::Message::displayFromPhoto", _cell, lambda c: [None], lambda v: None, lambda v: False),
    ("ChatMessageCell", "resetPressedLink"): Alias(
        "HistoryView::Message::clickHandlerPressedChanged", _cell, lambda c: [-1]),
    ("ChatActivityEnterView", "setRecordVideoButtonVisible"): SendKind(lambda record: [record, False], 0, False),
    ("ChatActivityEnterView", "setForceShowSendButton"): SendKind(lambda record: [False, False], 0, True),
    ("SendButton", "setVisibility"): SendKind(lambda record: [8 if record else 0], 0, 0),
    ("ChatActivity", "updateTopicButtons"): Alias(
        "HistoryView::TopBarWidget::updateControlsVisibility", lambda c: _open_fragment()),
    ("DialogFilter", "includesDialog"): Alias(
        "Data::ChatFilter::contains", _named("DialogFilter"), lambda c: [None, _peer_of(c), _dialog_of(c)]),
    ("MediaDataController", "getGroupStickerSetById"): Alias(
        "ChatHelpers::StickersListWidget::refreshMegagroupStickers", _controller("MediaDataController"), lambda c: [None]),
    ("BotCommandsMenuView", "setOpened"): Alias(
        "ChatHelpers::FieldAutocomplete::showAnimated", _named("BotCommandsMenuView"), lambda c: [True]),
    ("AudioPlayerAlert", "saveToProfile"): Alias("Data::SavedMusic::save", lambda c: _player_alert()),
    ("DialogsAdapter", "moveDialogs"): Alias(
        "Dialogs::InnerWidget::savePinnedOrder", _named("DialogsAdapter"), lambda c: [None, 0, 0]),
    ("UsersSelectActivity", "updateHint"): Alias(
        "EditFilterChatsListController::updateTitle", _named("UsersSelectActivity")),
    ("ListAdapter", "swapElements"): Alias(
        "Window::FiltersMenu::applyReorder", _named("ListAdapter"), lambda c: [int(c.args[1]), int(c.args[2])]),
    ("MessagesController", "isChatNoForwards"): Alias(
        "HistoryItem::forbidsForwardRaw", _controller("MessagesController"), lambda c: [_chat(c.this)]),
    ("ChatActivity", "hasSelectedNoforwardsMessage"): Alias("HistoryItem::forbidsForward", lambda c: _fragment()),
    ("ImageReceiver", "setForUserOrChat"): Alias(
        "PeerData::paintUserpic", _named("ImageReceiver"), lambda c: [_peer(c.this), None]),
    ("ChatActionCell", "drawReactionsLayout"): Alias(
        "HistoryView::Reactions::InlineList::paint", _named("ChatActionCell"), lambda c: [None, False, None]),
    ("ChatActionCell", "drawReactions"): Alias(
        "HistoryView::Reactions::InlineList::paint", _named("ChatActionCell"), lambda c: [None, False, None]),
    ("ActionBarMenuItem", "collapseSubMenu"): Alias("Ui::PopupMenu::hideMenu", _view),
    ("AndroidUtilities", "addLinks"): Alias(
        "TextUtilities::ParseEntities", args=lambda c: [_text_of(c.args[0]), 1], match="TextWithEntities &"),
    ("AndroidUtilities", "addLinksSafe"): Alias(
        "TextUtilities::ParseEntities", args=lambda c: [_text_of(c.args[0]), 1, False, True], match="TextWithEntities &"),
    ("ShareAlert", "onSendLongClick"): Alias("ShareBox::showMenu", _view, lambda c: [None], lambda v: True),
    ("PeerStoriesView", "createEnterView"): Alias("Media::Stories::ReplyArea::show", _named("PeerStoriesView")),
    ("GiftCell", "setChecked"): Alias("Info::PeerGifts::GiftButton::toggleSelected", _view,
                                      lambda c: [bool(c.args[0]), True]),
    ("GiftCell", "setStarsGift"): Alias("Info::PeerGifts::GiftButton::setDescriptor", _view, lambda c: [None]),
    ("ProfileGiftsContainer", "fillItems"): Alias(
        "Info::PeerGifts::InnerWidget::loaded", _view, lambda c: [exd_java.ArrayList(), None]),
    ("Page", "fillItems"): Alias(
        "Info::PeerGifts::InnerWidget::loaded", _view, lambda c: [exd_java.ArrayList(), None]),
    ("VideoPlayer", "setPlaybackSpeed"): (
        Alias("Media::Streaming::Player::setSpeed", args=lambda c: [float(c.args[0])],
              change=lambda c, p: [float(p.args[0])]),
        Alias("Media::Player::Instance::setPlaybackSpeed", args=lambda c: [float(c.args[0])],
              change=lambda c, p: [float(p.args[0])])),
    ("EmojiView", "updateColors"): Alias("ChatHelpers::EmojiListWidget::refreshSearchColors", _view),
    ("ActionBarMenuItem", "closeSearchField"): Alias("Dialogs::Widget::cancelSearch", _view, lambda c: [True]),
    ("ActionBarMenuItem", "toggleSearch"): Alias("Dialogs::Widget::processSearchFocusChange", _view, lambda c: [True]),
    ("DialogsActivity", "switchToCurrentSelectedMode"): Alias(
        "Dialogs::Widget::switchToChatsFilter", _root, lambda c: [False]),
    ("DialogsActivity", "openAccountSelector"): Alias(
        "Window::MainMenu::setupAccounts", _root, lambda c: [_view(c)], late=True, default=lambda c: False),
    ("DialogsActivity", "hideActionMode"): Alias("Dialogs::Selection::clear", _root, lambda c: [True]),
    ("DialogsActivity", "createActionMode"): Alias("Dialogs::Selection::setupBar", _root, lambda c: [None], late=True),
    ("EmojiView", "setAllow"): Alias(
        "ChatHelpers::TabbedSelector::setCurrentPeer", _view, lambda c: [True, True, False], late=True),
    ("EmojiView", "checkGridVisibility"): Alias(
        "ChatHelpers::TabbedSelector::switchTab", _view, lambda c: [0, 0], late=True),
    ("ChatMessageCell", "getExtraTimeX"): Alias(
        "HistoryView::Message::infoWidth", _cell, lambda c: [], late=True, default=lambda c: 0, back=_extra_width),
    ("ChatMessageCell", "calcBackgroundWidth"): Alias(
        "HistoryView::Message::infoWidth", _cell, lambda c: [0, int(c.result), 0], late=True,
        back=lambda c, p: int(p.args[1]) if int(p.args[1]) != int(c.result) else None),
    ("ChatMessageCell", "checkRoundSeekbar"): (
        Alias("HistoryView::Gif::startRoundSeeking", _named("ChatMessageCell"), _seek(0), lambda v: True),
        Alias("HistoryView::Gif::updateRoundSeeking", _named("ChatMessageCell"), _seek(2), lambda v: True)),
    ("ListAdapter", "moveElementToStart"): Alias(
        "Data::ChatFilters::moveAllToFront", _named("ListAdapter"), lambda c: [0]),
    ("ChatActivity", "updateChatListViewTopPadding"): Alias(
        "HistoryWidget::updateHistoryGeometry", lambda c: _open_fragment(), late=True),
    ("ChatActivity", "animateToNextChat"): Alias(
        "HistoryView::PullToNextChannel::jumpTo", lambda c: _open_fragment()),
    ("ActionBar", "setBackButtonDrawable"): Alias(
        "HistoryView::TopBarWidget::updateControlsVisibility",
        lambda c: _own_account(c).getActionBar(), lambda c: [None], late=True),
    ("ChatActionCell", "drawReactionsLayoutOverlay"): Alias(
        "HistoryView::Reactions::InlineList::paint", _named("ChatActionCell"), lambda c: [None, 1.0]),
    ("PhotoViewer", "updateQualityItems"): Alias(
        "Media::View::OverlayWidget::playbackControlsQualities", _named("PhotoViewer"), late=True),
    ("PhotoViewer", "openPhotoForSelect"): Found(
        "SendFilesBox", lambda e: (_named("PhotoViewer")(None), [exd_java.ArrayList(), 0, 0, False, None, _open_fragment()])),
    ("AdminLogFilterAlert2", "onClick"): Alias(
        "AdminLog::Widget::applyFilter", _named("AdminLogFilterAlert2"), lambda c: [None, None, 0, 0.0, 0.0], late=True),
    ("AdminLogFilterAlert2", "fillItems"): Alias(
        "AdminLog::InnerWidget::showFilter", _named("AdminLogFilterAlert2"),
        lambda c: [exd_java.ArrayList(), None], late=True),
    ("ChannelAdminLogActivity", "filterDeletedMessages"): Alias(
        "AdminLog::InnerWidget::addEvents", _named("ChannelAdminLogActivity"), late=True),
    ("WebActionBar", "setTitle"): Alias(
        "Ui::BotWebView::Panel::setTitle", _named("WebActionBar"), lambda c: [0, ""], late=True),
    ("WebActionBar", "setColors"): (
        Alias("Ui::BotWebView::Panel::processHeaderColor", _named("WebActionBar"), lambda c: [0, 0, False], late=True),
        Alias("Ui::BotWebView::Panel::updateColorOverrides", _named("WebActionBar"), lambda c: [0, 0, False], late=True)),
    ("ContextLinkCell", "setLink"): tuple(
        Alias("InlineBots::Layout::internal::%s::initDimensions" % kind, _named("ContextLinkCell"),
              lambda c: [None, None, True, False, False], late=True) for kind in ("Photo", "Gif", "Article")),
    ("MessagesController", "processNewDifferenceParams"): Alias(
        "Api::Updates::differenceDone", _controller("MessagesController"), lambda c: [-1, -1, -1, -1], late=True),
    ("TopicsController", "saveTopics"): Alias(
        "Data::Forum::reorderLastTopics", _named("TopicsController"), late=True),
    ("DialogCell", "setForumTopic"): Alias(
        "Data::ForumTopic::applyTopic", _named("DialogCell"), lambda c: [_topic(c), 0, None, False, False], late=True),
    ("SharedPhotoVideoCell2", "setMessageObject"): (
        Alias("Overview::Layout::Photo::initDimensions", _named("SharedPhotoVideoCell2"), lambda c: [None, 3], late=True),
        Alias("Overview::Layout::Video::initDimensions", _named("SharedPhotoVideoCell2"), lambda c: [None, 3], late=True)),
    ("SharedMediaLayout", "updateFastScrollVisibility"): Alias(
        "Info::Media::ListWidget::resizeGetHeight", _view,
        lambda c: [_bag(selectedType=0, fastScrollEnabled=True), False], late=True),
    ("ChatActivityEnterView", "setStickersExpanded"): (
        Alias("HistoryWidget::pushTabbedSelectorToThirdSection", _enter, lambda c: [True, True, False],
              lambda v: None, lambda v: False),
        Alias("HistoryView::ComposeControls::pushTabbedSelectorToThirdSection", _enter, lambda c: [True, True, False],
              lambda v: None, lambda v: False)),
    ("ChatActivityEnterView", "addView"): (
        Alias("HistoryWidget::refreshSendGiftToggle", _enter, _gift_button),
        Alias("HistoryView::ComposeControls::refreshSendGiftToggle", _enter, _gift_button)),
    ("ActionBarPopupWindowLayout", "setBackAlpha"): Alias(
        "Ui::PopupMenu::prepareCache", _view, lambda c: [255], late=True),
    ("AboutLinkCell", "setTextAndValue"): Cell(
        "Ui::FlatLabel", lambda e: [e.text, "", False], lambda e: _within(e, "Info::Profile::")),
    ("FragmentSearchField", "checkCloseButtonVisible"): Alias("Dialogs::Widget::updateCancelSearch", _view, late=True),
    ("FragmentSearchField", "updateColors"): Alias("Ui::SearchFieldController::createField", _view, late=True),
    ("SearchTextWatcher", "toggleSearch"): Alias(
        "ChatHelpers::EmojiListWidget::showSearchResults", _named("SearchTextWatcher"), lambda c: [True], late=True),
    ("BotWebViewSheet", "onCheckDismissByUser"): Alias(
        "Ui::BotWebView::Panel::closeWithConfirmation", _named("BotWebViewSheet"), read=lambda v: True),
    ("Sheet", "dismiss"): Alias("Iv::Controller::close", _named("Sheet"), lambda c: [True]),
    ("AvatarView", "setImage"): Alias(
        "PeerData::loadUserpic", _named("AvatarView"),
        lambda c: [None, None, None, None, None, None, None, 0, _peer(c.this)], late=True),
    ("ImageReceiver", "setImage"): Alias(
        "PeerData::loadUserpic", _named("ImageReceiver"),
        lambda c: [None, None, None, None, None, None, None, 0, _peer(c.this), 0], late=True),
    ("ChatObject", "isKickedFromChat"): Alias(
        "Data::CanSendAnyOf", args=lambda c: [_chat(c.args[0])], match="PeerData", only=_is_chat, late=True,
        default=_kicked, back=lambda c, p: False if p.getResult() is True and not _kicked(c) else None),
    ("AnimatedLinearLayout", "setViewVisible"): Alias(
        "HistoryView::BusinessBotStatus::show", _named("AnimatedLinearLayout"), lambda c: [None, True, True]),
    ("ApplicationLoader", "isNetworkOnline"): Alias(
        "Window::ConnectionState::refreshState", late=True, default=lambda c: True),
    ("StoryViewer", "allowScreenshots"): Alias(
        "Media::View::OverlayWidget::refreshScreenshotProtection", _named("StoryViewer"),
        lambda c: [not bool(c.args[0])]),
    ("BottomSheet", "dismiss"): (
        Alias("Ui::BoxLayerWidget::closeBox", _box),
        Alias("Ui::BoxLayerWidget::closeHook", _left_sheet, only=_left)),
    ("BottomSheet", "dismissWithButtonClick"): Alias("Ui::BoxLayerWidget::closeBox", _box, lambda c: [0], late=True),
    ("AnimatedTextView", "setText"): Alias(
        "Ui::NumbersAnimation::setText", _named("AnimatedTextView"), lambda c: [_text_of(c.args[0]), True],
        change=lambda c, p: [str(p.args[0]), c.args[1]]),
    ("ItemOptions", "addGap"): Alias("Ui::PopupMenu::addSeparator", _options, late=True),
    ("ContactsController", "formatName"): Alias(
        "UserData::setName", args=lambda c: [_text_of(c.args[0]), _text_of(c.args[1])], early=True,
        default=_full_name, change=_renamed),
    ("MediaDataController", "getRecentStickers"): Alias(
        "ChatHelpers::StickersListWidget::refreshRecentStickers", _controller("MediaDataController"),
        lambda c: [0, False], late=True, default=lambda c: exd_java.ArrayList()),
    ("MediaDataController", "getRecentStickersNoCopy"): Alias(
        "ChatHelpers::StickersListWidget::refreshRecentStickers", _controller("MediaDataController"),
        lambda c: [0], late=True, default=lambda c: exd_java.ArrayList()),
    ("MediaController", "isDownloadingCurrentMessage"): Alias(
        "DocumentData::loading", _controller("MediaController"), late=True, default=lambda c: bool(c.result)),
    ("MessagesController", "getChatFull"): Alias(
        "ApiWrap::processFullPeer", _controller("MessagesController"), lambda c: [abs(_peer_of(c))], only=_is_chat,
        late=True, default=lambda c: __import__("tgnet_bridge").get_chat_full(abs(_peer_of(c)))),
    ("ActionBarMenu", "onItemClick"): Alias(
        "Ui::PopupMenu::handleTriggered", _named("ActionBarMenu"), lambda c: [0], late=True),
    ("DialogsSearchAdapter", "getItemCount"): Alias(
        "Dialogs::InnerWidget::searchReceived", _named("DialogsSearchAdapter"), late=True,
        default=lambda c: int(c.args[3])),
    ("DialogsActivity", "getPinnedCount"): Alias(
        "Data::Session::pinnedChatsLimit", _root, match="Data::Folder", late=True, default=lambda c: int(c.result),
        back=lambda c, p: int(p.getResult()) if p.getResult() is not None and int(p.getResult()) > int(c.result) else None),
    ("FragmentContextView", "dispatchDraw"): Drawn("Media::Player::Widget", _list_view),
    ("PlayerCoverView", "onDraw"): Drawn("Exd::FullPlayer::PlayerBox", _list_view),
    ("TextDetailCell", "setTextWithEmojiAndValue"): Cell(
        "Ui::FlatLabel", lambda e: [e.text, "", False], lambda e: _within(e, "Info::Profile::")),
    ("TextDetailCell", "setImage"): Found("Info::Profile::FloatingIcon", lambda e: (_list_view(e), [None])),
    ("Window", "addFlags"): Alias(
        "Core::ScreenshotProtection::apply", _window, lambda c: [FLAG_SECURE], only=lambda c: bool(c.args[1]),
        early=True, change=_secure),
    ("Window", "setFlags"): Alias(
        "Core::ScreenshotProtection::apply", _window,
        lambda c: [FLAG_SECURE if c.args[1] else 0, FLAG_SECURE], early=True, change=_secure),
    ("SelectGiftsBottomSheet", "dismiss"): (
        Alias("Ui::BoxLayerWidget::closeBox", _box, only=_with_gifts),
        Alias("Ui::BoxLayerWidget::closeHook", _left_sheet, only=lambda c: _left(c) and _with_gifts(c))),
    ("TextDetailProxyCell", "setProxy"): Found("ProxyRow", lambda e: (_list_view(e), [None])),
    ("ProfileHoursCell", "set"): Found(
        "Ui::SlideWrap<.*RoundButton.*>", lambda e: (_list_view(e), [None, False, False, False])),
    ("Builder", "setItems"): Found("Ui::BoxLayerWidget", _choice),
    ("RichEditor", "onBackPressed"): Alias("Iv::Editor::WindowHost::close", _named("RichEditor"), lambda c: [True]),
}


def _variant(alias):
    if alias.match is None:
        return -1
    for row in exd_ui._command("function_variants", function=alias.function)["list"]:
        if row["name"] == alias.function and alias.match in row["signature"]:
            return row["variant"]
    return -1


def _failed(plugin, key, error):
    text = "%s.%s: %s: %s" % (key[0], key[1], type(error).__name__, error)
    notes = plugin.__dict__.setdefault("_exd_alias_failed", [])
    if text not in notes:
        notes.append(text)
    plugin.log("hook " + text)


def install(plugin, key, target, handler):
    alias = TABLE.get(key)
    if alias is None:
        return None
    if isinstance(alias, tuple):
        handles = [handle for handle in (_install(plugin, item, key, target, handler) for item in alias) if handle]
        return _Group(handles) if handles else None
    return _install(plugin, alias, key, target, handler)


def _install(plugin, alias, key, target, handler):
    if not isinstance(alias, Alias):
        try:
            return alias.attach(plugin, target, handler)
        except (exd_ui.UiError, PermissionError) as error:
            _failed(plugin, key, error)
            return None
    import base_plugin
    stack = []

    def param_of(call):
        this = alias.this(call)
        if this is None and alias.this is _enter:
            return None
        return base_plugin.VirtualParam(list(alias.args(call)), this, target)

    def before(call):
        if alias.only is not None and not alias.only(call):
            return
        param = param_of(call)
        if param is None:
            return
        first = list(param.args)
        stack.append(param)
        method = getattr(handler, "before_hooked_method", None)
        if callable(method):
            method(param)
        if getattr(param, "returnEarly", False):
            stack.pop()
            call.result = alias.write(param.getResult())
        elif alias.change is not None and param.args != first:
            call.args = list(alias.change(call, param))

    def after(call):
        if alias.only is not None and not alias.only(call):
            return
        param = stack.pop() if stack else param_of(call)
        if param is None:
            return
        first = alias.read(call.result)
        param.setResult(first)
        method = getattr(handler, "after_hooked_method", None)
        if callable(method):
            method(param)
        if param.getResult() != first:
            call.result = alias.write(param.getResult())
    def late(call):
        if alias.only is not None and not alias.only(call):
            return
        param = param_of(call)
        if param is None:
            return
        first = alias.default(call) if alias.default is not None else None
        _call(handler, "before_hooked_method", param)
        if not param.returnEarly:
            param.setResult(first)
            _call(handler, "after_hooked_method", param)
        if alias.back is not None:
            value = alias.back(call, param)
            if value is not None:
                call.result = value
    def early(call):
        if alias.only is not None and not alias.only(call):
            return
        param = param_of(call)
        if param is None:
            return
        first = alias.default(call) if alias.default is not None else None
        _call(handler, "before_hooked_method", param)
        if not param.returnEarly:
            param.setResult(first)
            _call(handler, "after_hooked_method", param)
        values = alias.change(call, param, first)
        if values is not None:
            call.args = list(values)
    wanted = {"before": before if _wants(handler, "before_hooked_method") else None,
              "after": after if _wants(handler, "after_hooked_method") else None}
    phases = {"before": early} if alias.early else {"after": late} if alias.late else wanted if any(wanted.values()) else {"after": after}
    try:
        return exd_ui.functions._attach(alias.function, phases, _variant(alias))
    except (exd_ui.UiError, PermissionError) as error:
        _failed(plugin, key, error)
        return None
