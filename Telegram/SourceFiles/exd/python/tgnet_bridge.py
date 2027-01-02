import json
import threading
import time

import _compat
import _extera
import tl_runtime

TLRPC = tl_runtime.TLRPC


def peer_info(dialog_id):
    try:
        return json.loads(_extera.peer_info(int(dialog_id or 0)) or "{}")
    except Exception:
        return {}


def get_input_peer(dialog_id):
    info = peer_info(dialog_id)
    kind = info.get("type")
    if info.get("self"):
        return TLRPC.TL_inputPeerSelf()
    if kind == "user":
        return TLRPC.TL_inputPeerUser(
            user_id=int(info.get("bare_id") or 0),
            access_hash=int(info.get("access_hash") or 0))
    if kind == "channel":
        return TLRPC.TL_inputPeerChannel(
            channel_id=int(info.get("bare_id") or 0),
            access_hash=int(info.get("access_hash") or 0))
    if kind == "chat":
        return TLRPC.TL_inputPeerChat(chat_id=int(info.get("bare_id") or 0))
    return TLRPC.TL_inputPeerEmpty()


def get_input_user(user_id):
    info = peer_info(user_id)
    if info.get("self"):
        return TLRPC.TL_inputUserSelf()
    if info.get("type") != "user":
        return TLRPC.TL_inputUserEmpty()
    return TLRPC.TL_inputUser(
        user_id=int(info.get("bare_id") or 0),
        access_hash=int(info.get("access_hash") or 0))


def get_input_channel(channel_id):
    dialog = -abs(int(channel_id or 0))
    info = peer_info(dialog)
    if info.get("type") != "channel":
        return TLRPC.TL_inputChannelEmpty()
    return TLRPC.TL_inputChannel(
        channel_id=int(info.get("bare_id") or 0),
        access_hash=int(info.get("access_hash") or 0))


def get_peer(dialog_id):
    dialog_id = int(dialog_id or 0)
    info = peer_info(dialog_id)
    kind = info.get("type")
    bare = int(info.get("bare_id") or abs(dialog_id))
    if kind == "channel":
        return TLRPC.TL_peerChannel(channel_id=bare)
    if kind == "chat":
        return TLRPC.TL_peerChat(chat_id=bare)
    return TLRPC.TL_peerUser(user_id=bare)


_pinned_peers = {}


class pin_peers:
    def __init__(self, objects):
        self.objects = objects
        self.previous = {}

    def __enter__(self):
        for key, value in self.objects.items():
            self.previous[key] = _pinned_peers.get(key)
            _pinned_peers[key] = value
        return self

    def __exit__(self, *args):
        for key, value in self.previous.items():
            if value is None:
                _pinned_peers.pop(key, None)
            else:
                _pinned_peers[key] = value


_put_guard = set()


def _notify_put(method, value):
    if value is None:
        return value
    key = (method, id(value))
    if key in _put_guard:
        return value
    try:
        import exd_java
        if exd_java.has_shim_hooks(MessagesController, method):
            _put_guard.add(key)
            try:
                getattr(MessagesController.getInstance(0), method)(value, False)
            finally:
                _put_guard.discard(key)
    except Exception:
        pass
    return value


def get_user(user_id):
    return _notify_put("putUser", _get_user(user_id))


def get_chat(chat_id):
    return _notify_put("putChat", _get_chat(chat_id))


def _get_user(user_id):
    pinned = _pinned_peers.get(("user", int(user_id or 0)))
    if pinned is not None:
        return pinned
    info = peer_info(user_id)
    if info.get("type") != "user":
        return None
    name = info.get("name") or ""
    first, _, last = name.partition(" ")
    return TLRPC.TL_user(
        id=int(info.get("bare_id") or user_id),
        access_hash=int(info.get("access_hash") or 0),
        first_name=first,
        last_name=last or None,
        username=info.get("username") or None,
        phone=info.get("phone") or None,
        bot=bool(info.get("bot")),
        premium=bool(info.get("premium")),
        verified=bool(info.get("verified")),
        scam=bool(info.get("scam")),
        fake=bool(info.get("fake")),
        contact=bool(info.get("contact")),
        deleted=bool(info.get("deleted")),
        support=bool(info.get("support")),
        self=bool(info.get("self")))


def _get_chat(chat_id):
    pinned = _pinned_peers.get(("chat", abs(int(chat_id or 0))))
    if pinned is not None:
        return pinned
    dialog = -abs(int(chat_id or 0))
    info = peer_info(dialog)
    kind = info.get("type")
    if kind == "channel":
        return TLRPC.TL_channel(
            id=int(info.get("bare_id") or abs(dialog)),
            access_hash=int(info.get("access_hash") or 0),
            title=info.get("name") or "",
            username=info.get("username") or None,
            megagroup=bool(info.get("megagroup")),
            broadcast=not info.get("megagroup"),
            forum=bool(info.get("forum")),
            verified=bool(info.get("verified")),
            scam=bool(info.get("scam")),
            fake=bool(info.get("fake")),
            creator=bool(info.get("creator")),
            left=bool(info.get("left")),
            participants_count=int(info.get("members") or 0))
    if kind == "chat":
        return TLRPC.TL_chat(
            id=int(info.get("bare_id") or abs(dialog)),
            title=info.get("name") or "",
            creator=bool(info.get("creator")),
            left=bool(info.get("left")),
            participants_count=int(info.get("members") or 0))
    return None


def get_user_full(user_id):
    info = peer_info(user_id)
    if info.get("type") != "user":
        return None
    full = TLRPC.TL_userFull(
        id=int(info.get("bare_id") or user_id),
        about=info.get("about") or None,
        blocked=bool(info.get("blocked")),
        common_chats_count=int(info.get("common_chats") or 0))
    full.user = get_user(user_id)
    return full


def get_chat_full(chat_id):
    dialog = -abs(int(chat_id or 0))
    info = peer_info(dialog)
    kind = info.get("type")
    if kind == "channel":
        return TLRPC.TL_channelFull(
            id=int(info.get("bare_id") or abs(dialog)),
            about=info.get("about") or "",
            participants_count=int(info.get("members") or 0))
    if kind == "chat":
        return TLRPC.TL_chatFull(
            id=int(info.get("bare_id") or abs(dialog)),
            about=info.get("about") or "")
    return None


def current_account():
    try:
        return int(_extera.get_selected_account() or 0)
    except Exception:
        return 0


def current_topic():
    try:
        return int(_extera.current_topic() or 0)
    except Exception:
        return 0


class _Instance(metaclass=_compat.ClassMeta):
    def __init__(self, account=0):
        self.currentAccount = account

    def __getattr__(self, item):
        if item.startswith("__"):
            raise AttributeError(item)
        import exd_java
        raise _compat.absent(exd_java._java_name_of(self), item)


class ConnectionsManager(_Instance):
    _java_name = "org.telegram.tgnet.ConnectionsManager"
    ConnectionStateConnecting = 1
    ConnectionStateWaitingForNetwork = 2
    ConnectionStateConnected = 3
    ConnectionStateConnectingToProxy = 4
    ConnectionStateUpdating = 5
    RequestFlagFailOnServerErrors = 2
    RequestFlagCanCompress = 4
    RequestFlagWithoutLogin = 8
    RequestFlagTryDifferentDc = 16
    RequestFlagForceDownload = 32
    RequestFlagInvokeAfter = 64
    RequestFlagNeedQuickAck = 128
    ConnectionTypeGeneric = 1
    DEFAULT_DATACENTER_ID = 2147483647
    _instances = {}

    @classmethod
    def getInstance(cls, account=0):
        account = int(account or 0)
        if account not in cls._instances:
            cls._instances[account] = cls(account)
        return cls._instances[account]

    def sendRequest(self, request, delegate=None, *args, **kwargs):
        import client_utils
        return client_utils.send_request(request, delegate)

    def cancelRequest(self, request_id, notify=False, *args):
        try:
            ident = int(request_id or 0)
        except Exception:
            return None
        if ident > 0:
            try:
                _extera.cancel_request(ident)
            except Exception:
                pass
        return None

    def getCurrentTime(self):
        return self.getCurrentTimeMillis() // 1000

    def getCurrentTimeMillis(self):
        return int(_extera.server_time_ms())

    def getTimeDifference(self):
        return round((self.getCurrentTimeMillis() - time.time_ns() // 1_000_000) / 1000)

    def getConnectionState(self):
        return int(_extera.connection_state())


class MessagesController(_Instance):
    _java_name = "org.telegram.messenger.MessagesController"
    _instances = {}

    def premiumFeaturesBlocked(self):
        return False

    def premiumPurchaseBlocked(self):
        return False

    def isPremiumUser(self, user=None):
        return bool(getattr(user, "premium", False)) if user is not None else UserConfig.getInstance(0).isPremium()

    @classmethod
    def getInstance(cls, account=0):
        account = int(account or 0)
        if account not in cls._instances:
            cls._instances[account] = cls(account)
        return cls._instances[account]

    def getInputPeer(self, dialog_or_peer):
        return get_input_peer(_dialog_of(dialog_or_peer))

    def getInputUser(self, user):
        if isinstance(user, tl_runtime.TLObject):
            user = getattr(user, "id", 0)
        return get_input_user(user)

    def getInputChannel(self, channel):
        if isinstance(channel, tl_runtime.TLObject):
            channel = getattr(channel, "id", 0)
        return get_input_channel(channel)

    def getPeer(self, dialog_id):
        return get_peer(dialog_id)

    DIALOG_FILTER_FLAG_CONTACTS = 0x00000001
    DIALOG_FILTER_FLAG_NON_CONTACTS = 0x00000002
    DIALOG_FILTER_FLAG_GROUPS = 0x00000004
    DIALOG_FILTER_FLAG_CHANNELS = 0x00000008
    DIALOG_FILTER_FLAG_BOTS = 0x00000010
    DIALOG_FILTER_FLAG_EXCLUDE_MUTED = 0x00000020
    DIALOG_FILTER_FLAG_EXCLUDE_READ = 0x00000040
    DIALOG_FILTER_FLAG_EXCLUDE_ARCHIVED = 0x00000080
    DIALOG_FILTER_FLAG_ONLY_ARCHIVED = 0x00000100
    DIALOG_FILTER_FLAG_ALL_CHATS = 0x0000001F
    def __init__(self, account=0):
        super().__init__(account)
        self._put_users = {}
        self._put_chats = {}

    def getMessagesStorage(self):
        from exd_java_more2 import MessagesStorage
        return MessagesStorage.getInstance(self.currentAccount)

    def getNotificationCenter(self):
        from exd_android import NotificationCenter
        return NotificationCenter.getInstance(self.currentAccount)

    def getConnectionsManager(self):
        return ConnectionsManager.getInstance(self.currentAccount)

    def getUserConfig(self):
        return UserConfig.getInstance(self.currentAccount)

    def getDialogFolderId(self, dialog_id):
        dialog = self.getDialog(dialog_id)
        return int(dialog.folder_id) if dialog is not None else 0

    def isDialogPinned(self, dialog_id, folder_id=None):
        dialog = self.getDialog(dialog_id)
        return bool(dialog and dialog.pinned and (folder_id is None or dialog.folder_id == int(folder_id)))

    def getPinnedCount(self, folder_id=0):
        return sum(1 for d in self.getDialogs(folder_id) if d.pinned)

    def getDialogFilterById(self, filter_id):
        return next((entry for entry in self.getDialogFilters() if entry.id == int(filter_id)), None)

    def getDialogMessage(self, dialog_id):
        dialog = self.getDialog(dialog_id)
        if dialog is None or not dialog.top_message:
            return None
        return self.getMessagesStorage().getMessageObject(dialog.id, dialog.top_message)

    def getDialogsCount(self, folder_id=0):
        return len(self.getDialogs(folder_id))

    @property
    def dialogs_dict(self):
        import exd_java_more4
        result = exd_java_more4.LongSparseArray()
        for dialog in self.getAllDialogs():
            result.put(dialog.id, dialog)
        return result

    @property
    def allDialogs(self):
        return self.getAllDialogs()

    @property
    def dialogsByFolder(self):
        import exd_java_more4
        result = exd_java_more4.SparseArray()
        for dialog in self.getAllDialogs():
            bucket = result.get(dialog.folder_id)
            if bucket is None:
                bucket = tl_runtime.ArrayList()
                result.put(dialog.folder_id, bucket)
            bucket.add(dialog)
        return result

    def getUser(self, user_id):
        found = get_user(user_id)
        if found is None:
            try:
                found = self._put_users.get(int(user_id or 0))
            except (TypeError, ValueError):
                found = None
        return found

    def getChat(self, chat_id):
        found = get_chat(chat_id)
        if found is None:
            try:
                found = self._put_chats.get(int(chat_id or 0))
            except (TypeError, ValueError):
                found = None
        return found

    @staticmethod
    def _store(target, value):
        ident = getattr(value, "id", None)
        if ident is None and isinstance(value, dict):
            ident = value.get("id")
        try:
            ident = int(ident or 0)
        except (TypeError, ValueError):
            return False
        if ident:
            target[ident] = value
        return bool(ident)

    def putUser(self, user=None, *args, **kwargs):
        return MessagesController._store(self._put_users, user)

    def putChat(self, chat=None, *args, **kwargs):
        return MessagesController._store(self._put_chats, chat)

    def putUsers(self, users=None, *args, **kwargs):
        for user in list(users or ()):
            MessagesController._store(self._put_users, user)

    def putChats(self, chats=None, *args, **kwargs):
        for chat in list(chats or ()):
            MessagesController._store(self._put_chats, chat)

    def getDialogFiltersList(self):
        return self.getDialogFilters()

    @property
    def dialogFilters(self):
        return self.getDialogFilters()

    def getUserOrChat(self, username):
        try:
            dialog = int(_extera.peer_by_username(str(username or "")) or 0)
        except Exception:
            dialog = 0
        if dialog > 0:
            return get_user(dialog)
        if dialog < 0:
            return get_chat(dialog)
        return None

    def _send(self, request):
        import client_utils
        return client_utils.send_request(request, None, self.currentAccount)

    @staticmethod
    def _is_channel(dialog_id):
        try:
            return int(dialog_id) < 0 and peer_info(int(dialog_id)).get("type") == "channel"
        except Exception:
            return False

    def openByUserName(self, username, fragment=None, *args):
        name = str(username or "").lstrip("@").strip()
        if not name:
            return
        _extera.open_url("tg://resolve?domain=" + name)

    def deleteMessages(self, messages=None, randoms=None, encrypted=None, dialog_id=0, *args):
        ids = [int(x) for x in (messages or [])]
        dialog_id = int(dialog_id or 0)
        if not ids:
            return
        for_all = bool(args[0]) if args and isinstance(args[0], bool) else True
        if self._is_channel(dialog_id):
            self._send(TLRPC.TL_channels_deleteMessages(channel=get_input_channel(-dialog_id),
                                                        id=tl_runtime.ArrayList(ids)))
        else:
            self._send(TLRPC.TL_messages_deleteMessages(revoke=for_all, id=tl_runtime.ArrayList(ids)))

    def pinDialog(self, dialog_id, pin=True, *args):
        self._send(TLRPC.TL_messages_toggleDialogPin(
            pinned=bool(pin), peer=TLRPC.TL_inputDialogPeer(peer=get_input_peer(int(dialog_id)))))
        return True

    def markDialogAsRead(self, dialog_id, max_id=0, *args):
        dialog_id = int(dialog_id)
        if self._is_channel(dialog_id):
            self._send(TLRPC.TL_channels_readHistory(channel=get_input_channel(-dialog_id), max_id=int(max_id)))
        else:
            self._send(TLRPC.TL_messages_readHistory(peer=get_input_peer(dialog_id), max_id=int(max_id)))

    def isForum(self, dialog_id, *args):
        try:
            return bool(peer_info(int(dialog_id)).get("forum"))
        except Exception:
            return False

    def isDialogMuted(self, dialog_id, *args):
        dialog = self.getDialog(dialog_id)
        if dialog is not None:
            return bool(dialog.muted)
        try:
            return bool(peer_info(int(dialog_id)).get("muted"))
        except Exception:
            return False

    def getAllDialogs(self):
        from exd_java import ArrayList
        current = _dialog_scope.get()
        if current is not None and current[0] == self.currentAccount:
            return current[1]
        return ArrayList(_dialogs())

    def getDialogs(self, folder_id=0):
        from exd_java import ArrayList
        return ArrayList([d for d in self.getAllDialogs() if int(d.folder_id) == int(folder_id)])

    def sortDialogs(self, chats=None):
        rows = self.getAllDialogs()
        rows.sort(key=lambda d: (not d.pinned, 0 if d.pinned else -d.last_message_date))

    def getDialog(self, dialog_id):
        return next((d for d in self.getAllDialogs() if int(d.id) == int(dialog_id)), None)

    def getDialogFilters(self):
        from exd_java import ArrayList
        return ArrayList(_filters())

    def getUserFull(self, user_id):
        if isinstance(user_id, tl_runtime.TLObject):
            user_id = getattr(user_id, "id", 0)
        return get_user_full(int(user_id or 0))

    def getChatFull(self, chat_id):
        if isinstance(chat_id, tl_runtime.TLObject):
            chat_id = getattr(chat_id, "id", 0)
        return get_chat_full(int(chat_id or 0))


from contextvars import ContextVar
from contextlib import contextmanager

_dialog_scope = ContextVar("exd_dialog_scope", default=None)


@contextmanager
def dialog_scope(controller):
    rows = controller.getAllDialogs()
    token = _dialog_scope.set((controller.currentAccount, rows))
    try:
        yield rows
    finally:
        _dialog_scope.reset(token)


_dialogs_seen = {}


def _dialogs():
    try:
        raw = _extera.dialogs_list() or "[]"
        seen = _dialogs_seen.get(current_account())
        if seen is not None and seen[0] == raw and time.monotonic() - seen[1] < 1.0:
            return list(seen[2])
        data = json.loads(raw)
    except Exception:
        return []
    result = []
    for entry in data:
        dialog = TLRPC.TL_dialog(
            id=int(entry.get("id") or 0), unread_count=int(entry.get("unread") or 0),
            pinned=bool(entry.get("pinned")), top_message=int(entry.get("top_message") or 0),
            folder_id=int(entry.get("folder_id") or 0))
        dialog.id = int(entry.get("id") or 0)
        dialog.peer = get_peer(dialog.id)
        dialog.last_message_date = int(entry.get("date") or 0)
        dialog.unread_mark = bool(entry.get("unread_mark"))
        dialog.muted = bool(entry.get("muted"))
        dialog.title = str(entry.get("name") or "")
        dialog.notify_settings = TLRPC.TL_peerNotifySettings(mute_until=2147483647 if dialog.muted else 0)
        dialog.unread_mentions_count = int(entry.get("mentions") or 0)
        result.append(dialog)
    _dialogs_seen[current_account()] = (raw, time.monotonic(), tuple(result))
    return result


class _DialogFilter:
    _java_name = "org.telegram.messenger.MessagesController$DialogFilter"

    def __init__(self, data, dialogs=None):
        import exd_java_more4
        self.id = int(data.get("id") or 0)
        self.name = str(data.get("title") or "")
        self.emoticon = str(data.get("emoji") or "")
        self.color = int(data.get("color", 255))
        if self.color == 255:
            self.color = -1
        self.flags = int(data.get("flags") or 0)
        self.locked = bool(data.get("locked"))
        self.selected = bool(data.get("selected"))
        self._chatlist = bool(data.get("chatlist"))
        self.has_my_invites = bool(data.get("has_my_links"))
        self._members = set(map(int, data.get("chats") or ()))
        self.alwaysShow = tl_runtime.ArrayList(map(int, data.get("always") or ()))
        self.neverShow = tl_runtime.ArrayList(map(int, data.get("never") or ()))
        self.pinnedDialogs = exd_java_more4.LongSparseArray()
        for index, ident in enumerate(data.get("pinned") or ()):
            self.pinnedDialogs.put(int(ident), index)
        source = _dialogs() if dialogs is None else dialogs
        members = [d for d in source if self.includesDialog(0, d.id)]
        members.sort(key=lambda d: self.pinnedDialogs.get(d.id, len(source)))
        self.dialogs = tl_runtime.ArrayList(members)
        self.unreadCount = sum(bool(d.unread_count or d.unread_mark) for d in members)

    def isDefault(self):
        return self.id == 0

    def includesDialog(self, account, dialog_id, *args):
        ident = _dialog_of(dialog_id)
        return ident not in self.neverShow and (ident in self._members or ident in self.alwaysShow
                                               or self.pinnedDialogs.containsKey(ident))

    def isChatlist(self):
        return self._chatlist

    def isPinned(self, dialog_id):
        return self.pinnedDialogs.containsKey(_dialog_of(dialog_id))

    def getPinnedCount(self):
        return self.pinnedDialogs.size()


def _dialog_subset(ids):
    wanted = {int(x) for x in ids}
    return [d for d in _dialogs() if int(d.id) in wanted]


def _filters():
    try:
        data = json.loads(_extera.dialog_filters() or "[]")
    except Exception:
        return []
    dialogs = _dialogs()
    return [_DialogFilter(entry, dialogs) for entry in data]


def _dialog_of(value):
    if isinstance(value, tl_runtime.TLObject):
        for attr, sign in (("user_id", 1), ("channel_id", -1), ("chat_id", -1)):
            bare = getattr(value, attr, None)
            if bare:
                return sign * int(bare)
        bare = getattr(value, "id", 0)
        return int(bare or 0)
    return int(value or 0)


def self_id():
    try:
        return int(_extera.self_id() or 0)
    except Exception:
        return 0


class UserConfig(_Instance):
    _java_name = "org.telegram.messenger.UserConfig"
    selectedAccount = 0
    _instances = {}
    _id_lock = threading.Lock()

    def __init__(self, account=0):
        super().__init__(account)
        self.lastSendMessageId = -210000

    @classmethod
    def getInstance(cls, account=0):
        account = int(account or 0)
        with cls._id_lock:
            if account not in cls._instances:
                cls._instances[account] = cls(account)
            return cls._instances[account]

    @property
    def clientUserId(self):
        return self_id()

    def getClientUserId(self):
        return self_id()

    def getCurrentUser(self):
        return get_user(self_id())

    def isClientActivated(self):
        return self_id() != 0

    def isPremium(self):
        try:
            return bool(peer_info(self_id()).get("premium"))
        except Exception:
            return False

    def hasPremiumOnAccounts(self):
        return self.isPremium()

    def getNewMessageId(self):
        with self._id_lock:
            value = self.lastSendMessageId
            self.lastSendMessageId -= 1
            return value


class _ClassGetter:
    def __init__(self, name):
        self.name = name

    def __get__(self, obj, owner):
        name = owner.__dict__.get("_java_name") or self.name

        def getter(*args):
            import exd_java
            return exd_java.JavaClassInfo(name, owner)
        return getter


def _class_getter(name):
    return _ClassGetter(name)


class ChatActivity(_Instance):
    _java_name = "org.telegram.ui.ChatActivity"

    @property
    def actionBar(self):
        return self.getActionBar()

    def getActionBar(self):
        import exd_java_more2
        bar = self.__dict__.get("_exd_action_bar")
        if bar is None:
            bar = exd_java_more2.ActionBar()
            self.__dict__["_exd_action_bar"] = bar
        return bar

    def __init__(self, dialog_id=0):
        super().__init__(0)
        self._dialog_id = int(dialog_id or 0)
        self.userId = max(0, self._dialog_id)
        self.chatId = max(0, -self._dialog_id)
        self.currentChatId = self.chatId
        self.fragmentView = None
        self._arguments = None
        self._paused = True
        self._destroyed = False
        self.fullyVisible = False
        self.transitionFinished = False

    @property
    def avatarContainer(self):
        import extera_host
        if "_header" not in self.__dict__:
            import exd_player
            self._header = exd_player.ChatAvatarContainer(self.getContext(), self)
        return self._header

    animatedAvatarContainer = avatarContainer

    def getArguments(self):
        if self._arguments is None:
            from exd_java import Bundle
            self._arguments = Bundle()
            if self.userId:
                self._arguments.putLong("user_id", self.userId)
            if self.chatId:
                self._arguments.putLong("chat_id", self.chatId)
        return self._arguments

    def getParentLayout(self):
        return navigation

    def getFragmentView(self):
        return self.fragmentView

    def createView(self, context):
        import android_views
        if self.fragmentView is None:
            self.fragmentView = android_views.FrameLayout(context)
        return self.fragmentView

    def onFragmentCreate(self):
        self._destroyed = False
        return True

    def onResume(self):
        self._paused = False

    def onTransitionAnimationEnd(self, isOpen, backward):
        self.transitionFinished = True
        self.fullyVisible = bool(isOpen)

    def onBecomeFullyVisible(self):
        self.fullyVisible = True

    def onBecomeFullyHidden(self):
        self.fullyVisible = False

    def onPause(self):
        self._paused = True
        self.transitionFinished = False
        self.fullyVisible = False

    def isPaused(self):
        return self._paused

    def onFragmentDestroy(self):
        self._paused = True
        self._destroyed = True
        self.fragmentView = None

    def isFinished(self):
        return self._destroyed

    def getDialogId(self):
        return self._dialog_id

    def getCurrentChat(self):
        return get_chat(self._dialog_id) if self._dialog_id < 0 else None

    def getCurrentUser(self):
        return get_user(self._dialog_id) if self._dialog_id > 0 else None

    def getCurrentEncryptedChat(self):
        return None

    def getCurrentAccount(self):
        return current_account()

    def getMessagesController(self):
        return MessagesController.getInstance(0)

    def getConnectionsManager(self):
        return ConnectionsManager.getInstance(0)

    def getUserConfig(self):
        return UserConfig.getInstance(0)

    def getTopicId(self):
        return current_topic()

    def getThreadId(self):
        return current_topic()

    def isInScheduleMode(self):
        return self.getChatActivityEnterView().isInScheduleMode()

    def getReplyingMessageObject(self):
        return self.getChatActivityEnterView().getReplyingMessageObject()

    def getEditingMessageObject(self):
        return self.getChatActivityEnterView().getEditingMessageObject()

    def getChatMode(self):
        return 0

    getClass = _class_getter("org.telegram.ui.ChatActivity")

    def getParentActivity(self):
        return _compat._LaunchActivity.instance

    def startActivityForResult(self, intent, request_code=0, *args):
        return _compat._LaunchActivity.instance.startActivityForResult(intent, request_code)

    def getContext(self):
        return self.getParentActivity()


class ProfileActivity(ChatActivity):
    _java_name = "org.telegram.ui.ProfileActivity"
    getClass = _class_getter("org.telegram.ui.ProfileActivity")

    def getUserId(self):
        return self._dialog_id if self._dialog_id > 0 else 0

    def getChatId(self):
        return -self._dialog_id if self._dialog_id < 0 else 0


class DialogsActivity(ChatActivity):
    _java_name = "org.telegram.ui.DialogsActivity"
    getClass = _class_getter("org.telegram.ui.DialogsActivity")

    def getDialogsType(self):
        return self.getArguments().getInt("dialogsType", 0)

    def getFolderId(self):
        return self.getArguments().getInt("folderId", 0)

    def getDialogsArray(self, *args):
        folder = int(args[2]) if len(args) > 2 else self.getFolderId()
        from exd_java import ArrayList
        account = int(args[0]) if args else self.currentAccount
        if not folder and account == self.currentAccount and self.__dict__.get("filterTabsView") is not None:
            selected = self.getSelectedFilter()
            if selected is not None and not selected.isDefault():
                return ArrayList(selected.dialogs)
        return ArrayList(MessagesController.getInstance(account).getDialogs(folder))

    def updateFilterTabs(self, animated=False, force=False):
        from exd_java_more4 import FilterTabsView
        self.dialogFilters = MessagesController.getInstance(self.currentAccount).getDialogFilters()
        if self.__dict__.get("filterTabsView") is None:
            self.filterTabsView = FilterTabsView()
        self.filterTabsView.bindFilters(self.dialogFilters, animated, force)

    def getFilterTabsView(self):
        if self.__dict__.get("filterTabsView") is None:
            self.updateFilterTabs()
        return self.filterTabsView

    def getSelectedFilter(self):
        tabs = self.getFilterTabsView()
        return next((f for f in self.dialogFilters if f.id == tabs.getCurrentStableId()), None)

    def updateRows(self):
        self.dialogs = self.getDialogsArray(self.currentAccount, self.getDialogsType(), self.getFolderId(), False)

    def updateCounters(self, animated=False):
        rows = self.__dict__.get("dialogs")
        if rows is None:
            self.updateRows()
            rows = self.__dict__.get("dialogs") or []
        unread = [d for d in rows if d.unread_count or d.unread_mark]
        self.unreadDialogsCount = len(unread)
        self.unreadCount = sum(max(1, int(d.unread_count)) for d in unread)
        self.unmutedDialogsCount = sum(1 for d in unread if not d.muted)

    def updateDialogsHint(self):
        self.dialogsEmpty = not self.__dict__.get("dialogs")

    def getSearchAdapter(self):
        adapter = self.__dict__.get("dialogsSearchAdapter")
        if adapter is None:
            import exd_java_more5
            adapter = exd_java_more5._DialogsSearchAdapter()
            adapter.currentAccount = self.currentAccount
            self.dialogsSearchAdapter = adapter
        return adapter

    def onSearchExpand(self):
        self.searching = True
        self.searchWas = False

    def closeSearch(self):
        self.searching = self.searchWas = False
        adapter = self.__dict__.get("dialogsSearchAdapter")
        if adapter is not None:
            adapter.clearSearch()

    closeSearching = closeSearch

    def showSearch(self, show, animated=True, update=True, *args):
        if show:
            self.onSearchExpand()
        else:
            self.closeSearch()

    def isSearching(self):
        return bool(self.__dict__.get("searching"))

    def isDialogPinned(self, dialog_id, *args):
        return MessagesController.getInstance(self.currentAccount).isDialogPinned(
            _dialog_of(dialog_id), self.getFolderId())

    def getPinnedCount(self, *args):
        return MessagesController.getInstance(self.currentAccount).getPinnedCount(self.getFolderId())

    def getDialogsActivity(self):
        return self


class ActionBarLayout:
    _java_name = "org.telegram.ui.ActionBar.ActionBarLayout"

    def __init__(self):
        self.dialogs = None
        self.chat = None
        self.profile = None

    def root(self):
        if self.dialogs is None:
            self.dialogs = DialogsActivity(0)
        return self.dialogs

    def getFragmentStack(self):
        from exd_java import ArrayList
        return ArrayList([f for f in (self.root(), self.chat, self.profile) if f is not None])

    def getLastFragment(self):
        return self.profile or self.chat or self.root()

    def getPreviousFragment(self):
        stack = self.getFragmentStack()
        return stack[-2] if len(stack) > 1 else None

    def presentFragment(self, fragment, *args):
        import exd_pickers
        return exd_pickers.present(fragment)


navigation = ActionBarLayout()


def current_fragment():
    if navigation.profile is not None or navigation.chat is not None:
        return navigation.getLastFragment()
    try:
        dialog = int(_extera.current_peer() or 0)
    except Exception:
        dialog = 0
    if not dialog:
        return navigation.root()
    return ChatActivity(dialog)


class RequestDelegate:
    def __init__(self, fn=None):
        self._fn = fn

    def run(self, response, error):
        if self._fn:
            self._fn(response, error)


def install(shims):
    shims.setdefault("org.telegram.ui.ActionBar", {})["ActionBarLayout"] = ActionBarLayout
    tgnet = shims.setdefault("org.telegram.tgnet", {})
    tgnet.update({
        "TLRPC": TLRPC,
        "TLObject": tl_runtime.TLObject,
        "ConnectionsManager": ConnectionsManager,
        "RequestDelegate": RequestDelegate,
    })
    tl = shims.setdefault("org.telegram.tgnet.tl", {})
    for name in ("TL_stars", "TL_account", "TL_bots", "TL_stories",
                 "TL_payments", "TL_chatlists", "TL_fragment", "TL_premium",
                 "TL_smsjobs", "TL_phone", "TL_business", "TL_stats",
                 "TL_channels", "TL_messages", "TL_contacts", "TL_users",
                 "TL_photos", "TL_upload", "TL_help", "TL_updates"):
        tl[name] = tl_runtime._Namespace(name)
    messenger = shims.setdefault("org.telegram.messenger", {})
    messenger["MessagesController"] = MessagesController
    messenger["UserConfig"] = UserConfig
    shims.setdefault("org.telegram.ui", {})["ChatActivity"] = ChatActivity
    shims["org.telegram.ui"]["ProfileActivity"] = ProfileActivity
    shims["org.telegram.ui"]["DialogsActivity"] = DialogsActivity
