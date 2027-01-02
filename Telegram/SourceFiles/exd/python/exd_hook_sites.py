import traceback


def _host():
    import extera_host
    return extera_host


# Context

class Context:
    def __init__(self, data):
        self.data = data
        self.account = int(data.get("account") or 0)
        self.default = data.get("default")
        self._message = None

    def get(self, key, fallback=None):
        value = self.data.get(key)
        return fallback if value is None else value

    def int(self, key):
        try:
            return int(self.data.get(key) or 0)
        except (TypeError, ValueError):
            return 0

    def str(self, key):
        return str(self.data.get(key) or "")

    def flag(self, key):
        return bool(self.data.get(key))

    @property
    def message(self):
        import exd_java
        raw = self.data.get("message")
        if self._message is None and raw:
            self._message = exd_java.message_object(raw, self.account)
        return self._message

    @property
    def dialog(self):
        return self.int("dialog_id") or int((self.data.get("message") or {}).get("dialog_id") or 0)

    @property
    def chat(self):
        return _host()._chat_for_event(self.dialog) if self.dialog else None

    @property
    def root(self):
        import tgnet_bridge
        return tgnet_bridge.navigation.root()

    def peer(self, dialog=None):
        import tgnet_bridge
        dialog = self.dialog if dialog is None else int(dialog)
        if not dialog:
            return None
        return tgnet_bridge.get_user(dialog) if dialog > 0 else tgnet_bridge.get_chat(-dialog)

    @property
    def activity(self):
        import _compat
        return _compat._LaunchActivity.instance

    def controller(self, name):
        import tgnet_bridge
        host = _host()
        if name == "MessagesController":
            return tgnet_bridge.MessagesController.getInstance(self.account)
        if name in host._CONTROLLER_GETTERS:
            return host._controller(name, self.account)
        return instance(name)


class Hook:
    __slots__ = ("cls", "method", "build", "out", "kind", "only")

    def __init__(self, cls, method, build=None, out=None, only=None):
        self.cls = cls
        self.method = method
        self.build = build or (lambda c: (instance(cls), []))
        self.out = out
        self.only = only
        self.kind = "site_%s_%s" % (cls, method)


KEEP = object()
SITES = {}
CUSTOM = {}
NOTIFY = set()


def site(name, *hooks, notify=False):
    SITES.setdefault(name, []).extend(hooks)
    if notify:
        NOTIFY.add(name)


# Objects

_instances = {}


def instance(name):
    import _compat
    import exd_java
    if name not in _instances:
        found = None
        for full, cls in exd_java._CLASSES.items():
            if isinstance(cls, type) and full.replace("$", ".").rpartition(".")[2] == name:
                found = cls
                break
        value = None
        if found is not None:
            try:
                getter = getattr(found, "getInstance", None)
                value = getter() if callable(getter) else found()
            except Exception:
                value = found
        if value is None:
            value = type(name, (exd_java.JavaObject,), {})()
        _instances[name] = value
    return _instances[name]


def drawable():
    import android_views
    cls = getattr(android_views, "ColorDrawable", None)
    try:
        return cls(0) if cls is not None else instance("Drawable")
    except Exception:
        return instance("Drawable")


def _truthy(value):
    return bool(value)


def _text(value):
    return None if value is None else str(value)


def _number(value):
    try:
        return int(value)
    except (TypeError, ValueError):
        return None


def _keep(value):
    return value


# Run

VISUAL = frozenset(("message_time", "message_touch", "share_button", "forward_allowed", "service_visible", "avatar_menu",
                    "reactions", "summarizable", "bot_button"))
PRIVATE = ("message", "messages", "query", "phone", "caption", "path")


def run(args, records=None, redacted=False):
    name = str(args.get("site") or "")
    context = Context(args)
    host = _host()
    records = [r for r in (list(host._records.values()) if records is None else records) if r.instance]
    if not redacted and any(args.get(key) for key in PRIVATE):
        closed = [r for r in records if not host._perm(r.id, "messages.read")]
        records = [r for r in records if r not in closed]
        if closed and name in VISUAL:
            import exd_groups
            safe = {key: value for key, value in args.items() if key not in PRIVATE}
            safe["message"] = exd_groups.redact(args.get("message"))
            first = run(safe, closed, True)
            if first.get("cancel"):
                return first
            if first.get("changed"):
                args = dict(args, default=first["value"])
                context = Context(args)
    if name in CUSTOM:
        def call(cls, method, this, values, default=None):
            return host._run_virtual("site_%s_%s" % (cls, method), this, cls + "." + method, list(values),
                                     original=lambda p: default, account=context.account, records=records)
        try:
            return CUSTOM[name](context, call) or {}
        except Exception:
            host.log("%s hooks failed: %s" % (name, traceback.format_exc(limit=4)))
            return {}
    cancelled = False
    changed = False
    for hook in SITES.get(name, ()):
        if not any(r.instance.__dict__.get("_exd_virtual_" + hook.kind) for r in records):
            continue
        if hook.only is not None and not hook.only(context):
            continue
        try:
            built = hook.build(context)
            if built is None:
                continue
            this, values = built[0], list(built[1])
            default = built[2] if len(built) > 2 else None
            param, early = host._run_virtual(
                hook.kind, this, hook.cls + "." + hook.method, values,
                original=lambda p, value=default: value(p) if callable(value) and not isinstance(value, type) else value,
                account=context.account, records=records)
        except Exception:
            host.log("%s.%s hook failed: %s" % (hook.cls, hook.method, traceback.format_exc(limit=4)))
            continue
        if hook.out is not None:
            result = hook.out(param) if getattr(hook.out, "param", False) else hook.out(param.getResult())
            if result is not KEEP and result != context.default:
                context.default = result
                changed = True
        elif early:
            cancelled = True
    if name in NOTIFY:
        cancelled = False
    result = {}
    if cancelled:
        result["cancel"] = True
    if changed:
        result["value"] = context.default
        result["changed"] = True
    return result


def by_param(fn):
    fn.param = True
    return fn


def argument(index, convert=_text):
    @by_param
    def read(param):
        return convert(param.args[index]) if len(param.args) > index else None
    return read


# Peers

def _verify_icon(c):
    return None, [c.peer()], 1


site("bot_verify",
     Hook("DialogObject", "getBotVerificationIcon", _verify_icon, _truthy),
     Hook("DialogObject", "getBotVerification", lambda c: (None, [c.peer()], drawable()), _truthy),
     Hook("ProfileActivity", "getBotVerificationDrawable", lambda c: (c.root, [c.dialog, False, 0], drawable()), _truthy),
     Hook("ChatAvatarContainer", "getBotVerificationDrawable",
          lambda c: (c.chat.avatarContainer if c.chat else None, [c.dialog, False], drawable()), _truthy))
site("profile_color",
     Hook("UserObject", "getProfileColorId", lambda c: (None, [c.peer()], c.default), _number, lambda c: c.dialog > 0),
     Hook("ChatObject", "getProfileColorId", lambda c: (None, [c.peer()], c.default), _number, lambda c: c.dialog < 0))
site("profile_collectible",
     Hook("PeerColor", "fromCollectible", lambda c: (None, [getattr(c.peer(), "emoji_status", None)], drawable()), _truthy),
     Hook("ProfileActivity", "setCollectibleGiftStatus",
          lambda c: (c.root, [getattr(c.peer(), "emoji_status", None)], True),
          by_param(lambda p: not (p.returnEarly and not p.getResult()))))
site("admin_rank",
     Hook("MessagesController", "getAdminRank",
          lambda c: (c.controller("MessagesController"), [abs(c.dialog), c.int("user_id")], c.default),
          lambda value: "" if value is None else str(value)))
site("phone_format",
     Hook("PhoneFormat", "format", lambda c: (instance("PhoneFormat"), [c.str("phone")], c.default),
          lambda value: "" if value is None else str(value)))
site("dialog_date",
     Hook("LocaleController", "formatDateChat", lambda c: (None, [c.int("date"), False], c.default),
          lambda value: "" if value is None else str(value)))
site("last_seen",
     Hook("LocaleController", "formatDateOnline", lambda c: (None, [c.int("date"), [False]], c.default),
          lambda value: "" if value is None else str(value)))
site("app_title",
     Hook("LocaleUtils", "getActionBarTitle", lambda c: (None, [], c.default),
          lambda value: "" if value is None else str(value)))
site("stars_balance",
     Hook("StarsController", "getBalance", lambda c: (instance("StarsController"), [False], c.default), _number))


def _row_cell(java_name, slot):
    def build(c):
        import android_views
        import exd_java
        import exd_java_more5
        cls = exd_java.lookup(java_name)
        cell = cls(None) if isinstance(cls, type) else exd_java_more5.UserCell(None)
        view = android_views.TextView(None)
        view.setText(c.str("default"))
        cell.nameTextView = view
        cell.currentName = c.str("default")
        cell.currentAccount = c.account
        cell.dialogId = cell.dialog_id = cell.currentDialogId = c.dialog
        peer = c.peer()
        cell.currentUser = peer if c.dialog > 0 else None
        cell.currentChat = peer if c.dialog < 0 else None
        cell.user, cell.chat = cell.currentUser, cell.currentChat
        cell.currentObject = cell.object = peer
        c.cell = cell
        return cell, [c.dialog, False, c.str("default")] if slot == "share" else ([0] if slot == "text" else []), None
    return build


@by_param
def _cell_text(param):
    return str(param.thisObject.nameTextView.getText() or "")


@by_param
def _cell_name(param):
    return str(param.thisObject.currentName or "")


def _search_layout(c):
    cell, values, default = _row_cell("org.telegram.ui.Cells.ProfileSearchCell", "name")(c)
    seen = {}
    def layout(param):
        seen["name"] = cell.currentName
    cell._seen = seen
    return cell, values, layout


@by_param
def _seen_name(param):
    cell = param.thisObject
    return str(cell._seen.get("name", cell.currentName) or "")


site("peer_row",
     Hook("UserCell", "update", _row_cell("org.telegram.ui.Cells.UserCell", "text"), _cell_text),
     Hook("UserCell2", "update", _row_cell("org.telegram.ui.Cells.UserCell2", "text"), _cell_text),
     Hook("GroupCreateUserCell", "update", _row_cell("org.telegram.ui.Cells.GroupCreateUserCell", "text"), _cell_text),
     Hook("ManageChatUserCell", "update", _row_cell("org.telegram.ui.Cells.ManageChatUserCell", "text"), _cell_text),
     Hook("ProfileSearchCell", "update", _row_cell("org.telegram.ui.Cells.ProfileSearchCell", "text"), _cell_name),
     Hook("ProfileSearchCell", "buildLayout", _search_layout, _seen_name),
     Hook("ShareDialogCell", "setDialog", _row_cell("org.telegram.ui.Cells.ShareDialogCell", "share"), argument(2)))


# Links

def _span(c):
    import exd_java_more
    return exd_java_more.URLSpan(c.str("url"))


site("link_open",
     Hook("URLSpanBrowser", "onClick", lambda c: (_span(c), [None])),
     Hook("URLSpanNoUnderline", "onClick", lambda c: (_span(c), [None])),
     Hook("URLSpanReplacement", "onClick", lambda c: (_span(c), [None])),
     Hook("Browser", "openAsInternalIntent", lambda c: (None, [c.activity, c.str("url")], False),
          only=lambda c: c.flag("internal")),
     Hook("MessagesController", "openByUserName",
          lambda c: (c.controller("MessagesController"), [_link_request(c)[1][1], c.chat or c.root, 1]),
          only=lambda c: c.flag("internal") and bool(_link_request(c)[1][1])),
     Hook("LaunchActivity", "openTelegramUrl", lambda c: (c.activity, [c.str("url")]),
          only=lambda c: c.flag("internal")),
     Hook("LaunchActivity", "runLinkRequest", lambda c: _link_request(c), only=lambda c: c.flag("internal")),
     Hook("AndroidUtilities", "handleProxyIntent",
          lambda c: (None, [c.activity, _view_intent(c.str("url")), False], False),
          only=lambda c: any(part in c.str("url") for part in ("proxy?", "socks?"))))


def _view_intent(url):
    import _compat
    import exd_java
    intent = _compat._Intent(_compat._Intent.ACTION_VIEW)
    try:
        uri = exd_java.lookup("android.net.Uri").parse(url)
        intent.setData(uri)
    except Exception:
        pass
    return intent


def _link_request(c):
    from urllib.parse import urlsplit, parse_qs
    parts = urlsplit(c.str("url"))
    query = {key: values[0] for key, values in parse_qs(parts.query).items()}
    tail = [p for p in parts.path.split("/") if p]
    username = query.get("domain") or (tail[0] if parts.scheme != "tg" and tail else None)
    group = query.get("invite") if parts.netloc == "join" else None
    if username and username.startswith("+"):
        username, group = None, username[1:]
    sticker = query.get("set") if parts.netloc == "addstickers" else None
    emoji = query.get("set") if parts.netloc == "addemoji" else None
    message = query.get("post") or (tail[1] if parts.scheme != "tg" and len(tail) > 1 and tail[1].isdigit() else None)
    values = [c.account, username, group, sticker, emoji, query.get("start"), query.get("startgroup"),
              query.get("startchannel"), query.get("admin"), None, None, None, query.get("text"), bool(query.get("url")),
              int(message) if message and message.isdigit() else None]
    return c.activity, values + [None] * 28


site("hashtag",
     Hook("ChatActivity", "openHashtagSearch", lambda c: (c.chat, [c.str("tag"), False])))
site("reply_jump",
     Hook("ChatActivity", "openOriginalReplyChat", lambda c: (c.chat, [c.message], False)))


# Bots

def _button(c):
    import exd_java
    data = c.str("data")
    try:
        raw = bytes.fromhex(data)
    except ValueError:
        raw = data.encode()
    kind = exd_java._tl("TL_inlineButtonTypeCallback", data=raw)
    return exd_java._tl("TL_keyboardInlineButton", text=c.str("text"), type=kind, data=raw)


def _inline_result(c):
    import exd_java
    found = exd_java._tl("TL_botInlineResult", id=c.str("result_id"), type=c.str("type"), title=c.str("title"),
                         description=c.str("description"), url=c.str("url"))
    return found if found is not None else instance("BotInlineResult")


def _inline_values(c):
    import exd_java
    params = exd_java.HashMap()
    params.put("id", c.str("result_id"))
    params.put("query_id", c.str("query_id"))
    params.put("bot", str(c.int("bot_id")))
    bot = c.peer(c.int("bot_id"))
    params.put("bot_name", str(getattr(bot, "username", "") or ""))
    return None, [c.chat, c.controller("AccountInstance"), _inline_result(c), params, c.dialog, None, None, None, None,
                  not c.flag("silent"), c.int("schedule"), 0, None, 0, 0]


site("bot_callback",
     Hook("SendMessagesHelper", "sendCallback",
          lambda c: (c.controller("SendMessagesHelper"), [True, c.message, _button(c), c.chat])),
     Hook("SendMessagesHelper", "isSendingCallback",
          lambda c: (c.controller("SendMessagesHelper"), [c.message, _button(c)], False)))
site("inline_result",
     Hook("SendMessagesHelper", "prepareSendingBotContextResult", _inline_values),
     Hook("ChatActivity", "sendBotInlineResult",
          lambda c: (c.chat, [_inline_result(c), not c.flag("silent"), c.int("schedule"), 0])))
site("webapp_show",
     Hook("BotWebViewSheet", "show", lambda c: (instance("BotWebViewSheet"), [])),
     Hook("ChatAttachAlertBotWebViewLayout", "onShow", lambda c: (instance("ChatAttachAlertBotWebViewLayout"), [None])))
site("webapp_close",
     Hook("BotWebViewSheet", "dismiss", lambda c: (instance("BotWebViewSheet"), [False])),
     Hook("ChatAttachAlertBotWebViewLayout", "onHide", lambda c: (instance("ChatAttachAlertBotWebViewLayout"), [])),
     notify=True)
site("webapp_loaded",
     Hook("WebViewClient", "onPageFinished",
          lambda c: (instance("WebViewClient"), [instance("WebView"), c.str("url")])), notify=True)
site("webapp_url",
     Hook("BotWebViewContainer", "onURLChanged",
          lambda c: (instance("BotWebViewContainer"), [c.str("url"), False, False])),
     Hook("WebViewClient", "onPageFinished",
          lambda c: (instance("WebViewClient"), [instance("WebView"), c.str("url")])), notify=True)


# Calls

_CALL_STATES = {"requesting": 14, "ringing": 16, "waiting": 13, "waiting_incoming": 15, "exchanging": 12,
                "init": 1, "init_ack": 2, "established": 3, "failed": 4, "hanging_up": 10, "ended": 11, "busy": 17}


def _call_service(c):
    service = instance("VoIPService")
    try:
        service.user = c.peer()
        service.currentState = _CALL_STATES.get(c.str("state"), 0)
    except Exception:
        pass
    return service


site("call_state",
     Hook("VoIPService", "onCreate", lambda c: (_call_service(c), []), only=lambda c: c.flag("first")),
     Hook("VoIPService", "dispatchStateChanged",
          lambda c: (_call_service(c), [_CALL_STATES.get(c.str("state"), 0)]),
          only=lambda c: c.str("state") in _CALL_STATES),
     Hook("VoIPService", "onDestroy", lambda c: (_call_service(c), []), only=lambda c: c.flag("last")),
     notify=True)
site("group_call",
     Hook("VoIPHelper", "showGroupCallAlert",
          lambda c: (None, [c.chat, c.peer(), None, c.flag("create"), c.controller("AccountInstance")])),
     Hook("VoIPHelper", "joinGroupCall",
          lambda c: (None, [c.chat, c.peer(), None, c.controller("AccountInstance")])))


# Recording

site("record_start",
     Hook("MediaController", "startRecording",
          lambda c: (c.controller("MediaController"), [c.account, c.dialog, None, None, None, 0, True, None, 0, 0, None])),
     Hook("ChatActivityEnterView", "updateRecordInterface",
          lambda c: (c.chat.getChatActivityEnterView() if c.chat else None, [0, True])))
site("record_stop",
     Hook("MediaController", "stopRecording",
          lambda c: (c.controller("MediaController"), [2 if c.flag("listen") else 1 if c.flag("send") else 0, True, 0, False, 0])),
     Hook("MediaController", "cleanRecording", lambda c: (c.controller("MediaController"), [True]),
          only=lambda c: not c.flag("send") and not c.flag("listen")),
     notify=True)


# Dialogs

DIALOG_ACTIONS = {"pin": 100, "read": 101, "delete": 102, "clear": 103, "mute": 104, "archive": 105, "block": 106,
                  "unarchive": 107, "add_folder": 109, "remove_folder": 110}


def _dialog_action(c):
    import exd_java
    return c.root, [exd_java.ArrayList([c.dialog]), DIALOG_ACTIONS[c.str("action")], True, False]


site("dialog_action",
     Hook("DialogsActivity", "performSelectedDialogsAction", _dialog_action,
          only=lambda c: c.str("action") in DIALOG_ACTIONS),
     Hook("MessagesController", "pinDialog",
          lambda c: (c.controller("MessagesController"), [c.dialog, not c.flag("pinned"), None, -1], True),
          only=lambda c: c.str("action") == "pin"),
     Hook("MessagesController", "deleteDialog",
          lambda c: (c.controller("MessagesController"), [c.dialog, 1 if c.str("action") == "clear" else 0, c.flag("revoke")]),
          only=lambda c: c.str("action") in ("delete", "clear")),
     Hook("MessagesController", "blockPeer", lambda c: (c.controller("MessagesController"), [c.dialog]),
          only=lambda c: c.str("action") == "block"))
site("dialogs_back",
     Hook("DialogsActivity", "onBackPressed", lambda c: (c.root, [True], True)),
     Hook("TopicsFragment", "onBackPressed", lambda c: (instance("TopicsFragment"), [True], True),
          only=lambda c: c.flag("forum")))


def _ids(c, key):
    import exd_java
    return exd_java.ArrayList([int(value) for value in c.get(key, ())])


def _filter(c):
    value = c.controller("MessagesController").getDialogFilterById(c.int("filter_id"))
    if value is None:
        value = instance("DialogFilter")
        value.id = c.int("filter_id")
        value.name = c.str("title")
    return value


def _filter_activity(c):
    screen = instance("FilterCreateActivity")
    try:
        screen.filter = _filter(c)
        screen.newFilterName = c.str("title")
    except Exception:
        pass
    return screen


site("filter_open",
     Hook("FilterCreateActivity", "updateRows", lambda c: (_filter_activity(c), [])),
     Hook("FilterCreateActivity", "checkDoneButton", lambda c: (_filter_activity(c), [False])), notify=True)
site("filter_save",
     Hook("FilterCreateActivity", "saveFilterToServer",
          lambda c: (None, [_filter(c), c.int("flags"), c.str("title"), None, False, c.int("color"), None, _ids(c, "always"),
                            _ids(c, "never"), None, c.flag("create"), False, True, True, False, _filter_activity(c), None])))
site("filter_delete",
     Hook("FilterCreateActivity", "deleteFolder", lambda c: (_filter_activity(c), [None])))
site("filter_pick",
     Hook("FilterCreateActivity", "selectChatsFor", lambda c: (_filter_activity(c), [c.flag("include")])),
     Hook("UsersSelectActivity", "createView", lambda c: (instance("UsersSelectActivity"), [c.activity])))
site("filter_picked",
     Hook("UsersSelectActivity", "onFragmentDestroy", lambda c: (instance("UsersSelectActivity"), [])), notify=True)
site("folder_invite",
     Hook("FolderBottomSheet", "updateCount", lambda c: (instance("FolderBottomSheet"), [False])),
     Hook("TitleCell", "setSelectedCount", lambda c: (instance("TitleCell"), [c.int("count"), False])), notify=True)
site("folder_join",
     Hook("FolderBottomSheet", "onJoinButtonClicked", lambda c: (instance("FolderBottomSheet"), [])))
site("folder_close",
     Hook("FolderBottomSheet", "dismiss", lambda c: (instance("FolderBottomSheet"), [])), notify=True)
site("join_alert",
     Hook("JoinGroupAlert", "<init>",
          lambda c: (instance("JoinGroupAlert"), [c.activity, c.peer(), c.str("hash"), c.root, None])))
site("unread_count",
     Hook("MainTabsActivity", "checkUnreadCount", lambda c: (instance("MainTabsActivity"), [True])), notify=True)


# Messages

def _reactions(c):
    import exd_java
    message = c.message
    results = exd_java.ArrayList()
    for entry in c.get("reactions", ()):
        if entry.get("paid"):
            reaction = exd_java._tl("TL_reactionPaid")
        elif entry.get("document_id"):
            reaction = exd_java._tl("TL_reactionCustomEmoji", document_id=int(entry["document_id"]))
        else:
            reaction = exd_java._tl("TL_reactionEmoji", emoticon=str(entry.get("emoji") or ""))
        count = exd_java._tl("TL_reactionCount", reaction=reaction, count=int(entry.get("count") or 0),
                             chosen=bool(entry.get("my")))
        count._index = int(entry.get("index") or 0)
        results.add(count)
    holder = exd_java._tl("TL_messageReactions", results=results)
    message.messageOwner.reactions = holder
    return holder


def _bubble(c):
    _reactions(c)
    return instance("ReactionsLayoutInBubble"), [c.message, False, False, None]


@by_param
def _reactions_left(param):
    message = param.args[0]
    holder = getattr(getattr(message, "messageOwner", None), "reactions", None)
    if param.returnEarly:
        return []
    return [{"index": entry._index, "count": int(entry.count or 0)}
            for entry in (getattr(holder, "results", None) or ()) if hasattr(entry, "_index")]


site("reactions", Hook("ReactionsLayoutInBubble", "setMessage", _bubble, _reactions_left))


_cells = {}


def _action_cell(c):
    import android_views
    if "action" not in _cells:
        _cells["action"] = type("ChatActionCell", (android_views.View,),
                                {"_java_name": "org.telegram.ui.Cells.ChatActionCell",
                                 "getMessageObject": lambda self: self.currentMessageObject,
                                 "getLayoutParams": lambda self: self._params,
                                 "setLayoutParams": lambda self, value: setattr(self, "_params", value)})
    cell = _cells["action"]()
    cell._params = instance("LayoutParams")
    cell.currentMessageObject = c.message
    return cell


def _service_message(c):
    cell = _action_cell(c)
    cell._before = str(c.message.messageText or "")
    cell._default = c.default
    return cell, [c.message]


@by_param
def _service_result(param):
    text = str(getattr(param.args[0], "messageText", "") or "") if param.args else ""
    return text if text != param.thisObject._before else param.thisObject._default


site("service_text",
     Hook("ChatActionCell", "setMessageObject", _service_message, _service_result),
     Hook("ChatActionCell", "createLayout", lambda c: (_action_cell(c), [c.str("default"), 0]), argument(0)))


class Adapter:
    _java_name = "org.telegram.ui.ChatActivity$ChatActivityAdapter"

    def __init__(self, chat, message):
        import exd_java
        self.messagesStartRow = 0
        self.messages = exd_java.ArrayList([message])
        self.this_0 = chat

    def getMessages(self):
        return self.messages

    def getMessage(self, position):
        return self.messages.get(position)

    def getMessageObject(self, position):
        return self.messages.get(position)


def _holder(c):
    import exd_java_more5
    return Adapter(c.chat, c.message), [exd_java_more5._ViewHolder(_action_cell(c)), 0]


def _shown(view):
    return bool(view is None or view._props.get("visibility", 0) == 0)


@by_param
def _bound(param):
    return not param.returnEarly and _shown(param.args[0].itemView)


@by_param
def _cell_shown(param):
    return _shown(param.thisObject)


site("service_visible",
     Hook("ChatActivityAdapter", "onBindViewHolder", _holder, _bound))
SITES["service_visible"].append(Hook("ChatActionCell", "setMessageObject", lambda c: (_action_cell(c), [c.message]), _cell_shown))
site("sticker_favorite",
     Hook("MediaDataController", "isStickerInFavorites", lambda c: (instance("MediaDataController"), [_document(c)], c.default),
          _truthy))
site("double_tap",
     Hook("MediaDataController", "getDoubleTapReaction", lambda c: (instance("MediaDataController"), [], c.default),
          lambda value: "" if value is None else str(value)))
site("summarizable",
     Hook("TranslateController", "isSummarizable", lambda c: (None, [c.message], c.default), _truthy))
site("summarize",
     Hook("TranslateController", "pushToSummarize",
          lambda c: (instance("TranslateController"), [c.message, c.str("lang") or None, None])))
site("feed_ads", Hook("FeedAdController", "isEnabled", lambda c: (instance("FeedAdController"), [], c.default), _truthy))
@by_param
def _ai_shown(param):
    return not param.returnEarly and bool(param.args[0])


site("ai_button",
     Hook("AiController", "canUseAI", lambda c: (None, [], c.default), _truthy),
     Hook("ChatAttachAlert", "showAiButton", lambda c: (instance("ChatAttachAlert"), [c.default]), _ai_shown),
     Hook("CaptionPhotoViewer", "showAiButton", lambda c: (instance("CaptionPhotoViewer"), [c.default]), _ai_shown))
site("forum_tabs",
     Hook("ChatObject", "areTabsEnabled", lambda c: (None, [c.peer()], c.default), _truthy,
          only=lambda c: c.dialog < 0))
site("select_limit", Hook("ChatActivity", "limitReached", lambda c: (c.chat, [], c.default), _truthy))
def _document(c):
    import exd_java
    return exd_java._tl("TL_document", id=c.int("document_id"))


# Screens

def _screen(java_name):
    def build(c):
        import android_views
        return instance(java_name), [c.activity], android_views.FrameLayout(None)
    return build


for _name, _hooks in {
    "screen_contacts": (("ContactsActivity", "createView"), ("ContactsActivity", "onResume")),
    "screen_members": (("ChatUsersActivity", "updateRows"),),
    "screen_admin_log": (("ChannelAdminLogActivity", "onResume"), ("ChannelAdminLogActivity", "loadMessages")),
    "screen_admin_log_close": (("ChannelAdminLogActivity", "onFragmentDestroy"),),
    "screen_members_close": (("ChatUsersActivity", "onFragmentDestroy"),),
    "screen_exd": (("BasePreferencesActivity", "createView"),),
}.items():
    site(_name, *(Hook(cls, method, _screen(cls) if method == "createView" else (
        lambda c, cls=cls, method=method: (instance(cls), [True] if method == "loadMessages" else []))) for cls, method in _hooks),
         notify=True)

site("devices_count",
     Hook("SettingsActivity", "getDevicesCount", lambda c: (instance("SettingsActivity"), [], c.default),
          lambda value: "" if value is None else str(value)))


def _sessions_screen(c):
    import exd_java
    screen = instance("SessionsActivity")
    values = []
    for entry in c.get("sessions", ()):
        found = exd_java._tl("TL_authorization", hash=int(entry.get("hash") or 0), app_name=str(entry.get("app") or ""),
                             device_model=str(entry.get("device") or ""), platform=str(entry.get("platform") or ""),
                             ip=str(entry.get("ip") or ""), country=str(entry.get("country") or ""))
        found._index = int(entry.get("index") or 0)
        values.append(found)
    screen.sessions = exd_java.ArrayList(values)
    screen.passwordSessions = exd_java.ArrayList()
    return screen, []


site("sessions_rows",
     Hook("SessionsActivity", "updateRows", _sessions_screen,
          by_param(lambda p: [entry._index for entry in p.thisObject.sessions if hasattr(entry, "_index")])))


# Chat

site("chat_search",
     Hook("MediaDataController", "searchMessagesInChat",
          lambda c: (instance("MediaDataController"), [c.str("query"), c.dialog, 0, 0, 0, 0, None, None, None])))
def _search_bar(c):
    bar = c.chat.getActionBar() if c.chat else None
    if bar is not None:
        bar._exd_search = c.flag("open")
    return bar


site("chat_search_toggle",
     Hook("ActionBar", "onSearchFieldVisibilityChanged", lambda c: (_search_bar(c), [c.flag("open")])),
     Hook("ActionBar", "closeSearchField", lambda c: (_search_bar(c), []),
          only=lambda c: not c.flag("open")), notify=True)
site("dialogs_message_search",
     Hook("DialogsSearchAdapter", "searchMessagesInternal",
          lambda c: (c.root.getSearchAdapter(), [c.str("query"), 0])),
     Hook("SearchAdapterHelper", "queryServerSearch",
          lambda c: (instance("SearchAdapterHelper"), [c.str("query"), True, True, True, True, False, 0, False, 0, 0])))
site("draft_apply",
     Hook("ChatActivity", "applyDraftMaybe", lambda c: (c.chat, [False])))
site("selection_title",
     Hook("ChatActivity", "updateActionModeTitle", lambda c: (c.chat, [])), notify=True)
site("chat_preview",
     Hook("ChatActivity", "setInPreviewMode", lambda c: (c.chat, [c.flag("open")])), notify=True)
site("chat_empty",
     Hook("ChatActivity", "createEmptyView", lambda c: (c.chat, [False], True),
          by_param(lambda p: not p.returnEarly)))
site("chat_theme",
     Hook("ChatActivity", "checkThemeEmoticonOrWallpaper", lambda c: (c.chat, [])),
     Hook("ThemeDelegate", "setupChatTheme", lambda c: (instance("ThemeDelegate"), [None, None, True, False])),
     notify=True)
site("send_video",
     Hook("SendMessagesHelper", "prepareSendingVideo",
          lambda c: (None, [c.controller("AccountInstance"), c.str("path"), None, None, None, c.dialog, None, None, None, None,
                            None, 0, None, True, 0, 0, False, False, c.str("caption"), None, 0, 0, 0, None])))
site("badge_bulletin",
     Hook("BadgesController", "showBadgeBulletin",
          lambda c: (instance("BadgesController"), [c.root, c.peer(), None, c.account, None, None])))
site("player_mini",
     Hook("FragmentContextView", "checkPlayer", lambda c: (instance("FragmentContextView"), [False])), notify=True)


# Attach

ATTACH_FIELDS = {"photo": ("photosEnabled",), "file": ("documentsEnabled",), "poll": ("pollsEnabled",),
                 "todo": ("todoEnabled",), "music": ("musicEnabled",)}
ATTACH_IDS = {"photo": 1, "music": 3, "file": 4, "location": 6, "poll": 9, "todo": 12}


ATTACH_ROWS = {"photo": "galleryButton", "music": "musicButton", "file": "documentButton",
               "location": "locationButton", "poll": "pollButton", "todo": "todoButton"}


class AttachAlert:
    _java_name = "org.telegram.ui.Components.ChatAttachAlert"

    def __init__(self, chat):
        self.baseFragment = chat
        self.photosEnabled = self.videosEnabled = self.documentsEnabled = True
        self.pollsEnabled = self.todoEnabled = self.musicEnabled = self.plainTextEnabled = True


class ButtonsAdapter:
    _java_name = "org.telegram.ui.Components.ChatAttachAlert$ButtonsAdapter"
    contactButton = documentButton = emojiButton = galleryButton = linksButton = locationButton = -1
    musicButton = pollButton = quickRepliesButton = richButton = stickerButton = todoButton = -1
    attachBotsStartRow = attachBotsEndRow = -1

    def __init__(self, alert, count, kinds=()):
        setattr(self, "this$0", alert)
        self.buttonsCount = count
        self.attachMenuBots = []
        for index, kind in enumerate(kinds):
            if kind in ATTACH_ROWS:
                setattr(self, ATTACH_ROWS[kind], index)
            elif kind == "bot":
                if self.attachBotsStartRow < 0:
                    self.attachBotsStartRow = index
                self.attachBotsEndRow = index + 1

    def getItemCount(self):
        return self.buttonsCount

    def notifyDataSetChanged(self):
        return None


def _attach_view(java_name, text):
    import android_views
    key = "attach" + java_name
    if key not in _cells:
        _cells[key] = type(java_name.rpartition("$")[2], (android_views.FrameLayout,), {"_java_name": java_name})
    view = _cells[key](None)
    view.textView = android_views.TextView(None)
    view.textView.setText(text)
    view.addView(view.textView)
    return view


def _attach(c, call):
    import exd_java_more5
    entries = list(c.get("buttons", ()))
    alert = AttachAlert(c.chat)
    adapter = ButtonsAdapter(alert, len(entries), [
        "bot" if int(e.get("bot_id") or 0) else str(e.get("kind") or "") for e in entries])
    call("ChatAttachAlert", "init", alert, [])
    call("ButtonsAdapter", "notifyDataSetChanged", adapter, [])
    count, _ = call("ButtonsAdapter", "getItemCount", adapter, [], len(entries))
    hidden = []
    for index, entry in enumerate(entries):
        text = str(entry.get("text") or "")
        kind = str(entry.get("kind") or "")
        bot = int(entry.get("bot_id") or 0)
        if bot:
            view = _attach_view("org.telegram.ui.Components.ChatAttachAlert$AttachBotButton", text)
            user = c.peer(bot)
            view.currentUser = user
            call("AttachBotButton", "setUser", view, [user])
            call("AttachBotButton", "setAttachBot", view, [user, None])
        else:
            view = _attach_view("org.telegram.ui.Components.ChatAttachAlert$AttachButton", text)
            view.currentId = ATTACH_IDS.get(kind, 0)
            call("AttachButton", "setTextAndIcon", view, [view.currentId, text, None])
        call("AttachButton", "updateCheckedState", view, [False])
        _, skipped = call("ButtonsAdapter", "onBindViewHolder", adapter, [exd_java_more5._ViewHolder(view), index])
        enabled = all(bool(getattr(alert, name, True)) for name in ATTACH_FIELDS.get(kind, ()))
        if skipped or not enabled or not _shown(view):
            hidden.append(index)
    return {"changed": True, "value": hidden} if hidden else {}


CUSTOM["attach_buttons"] = _attach
site("attach_buttons",
     Hook("ChatAttachAlert", "init"), Hook("ButtonsAdapter", "notifyDataSetChanged"),
     Hook("ButtonsAdapter", "getItemCount"), Hook("ButtonsAdapter", "onBindViewHolder"),
     Hook("AttachButton", "setTextAndIcon"), Hook("AttachButton", "updateCheckedState"),
     Hook("AttachBotButton", "setUser"), Hook("AttachBotButton", "setAttachBot"))


site("attach_click",
     Hook("ChatActivity", "processSelectedAttach", lambda c: (c.chat, [ATTACH_IDS.get(c.str("kind"), 0)])),
     Hook("ChatAttachAlert", "dismissWithButtonClick",
          lambda c: (AttachAlert(c.chat), [ATTACH_IDS.get(c.str("kind"), 0)])), notify=True)


# Pills

_pill_times = {}


def _pills(c, call):
    import time
    from exd_java_more5 import PillRegistry
    result = []
    for pill_id, entry in list(PillRegistry._pills.items()):
        if not PillRegistry._alive(entry):
            PillRegistry._pills.pop(pill_id, None)
            continue
        pill = entry["pill"]
        try:
            pill.getPillId()
            if time.monotonic() - _pill_times.get(pill_id, -1e9) > 60:
                _pill_times[pill_id] = time.monotonic()
                pill.onUpdateData()
            text = pill.displayText() if hasattr(pill, "displayText") else ""
        except Exception:
            _host().log("pill %s failed: %s" % (pill_id, traceback.format_exc(limit=3)))
            continue
        if _shown(pill):
            result.append({"id": pill_id, "text": text or str(getattr(entry["info"], "name", pill_id))})
    return {"changed": True, "value": result}


def pill_click(args):
    from exd_java_more5 import PillRegistry
    pill = PillRegistry.getPill(args.get("id"))
    if pill is None:
        return False
    try:
        return bool(pill.onPillLongClicked(pill)) if args.get("long") else pill.onPillClicked() is not False
    except Exception:
        _host().log("pill click failed: %s" % traceback.format_exc(limit=3))
        return False


CUSTOM["home_pills"] = _pills


# Field

class MenuItem:
    _java_name = "android.view.MenuItem"

    def __init__(self, item_id, title):
        self._id = int(item_id or 0)
        self._title = title
        self._visible = True
        self._listener = None

    def getItemId(self):
        return self._id

    def getTitle(self):
        return self._title

    def setTitle(self, title):
        self._title = title
        return self

    def setVisible(self, visible):
        self._visible = bool(visible)
        return self

    def isVisible(self):
        return self._visible

    def setOnMenuItemClickListener(self, listener):
        self._listener = listener
        return self

    def __getattr__(self, name):
        import _compat
        return _compat.bean(self, "android.view.MenuItem", name)


class Menu:
    _java_name = "android.view.Menu"

    def __init__(self):
        self._items = []

    def add(self, *args):
        item = MenuItem(args[1], args[3]) if len(args) >= 4 else MenuItem(0, args[-1] if args else "")
        self._items.append(item)
        return item

    def findItem(self, item_id):
        return next((item for item in self._items if item._id == int(item_id)), None)

    def removeItem(self, item_id):
        self._items = [item for item in self._items if item._id != int(item_id)]

    def size(self):
        return len(self._items)

    def getItem(self, index):
        return self._items[int(index)]


_field_menu = []


def _field_items(c, call):
    menu = Menu()
    first = []
    for row in c.get("native", ()):
        item = MenuItem(_field_id(row["text"], row["native"]), row["text"])
        item._native = row["native"]
        menu._items.append(item)
        first.append((item._native, str(item._title)))
    call("ChatActivity", "fillActionModeMenu", None, [menu, None, True, False, False, False])
    _field_menu[:] = menu._items
    items = []
    for index, item in enumerate(menu._items):
        if not item._visible or not item._title:
            continue
        native = item.__dict__.get("_native")
        items.append({"text": str(item._title), **({"index": index} if native is None else {"native": native})})
    if [(item.get("native"), item["text"]) for item in items] == first:
        return {}
    return {"changed": True, "value": items}


_FIELD_IDS = {"lng_mac_menu_cut": 16908320, "lng_mac_menu_copy": 16908321, "lng_mac_menu_paste": 16908322,
              "lng_mac_menu_select_all": 16908319}
_FIELD_NAMES = {"Cut": 16908320, "Copy": 16908321, "Paste": 16908322, "Select All": 16908319, "Undo": 16908338,
                "Redo": 16908339}


def _field_id(text, index):
    import _extera
    import json
    if text in _FIELD_NAMES:
        return _FIELD_NAMES[text]
    for key, value in _FIELD_IDS.items():
        shown = json.loads(_extera.ui_command(json.dumps({"op": "lang_get", "key": key, "owner": ""})) or "{}").get("text")
        if shown and shown.replace("&", "") == text:
            return value
    return 100000 + int(index)


def field_click(args):
    index = int(args.get("index", -1))
    if not 0 <= index < len(_field_menu):
        return False
    item = _field_menu[index]
    listener = getattr(item._listener, "onMenuItemClick", item._listener)
    if callable(listener):
        listener(item)
        return True
    chat = _host()._chat_for_event(int(args.get("dialog_id") or 0))
    field = chat.getChatActivityEnterView().getEditField()
    field.performMenuAction(item._id)
    return True


CUSTOM["field_menu"] = _field_items


# Messages

def _message_cell(c):
    return _host()._ChatMessageCell(c.message)


def _time_cell(c):
    cell = _message_cell(c)
    cell.currentTimeString = c.str("default")
    cell.timeTextWidth = 0
    return cell, [c.message]


@by_param
def _time_result(param):
    return _text(param.thisObject.currentTimeString)


def _touch(c):
    import exd_java
    event = exd_java.MotionEvent(c.int("action"), float(c.data.get("x") or 0), float(c.data.get("y") or 0))
    return _message_cell(c), [event]


def _delegate(build):
    return lambda c: (instance("ChatMessageCellDelegate"), [_message_cell(c), *build(c)])


@by_param
def _keep_default(param):
    return KEEP


site("message_time",
     Hook("ChatMessageCell", "measureTime", _time_cell, _time_result),
     Hook("ChatMessageCell", "timeString",
          lambda c: (_message_cell(c), [c.message, True], c.str("default")),
          lambda value: "" if value is None else str(value)))
site("message_touch",
     Hook("ChatMessageCell", "onTouchEvent", _touch),
     Hook("ChatMessageCell", "checkAdminTouchEvent", _touch, _keep_default),
     Hook("ChatMessageCell", "checkAdminMotionEvent", _touch, _keep_default))
site("avatar_menu",
     Hook("ChatMessageCellDelegate", "didLongPressUserAvatar",
          _delegate(lambda c: [c.peer(c.int("sender_id")), 0.0, 0.0, False]), only=lambda c: c.int("sender_id") > 0),
     Hook("ChatMessageCellDelegate", "didLongPressChannelAvatar",
          _delegate(lambda c: [c.peer(c.int("sender_id")), 0, 0.0, 0.0, False]), only=lambda c: c.int("sender_id") < 0))
site("bot_button",
     Hook("ChatMessageCellDelegate", "didPressBotButton", _delegate(lambda c: [_button(c)])),
     Hook("ChatMessageCellDelegate", "didPressCustomBotButton", _delegate(lambda c: [_button(c)])))


# Authors

def _number_text(value):
    return str(int(value or 0))


def _long(c):
    return int(c.str("default") or 0)


site("author_name", Hook("ChatMessageCell", "getAuthorName",
                         lambda c: (_named_cell(c), [], c.default), lambda v: "" if v is None else str(v)))
site("author_badge", Hook("ChatMessageCell", "getAuthorSecondaryBadge",
                          lambda c: (_named_cell(c), [], _long(c)), _number_text))
site("author_verified", Hook("ChatMessageCell", "getAuthorBotVerificationId",
                             lambda c: (_named_cell(c), [], _long(c)), _number_text))
site("reply_name", Hook("ChatMessageCell", "getNameFromDialogId",
                        lambda c: (_named_cell(c), [c.dialog], c.default), lambda v: "" if v is None else str(v)))


def _named_cell(c):
    import exd_java
    cell = _host()._ChatMessageCell(c.message or exd_java.message_object(
        {"id": 0, "dialog_id": c.dialog, "from_id": c.dialog, "text": ""}, 0))
    peer = c.peer()
    cell.currentUser, cell.currentChat = (peer, None) if c.dialog > 0 else (None, peer)
    return cell


def _topic_list(c):
    import exd_java
    from org.telegram.tgnet import TLRPC
    topic = TLRPC.TL_forumTopic(id=c.int("topic_id"), title=c.str("title"))
    return instance("TopicsController"), [abs(c.dialog)], exd_java.ArrayList([topic])


site("topic_visible", Hook("TopicsController", "getTopics", _topic_list, lambda value: bool(value and len(value))))
site("bot_button_long", Hook("ChatMessageCellDelegate", "didLongPressBotButton", _delegate(lambda c: [_button(c)])))


def _gift_item(c):
    import exd_gifts
    import exd_java_more2
    item = exd_java_more2.UItem("gift", 0, 0, c.str("title"))
    item.object = exd_gifts.saved_gift(c)
    return instance("Page"), [item, None, 0, 0.0, 0.0]


site("gift_click", Hook("Page", "onItemClick", _gift_item))


# Other names

def _profile_search(c):
    this, values = _row_cell("org.telegram.ui.Cells.ProfileSearchCell", "search")(c)[:2]
    return this, [c.peer(), None, c.str("default") or c.str("text"), None, False, False]


site("peer_row", Hook("ProfileSearchCell", "setData", _profile_search, only=lambda c: c.str("slot") in ("", "search")))
site("install_opened", Hook("PythonPluginsEngine", "showInstallDialog",
                            lambda c: (instance("PythonPluginsEngine"), [c.str("path")])))
site("player_mini", Hook("FragmentContextView", "updateStyle", lambda c: (instance("FragmentContextView"), [0])),
     Hook("FragmentContextView", "checkCreateView"))
site("sticker_used", Hook("ChatActivityEnterView", "onStickerSelected",
                          lambda c: (instance("ChatActivityEnterView"), [None, None, None, None, None, True, 0, 0])))


# Gifts

def _gifts(name):
    return lambda c, *args: getattr(__import__("exd_gifts"), name)(c, *args)


site("gift_info", Hook("StarGiftSheet", "set"), Hook("StarGiftSheet", "show"))
site("gift_send", Hook("SendGiftSheet", "fillItems"))
site("gift_open", Hook("SendGiftSheet", "show", _gifts("_open")))
CUSTOM["gift_info"] = _gifts("_info")
CUSTOM["gift_send"] = _gifts("_send")
site("field_menu", Hook("ChatActivity", "fillActionModeMenu"))
site("settings_row_menu",
     Hook("SettingsActivity", "onLongClick",
          lambda c: (instance("SettingsActivity"), [_row_item(c), None, 0, 0.0, 0.0], False), only=lambda c: not c.flag("exd")),
     Hook("PluginSettingsActivity", "onLongClick",
          lambda c: (instance("PluginSettingsActivity"), [_row_item(c), None, 0, 0.0, 0.0], False), only=lambda c: c.flag("plugin")),
     Hook("BasePreferencesActivity", "showCopyLinkOptions",
          lambda c: (instance("BasePreferencesActivity"), [None, c.str("link")]), only=lambda c: c.flag("exd")),
     Hook("SettingsRowMenu", "show", lambda c: (None, [None, None, c.str("link")])))


def _row_item(c):
    import exd_java_more2
    item = exd_java_more2.UItem("button", 0, 0, c.str("title"))
    item.link = c.str("link")
    return item


# Lifecycle

def _frag(c):
    return c.data["fragment"]


site("base_onFragmentDestroy",
     Hook("BaseFragment", "onFragmentDestroy", lambda c: (_frag(c), [])),
     Hook("BaseFragment", "finishFragment", lambda c: (_frag(c), [])), notify=True)
site("base_onFragmentCreate",
     Hook("BaseFragment", "onFragmentCreate", lambda c: (_frag(c), [], True)),
     Hook("BaseFragment", "presentFragment", lambda c: (c.root, [_frag(c)], True)), notify=True)
site("screen_settings_close",
     Hook("SettingsActivity", "onFragmentDestroy", lambda c: (instance("SettingsActivity"), [])), notify=True)
site("screen_plugin_settings",
     Hook("PluginsController", "openPluginSettings", lambda c: (instance("PluginsController"), [c.str("plugin"), _frag(c)])),
     Hook("UniversalFragment", "createView", lambda c: _screen("PluginSettingsActivity")(c)), notify=True)
site("screen_plugin_settings_close",
     Hook("PluginSettingsActivity", "onFragmentDestroy", lambda c: (_plugin_screen(c), [])), notify=True)
site("screen_storage",
     Hook("CacheControlActivity", "createView", lambda c: _screen("CacheControlActivity")(c)), notify=True)
site("shared_media",
     Hook("MediaDataController", "loadMedia",
          lambda c: (instance("MediaDataController"), [c.dialog, 50, 0, 0, c.int("type"), 0, 1, 0, 0, 0])), notify=True)
site("article_open",
     Hook("ArticleViewer", "open", lambda c: (instance("ArticleViewer"), [c.str("url")])))
site("proxy_changed",
     Hook("ConnectionsManager", "setProxySettings",
          lambda c: (None, [c.flag("enabled"), c.str("address"), c.int("port"), "", "", ""])), notify=True)
site("sticker_used",
     Hook("MediaDataController", "addRecentSticker",
          lambda c: (instance("MediaDataController"), [0, None, _document(c), c.int("date"), False])))
site("send_photo",
     Hook("SendMessagesHelper", "prepareSendingPhoto",
          lambda c: (None, [c.controller("AccountInstance"), c.str("path"), None, c.dialog, None, None, None, None,
                            None, None, None, 0, None, True, 0, 0, None, 0])))
site("send_document",
     Hook("SendMessagesHelper", "prepareSendingDocument",
          lambda c: (None, [c.controller("AccountInstance"), c.str("path"), c.str("path"), None, c.str("caption"), None,
                            c.dialog, None, None, None, None, None, True, 0, None, None, 0, False])))
def _author_cell(c):
    cell = _host()._ChatMessageCell(c.message)
    peer = c.peer()
    cell.currentUser, cell.currentChat = (peer, None) if c.dialog > 0 else (None, peer)
    return cell


site("emoji_status",
     Hook("ChatMessageCell", "getAuthorStatus", lambda c: (_author_cell(c), [], c.default), _number),
     Hook("UserObject", "getEmojiStatusDocumentId", lambda c: (None, [c.peer()], c.default), _number, lambda c: c.dialog > 0),
     Hook("DialogObject", "getEmojiStatusDocumentId",
          lambda c: (None, [getattr(c.peer(), "emoji_status", None)], c.default), _number))
site("user_premium",
     Hook("MessagesController", "isPremiumUser", lambda c: (c.controller("MessagesController"), [c.peer()], c.default), _truthy))
site("forward_allowed",
     Hook("MessageObject", "canForwardMessage", lambda c: (c.message, [], c.default), _truthy))
site("share_button",
     Hook("MessageObject", "needDrawShareButton", lambda c: (c.message, [], c.default), _truthy))


def _plugin_screen(c):
    import exd_java
    cls = exd_java.lookup("com.exteragram.messenger.plugins.ui.PluginSettingsActivity")
    screen = instance("PluginSettingsActivity")
    try:
        screen.pluginId = c.str("plugin")
    except Exception:
        pass
    return screen


# Data

site("inline_query",
     Hook("MentionsAdapter", "searchForContextBot",
          lambda c: (instance("MentionsAdapter"), [getattr(c.peer(c.int("bot_id")), "username", None), c.str("query")])),
     Hook("MentionsAdapter", "searchForContextBotResults",
          lambda c: (instance("MentionsAdapter"), [True, c.peer(c.int("bot_id")), c.str("query"), c.str("offset")])))
site("app_config",
     Hook("MessagesController", "applyAppConfig", lambda c: (c.controller("MessagesController"), [_json_object(c.get("config", {}))])),
     notify=True)
site("sticker_preview",
     Hook("ContentPreviewViewer", "run", lambda c: (instance("ContentPreviewViewer"), [_document(c)])))
site("short_name",
     Hook("UserObject", "getFirstName", lambda c: (None, [c.peer()], c.default),
          lambda value: "" if value is None else str(value)),
     Hook("UserObject", "getForcedFirstName", lambda c: (None, [c.peer()], c.default),
          lambda value: "" if value is None else str(value)))
site("install_opened",
     Hook("PluginsController", "showInstallDialog", lambda c: (instance("PluginsController"), [None, None])),
     Hook("InstallPluginBottomSheet", "<init>", lambda c: (instance("InstallPluginBottomSheet"), [None, None])),
     Hook("InstallPluginBottomSheet", "onViewCreated", lambda c: (instance("InstallPluginBottomSheet"), [None])), notify=True)
site("install_closed",
     Hook("InstallPluginBottomSheet", "dismiss", lambda c: (instance("InstallPluginBottomSheet"), [])), notify=True)
site("stories_bar",
     Hook("DialogsActivity", "updateStoriesVisibility", lambda c: (c.root, [True], True),
          by_param(lambda p: not p.returnEarly)))
site("player_lyrics",
     Hook("MusicPlayerSheet", "loadLyrics", lambda c: (_player_sheet(), [False])),
     Hook("MusicPlayerSheet", "updateProfileState", lambda c: (_player_sheet(), [False])))
site("player_modes",
     Hook("MusicPlayerSheet", "updateOrderButtons", lambda c: (_player_sheet(), [False])), notify=True)


def _player_sheet():
    import exd_player
    return exd_player.current() or instance("MusicPlayerSheet")


def _json_object(values):
    import exd_java
    entries = []
    for key, value in values.items():
        if isinstance(value, bool):
            node = exd_java._tl("TL_jsonBool", value=value)
        elif isinstance(value, (int, float)):
            node = exd_java._tl("TL_jsonNumber", value=float(value))
        elif isinstance(value, str):
            node = exd_java._tl("TL_jsonString", value=value)
        else:
            continue
        entries.append(exd_java._tl("TL_jsonObjectValue", key=key, value=node))
    return exd_java._tl("TL_jsonObject", value=exd_java.ArrayList(entries))


site("center_event",
     Hook("ChatActivity", "didReceivedNotification", lambda c: (c.data["chat"], c.data["values"]), only=lambda c: c.data["chat"] is not None),
     Hook("DialogsActivity", "didReceivedNotification", lambda c: (c.root, c.data["values"])),
     Hook("ChatAttachAlertPhotoLayout", "didReceivedNotification",
          lambda c: (instance("ChatAttachAlertPhotoLayout"), c.data["values"])),
     Hook("FragmentContextView", "didReceivedNotification", lambda c: (instance("FragmentContextView"), c.data["values"])),
     Hook("SharedMediaLayout", "didReceivedNotification", lambda c: (instance("SharedMediaLayout"), c.data["values"])),
     notify=True)
site("player_layout",
     Hook("AudioPlayerAlert", "updateLayout", lambda c: (c.data["sheet"], [])), notify=True)
site("player_track",
     Hook("MusicPlayerSheet", "checkIfMusicDownloaded", lambda c: (c.data["sheet"], [c.data["messages"][0]])),
     Hook("AudioPlayerAlert", "checkIfMusicDownloaded", lambda c: (c.data["sheet"], [c.data["messages"][0]])), notify=True)
site("dialogs_items",
     Hook("DialogsAdapter", "updateItemList", lambda c: (instance("DialogsAdapter"), [])), notify=True)
site("messages_stored",
     Hook("MessagesStorage", "putMessages",
          lambda c: (instance("MessagesStorage"), [__import__("exd_java").ArrayList(c.data["messages"]), True, True, False, 0, False, 0, 0])), notify=True)


# Plugins

site("plugin_delete",
     Hook("PluginsController", "deletePlugin", lambda c: (instance("PluginsController"), [c.str("plugin"), None])),
     Hook("PluginsController", "clearPluginSettingsPreferences",
          lambda c: (instance("PluginsController"), [c.str("plugin")])), notify=True)
site("plugin_setting",
     Hook("PythonPluginsEngine", "setPluginSetting",
          lambda c: (instance("PythonPluginsEngine"), [c.str("plugin"), c.str("key"), c.get("value")])), notify=True)
site("plugin_file",
     Hook("PythonPluginsEngine", "isPlugin", lambda c: (instance("PythonPluginsEngine"), [_file(c), c.message], c.default),
          _truthy))



def _round_info(c):
    import exd_java
    info = exd_java.lookup("org.telegram.messenger.VideoEditedInfo")()
    info.roundVideo = False
    info.originalPath = c.str("path")
    return instance("PhotoViewer"), [], info


def _flat(value):
    try:
        return bool(value.roundVideo)
    except Exception:
        return False


def _status_drawable(c):
    import exd_java_more5
    drawable = exd_java_more5.AnimatedEmojiDrawable
    receiver = type("StatusReceiver", (__import__("exd_java").JavaObject,), {})()
    receiver.count = c.default
    receiver.setAutoRepeatCount = lambda count: setattr(receiver, "count", int(count))
    receiver.setAutoRepeat = lambda mode: None
    view = drawable.__new__(drawable)
    view.cacheType = 7
    return view, [receiver]


def _frame(c):
    import base64
    import exd_java
    raw = base64.b64decode(c.str("default"))
    buffer = exd_java.ByteBuffer(raw)
    buffer.order(exd_java.ByteOrder.LITTLE_ENDIAN)
    return c.controller("MediaController"), [buffer, len(raw)]


@by_param
def _frame_out(param):
    import base64
    return base64.b64encode(bytes(param.args[0]._data)).decode()


def _mention(c):
    import android_views
    cell = type("MentionCell", (android_views.LinearLayout,), {"_java_name": "org.telegram.ui.Cells.MentionCell"})(None)
    cell.nameTextView, cell.usernameTextView = android_views.TextView(None), android_views.TextView(None)
    cell.imageView = android_views.ImageView(None)
    cell.nameTextView.setText(c.str("default"))
    return cell


def _command_cell(c):
    cell = _mention(c)
    cell.usernameTextView.setText(c.str("default"))
    return cell, [c.str("command"), c.str("default"), c.peer()]


@by_param
def _command_text(param):
    return str(param.thisObject.usernameTextView.getText() or "")


site("mention_user", Hook("MentionCell", "setUser", lambda c: (_mention(c), [c.peer()]), _cell_text))
site("mention_command", Hook("MentionCell", "setBotCommand", _command_cell, _command_text))
site("dialog_pinned",
     Hook("DialogsActivity", "isDialogPinned", lambda c: (c.root, [_dialog_object(c.dialog)], c.default), _truthy))


def _dialog_object(ident):
    import tgnet_bridge
    return tgnet_bridge.MessagesController.getInstance(0).dialogs_dict.get(int(ident))


def _settings_click(c, call):
    import android_views
    import exd_java_more2
    item = exd_java_more2.UItem("button", 0, 0, c.str("title"))
    item.link = c.str("id")
    param, early = _host()._run_virtual("settings_main_click", instance("SettingsActivity"), "SettingsActivity.onClick",
                                        [item, android_views.View(None), 0, 0.0, 0.0])
    return {"cancel": True} if early else {}


CUSTOM["settings_click"] = _settings_click
site("emoji_tab_title",
     Hook("EmojiPagesAdapter", "getPageTitle",
          lambda c: (instance("EmojiPagesAdapter"), [c.int("index")], c.str("default")),
          lambda value: "" if value is None else str(value)))
site("media_spoiler",
     Hook("MessageObject", "hasMediaSpoilers", lambda c: (c.message, [], c.default), _truthy))
site("emoji_columns",
     Hook("GridLayoutManager", "setSpanCount", lambda c: (instance("GridLayoutManager"), [c.int("default")]),
          argument(0, _number)))
site("status_loops",
     Hook("AnimatedEmojiDrawable", "updateAutoRepeat", _status_drawable, by_param(lambda p: p.args[0].count)))
site("artwork_small",
     Hook("MessageObject", "getArtworkUrl", lambda c: (None, [None, True]), by_param(lambda p: bool(p.args[1]))))
site("user_info_row",
     Hook("UserInfoCell", "addRow",
          lambda c: (instance("UserInfoCell"), [c.str("label"), c.str("default"), False]), argument(1)))
site("title_icons",
     Hook("ChatAvatarContainer", "setTitleIcons",
          lambda c: (c.chat.avatarContainer if c.chat else None, [drawable(), drawable()]),
          by_param(lambda p: any(value is not None for value in p.args[:2]) and not p.returnEarly)))
site("video_round", Hook("PhotoViewer", "getCurrentVideoEditedInfo", _round_info, _flat))
site("round_send",
     Hook("Delegate", "sendMedia", lambda c: (instance("Delegate"), [None, None, True, 0, 0, False, 0])))
site("record_frame", Hook("MediaController", "writeFrame", _frame, _frame_out))
site("send_video",
     Hook("SendMessagesHelper", "fillVideoAttribute",
          lambda c: (None, [c.str("path"), _round_attribute(), None]), _keep_default),
     Hook("MediaController", "scheduleVideoConvert",
          lambda c: (c.controller("MediaController"), [c.message, False, False, False], True), _keep_default))
site("send_photo",
     Hook("ChatActivity", "lambda$sendMedia$383",
          lambda c: (c.chat, [None, c.str("path"), c.str("path"), None, None, c.dialog]), _keep_default))


def _round_attribute():
    from org.telegram.tgnet import TLRPC
    return TLRPC.TL_documentAttributeVideo()


LOCAL = {"plugin_delete", "plugin_setting", "center_event", "messages_stored", "player_layout",
         "player_track", "dialogs_items", "base_onFragmentDestroy", "base_onFragmentCreate"}


def _file(c):
    import exd_java
    return exd_java.File(c.str("path"))


def local(name, **data):
    records = [r for r in list(_host()._records.values())
               if r.instance and (name != "plugin_setting" or r.id == data.get("plugin"))]
    if not any(r.instance.__dict__.get("_exd_virtual_" + hook.kind) for hook in SITES[name] for r in records):
        return {}
    return run(dict(data, site=name), records)


# Register

def register(base):
    known = base._HOST_KINDS.get("settings_main_click")
    base._HOST_KINDS["settings_main_click"] = {"settings_click", *((known,) if isinstance(known, str) else known or ())}
    for name, hooks in SITES.items():
        for hook in hooks:
            base._VIRTUAL_HOOKS[(hook.cls, hook.method)] = hook.kind
            if hook.cls == "MainTabsActivity":
                base._VIRTUAL_HOOKS[("DialogsActivity", hook.method)] = hook.kind
            if name not in LOCAL:
                base._EVENT_KINDS.setdefault(hook.kind, set()).add(name)
                base._HOST_KINDS.setdefault(hook.kind, set()).add(name)
