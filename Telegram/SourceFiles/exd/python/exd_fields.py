import exd_java
import exd_java_more2
import tgnet_bridge
from exd_java import ArrayList, JavaObject


# Send

_NONE = ("cover", "document", "entities", "game", "invoice", "location", "mediaWebPage", "caption", "message",
         "params", "parentObject", "path", "photo", "poll", "pollSendParams", "quick_reply_shortcut", "replyMarkup",
         "replyQuote", "replyToMsg", "replyToStoryItem", "replyToTopMsg", "retryMessageObject", "richMessage",
         "richMessageInputUsers", "sendAnimationData", "sendMessageChatArguments", "sendingStory",
         "suggestionParams", "todo", "user", "videoEditedInfo", "webPage")
_ZERO = ("dice_stake", "effect_id", "ephemeralReceiverBotId", "livePhotoTimestamp", "monoForumPeer", "payStars",
         "pollIndex", "quick_reply_shortcut_id", "scheduleDate", "scheduleRepeatPeriod", "stars", "ttl")
_FALSE = ("hasMediaSpoilers", "invert_media", "isLivePhoto", "sendingHighQuality", "updateStickersOrder")


def _defaults(cls, none=(), zero=(), false=(), empty=()):
    for names, value in ((none, None), (zero, 0), (false, False), (empty, "")):
        for name in names:
            if name not in vars(cls):
                setattr(cls, name, value)


# Message

_MESSAGE = {
    "none": ("action", "factcheck", "from_rank", "fwd_from", "guestchat_via_from", "originalLanguage", "params",
             "pollMediaAttachPaths", "post_author", "quick_reply_shortcut", "reactions", "replies", "replyMessage",
             "replyStory", "reply_markup", "reply_to", "rich_message", "saved_peer_id", "suggested_post",
             "summaryText", "summary_from_language", "translatedPoll", "translatedRichMessage",
             "translatedSummaryLanguage", "translatedSummaryText", "translatedText", "translatedToLanguage",
             "translatedVoiceTranscription", "via_bot_name", "voiceTranscription"),
    "zero": ("destroyTimeMillis", "effect", "ephemeralAnchorMsgId", "ephemeralReceiverBotId",
             "errorAllowedPriceStars", "errorNewPriceStars", "expire_date", "flags2", "forwards",
             "from_boosts_applied", "fwd_msg_id", "layer", "local_id", "paid_message_stars",
             "quick_reply_shortcut_id", "random_id", "realId", "report_delivery_until_date", "reqId",
             "schedule_repeat_period", "seq_in", "seq_out", "stickerVerified", "ttl_period",
             "via_business_bot_id", "voiceTranscriptionId"),
    "false": ("edit_hide", "invert_media", "isThreadMessage", "legacy", "offline", "paid_suggested_post_stars",
              "paid_suggested_post_ton", "premiumEffectWasPlayed", "reactions_are_possible", "silent",
              "summarizedOpen", "video_processing_pending", "voiceTranscriptionFinal", "voiceTranscriptionForce",
              "voiceTranscriptionOpen", "voiceTranscriptionRated", "welcomeTemplateFirst", "with_my_score"),
    "empty": ("attachPath",),
}


def _message_missing(self, name):
    if name == "restriction_reason":
        self.restriction_reason = ArrayList()
        return self.restriction_reason
    raise AttributeError("'TL_message' object has no attribute '%s'" % name)


# Header

class ActionBarMenu(JavaObject):
    _java_name = "org.telegram.ui.ActionBar.ActionBarMenu"

    def __init__(self, bar=None):
        self.parentActionBar = bar
        self._items = []

    def getItem(self, item_id):
        return next((item for item in self._items if item.item_id == int(item_id)), None)

    def addItem(self, item_id, icon=0, *args):
        import exd_player
        import extera_host
        item = self.getItem(item_id)
        if item is None:
            item = exd_player.ActionBarMenuItem()
            item.item_id = int(item_id)
            item.shown = True
            item._parent = self
            item._menu_owner = extera_host.owner_now()
            self._items.append(item)
        if isinstance(icon, str):
            item.setText(icon)
        else:
            item.icon = icon
        return item

    addItemWithWidth = addItem

    def addView(self, view, *args):
        if view not in self._items:
            view._parent = self
            self._items.append(view)

    def removeView(self, view):
        if view in self._items:
            self._items.remove(view)
            view._parent = None

    def getChildCount(self):
        return len(self._items)

    def getChildAt(self, index):
        return self._items[index] if 0 <= index < len(self._items) else None

    def onItemClick(self, item_id):
        delegate = self.parentActionBar.__dict__.get("actionBarMenuOnItemClick") if self.parentActionBar else None
        if delegate is not None:
            delegate.onItemClick(int(item_id))

    def clearItems(self):
        for item in list(self._items):
            self.removeView(item)


def _create_menu(self):
    menu = self.__dict__.get("menu")
    if menu is None:
        menu = self.menu = ActionBarMenu(self)
    return menu


def _header_item(self):
    menu = self.getActionBar().createMenu()
    item = menu.getItem(0)
    if item is None:
        item = menu.addItem(0)
        item._menu_owner = ""
    return item


def _label(item):
    text = getattr(item, "_props", {}).get("text")
    if not text and callable(getattr(item, "getContentDescription", None)):
        text = item.getContentDescription()
    return str(text or "")


def _entries(chat):
    menu = chat.getActionBar().__dict__.get("menu")
    if menu is None:
        return []
    result = []
    for item in menu._items:
        if getattr(item, "item_id", None) == 0:
            result.extend((0, sub) for sub in item._visible())
        elif item.getVisibility() == 0 and getattr(item, "_menu_owner", ""):
            visible = item._visible() if hasattr(item, "_visible") else []
            result.extend((item.item_id, sub) for sub in visible) if visible else result.append((None, item))
    return result


def _screen(menu):
    nav = tgnet_bridge.navigation
    return {"CHAT_ACTION_MENU": nav.chat, "PROFILE_ACTION_MENU": nav.profile,
            "DRAWER_MENU": nav.__dict__.get("dialogs")}.get(menu)


def header_items(menu="CHAT_ACTION_MENU"):
    import extera_host
    chat = _screen(menu)
    result = []
    if chat is None:
        return result
    for parent, item in _entries(chat):
        owner = getattr(item, "_menu_owner", "")
        record = extera_host._records.get(owner)
        if record is None or not record.instance:
            continue
        text = _label(item)
        if text:
            result.append({"id": "header_item:%s:%s:%d" % (menu, "" if parent is None else parent, item.item_id),
                           "text": text, "subtext": "", "icon": "", "priority": 0})
    return result


def header_click(ident):
    import android_views
    import extera_host
    _, menu, parent, item_id = ident.split(":")
    chat = _screen(menu)
    if chat is None:
        return False
    for holder, item in _entries(chat):
        if item.item_id != int(item_id) or ("" if holder is None else str(holder)) != parent:
            continue
        owner = item._menu_owner
        if not extera_host._perm(owner, "hooks.menu"):
            return False
        with extera_host._plugin_context(owner):
            if item._click is not None:
                android_views.call_listener(item._click, "onClick", item)
            elif holder is not None:
                chat.getActionBar().createMenu().getItem(holder)._clicked(item.item_id)
            chat.getActionBar().createMenu().onItemClick(item.item_id)
        return True
    return False


def _set_click(self, listener):
    self.actionBarMenuOnItemClick = listener


# Selection

def _arrays(name):
    def read(self):
        import json
        import sys
        from exd_java_more4 import SparseArray
        result = [SparseArray(), SparseArray()]
        native = getattr(sys.modules["_extera"], "selected_messages", None)
        data = json.loads(native() or "{}") if native else {}
        if int(data.get("dialog_id") or 0) == self._dialog_id:
            for raw in data.get("messages") or ():
                message = exd_java.message_object(raw, tgnet_bridge.current_account())
                if name == "selectedMessagesIds" or str(raw.get("text") or ""):
                    result[0 if message.getDialogId() == self._dialog_id else 1].put(message.getId(), message)
        return result
    return property(read)


def _selecting(bar):
    chat = tgnet_bridge.navigation.chat
    return bool(chat is not None and chat.__dict__.get("_exd_action_bar") is bar
                and any(values.size() for values in chat.selectedMessagesIds))


# Quote

class ReplyQuote(JavaObject):
    _java_name = "org.telegram.ui.ChatActivity$ReplyQuote"

    def __init__(self, message, text, start):
        self.answer = self.option_id = self.task = None
        self.message = message
        self.peerId = message.getDialogId()
        self.text = text
        self.start = self.offset = start
        self.end = start + len(text)
        self.length = len(text)
        self.entities = ArrayList()
        self.outdated = self.poll = self.todo = False
        self.task_id = -1

    @staticmethod
    def of(message, text=None, start=0, *args):
        owner = getattr(message, "messageOwner", None)
        source = getattr(owner, "message", None)
        if source is None or (text is not None and not isinstance(text, str)):
            return None
        text = source if text is None else text
        found = source.find(text, max(0, int(start or 0)))
        if found < 0:
            found = source.find(text)
        return ReplyQuote(message, text, found) if text and found >= 0 else None

    def getText(self):
        return self.text

    def update(self):
        return False


setattr(ReplyQuote, "from", ReplyQuote.__dict__["of"])
ReplyQuote.from_ = ReplyQuote.__dict__["of"]


# Cell

def _attach_type(self):
    message = self.message
    if message is None:
        return 0
    for name, value in (("isRoundVideo", 7), ("isMusic", 5), ("isVoice", 3), ("isSticker", 6), ("isGif", 2),
                        ("isVideo", 4)):
        if getattr(message, name)():
            return value
    return 1 if message.getDocument() is not None else 0


def _forwarded(self):
    owner = getattr(self.message, "messageOwner", None)
    return getattr(owner, "fwd_from", None) is not None


def _peer_object(field):
    def read(self):
        peer = getattr(self.messageOwner, field, None)
        ident = tgnet_bridge._dialog_of(peer) if peer is not None else 0
        controller = tgnet_bridge.MessagesController.getInstance(self.currentAccount)
        return controller.getUser(ident) if ident > 0 else controller.getChat(-ident) if ident < 0 else None
    return read


# Objects

_OBJECT = ("hashCode", "equals", "toString")
_CLASS = ("getClass", "getDeclaredMethod", "getMethod", "getDeclaredField", "getField", "getDeclaredFields",
          "getDeclaredMethods", "getMethods")


def _java_methods(cls, names=_OBJECT + _CLASS):
    import inspect
    for name in names:
        try:
            inspect.getattr_static(cls, name)
        except AttributeError:
            setattr(cls, name, JavaObject.__dict__[name])


def install():
    import _compat
    import android_views
    import exd_android
    import exd_hook_sites
    import exd_player
    import extera_host

    for cls in (exd_android.SendMessageParams, _compat.SendMessageParams):
        _defaults(cls, _NONE, _ZERO, _FALSE)
    _compat.SendMessageParams._java_name = exd_android.SendMessageParams._java_name
    _defaults(exd_java._MessageOwner, *_MESSAGE.values())
    exd_java._MessageOwner.__getattr__ = _message_missing

    exd_java_more2.ActionBar.createMenu = _create_menu
    exd_java_more2.ActionBar.setActionBarMenuOnItemClick = _set_click
    chat = tgnet_bridge.ChatActivity
    chat.headerItem = property(_header_item)
    chat.currentChat = property(lambda self: self.getCurrentChat())
    chat.currentUser = property(lambda self: self.getCurrentUser())
    chat.chatInfo = property(lambda self: tgnet_bridge.get_chat_full(self._dialog_id) if self._dialog_id < 0 else None)
    chat.ReplyQuote = ReplyQuote
    for name in ("selectedMessagesIds", "selectedMessagesCanCopyIds", "selectedMessagesCanStarIds"):
        setattr(chat, name, _arrays(name))

    chat.getAvatarContainer = lambda self: self.avatarContainer
    bar = exd_java_more2.ActionBar
    bar.isSearchFieldVisible = lambda self: bool(self.__dict__.get("_exd_search"))
    bar.isActionModeShowed = lambda self, *args: _selecting(self)

    cell = extera_host._ChatMessageCell
    cell.documentAttachType = property(_attach_type)
    cell.drawForwardedName = property(_forwarded)
    item = exd_java.MessageObject
    item.getFromPeerObject = _peer_object("from_id")
    item.getPeerObject = _peer_object("peer_id")
    _defaults(item, none=("linkDescription",))
    item.isVoiceOnce = lambda self: bool(self.isVoice() and self.messageOwner.ttl == 0x7FFFFFFF)
    item.isRoundOnce = lambda self: bool(self.isRoundVideo() and self.messageOwner.ttl == 0x7FFFFFFF)
    exd_java_more2.PhotoViewer.getVideoTextureView = lambda self: None
    exd_player.ActionBarMenuItem.hasSubItem = lambda self, ident: self._find(ident) is not None

    messages = tgnet_bridge.MessagesController
    messages.PROMO_TYPE_PROXY, messages.PROMO_TYPE_PSA, messages.PROMO_TYPE_OTHER = 0, 1, 2
    _compat._ApplicationLoader.mainInterfacePaused = False
    _compat._ApplicationLoader.mainInterfacePausedStageQueue = False

    for cls in (extera_host._ChatMessageCell, exd_hook_sites.AttachAlert, exd_hook_sites.ButtonsAdapter,
                _compat.SendMessageParams):
        _java_methods(cls)
    for cls in (android_views.View, tgnet_bridge._Instance):
        _java_methods(cls, _OBJECT)
    for value in (ActionBarMenu, ReplyQuote):
        exd_java._CLASSES[value._java_name] = value
    _compat.SHIMS.setdefault("org.telegram.ui.ActionBar", {})["ActionBarMenu"] = ActionBarMenu
