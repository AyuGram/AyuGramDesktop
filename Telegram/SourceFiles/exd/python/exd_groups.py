import re

GROUPS = ("look", "menu", "read", "write", "profile", "player", "notify", "system")
KEYS = tuple("hooks." + name for name in GROUPS)

# Rules

_RULES = (
    ("system", r"SharedConfig", r"checkPasscode\w*"),
    ("look", r"LocaleController", r".*"),
    ("read", r"AndroidUtilities|FileLoader", r"openForView|getPathTo\w*"),
    ("write", r"SendMessagesHelper|ChatAttachAlertDocumentLayout|SendGiftSheet",
     r"send\w*|prepareSending\w*|performSend\w*|edit\w*|retry\w*|show|fillItems"),
    ("write", r"MessagesController|ChatActivity|MediaDataController|Delegate|PhotoViewer|ChatActivityEnterView",
     r"(send|forward|delete|markDialogMessageAsDeleted|block|unblock|pin|didSelectDialogs|openForward|processSelectedAttach"
     r"|editMessage|addUserToChat|deleteParticipant)\w*"),
    ("look", r".*",
     r"onDraw|dispatchDraw|drawChild|draw[A-Z]\w*|onMeasure|measure\w*|onLayout|layout|requestLayout|onSizeChanged|invalidate\w*"
     r"|onAttachedToWindow|onDetachedFromWindow|updateColors|setBackground\w*|set\w*Color|getColor\w*|apply\w*Theme\w*"
     r"|refreshThemeColors|removeCustomColors|onConfigurationChanged|setPadding\w*|setPaddings|setAlpha|onTouchEvent"
     r"|dispatchTouchEvent|performClick|calcBackgroundWidth|getExtraTimeX|setUnder\w*|getThemedColor|canBeginSlide|onApplyWindowInsets"),
    ("look", r"Theme|ThemeInfo|TextCell|TextSettingsCell|TextCheckCell|HeaderCell|TextInfoPrivacyCell|SharedConfig|AnimatedFloat"
             r"|AnimatedColor|AnimatedTextView|SimpleTextView|TextView|View|ViewGroup|Drawable|GlassTabView|BotKeyboardView"
             r"|ChatInputViewsContainer|EmojiPagesAdapter|EmojiView|StickersGridAdapter|SnowflakesEffect|ReactionsEffectOverlay"
             r"|AnimatedEmojiDrawable|ImageReceiver|LocaleUtils|WeatherPill|BasePill|UniversalAdapter|TabsView", r".*"),
    ("look", r"ChatMessageCell|ChatActionCell", r"setAvatar|setPressed\w*|resetPressedLink|getAuthorStatus|getAuthorSecondaryBadge"
                                                r"|getAuthorBotVerificationId"),
    ("read", r"ChatMessageCell|ChatActionCell|MessageObject|MessagesStorage|MentionsAdapter|MentionCell|EditTextCaption|DialogsSearchAdapter"
             r"|ContextLinkCell|TranscribeButton|ChannelAdminLogActivity|DownloadController", r".*"),
    ("read", r"MessagesController|NotificationCenter|NotificationsController|ChatActivity|MediaDataController",
     r"process\w*Updat\w*|processNewMessages|processNewDifferenceParams|didReceived\w*|updateInterfaceWithMessages|putMessages"
     r"|addToMessages\w*|loadMessages|getMessage\w*|removeMessageObject|processDeletedMessages|loadMedia|getDialogs?|sortDialogs"
     r"|applyDraftMaybe|saveDraft|getDraft\w*|addToSelectedMessages|processRowSelect"),
    ("read", r"ChatActivityEnterView|AndroidUtilities|SearchTextWatcher|EditTextBoldCursor|RichEditor",
     r"onTextChanged|setFieldText|setReplyingMessageObject|addToClipboard|toggleSearch|setText|beforeTextChanged|afterTextChanged"),
    ("player", r"MediaController|AudioPlayerAlert|MusicPlayerSheet|PlayerCoverView|VideoPlayer\w*|PhotoViewer|FragmentContextView"
               r"|AudioTrack|MediaPlayer|SecretMediaViewer|StoryViewer|PeerStoriesView|GroupedPhotosListView|AudioInfo", r".*"),
    ("notify", r"NotificationsController|NotificationsService|Bulletin\w*|NotificationCenter", r".*"),
    ("profile", r"Profile\w*|UserObject|ChatObject|DialogObject|ContactsController|User\w*Cell\w*|GroupCreateUserCell|ManageChatUserCell"
                r"|ShareDialogCell|BadgesController|ApiBadgeSource|PeerColor|StarGiftSheet|GiftCell|Page|SelectGifts\w*|UserConfig"
                r"|AboutLinkCell|TextDetailCell|PhoneFormat|AvatarDrawable|AvatarsDrawable|SharedMediaLayout|Contacts\w*", r".*"),
    ("profile", r"MessagesController", r"put(User|Chat)s?|get(User|Chat)\w*|getAdminRank|isPremiumUser|isChatNoForwards|getPeerName"),
    ("menu", r"\w*Activity|\w*Fragment|ActionBar\w*|ItemOptions|PopupWindow|BottomSheet|Dialog|AlertDialog|Builder|FilterTabsView"
             r"|Dialog(Cell|sAdapter|Filter|sActivity)|ListAdapter|ButtonsAdapter|AttachButton\w*|AttachBotButton|ChatAttachAlert\w*"
             r"|ChatActivityEnterView|SendButton|ChatAvatarContainer|FragmentSearchField|RecyclerListView|ScrollSliding\w*|\w*Layout"
             r"|SettingsRowMenu|MessageSendPreview|\w*Cell|\w*CellDelegate|\w*Sheet|Browser|ArticleViewer|WebActionBar|TopicsController"
             r"|BotCommandsMenuView|ShareAlert|ButtonWithCounterView|ReactionsContainerLayout|ContentPreviewViewer", r".*"),
)
_COMPILED = tuple((group, re.compile(cls + r"\Z"), re.compile(method + r"\Z")) for group, cls, method in _RULES)
_cache = {}


def group(cls, method):
    key = (cls, method)
    found = _cache.get(key)
    if found is None:
        found = "system"
        name = cls if method == "<init>" else method
        for value, owner, action in _COMPILED:
            if owner.match(cls) and action.match(name):
                found = value
                break
        if len(_cache) > 4096:
            _cache.clear()
        _cache[key] = found
    return found


def key(cls, method):
    return "hooks." + group(str(cls).lstrip("_"), str(method or ""))


# Interface commands

_LOOK = frozenset(("describe", "tree", "find", "paint", "row", "rule", "remove", "update", "insert", "ops",
                   "style_list", "style_get", "style_set", "style_reset", "style_apply", "style_color",
                   "forget", "function_find", "function_variants", "function_info", "function_check", "function_audit", "function_unhook"))
_LOOK = tuple(_LOOK) + ("part", "lang", "lang_get", "texts", "dock", "insert_row")
_functions = {}


def command_key(data):
    op = data.get("op")
    if op in ("text", "grab", "pixel"):
        return "messages.read"
    if op == "watch":
        events = data.get("events") or ()
        return "messages.read" if any(str(e).startswith("key") for e in events) else "hooks.menu"
    if op in ("click", "focus"):
        return "messages.send"
    if op == "change" or op in _LOOK:
        return "hooks.look"
    if op == "function_hook":
        return function_key(data.get("function"))
    return "hooks.system"


def function_key(name):
    if not _functions:
        import exd_alias
        for (cls, method), alias in exd_alias.TABLE.items():
            for item in alias if isinstance(alias, tuple) else (alias,):
                for function in getattr(item, "functions", None) or [getattr(item, "function", None)]:
                    if function:
                        _functions.setdefault(function, key(cls, method))
    return _functions.get(name, "hooks.system")


def redact(raw):
    return {name: raw[name] for name in ("id", "dialog_id", "from_id", "sender_id", "date", "out", "account", "service")
            if name in (raw or {})}
