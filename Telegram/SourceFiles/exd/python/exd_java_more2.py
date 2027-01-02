import json
import os
import re
import shutil
import sys
import threading

import _compat
import android_views
import exd_java
import tgnet_bridge
from exd_java import JavaObject


# Theme

_THEME_KEYS = {
    "key_dialogBackground": "boxBg",
    "key_dialogBackgroundGray": "windowBgOver",
    "key_dialogTextBlack": "boxTextFg",
    "key_dialogTextGray": "windowSubTextFg",
    "key_dialogTextGray2": "windowSubTextFg",
    "key_dialogTextGray3": "windowSubTextFg",
    "key_dialogTextGray4": "windowSubTextFg",
    "key_dialogTextHint": "windowSubTextFg",
    "key_dialogTextBlue": "windowActiveTextFg",
    "key_dialogTextBlue2": "windowActiveTextFg",
    "key_dialogTextLink": "windowActiveTextFg",
    "key_dialogTextRed": "attentionButtonFg",
    "key_dialogButton": "windowActiveTextFg",
    "key_dialogIcon": "menuIconFg",
    "key_dialogInputField": "inputBorderFg",
    "key_dialogInputFieldActivated": "activeLineFg",
    "key_dialogLineProgress": "activeLineFg",
    "key_listSelector": "windowBgOver",
    "key_divider": "shadowFg",
    "key_text_RedRegular": "attentionButtonFg",
    "key_text_RedBold": "attentionButtonFg",
    "key_featuredStickers_buttonText": "activeButtonFg",
    "key_featuredStickers_addButton": "activeButtonBg",
    "key_featuredStickers_addButtonPressed": "activeButtonBgOver",
    "key_windowBackgroundGray": "windowBgOver",
    "key_windowBackgroundWhite": "windowBg",
    "key_windowBackgroundWhiteBlackText": "windowFg",
    "key_windowBackgroundWhiteGrayText": "windowSubTextFg",
    "key_windowBackgroundWhiteGrayText2": "windowSubTextFg",
    "key_windowBackgroundWhiteGrayText3": "windowSubTextFg",
    "key_windowBackgroundWhiteGrayText4": "windowSubTextFg",
    "key_windowBackgroundWhiteHintText": "windowSubTextFg",
    "key_windowBackgroundWhiteGrayIcon": "menuIconFg",
    "key_windowBackgroundWhiteBlueHeader": "windowActiveTextFg",
    "key_windowBackgroundWhiteBlueText": "windowActiveTextFg",
    "key_windowBackgroundWhiteBlueText4": "windowActiveTextFg",
    "key_windowBackgroundWhiteLinkText": "windowActiveTextFg",
    "key_windowBackgroundWhiteValueText": "windowActiveTextFg",
    "key_windowBackgroundWhiteRedText": "attentionButtonFg",
    "key_windowBackgroundWhiteGreenText": "boxTextFgGood",
    "key_switchTrack": "windowSubTextFg",
    "key_switchTrackChecked": "activeButtonBg",
    "key_checkbox": "activeButtonBg",
    "key_checkboxCheck": "activeButtonFg",
    "key_radioBackgroundChecked": "activeButtonBg",
    "key_actionBarDefault": "windowBg",
    "key_actionBarDefaultIcon": "menuIconFg",
    "key_actionBarDefaultTitle": "windowFg",
    "key_actionBarDefaultSubmenuBackground": "menuBg",
    "key_actionBarDefaultSubmenuItem": "windowFg",
    "key_actionBarDefaultSubmenuItemIcon": "menuIconFg",
    "key_chats_actionBackground": "activeButtonBg",
    "key_chats_actionIcon": "activeButtonFg",
    "key_chats_menuItemText": "windowFg",
    "key_chats_name": "dialogsNameFg",
    "key_chats_message": "dialogsTextFg",
    "key_chat_inLoader": "msgFileInBg",
    "key_chat_outLoader": "msgFileOutBg",
    "key_chat_messagePanelBackground": "historyComposeAreaBg",
    "key_chat_messagePanelText": "historyComposeAreaFg",
    "key_chat_messagePanelHint": "historyComposeAreaFgService",
    "key_chat_inBubble": "msgInBg",
    "key_chat_outBubble": "msgOutBg",
    "key_chat_messageTextIn": "historyTextInFg",
    "key_chat_messageTextOut": "historyTextOutFg",
    "key_chat_serviceBackground": "msgServiceBg",
    "key_chat_serviceText": "msgServiceFg",
    "key_profile_title": "windowFg",
    "key_avatar_text": "activeButtonFg",
    "key_undo_background": "toastBg",
    "key_undo_infoColor": "toastFg",
    "key_undo_cancelColor": "windowActiveTextFg",
    "key_player_progress": "activeLineFg",
}


class ThemeInfo(JavaObject):
    _java_name = "org.telegram.ui.ActionBar.Theme$ThemeInfo"

    def isDark(self):
        return Theme.isCurrentThemeDark()

    def isLight(self):
        return not self.isDark()

    @property
    def name(self):
        return "Night" if self.isDark() else "Day"

    def getName(self):
        return self.name

    def getKey(self):
        return self.name


def _theme_meta_getattr(cls, item):
    if item == "class_":
        import exd_java
        return exd_java.JavaClassInfo("org.telegram.ui.ActionBar.Theme", cls)
    if item.startswith("key_"):
        return _THEME_KEYS.get(item, "windowFg")
    if item.startswith("__"):
        raise AttributeError(item)
    raise _compat.absent("org.telegram.ui.ActionBar.Theme", item)


def _theme_getattr(self, item):
    return _theme_meta_getattr(type(self), item)


def _luminance(color):
    color = int(color)
    r = (color >> 16) & 0xFF
    g = (color >> 8) & 0xFF
    b = color & 0xFF
    return (0.299 * r + 0.587 * g + 0.114 * b) / 255.0


def _rounded(radius, color):
    drawable = android_views.GradientDrawable()
    drawable.setCornerRadius(radius)
    drawable.setColor(color)
    return drawable


class _ThemeExtras:
    @staticmethod
    def getColorOrDefault(key, resourcesProvider=None):
        if isinstance(key, str):
            key = _THEME_KEYS.get(key, _THEME_KEYS.get("key_" + key, key))
        return android_views._Theme.getColor(key, resourcesProvider)

    @staticmethod
    def getDefaultColor(key):
        return _ThemeExtras.getColorOrDefault(key)

    @staticmethod
    def createSimpleSelectorRoundRectDrawable(radius, default_color=0, *args):
        return _rounded(radius, default_color)

    @staticmethod
    def createRoundRectDrawable(radius, *args):
        return _rounded(radius, args[-1] if args else 0)

    @staticmethod
    def createSelectorDrawable(*args):
        return _rounded(0, 0)

    @staticmethod
    def createSelectorWithBackgroundDrawable(background=0, *args):
        return _rounded(0, background)

    @staticmethod
    def createRadSelectorDrawable(*args):
        return _rounded(0, 0)

    @staticmethod
    def getSelectorDrawable(*args):
        return _rounded(0, 0)

    @staticmethod
    def isCurrentThemeDark(*args):
        return _luminance(android_views.theme_color("windowBg")) < 0.5

    @staticmethod
    def isCurrentThemeNight(*args):
        return _luminance(android_views.theme_color("windowBg")) < 0.5

    @staticmethod
    def multAlpha(color, multiplier):
        color = int(color) & 0xFFFFFFFF
        alpha = int(((color >> 24) & 0xFF) * float(multiplier))
        return (max(0, min(255, alpha)) << 24) | (color & 0xFFFFFF)

    @staticmethod
    def adaptHSV(color, *args):
        return int(color)

    @staticmethod
    def blendOver(a, b):
        return int(b)

    @staticmethod
    def getActiveTheme(*args):
        return ThemeInfo()

    @staticmethod
    def getCurrentTheme(*args):
        return ThemeInfo()

    @staticmethod
    def createEditTextDrawable(context=None, alert=False, *args):
        return _rounded(android_views.dp(8), android_views.theme_color("windowBgOver"))

    @staticmethod
    def createInsetRoundRectDrawable(color=0, *args):
        return _rounded(android_views.dp(8), color)

    @staticmethod
    def createCircleDrawable(size=0, color=0, *args):
        return _rounded(android_views.dp(int(size or 0)) / 2.0, color)

    @staticmethod
    def createServiceDrawable(radius=0, *args):
        return _rounded(radius, android_views.theme_color("msgServiceBg"))

    @staticmethod
    def getCachedWallpaper(*args):
        return android_views.ColorDrawable(android_views.theme_color("windowBg"))

    @staticmethod
    def getCachedWallpaperNonBlocking(*args):
        return _ThemeExtras.getCachedWallpaper()

    @staticmethod
    def isPatternWallpaper(*args):
        return False

    @staticmethod
    def isWallpaperMotion(*args):
        return False

    @staticmethod
    def getWallpaperColor(*args):
        return android_views.theme_color("windowBg")


def _chat_paint(size, color_key, bold=False):
    import exd_java_more4
    paint = exd_java_more4.TextPaint(1)
    paint.setTextSize(android_views.dp(size))
    paint.setColor(android_views.theme_color(color_key))
    if bold:
        paint.setTypeface(android_views.Typeface.DEFAULT_BOLD)
    return paint


_CHAT_PAINTS = {
    "chat_msgTextPaint": (16, "historyTextInFg", False),
    "chat_timePaint": (12, "historyOutIconFg", False),
    "chat_audioTimePaint": (12, "historyFileInIconFg", False),
    "chat_replyNamePaint": (14, "msgInReplyBarColor", True),
    "chat_replyTextPaint": (14, "historyTextInFg", False),
    "chat_namePaint": (14, "historyPeer1NameFg", True),
    "chat_forwardNamePaint": (14, "msgInServiceFg", False),
    "chat_infoPaint": (12, "historyOutIconFg", False),
    "chat_docNamePaint": (15, "historyTextInFg", True),
    "chat_actionTextPaint": (13, "msgServiceFg", False),
}


def _patch_theme():
    type(android_views._Theme).__getattr__ = _theme_meta_getattr
    android_views._Theme.__getattr__ = _theme_getattr
    for name, value in vars(_ThemeExtras).items():
        if not name.startswith("_"):
            setattr(android_views._Theme, name, value)
    for key, palette in _THEME_KEYS.items():
        if key not in vars(android_views._Theme):
            setattr(android_views._Theme, key, palette)
    for name, (size, color_key, bold) in _CHAT_PAINTS.items():
        try:
            setattr(android_views._Theme, name, _chat_paint(size, color_key, bold))
        except Exception:
            pass


# Utilities

def _launch():
    return _compat._LaunchActivity.instance


class _AndroidUtilitiesExtras:
    TYPEFACE_ROBOTO_REGULAR = "fonts/rregular.ttf"
    leftBaseline = 72

    @staticmethod
    def getActivity(context=None):
        return _launch()

    @staticmethod
    def getApplicationContext():
        return _compat._ApplicationLoader.applicationContext

    @staticmethod
    def getCacheDir():
        return _compat._ApplicationLoader.getCacheDirFixed()

    @staticmethod
    def isOnUIThread():
        import threading
        return threading.current_thread() is threading.main_thread()

    @staticmethod
    def removeFromParent(view=None):
        parent = getattr(view, "getParent", lambda: None)() if view is not None else None
        remove = getattr(parent, "removeView", None)
        if callable(remove):
            remove(view)
            return True
        return False

    @staticmethod
    def shakeView(view=None, *args):
        if view is None:
            return None
        steps = (-6, 6, -4, 4, -2, 2, 0)
        for index, value in enumerate(steps):
            _compat._AndroidUtilities.runOnUIThread(
                (lambda v=value: view.setTranslationX(android_views.dp(v))), index * 40)
        return None

    @staticmethod
    def shakeViewSpring(view=None, *args):
        return _AndroidUtilitiesExtras.shakeView(view)

    @staticmethod
    def updateViewVisibilityAnimated(view=None, show=True, *args):
        if view is not None:
            view.setVisibility(0 if show else 8)
            view.setAlpha(1.0 if show else 0.0)
        return None

    @staticmethod
    def formatShortDuration(seconds=0, *args):
        seconds = int(seconds or 0)
        hours, rest = divmod(abs(seconds), 3600)
        minutes, secs = divmod(rest, 60)
        sign = "-" if seconds < 0 else ""
        return "%s%d:%02d:%02d" % (sign, hours, minutes, secs) if hours else "%s%d:%02d" % (sign, minutes, secs)

    @staticmethod
    def formatDuration(seconds=0, *args):
        return _AndroidUtilitiesExtras.formatShortDuration(seconds)

    @staticmethod
    def showToast(text=None, *args):
        try:
            import _extera
            _extera.toast(str(text or ""))
        except Exception:
            pass
        return None

    TYPEFACE_ROBOTO_MEDIUM = "fonts/rmedium.ttf"
    TYPEFACE_ROBOTO_MONO = "fonts/rmono.ttf"
    TYPEFACE_MERRIWEATHER_BOLD = "fonts/mw_bold.ttf"
    statusBarHeight = 0
    navigationBarHeight = 0

    @staticmethod
    def bold():
        return android_views.Typeface.DEFAULT_BOLD

    @staticmethod
    def getTypeface(name=None):
        text = str(name or "")
        if "medium" in text or "bold" in text:
            return android_views.Typeface.DEFAULT_BOLD
        if "mono" in text:
            return android_views.Typeface.MONOSPACE
        return android_views.Typeface.DEFAULT

    @staticmethod
    def showKeyboard(view=None):
        request = getattr(view, "requestFocus", None)
        if callable(request):
            request()
        return True

    @staticmethod
    def hideKeyboard(view=None):
        clear = getattr(view, "clearFocus", None)
        if callable(clear):
            clear()
        return False

    @staticmethod
    def cancelRunOnUIThread(runnable):
        import _compat
        return bool(_compat._UI_PENDING.pop(id(runnable), None))

    @staticmethod
    def findActivity(context=None):
        return _launch()

    @staticmethod
    def replaceTags(text):
        return re.sub(r"\*\*(.+?)\*\*", r"\1", str(text or ""))

    @staticmethod
    def makeAccessibilityAnnouncement(text):
        return None

    @staticmethod
    def getPhotoSize(*args):
        return 1280

    @staticmethod
    def setAdjustResizeToNothing(*args):
        return None

    @staticmethod
    def requestAdjustResize(*args):
        return None

    @staticmethod
    def removeAdjustResize(*args):
        return None

    @staticmethod
    def getStatusBarHeight(*args):
        return 0

    @staticmethod
    def isTablet(*args):
        return False

    @staticmethod
    def isDarkColor(color):
        return _luminance(color) < 0.5

    @staticmethod
    def computePerceivedBrightness(color):
        return _luminance(color)

    @staticmethod
    def lerp(a, b, f):
        return a + (b - a) * float(f)

    @staticmethod
    def isRTL(*args):
        return False

    @staticmethod
    def readRes(resource, *args):
        raise _compat.UnsupportedOperationException("raw resource %s of the Android application" % (resource,))

    @staticmethod
    def openSharing(fragment, url=None, *args):
        import _extera
        from urllib.parse import quote
        if url:
            _extera.open_url("tg://msg_url?url=" + quote(str(url), safe=""))
        return bool(url)

    @staticmethod
    def formatFileSize(size, *args):
        size = float(size or 0)
        if size < 1024:
            return "%d B" % size
        for unit in ("KB", "MB", "GB"):
            size /= 1024.0
            if size < 1024 or unit == "GB":
                return "%.1f %s" % (size, unit)

    @staticmethod
    def getHostAuthority(url, *args):
        from urllib.parse import urlparse
        try:
            return urlparse(str(url)).netloc.lower()
        except Exception:
            return None


class _DisplayMetrics(JavaObject):
    _java_name = "android.util.DisplayMetrics"

    @property
    def density(self):
        return float(android_views._metrics_data().get("dp", 2.0))

    @property
    def widthPixels(self):
        return int(android_views._metrics_data().get("width", 1080))

    @property
    def heightPixels(self):
        return int(android_views._metrics_data().get("height", 1920))

    @property
    def densityDpi(self):
        return int(self.density * 160)


def _patch_utilities():
    target = _compat._AndroidUtilities
    for name, value in vars(_AndroidUtilitiesExtras).items():
        if not name.startswith("_") and name not in vars(target):
            setattr(target, name, value)
    target.displayMetrics = _DisplayMetrics()
    target.decelerateInterpolator = android_views.DecelerateInterpolator()
    target.overshootInterpolator = android_views.OvershootInterpolator()
    target.accelerateInterpolator = android_views.DecelerateInterpolator()


# Intent

def _patch_intent():
    intent = _compat._Intent
    extras = {
        "FLAG_ACTIVITY_CLEAR_TASK": 0x8000,
        "FLAG_ACTIVITY_CLEAR_TOP": 0x4000000,
        "FLAG_ACTIVITY_SINGLE_TOP": 0x20000000,
        "FLAG_ACTIVITY_NO_HISTORY": 0x40000000,
        "FLAG_GRANT_WRITE_URI_PERMISSION": 2,
        "ACTION_BATTERY_CHANGED": "android.intent.action.BATTERY_CHANGED",
        "ACTION_MAIN": "android.intent.action.MAIN",
        "ACTION_DIAL": "android.intent.action.DIAL",
        "ACTION_SENDTO": "android.intent.action.SENDTO",
        "ACTION_CHOOSER": "android.intent.action.CHOOSER",
        "ACTION_SCREEN_ON": "android.intent.action.SCREEN_ON",
        "ACTION_SCREEN_OFF": "android.intent.action.SCREEN_OFF",
        "CATEGORY_LAUNCHER": "android.intent.category.LAUNCHER",
        "CATEGORY_DEFAULT": "android.intent.category.DEFAULT",
        "EXTRA_SUBJECT": "android.intent.extra.SUBJECT",
        "EXTRA_TITLE": "android.intent.extra.TITLE",
        "EXTRA_EMAIL": "android.intent.extra.EMAIL",
    }
    for key, value in extras.items():
        if key not in vars(intent):
            setattr(intent, key, value)
    if "createChooser" not in vars(intent):
        intent.createChooser = staticmethod(lambda target, *args: target)


class TruncateAt(JavaObject):
    _java_name = "android.text.TextUtils$TruncateAt"
    START = "START"
    MIDDLE = "MIDDLE"
    END = "END"
    MARQUEE = "MARQUEE"


# Preferences

_prefs_lock = threading.RLock()
_prefs = {}


class _Editor(JavaObject):
    _java_name = "android.content.SharedPreferences$Editor"

    def __init__(self, owner):
        self._owner = owner
        self._changes = {}
        self._removed = set()
        self._clear = False

    def _put(self, key, value):
        self._changes[str(key)] = value
        self._removed.discard(str(key))
        return self

    def putString(self, key, value):
        return self._put(key, None if value is None else str(value))

    def putInt(self, key, value):
        return self._put(key, int(value))

    def putLong(self, key, value):
        return self._put(key, int(value))

    def putFloat(self, key, value):
        return self._put(key, float(value))

    def putBoolean(self, key, value):
        return self._put(key, bool(value))

    def putStringSet(self, key, value):
        return self._put(key, sorted(str(v) for v in (value or [])))

    def remove(self, key):
        self._removed.add(str(key))
        self._changes.pop(str(key), None)
        return self

    def clear(self):
        self._clear = True
        return self

    def commit(self):
        self._owner._apply(self)
        return True

    def apply(self):
        self._owner._apply(self)


class SharedPreferences(JavaObject):
    _java_name = "android.content.SharedPreferences"
    Editor = _Editor

    def __init__(self, name="mainconfig"):
        self._name = re.sub(r"[^A-Za-z0-9_.-]", "_", str(name or "mainconfig"))
        self._data = None

    def _path(self):
        base = os.path.join(_compat._plugin_files_dir().getAbsolutePath(), "shared_prefs")
        os.makedirs(base, exist_ok=True)
        return os.path.join(base, self._name + ".json")

    def _load(self):
        if self._data is None:
            try:
                with open(self._path(), encoding="utf-8") as handle:
                    self._data = json.load(handle)
            except Exception:
                self._data = {}
        return self._data

    def _apply(self, editor):
        with _prefs_lock:
            data = self._load()
            if editor._clear:
                data.clear()
            for key in editor._removed:
                data.pop(key, None)
            data.update(editor._changes)
            try:
                with open(self._path(), "w", encoding="utf-8") as handle:
                    json.dump(data, handle, ensure_ascii=False)
            except Exception:
                pass
        self._notify([*editor._removed, *editor._changes])

    def _get(self, key, default):
        with _prefs_lock:
            return self._load().get(str(key), default)

    def getString(self, key, default=None):
        return self._get(key, default)

    def getInt(self, key, default=0):
        return int(self._get(key, default))

    def getLong(self, key, default=0):
        return int(self._get(key, default))

    def getFloat(self, key, default=0.0):
        return float(self._get(key, default))

    def getBoolean(self, key, default=False):
        return bool(self._get(key, default))

    def getStringSet(self, key, default=None):
        value = self._get(key, None)
        return set(value) if value is not None else default

    def contains(self, key):
        with _prefs_lock:
            return str(key) in self._load()

    def getAll(self):
        with _prefs_lock:
            return dict(self._load())

    def edit(self):
        return _Editor(self)

    def registerOnSharedPreferenceChangeListener(self, listener):
        listeners = self.__dict__.setdefault("_listeners", [])
        if listener is not None and listener not in listeners:
            listeners.append(listener)

    def unregisterOnSharedPreferenceChangeListener(self, listener):
        listeners = self.__dict__.setdefault("_listeners", [])
        if listener in listeners:
            listeners.remove(listener)

    def _notify(self, keys):
        for listener in list(self.__dict__.get("_listeners", ())):
            changed = getattr(listener, "onSharedPreferenceChanged", listener)
            for key in keys:
                changed(self, key)


def shared_preferences(name="mainconfig", *args):
    try:
        import extera_host
        owner = extera_host.current_plugin_id() or ""
    except Exception:
        owner = ""
    key = (owner, str(name))
    with _prefs_lock:
        if key not in _prefs:
            _prefs[key] = SharedPreferences(name)
        return _prefs[key]


def _patch_preferences():
    controller = tgnet_bridge.MessagesController
    controller.getGlobalMainSettings = staticmethod(lambda *args: shared_preferences("mainconfig"))
    controller.getNotificationsSettings = staticmethod(lambda *args: shared_preferences("Notifications"))
    controller.getGlobalNotificationsSettings = staticmethod(lambda *args: shared_preferences("Notifications"))
    controller.getMainSettings = staticmethod(lambda *args: shared_preferences("mainconfig"))
    controller.getEmojiSettings = staticmethod(lambda *args: shared_preferences("emoji"))
    controller.UPDATE_MASK_NAME = 1
    controller.UPDATE_MASK_AVATAR = 2
    controller.UPDATE_MASK_STATUS = 4
    controller.UPDATE_MASK_ALL = -1
    context = _compat._Context
    if "getSharedPreferences" not in vars(context):
        context.getSharedPreferences = lambda self, name="mainconfig", *args: shared_preferences(name)
    tgnet_bridge.UserConfig.MAX_ACCOUNT_COUNT = 1
    tgnet_bridge.UserConfig.FAKE_MAX_ACCOUNT_COUNT = 1
    tgnet_bridge.UserConfig.getActivatedAccountsCount = staticmethod(lambda *args: 1)


# Controllers

class _Singleton(tgnet_bridge._Instance):
    @classmethod
    def getInstance(cls, account=0):
        account = int(account or 0)
        store = cls.__dict__.get("_store")
        if store is None:
            store = {}
            cls._store = store
        if account not in store:
            store[account] = cls(account)
        return store[account]

    def getCurrentAccount(self):
        return self.currentAccount

    def getMessagesController(self):
        return tgnet_bridge.MessagesController.getInstance(self.currentAccount)

    def getConnectionsManager(self):
        return tgnet_bridge.ConnectionsManager.getInstance(self.currentAccount)

    def getUserConfig(self):
        return tgnet_bridge.UserConfig.getInstance(self.currentAccount)

    def getMediaDataController(self):
        return MediaDataController.getInstance(self.currentAccount)

    def getMessagesStorage(self):
        return MessagesStorage.getInstance(self.currentAccount)

    def getNotificationsController(self):
        return NotificationsController.getInstance(self.currentAccount)

    def getNotificationCenter(self):
        import exd_android
        return exd_android.NotificationCenter.getInstance(self.currentAccount)

    def getSendMessagesHelper(self):
        import exd_android
        return exd_android.SendMessagesHelper.getInstance(self.currentAccount)

    def getFileLoader(self):
        import exd_android
        return exd_android.FileLoader.getInstance(self.currentAccount)


class MediaDataController(_Singleton):
    _java_name = "org.telegram.messenger.MediaDataController"
    TYPE_IMAGE = 0
    TYPE_MASK = 1
    TYPE_FAVE = 2
    TYPE_FEATURED = 3
    TYPE_EMOJI = 4
    TYPE_EMOJIPACKS = 5
    TYPE_FEATURED_EMOJIPACKS = 6
    TYPE_PREMIUM_STICKERS = 7

    MEDIA_PHOTOVIDEO = 0
    MEDIA_FILE = 1
    MEDIA_AUDIO = 2
    MEDIA_URL = 3
    MEDIA_MUSIC = 4
    MEDIA_GIF = 5
    MEDIA_PHOTOS_ONLY = 6
    MEDIA_VIDEOS_ONLY = 7
    MEDIA_POLL = 8
    MEDIA_TYPES_COUNT = 9
    _filters = ("PhotoVideo", "Document", "RoundVoice", "Url", "Music", "Gif", "Photos", "Video", "Poll")

    @staticmethod
    def _kindOf(owner):
        data = getattr(owner, "_exd_data", None)
        if isinstance(data, dict):
            kind = (data.get("media") or {}).get("type")
            if kind:
                return kind
        media = getattr(owner, "media", None)
        name = type(media).__name__
        if name.endswith("MediaPhoto"):
            return "photo"
        if name.endswith("MediaPoll"):
            return "poll"
        document = getattr(media, "document", None)
        if document is not None:
            attrs = {type(v).__name__: v for v in getattr(document, "attributes", ()) or ()}
            audio = attrs.get("TL_documentAttributeAudio")
            video = attrs.get("TL_documentAttributeVideo")
            if audio is not None:
                return "voice" if audio.voice else "audio"
            if "TL_documentAttributeSticker" in attrs:
                return "sticker"
            if "TL_documentAttributeAnimated" in attrs:
                return "gif"
            if video is not None:
                return "round" if video.round_message else "video"
            return "document"
        return ""

    @staticmethod
    def getMediaType(message):
        if message is None:
            return -1
        owner = message.messageOwner if isinstance(message, exd_java.MessageObject) else message
        kind = MediaDataController._kindOf(owner)
        types = {"photo": 0, "video": 0, "document": 1, "voice": 2, "round": 2,
                 "audio": 4, "gif": 5, "poll": 8, "sticker": -1}
        if kind in types:
            return types[kind]
        for entity in getattr(owner, "entities", ()) or ():
            if type(entity).__name__ in ("TL_messageEntityUrl", "TL_messageEntityTextUrl", "TL_messageEntityEmail"):
                return 3
        return 3 if kind == "webpage" else -1

    @staticmethod
    def _matches(item, kind):
        if kind == 6:
            return item.isPhoto()
        if kind == 7:
            return item.isVideo()
        return MediaDataController.getMediaType(item) == kind

    def _localMedia(self, dialog, topic=0):
        items = self.getMessagesStorage().getMessages(dialog, 500)
        if topic:
            if dialog == self.getUserConfig().getClientUserId():
                items = [item for item in items if item.getForwardedFromId() == topic]
            else:
                items = [item for item in items if item.getTopicId() == topic or item.getId() == topic]
        return sorted(items, key=lambda m: m.getId(), reverse=True)

    def _fromServer(self, owner, dialog, topic):
        owner.dialog_id = dialog
        kind = self._kindOf(owner)
        media = {"type": kind} if kind else {}
        document = getattr(getattr(owner, "media", None), "document", None)
        if document is not None:
            media.update(document_id=document.id, mime=document.mime_type, size=document.size)
            for attr in document.attributes or ():
                for field in ("title", "performer", "file_name", "w", "h"):
                    value = getattr(attr, field, None)
                    if value is not None:
                        media[field] = value
                if getattr(attr, "duration", None):
                    media["duration_ms"] = int(attr.duration * 1000)
        reply = getattr(owner, "reply_to", None)
        owner._exd_data = {
            "id": owner.id, "dialog_id": dialog, "media": media,
            "sender_id": tgnet_bridge._dialog_of(getattr(owner, "from_id", None)),
            "topic_id": int(getattr(reply, "reply_to_top_id", 0) or topic or 0),
            "text": getattr(owner, "message", "") or "",
        }
        return exd_java.MessageObject(self.currentAccount, owner)

    def _search(self, dialog, topic, kind, count, older, newer, query, reaction, callback):
        import client_utils
        import _extera
        import extera_host
        if self.currentAccount != int(_extera.get_selected_account()):
            return 0
        plugin = extera_host.owner_now()
        if plugin and not extera_host._perm(plugin, "messages.read", True, "MediaDataController.loadMedia"):
            return 0
        peer = tgnet_bridge.get_input_peer(dialog)
        filter_ = exd_java._tl("TL_inputMessagesFilter" + self._filters[kind])
        if peer is None or filter_ is None:
            return 0
        request = exd_java._tl("TL_messages_search", peer=peer, filter=filter_, q=query or "",
                               offset_id=newer or older, add_offset=-count if newer else 0,
                               limit=count, min_id=0, max_id=0, min_date=0, max_date=0, hash=0)
        if request is None:
            return 0
        request.flags = 0
        if topic:
            if dialog == self.getUserConfig().getClientUserId():
                request.saved_peer_id = tgnet_bridge.get_input_peer(topic)
                if request.saved_peer_id is None:
                    return 0
                request.flags |= 4
            else:
                request.top_msg_id = int(topic)
                request.flags |= 2
        if reaction is not None:
            convert = getattr(type(reaction), "toTLReaction", None)
            value = reaction.toTLReaction() if callable(convert) else reaction
            request.saved_reaction = exd_java.ArrayList([value])
            request.flags |= 8

        def done(response, error):
            if error is not None or response is None:
                callback(None, None)
                return
            raw = getattr(response, "messages", ()) or ()
            items = exd_java.ArrayList(self._fromServer(m, dialog, topic) for m in raw
                                       if type(m).__name__ != "TL_messageEmpty")
            total = getattr(response, "count", None)
            callback(items, max(len(items), int(total or 0)))
        return client_utils.send_request(request, done, account=self.currentAccount)

    def loadMedia(self, dialogId, count, max_id, min_id, type, topicId=0, fromCache=1,
                  classGuid=0, requestIndex=0, reaction=None, query=None):
        dialog, topic, kind = int(dialogId), int(topicId), int(type)
        if not dialog or not 0 <= kind < self.MEDIA_TYPES_COUNT or int(count) <= 0:
            return
        limit = min(int(count), 100)
        center = self.getNotificationCenter()

        def local():
            matches = [item for item in self._localMedia(dialog, topic)
                       if self._matches(item, kind) and (not query or
                           str(query).casefold() in str(item.messageText).casefold())]
            if reaction is not None:
                matches = [item for item in matches if any(
                    getattr(entry, "chosen_order", None) is not None and
                    getattr(entry, "reaction", None) == reaction
                    for entry in getattr(getattr(item.messageOwner, "reactions", None), "results", ()) or ())]
            window = [item for item in matches if (not max_id or item.getId() < max_id)
                      and (not min_id or item.getId() > min_id)]
            page = window[-limit:] if min_id else window[:limit]
            return exd_java.ArrayList(page), len(matches), len(window) <= limit

        def publish(items, total, end, cached):
            center.postNotificationNameOnUIThread(center.mediaDidLoad, dialog, total, items,
                                                  int(classGuid), kind, end, cached, int(requestIndex))

        if fromCache and not query and reaction is None:
            items, total, end = local()
            if items or int(fromCache) == 2:
                publish(items, total, end, True)
                return

        def received(items, total):
            if items is None:
                publish(*local(), True)
            else:
                publish(items, total, len(items) < limit or len(items) >= total, False)
        if not self._search(dialog, topic, kind, limit, int(max_id), int(min_id), query, reaction, received):
            publish(*local(), True)

    def getMediaCount(self, dialogId, topicId, type, classGuid, fromCache=True):
        kind = int(type)
        if not 0 <= kind < self.MEDIA_TYPES_COUNT:
            return
        center = self.getNotificationCenter()
        def publish(items, total):
            cached = total is None
            if cached:
                total = sum(self._matches(m, kind) for m in self._localMedia(dialogId, topicId))
            center.postNotificationNameOnUIThread(center.mediaCountDidLoad, dialogId, topicId,
                                                  total, cached, kind)
        if fromCache or not self._search(dialogId, topicId, kind, 1, 0, 0, "", None, publish):
            publish(None, None)

    def getMediaCounts(self, dialogId, topicId=0, classGuid=0):
        items = self._localMedia(dialogId, topicId)
        counts = [0] * self.MEDIA_TYPES_COUNT
        for item in items:
            kind = self.getMediaType(item)
            if kind >= 0:
                counts[kind] += 1
            if item.isPhoto():
                counts[self.MEDIA_PHOTOS_ONLY] += 1
            elif item.isVideo():
                counts[self.MEDIA_VIDEOS_ONLY] += 1
        center = self.getNotificationCenter()
        center.postNotificationNameOnUIThread(center.mediaCountsDidLoad, dialogId, topicId, counts)

    def loadMusic(self, dialogId, maxId, minId):
        music = [m for m in reversed(self._localMedia(dialogId)) if m.isMusic()]
        before = exd_java.ArrayList(m for m in music if m.getId() < maxId)
        after = exd_java.ArrayList(m for m in music if m.getId() > minId)
        center = self.getNotificationCenter()
        center.postNotificationNameOnUIThread(center.musicDidLoad, dialogId, before, after)

    @staticmethod
    def _sticker_set(data):
        if not data:
            return None
        from org.telegram.tgnet import TLRPC
        documents = []
        for entry in data.get("documents") or ():
            attributes = exd_java.ArrayList([TLRPC.TL_documentAttributeSticker(alt=str(entry.get("emoji") or ""))])
            documents.append(TLRPC.TL_document(id=int(entry.get("id") or 0), size=int(entry.get("size") or 0),
                                               mime_type=str(entry.get("mime") or ""), attributes=attributes))
        result = TLRPC.TL_messages_stickerSet()
        result.set = TLRPC.TL_stickerSet(id=int(data.get("id") or 0), access_hash=int(data.get("access_hash") or 0),
                                         title=str(data.get("title") or ""),
                                         short_name=str(data.get("short_name") or ""),
                                         count=int(data.get("count") or 0))
        result.documents = exd_java.ArrayList(documents)
        return result

    @staticmethod
    def _sticker_key(value):
        if value is None:
            return ""
        if isinstance(value, str):
            return value
        if isinstance(value, int):
            return str(value)
        name = getattr(value, "short_name", None)
        if isinstance(name, str) and name:
            return name
        ident = getattr(value, "id", None)
        if ident:
            return str(int(ident))
        inner = getattr(value, "set", None)
        if inner is not None and inner is not value:
            return MediaDataController._sticker_key(inner)
        return ""

    def getStickerSets(self, *args):
        import _extera
        try:
            data = json.loads(_extera.sticker_sets() or "[]")
        except Exception:
            return exd_java.ArrayList([])
        return exd_java.ArrayList([s for s in (self._sticker_set(entry) for entry in data) if s is not None])

    def _recent(self, kind):
        import _extera
        try:
            data = json.loads(_extera.recent_stickers(kind) or "[]")
        except Exception:
            return exd_java.ArrayList([])
        wrapper = self._sticker_set({"documents": data})
        return wrapper.documents if wrapper is not None else exd_java.ArrayList([])

    def getRecentStickers(self, kind=0, *args):
        try:
            kind = int(kind)
        except Exception:
            kind = 0
        if kind == 2:
            return self._recent("faved")
        if kind == 0:
            return self._recent("recent")
        return exd_java.ArrayList([])

    def getRecentStickersNoCopy(self, kind=0, *args):
        return self.getRecentStickers(kind)

    def getRecentGifs(self, *args):
        return self._recent("gifs")

    def getStickerSet(self, value=None, *args):
        import _extera
        key = self._sticker_key(value)
        if not key:
            return None
        try:
            data = json.loads(_extera.sticker_set(key) or "{}")
        except Exception:
            return None
        return self._sticker_set(data)

    def getStickerSetByName(self, name=None, *args):
        return self.getStickerSet(name)

    def getStickerSetByEmojiOrName(self, value=None, *args):
        return self.getStickerSet(value)

    def loadStickersByEmojiOrName(self, value=None, *args):
        result = self.getStickerSet(value)
        if result is not None:
            try:
                import exd_android
                center = exd_android.NotificationCenter.getInstance(0)
                center.postNotificationName(exd_android.NotificationCenter.groupStickersDidLoad,
                                            getattr(getattr(result, "set", None), "id", 0), result)
            except Exception:
                pass
        return None

    def getStickerSetById(self, ident=None, *args):
        return self.getStickerSet(str(int(ident or 0))) if ident else None

    def getEmojiStatuses(self, *args):
        return []

    def getEntities(self, message, *args):
        import exd_java
        import markdown_utils
        holder = message if isinstance(message, (list, exd_java.ArrayList)) or hasattr(message, "__setitem__") else None
        try:
            source = holder[0] if holder is not None else message
        except Exception:
            source = message
        try:
            parsed = markdown_utils.parse_markdown(str(source if source is not None else ""))
        except Exception:
            return exd_java.ArrayList([])
        if holder is not None:
            try:
                holder[0] = parsed.text
            except Exception:
                pass
        result = []
        for entity in parsed.entities:
            try:
                result.append(entity.to_tlrpc_object())
            except Exception:
                pass
        return exd_java.ArrayList(result)

    def loadStickers(self, *args):
        return None

    def addRecentSticker(self, *args):
        return None

    def addRecentGif(self, *args):
        return None

    def getEmojiSuggestions(self, *args):
        return None


class MessagesStorage(_Singleton):
    _java_name = "org.telegram.messenger.MessagesStorage"

    def __init__(self, account=0):
        super().__init__(account)
        self._transcriptions = {}
        self._transcription_open = {}

    def updateMessageVoiceTranscription(self, dialog_id=0, message_id=0, text=None, *args):
        self._transcriptions[(int(dialog_id or 0), int(message_id or 0))] = text
        if args and args[0] is not None and hasattr(args[0], "__dict__"):
            args[0].voiceTranscription = text
            self.updateMessageVoiceTranscriptionOpen(dialog_id, message_id, args[0])
        return text

    def updateMessageVoiceTranscriptionOpen(self, dialog_id=0, message_id=0, *args):
        key = (int(dialog_id or 0), int(message_id or 0))
        owner = args[0] if args else None
        if isinstance(owner, bool):
            self._transcription_open[key] = owner
        elif owner is not None and hasattr(owner, "__dict__"):
            self._transcription_open[key] = bool(vars(owner).get("voiceTranscriptionOpen", False))
        return self._transcription_open.get(key, False)

    def isVoiceTranscriptionOpen(self, dialog_id, message_id):
        return self._transcription_open.get((int(dialog_id), int(message_id)), False)

    def getVoiceTranscription(self, dialog_id=0, message_id=0):
        return self._transcriptions.get((int(dialog_id or 0), int(message_id or 0)))

    def getMainUnreadCount(self):
        import _extera
        native = getattr(_extera, "unread_count", None)
        try:
            return int(native() if native else 0)
        except Exception:
            return 0

    def putUsersAndChats(self, users=None, chats=None, *args):
        import tgnet_bridge
        controller = tgnet_bridge.MessagesController.getInstance(self.currentAccount)
        controller.putUsers(users, False)
        controller.putChats(chats, False)
        return True

    def getStorageQueue(self):
        import client_utils
        return client_utils.get_queue_by_name("storageQueue:%d" % self.currentAccount)

    def getDatabase(self):
        import exd_database
        return exd_database.shared(self.currentAccount)

    def getDialogFolderId(self, dialog_id, *args):
        return tgnet_bridge.MessagesController.getInstance(self.currentAccount).getDialogFolderId(dialog_id)

    def getUser(self, user_id):
        return tgnet_bridge.MessagesController.getInstance(self.currentAccount).getUser(user_id)

    def getChat(self, chat_id):
        return tgnet_bridge.MessagesController.getInstance(self.currentAccount).getChat(chat_id)

    def getUsers(self, ids):
        return exd_java.ArrayList([user for ident in ids if (user := self.getUser(ident)) is not None])

    def getChats(self, ids):
        return exd_java.ArrayList([chat for ident in ids if (chat := self.getChat(ident)) is not None])

    def getMessageObject(self, dialog_id, message_id):
        import _extera
        if self.currentAccount != int(_extera.get_selected_account()):
            return None
        did, mid = int(dialog_id), int(message_id)
        if not did or not mid:
            return None
        raw = json.loads(_extera.message_info(did, mid) or "{}")
        if raw.get("dialog_id") != did or raw.get("id") != mid:
            return None
        return exd_java.message_object(raw, self.currentAccount)

    def getMessage(self, dialog_id, message_id):
        message = self.getMessageObject(dialog_id, message_id)
        return message.messageOwner if message is not None else None

    def getDialog(self, dialog_id):
        return tgnet_bridge.MessagesController.getInstance(self.currentAccount).getDialog(dialog_id)

    def getMessages(self, dialog_id, limit=50, *args):
        import _extera
        if self.currentAccount != int(_extera.get_selected_account()):
            return exd_java.ArrayList()
        size = 50 if isinstance(limit, bool) else int(limit)
        if size < 1:
            return exd_java.ArrayList()
        data = json.loads(_extera.get_history(int(dialog_id), min(500, size)) or "[]")
        return exd_java.ArrayList([exd_java.message_object(row, self.currentAccount) for row in data
                                   if int(row.get("dialog_id", 0)) == int(dialog_id)])

    def getMessagesByIds(self, dialog_id, message_ids):
        return exd_java.ArrayList([message for mid in message_ids
                                   if (message := self.getMessage(dialog_id, mid)) is not None])

    def getDialogUnreadCount(self, dialog_id):
        dialog = self.getDialog(dialog_id)
        return int(dialog.unread_count) if dialog is not None else 0


class AccountInstance(_Singleton):
    _java_name = "org.telegram.messenger.AccountInstance"

    def _account(self):
        return int(getattr(self, "_exd_account", 0) or getattr(self, "currentAccount", 0) or 0)

    def _get(self, name):
        import client_utils
        return getattr(client_utils, name)(self._account())

    def getCurrentAccount(self):
        return self._account()

    def getMessagesController(self):
        return self._get("get_messages_controller")

    def getMessagesStorage(self):
        return self._get("get_messages_storage")

    def getConnectionsManager(self):
        return self._get("get_connections_manager")

    def getMediaDataController(self):
        return self._get("get_media_data_controller")

    def getSendMessagesHelper(self):
        return self._get("get_send_messages_helper")

    def getUserConfig(self):
        return self._get("get_user_config")

    def getNotificationCenter(self):
        return self._get("get_notification_center")

    def getNotificationsController(self):
        return self._get("get_notifications_controller")

    def getFileLoader(self):
        return self._get("get_file_loader")

    def getContactsController(self):
        return self._get("get_contacts_controller")

    def getLocationController(self):
        return self._get("get_location_controller")

    def getDownloadController(self):
        return self._get("get_download_controller")

    def getSecretChatHelper(self):
        return self._get("get_secret_chat_helper")

    def getNotificationsSettings(self):
        return self._get("get_notifications_settings")

    def getMediaController(self):
        return self._get("get_media_controller")

    def getLocaleController(self):
        return self._get("get_locale_controller")


class NotificationsController(_Singleton):
    _java_name = "org.telegram.messenger.NotificationsController"
    SETTING_MUTE_FOREVER = 2
    SETTING_MUTE_UNMUTE = 4
    TYPE_PRIVATE = 1
    TYPE_GROUP = 0
    TYPE_CHANNEL = 2

    def isGlobalNotificationsEnabled(self, *args):
        return True

    def showNotifications(self, *args):
        return None

    def processNewMessages(self, *args):
        return None


class _CropState(JavaObject):
    _java_name = "org.telegram.messenger.MediaController$CropState"

    def __init__(self, *args):
        self.cropPx = 0.0
        self.cropPy = 0.0
        self.cropScale = 1.0
        self.cropRotate = 0.0
        self.cropPw = 1.0
        self.cropPh = 1.0
        self.transformRotation = 0
        self.mirrored = False


class _PhotoEntry(JavaObject):
    _java_name = "org.telegram.messenger.MediaController$PhotoEntry"

    def __init__(self, bucket_id=0, image_id=0, date_taken=0, path="", orientation=0, is_video=False, *args):
        self.bucketId = bucket_id
        self.imageId = image_id
        self.dateTaken = date_taken
        self.path = path
        self.orientation = orientation
        self.isVideo = is_video
        self.caption = None
        self.entities = None


def _downloads_dir():
    folder = os.path.join(os.path.expanduser("~"), "Downloads")
    os.makedirs(folder, exist_ok=True)
    return folder


def _path_of(value):
    getter = getattr(value, "getAbsolutePath", None)
    if callable(getter):
        return str(getter())
    return str(value or "")


class MediaController(_Singleton):
    _java_name = "org.telegram.messenger.MediaController"
    CropState = _CropState
    PhotoEntry = _PhotoEntry
    allMediaAlbumEntry = None
    allPhotosAlbumEntry = None
    allVideosAlbumEntry = None

    @staticmethod
    def saveFile(path, context=None, kind=0, name=None, mime=None, *args):
        source = _path_of(path)
        if not source or not os.path.isfile(source):
            return None
        target = os.path.join(_downloads_dir(), str(name) if name else os.path.basename(source))
        base, ext = os.path.splitext(target)
        index = 1
        while os.path.exists(target):
            target = "%s (%d)%s" % (base, index, ext)
            index += 1
        try:
            shutil.copyfile(source, target)
        except Exception:
            return None
        callback = args[-1] if args else None
        run = getattr(callback, "run", callback)
        if callable(run):
            try:
                run(target)
            except TypeError:
                run()
        return target

    REPEAT_MODE_NONE = 0
    REPEAT_MODE_LIST = 1
    REPEAT_MODE_ONE = 2

    @staticmethod
    def _state():
        try:
            _extera = sys.modules["_extera"]
            return json.loads(_extera.player_state() or "{}")
        except Exception:
            return {}

    @staticmethod
    def _action(name, value=0.0, dialog=0):
        try:
            _extera = sys.modules["_extera"]
            _extera.player_action(str(name), float(value), int(dialog))
            return True
        except Exception:
            return False

    @staticmethod
    def _same(state, message):
        data = state.get("message") or {}
        if message is None or not data:
            return message is None and bool(data)
        try:
            return int(message.getId()) == int(data.get("id") or 0) and                 int(message.getDialogId()) == int(data.get("dialog_id") or 0)
        except Exception:
            return False

    def getPlayingMessageObject(self, *args):
        state = self._state()
        data = state.get("message")
        if not data:
            return None
        message = exd_java.message_object(data, self.currentAccount)
        duration = float(state.get("duration_ms") or 0)
        if duration > 0:
            message.audioProgress = float(state.get("position_ms") or 0) / duration
            message.audioProgressSec = int(float(state.get("position_ms") or 0) / 1000)
        return message

    def isMessagePaused(self, *args):
        state = self._state()
        return not state.get("playing", False)

    def isPlayingMessage(self, message=None, *args):
        state = self._state()
        return bool(state.get("playing")) and self._same(state, message)

    def isCurrentPlayer(self, *args):
        return bool(self._state().get("message"))

    def pauseMessage(self, message=None, *args):
        state = self._state()
        if not state.get("playing") or (message is not None and not self._same(state, message)):
            return False
        return self._action("pause")

    def resumeAudio(self, message=None, *args):
        state = self._state()
        if message is not None and not self._same(state, message):
            return False
        return self._action("play")

    def playMessage(self, message=None, *args):
        if message is None:
            return False
        state = self._state()
        if self._same(state, message):
            return self._action("play")
        try:
            return self._action("play_msg", int(message.getId()), int(message.getDialogId()))
        except Exception:
            return False

    def playNextMessage(self, *args):
        return self._advanceCustom(1) or self._action("next")

    def playNextMessageWithoutOrder(self, *args):
        return self._action("next")

    def playPreviousMessage(self, *args):
        return self._advanceCustom(-1) or self._action("prev")

    def cleanupPlayer(self, *args):
        return self._action("close")

    def seekToProgress(self, message=None, progress=0.0, *args):
        if isinstance(message, (int, float)) and not args:
            message, progress = None, message
        return self._action("seek", float(progress))

    def seekToProgressMs(self, message=None, ms=0, *args):
        duration = float(self._state().get("duration_ms") or 0)
        return self._action("seek", float(ms) / duration) if duration > 0 else False

    def getDuration(self, *args):
        return int(self._state().get("duration_ms") or 0)

    def __init__(self, account=0):
        super().__init__(account)
        self.playlist = exd_java.ArrayList()
        self.shuffledPlaylist = exd_java.ArrayList()
        self.playlistMap = exd_java.HashMap()
        self.currentPlaylistNum = -1
        self.playlistClassGuid = 0
        self._custom_order = False
        self._playlist_anchor = None
        self._playlist_owners = set()

    def _resetPlaylist(self):
        self.playlist.clear()
        self.shuffledPlaylist.clear()
        self.playlistMap.clear()
        self._custom_order = False
        self._playlist_anchor = None
        self._playlist_owners.clear()
        self.currentPlaylistNum = -1

    @staticmethod
    def _trackKey(item):
        return (int(item.getDialogId()), int(item.getId())) if item is not None else None

    def _nativePlaylist(self):
        import _extera
        if int(_extera.get_selected_account()) != self.currentAccount:
            return exd_java.ArrayList()
        native = getattr(_extera, "player_playlist", None)
        if native is not None:
            data = json.loads(native() or "[]")
            return exd_java.ArrayList([exd_java.message_object(item, self.currentAccount) for item in data])
        return exd_java.ArrayList()

    def _preparePlaylist(self, messages, current, custom=False):
        import random
        seen = set()
        items = exd_java.ArrayList()
        for item in messages or ():
            if not isinstance(item, exd_java.MessageObject) or item.currentAccount != self.currentAccount:
                continue
            key = self._trackKey(item)
            if key in seen:
                continue
            seen.add(key)
            items.add(item)
        anchor = self._trackKey(current)
        if current is not None and anchor not in seen:
            items.add(current)
        self._playlist_anchor = anchor
        self._custom_order = bool(custom)
        self.playlistClassGuid = (self.playlistClassGuid % 2147483646) + 1
        self.playlist = items
        self.playlistMap = exd_java.HashMap({item.getId(): item for item in items})
        self.shuffledPlaylist = exd_java.ArrayList(items)
        if len(items) > 1:
            random.shuffle(self.shuffledPlaylist)
        self._syncPlaylistIndex(anchor)
        return bool(items)

    def _syncPlaylistIndex(self, anchor):
        active = self.shuffledPlaylist if self.isShuffleEnabled() else self.playlist
        self.currentPlaylistNum = next((i for i, item in enumerate(active)
                                        if self._trackKey(item) == anchor), -1)
        return active

    def didReceivedNotification(self, event, account, *args):
        from exd_android import NotificationCenter as Center
        if int(account) != self.currentAccount:
            return
        if len(args) == 1 and isinstance(args[0], (list, tuple)):
            args = args[0]
        if event == Center.messagePlayingDidReset:
            if self._custom_order and self._playlist_anchor and args and args[0] == self._playlist_anchor[1]:
                current = self.getPlayingMessageObject()
                if current and self._trackKey(current) != self._playlist_anchor:
                    if any(self._trackKey(m) == self._trackKey(current) for m in self.playlist):
                        return
            self._resetPlaylist()
        elif event == Center.messagePlayingDidStart and args:
            anchor = self._trackKey(args[0])
            self._syncPlaylistIndex(anchor)
            if self.currentPlaylistNum < 0:
                self._preparePlaylist(self._nativePlaylist(), args[0])
            else:
                self._playlist_anchor = anchor
        elif event in (Center.mediaDidLoad, Center.musicDidLoad) and self._playlist_anchor:
            if not args or int(args[0]) != self._playlist_anchor[0]:
                return
            if event == Center.mediaDidLoad:
                if len(args) < 5 or args[3] != self.playlistClassGuid or args[4] != MediaDataController.MEDIA_MUSIC:
                    return
                incoming = args[2] or ()
            else:
                if len(args) < 3:
                    return
                incoming = list(args[1] or ()) + list(args[2] or ())
            known = {self._trackKey(item) for item in self.playlist}
            for item in incoming:
                if not isinstance(item, exd_java.MessageObject) or not item.isMusic():
                    continue
                key = self._trackKey(item)
                if key in known or key[0] != self._playlist_anchor[0] or item.currentAccount != self.currentAccount:
                    continue
                known.add(key)
                self.playlist.add(item)
                self.shuffledPlaylist.add(item)
                self.playlistMap.put(item.getId(), item)
            if not self._custom_order:
                self.playlist.sort(key=lambda m: m.getId())
            self._syncPlaylistIndex(self._playlist_anchor)

    def getPlaylist(self, *args):
        if self.playlist:
            return self.playlist
        result = self._nativePlaylist()
        if not result:
            message = self.getPlayingMessageObject()
            if message is not None:
                result.add(message)
        return result

    def getCurrentPlaylistNum(self, *args):
        state = self._state()
        items = self.getPlaylist()
        if items is self.playlist and self.isShuffleEnabled():
            items = self.shuffledPlaylist
        self.currentPlaylistNum = next((i for i, item in enumerate(items) if self._same(state, item)), -1)
        return self.currentPlaylistNum

    def playMessageAtIndex(self, index):
        items = self.shuffledPlaylist if self.shuffledPlaylist and self.isShuffleEnabled() else self.getPlaylist()
        index = int(index)
        return 0 <= index < len(items) and self.playMessage(items[index])

    def _advanceCustom(self, step):
        if not self._custom_order or not self.playlist:
            return False
        current = self.getPlayingMessageObject()
        items = self._syncPlaylistIndex(self._trackKey(current))
        if self.currentPlaylistNum < 0 or not items:
            return False
        index = self.currentPlaylistNum + int(step)
        if 0 <= index < len(items):
            return self.playMessageAtIndex(index)
        if self.getRepeatMode() == self.REPEAT_MODE_LIST:
            return self.playMessageAtIndex(index % len(items))
        return True

    def setPlaylist(self, messages=None, current=None, *args):
        items = list(messages or ())
        if current is None:
            current = items[0] if items else None
        if not isinstance(current, exd_java.MessageObject) or current.currentAccount != self.currentAccount:
            return False
        import extera_host
        self._preparePlaylist(items, current, True)
        self._playlist_owners = {extera_host.owner_now()}
        return self.playMessage(current)

    def isDownloadingCurrentMessage(self, *args):
        return bool(self._state().get("loading"))

    def getRepeatMode(self, *args):
        return int(self._state().get("repeat", self.REPEAT_MODE_NONE))

    def isShuffleEnabled(self, *args):
        return bool(self._state().get("shuffle"))

    def getPlaybackSpeed(self, music=None, *args):
        state = self._state()
        if music is None:
            music = state.get("type") == "song"
        return float(state.get("audio_speed" if music else "voice_speed", 1.0))

    def getWaveform(self, source=None, *args):
        if source is None or isinstance(source, exd_java.MessageObject):
            message = source if source is not None else self.getPlayingMessageObject()
            if message is None:
                return None
            samples = message._media_data.get("waveform")
            if samples and min(samples) >= 0:
                return bytes(int(v) & 31 for v in samples)
            return None
        import wave
        with wave.open(str(source), "rb") as stream:
            width = stream.getsampwidth()
            stride = max(1, (stream.getnframes() + 99) // 100)
            peaks = []
            for _ in range(100):
                block = stream.readframes(stride)
                if not block:
                    break
                values = (int.from_bytes(block[i:i + width], "little", signed=width != 1)
                          for i in range(0, len(block), width))
                bias = 128 if width == 1 else 0
                peaks.append(max(abs(v - bias) for v in values))
            scale = max(peaks, default=0) or 1
            return bytes(round(31 * peak / scale) for peak in peaks)

    def isRecordingAudio(self, *args):
        return bool(self._state().get("recording"))


# Locations

class ImageLocation(JavaObject):
    _java_name = "org.telegram.messenger.ImageLocation"
    TYPE_BIG = 0
    TYPE_SMALL = 1
    TYPE_STRIPPED = 2
    TYPE_VIDEO_SMALL = 3
    TYPE_VIDEO_BIG = 4

    def __init__(self, kind="", source=None, extra=None):
        self.kind = kind
        self.source = source
        self.extra = extra
        self.path = source if kind == "path" else None
        self.document = source if kind == "document" else None
        self.photoSize = extra if kind in ("photo", "document") else None
        self.imageType = 0

    @staticmethod
    def getForDocument(first, second=None, *args):
        if second is not None:
            return ImageLocation("document", second, first)
        return ImageLocation("document", first) if first is not None else None

    @staticmethod
    def getForPhoto(size, photo=None, *args):
        return ImageLocation("photo", photo, size) if size is not None else None

    @staticmethod
    def getForPath(path):
        return ImageLocation("path", str(path)) if path else None

    @staticmethod
    def getForUser(user, kind=0):
        return ImageLocation("user", user, kind) if user is not None else None

    @staticmethod
    def getForChat(chat, kind=0):
        return ImageLocation("chat", chat, kind) if chat is not None else None

    @staticmethod
    def getForUserOrChat(peer, kind=0, *args):
        return ImageLocation("peer", peer, kind) if peer is not None else None

    @staticmethod
    def getForObject(obj, parent=None):
        return ImageLocation("object", obj, parent) if obj is not None else None

    @staticmethod
    def getForSticker(size, sticker=None, *args):
        return ImageLocation("sticker", sticker, size) if size is not None else None

    def getKey(self, *args):
        return "%s_%s" % (self.kind, id(self.source))

    def getSize(self):
        return int(getattr(self.extra, "size", 0) or 0)


# Bulletins

class _Bulletin(JavaObject):
    _java_name = "org.telegram.ui.Components.Bulletin"
    DURATION_SHORT = 1500
    DURATION_LONG = 2750
    DURATION_PROLONG = 5000

    def __init__(self, kind="info", text="", subtitle=None, button=None, action=None):
        self._kind = kind
        self._text = str(text or "")
        self._subtitle = subtitle
        self._button = button
        self._action = action

    def show(self, *args):
        from ui.bulletin import BulletinHelper
        if self._subtitle:
            BulletinHelper.show_two_line(self._text, str(self._subtitle))
        elif self._button and self._action is not None:
            BulletinHelper.show_with_button(self._text, None, str(self._button), getattr(self._action, "run", self._action))
        elif self._kind == "error":
            BulletinHelper.show_error(self._text)
        elif self._kind == "success":
            BulletinHelper.show_success(self._text)
        else:
            BulletinHelper.show_info(self._text)
        return self

    def setDuration(self, *args):
        return self

    def hide(self, *args):
        return None

    def hideAfterBottomSheet(self, *args):
        return self

    def ignoreDetach(self, *args):
        return self


def _texts(args):
    return [a for a in args if isinstance(a, str)]


class BulletinFactory(JavaObject):
    _java_name = "org.telegram.ui.Components.BulletinFactory"

    def __init__(self, *args):
        self._args = args

    @staticmethod
    def of(*args):
        return BulletinFactory(*args)

    @staticmethod
    def canShowBulletin(*args):
        return True

    def createSimpleBulletin(self, *args):
        texts = _texts(args)
        actions = [a for a in args if not isinstance(a, (str, int, float)) and (callable(a) or hasattr(a, "run"))]
        if len(texts) >= 2 and actions:
            return _Bulletin("info", texts[0], button=texts[1], action=actions[-1])
        if len(texts) >= 2:
            return _Bulletin("info", texts[0], subtitle=texts[1])
        return _Bulletin("info", texts[0] if texts else "")

    def createErrorBulletin(self, *args):
        texts = _texts(args)
        return _Bulletin("error", texts[0] if texts else "")

    def createSuccessBulletin(self, *args):
        texts = _texts(args)
        return _Bulletin("success", texts[0] if texts else "")

    def createCopyBulletin(self, *args):
        texts = _texts(args)
        return _Bulletin("success", texts[0] if texts else "Copied")

    def createCopyLinkBulletin(self, *args):
        return _Bulletin("success", "Link copied")

    def createUndoBulletin(self, *args):
        texts = _texts(args)
        return _Bulletin("info", texts[0] if texts else "")

    def createEmojiBulletin(self, *args):
        texts = _texts(args)
        return _Bulletin("info", texts[0] if texts else "")

    def showForError(self, *args):
        return _Bulletin("error", "Error").show()


setattr(BulletinFactory, "global", staticmethod(lambda *args: BulletinFactory()))


# Constants

class HapticFeedbackConstants(JavaObject):
    _java_name = "android.view.HapticFeedbackConstants"
    LONG_PRESS = 0
    VIRTUAL_KEY = 1
    KEYBOARD_TAP = 3
    CLOCK_TICK = 4
    CONTEXT_CLICK = 6
    KEYBOARD_PRESS = 3
    KEYBOARD_RELEASE = 7
    CONFIRM = 16
    REJECT = 17
    FLAG_IGNORE_VIEW_SETTING = 1
    FLAG_IGNORE_GLOBAL_SETTING = 2


class Modifier(JavaObject):
    _java_name = "java.lang.reflect.Modifier"
    PUBLIC = 1
    PRIVATE = 2
    PROTECTED = 4
    STATIC = 8
    FINAL = 16
    SYNCHRONIZED = 32
    VOLATILE = 64
    TRANSIENT = 128
    NATIVE = 256
    INTERFACE = 512
    ABSTRACT = 1024

    @staticmethod
    def isStatic(mod):
        return bool(int(mod) & 8)

    @staticmethod
    def isAbstract(mod):
        return bool(int(mod) & 1024)

    @staticmethod
    def isPrivate(mod):
        return bool(int(mod) & 2)

    @staticmethod
    def isPublic(mod):
        return bool(int(mod) & 1)

    @staticmethod
    def isFinal(mod):
        return bool(int(mod) & 16)

    @staticmethod
    def isProtected(mod):
        return bool(int(mod) & 4)


class ReflectArray(JavaObject):
    _java_name = "java.lang.reflect.Array"

    @staticmethod
    def newInstance(kind, *dims):
        return [None] * (int(dims[0]) if dims else 0)

    @staticmethod
    def get(array, index):
        return array[int(index)]

    @staticmethod
    def set(array, index, value):
        array[int(index)] = value

    @staticmethod
    def getLength(array):
        return len(array)

    @staticmethod
    def getInt(array, index):
        return int(array[int(index)])

    @staticmethod
    def getBoolean(array, index):
        return bool(array[int(index)])


_JAVA_DATE = (
    ("yyyy", "{Y}"), ("yy", "{y}"), ("MMMM", "{B}"), ("MMM", "{b}"), ("MM", "{m}"),
    ("dd", "{d}"), ("EEEE", "{A}"), ("EEE", "{a}"), ("HH", "{H}"), ("hh", "{I}"),
    ("mm", "{M}"), ("ss", "{S}"), ("SSS", "{f}"), ("a", "{p}"), ("d", "{dn}"),
    ("M", "{mn}"), ("H", "{Hn}"), ("h", "{In}"), ("Z", "{z}"), ("z", "{Z}"),
)


def _java_template(pattern):
    out = []
    i = 0
    pattern = str(pattern)
    while i < len(pattern):
        if pattern[i] == "'":
            j = pattern.find("'", i + 1)
            j = len(pattern) if j < 0 else j
            literal = pattern[i + 1:j] or "'"
            out.append(literal.replace("{", "{{").replace("}", "}}"))
            i = j + 1
            continue
        for java, token in _JAVA_DATE:
            if pattern.startswith(java, i):
                out.append(token)
                i += len(java)
                break
        else:
            out.append(pattern[i].replace("{", "{{").replace("}", "}}"))
            i += 1
    return "".join(out)


def _fields(moment):
    values = {code: moment.strftime("%" + code) for code in ("Y", "y", "B", "b", "m", "d", "A", "a", "H", "I", "M", "S", "p", "z", "Z")}
    values["f"] = "%03d" % (moment.microsecond // 1000)
    values["dn"] = str(moment.day)
    values["mn"] = str(moment.month)
    values["Hn"] = str(moment.hour)
    values["In"] = str(int(moment.strftime("%I")))
    return values


class SimpleDateFormat(JavaObject):
    _java_name = "java.text.SimpleDateFormat"

    def __init__(self, pattern="yyyy-MM-dd HH:mm:ss", *args):
        self._pattern = str(pattern)
        self._template = _java_template(pattern)

    def format(self, value):
        import datetime
        if hasattr(value, "getTime"):
            value = value.getTime()
        moment = datetime.datetime.fromtimestamp(float(value) / 1000.0, self.__dict__.get("_zone"))
        return self._template.format(**_fields(moment))

    def parse(self, text):
        import datetime
        strp = self._template
        for token, code in (("{dn}", "%d"), ("{mn}", "%m"), ("{Hn}", "%H"), ("{In}", "%I")):
            strp = strp.replace(token, code)
        strp = re.sub(r"\{(\w)\}", r"%\1", strp).replace("{{", "{").replace("}}", "}")
        parsed = datetime.datetime.strptime(str(text), strp)
        if self.__dict__.get("_zone") is not None:
            parsed = parsed.replace(tzinfo=self._zone)
        return exd_java.Date(int(parsed.timestamp() * 1000))

    def toPattern(self):
        return self._pattern

    def setTimeZone(self, zone=None):
        import datetime
        import zoneinfo
        name = zone.getID() if hasattr(zone, "getID") else str(zone or "")
        shift = re.fullmatch(r"(?:GMT|UTC)([+-])(\d{1,2})(?::?(\d{2}))?", name)
        if name in ("UTC", "GMT", "Z"):
            self._zone = datetime.timezone.utc
        elif shift:
            offset = datetime.timedelta(hours=int(shift[2]), minutes=int(shift[3] or 0))
            self._zone = datetime.timezone(offset if shift[1] == "+" else -offset)
        else:
            try:
                self._zone = zoneinfo.ZoneInfo(name)
            except Exception:
                self._zone = None

    def setLenient(self, *args):
        return None


class _HttpConnection(JavaObject):
    _java_name = "java.net.HttpURLConnection"
    HTTP_OK = 200
    HTTP_NOT_FOUND = 404

    def __init__(self, url):
        self._url = url
        self._method = "GET"
        self._redirects = True
        self._headers = {}
        self._body = None
        self._response = None
        self._timeout = 30

    def setRequestMethod(self, method):
        self._method = str(method)

    def setRequestProperty(self, key, value):
        self._headers[str(key)] = str(value)

    def addRequestProperty(self, key, value):
        self._headers[str(key)] = str(value)

    def setConnectTimeout(self, value):
        self._timeout = max(1, int(value) / 1000.0)

    def setReadTimeout(self, value):
        self._timeout = max(1, int(value) / 1000.0)

    def setDoOutput(self, value=True):
        if value and self._method == "GET":
            self._method = "POST"

    def setDoInput(self, *args):
        return None

    def setUseCaches(self, *args):
        return None

    def setInstanceFollowRedirects(self, value):
        self._redirects = bool(value)

    def getOutputStream(self):
        connection = self

        class _Out:
            def write(self, data, *args):
                if isinstance(data, str):
                    data = data.encode("utf-8")
                connection._body = (connection._body or b"") + bytes(data)

            def flush(self):
                return None

            def close(self):
                return None

        return _Out()

    def _open(self):
        if self._response is None:
            import urllib.error
            import urllib.request
            request = urllib.request.Request(self._url, data=self._body, headers=self._headers, method=self._method)
            try:
                if self._redirects:
                    self._response = urllib.request.urlopen(request, timeout=self._timeout)
                else:
                    class Stay(urllib.request.HTTPRedirectHandler):
                        def redirect_request(self, *args):
                            return None
                    self._response = urllib.request.build_opener(Stay).open(request, timeout=self._timeout)
            except urllib.error.HTTPError as error:
                self._response = error
        return self._response

    def connect(self):
        self._open()

    def getResponseCode(self):
        response = self._open()
        return int(getattr(response, "status", None) or getattr(response, "code", 0))

    def getInputStream(self):
        return self._open()

    def getErrorStream(self):
        return self._open()

    def getHeaderField(self, name):
        return self._open().headers.get(str(name))

    def disconnect(self):
        if self._response is not None:
            try:
                self._response.close()
            except Exception:
                pass


class URL(JavaObject):
    _java_name = "java.net.URL"

    def __init__(self, spec, *args):
        from urllib.parse import urlparse
        self._spec = str(spec)
        self._parsed = urlparse(self._spec)

    def toString(self):
        return self._spec

    def __str__(self):
        return self._spec

    def getHost(self):
        return self._parsed.hostname or ""

    def getPath(self):
        return self._parsed.path

    def getQuery(self):
        return self._parsed.query or None

    def getProtocol(self):
        return self._parsed.scheme

    def getPort(self):
        return self._parsed.port or -1

    def getRef(self):
        return self._parsed.fragment or None

    def openStream(self):
        import urllib.request
        return urllib.request.urlopen(self._spec, timeout=30)

    def openConnection(self, *args):
        return _HttpConnection(self._spec)


# Graphics

class _TileMode(JavaObject):
    _java_name = "android.graphics.Shader$TileMode"
    CLAMP = "CLAMP"
    REPEAT = "REPEAT"
    MIRROR = "MIRROR"
    DECAL = "DECAL"


class Shader(JavaObject):
    _java_name = "android.graphics.Shader"
    TileMode = _TileMode

    def __init__(self, *args):
        self._args = args

    def setLocalMatrix(self, *args):
        return None


class LinearGradient(Shader):
    _java_name = "android.graphics.LinearGradient"


class RadialGradient(Shader):
    _java_name = "android.graphics.RadialGradient"


class Rect(JavaObject):
    _java_name = "android.graphics.Rect"

    def __init__(self, left=0, top=0, right=0, bottom=0):
        if isinstance(left, Rect):
            left, top, right, bottom = left.left, left.top, left.right, left.bottom
        self.left = int(left)
        self.top = int(top)
        self.right = int(right)
        self.bottom = int(bottom)

    def set(self, left, top=0, right=0, bottom=0):
        Rect.__init__(self, left, top, right, bottom)

    def width(self):
        return self.right - self.left

    def height(self):
        return self.bottom - self.top

    def centerX(self):
        return (self.left + self.right) // 2

    def centerY(self):
        return (self.top + self.bottom) // 2

    def contains(self, x, y):
        return self.left <= x < self.right and self.top <= y < self.bottom

    def isEmpty(self):
        return self.left >= self.right or self.top >= self.bottom

    def offset(self, dx, dy):
        self.left += int(dx)
        self.right += int(dx)
        self.top += int(dy)
        self.bottom += int(dy)

    def inset(self, dx, dy):
        self.left += int(dx)
        self.right -= int(dx)
        self.top += int(dy)
        self.bottom -= int(dy)

    def setEmpty(self):
        Rect.__init__(self)


_IDENTITY = [1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0]


class Matrix(JavaObject):
    _java_name = "android.graphics.Matrix"

    def __init__(self, *args):
        self._values = list(_IDENTITY)

    def reset(self):
        self._values = list(_IDENTITY)

    def setTranslate(self, dx, dy):
        self.reset()
        self._values[2] = float(dx)
        self._values[5] = float(dy)

    def postTranslate(self, dx, dy):
        self._values[2] += float(dx)
        self._values[5] += float(dy)
        return True

    def setScale(self, sx, sy, *args):
        self.reset()
        self._values[0] = float(sx)
        self._values[4] = float(sy)

    def postScale(self, sx, sy, *args):
        for i in (0, 1, 2):
            self._values[i] *= float(sx)
        for i in (3, 4, 5):
            self._values[i] *= float(sy)
        return True

    def preScale(self, sx, sy, *args):
        return self.postScale(sx, sy)

    def setRotate(self, *args):
        return None

    def postRotate(self, *args):
        return True

    def getValues(self, out):
        out[:] = list(self._values)

    def setValues(self, values):
        self._values = [float(v) for v in values][:9]

    def isIdentity(self):
        return self._values == _IDENTITY

    def mapPoints(self, points, *args):
        for i in range(0, len(points) - 1, 2):
            x, y = points[i], points[i + 1]
            points[i] = self._values[0] * x + self._values[1] * y + self._values[2]
            points[i + 1] = self._values[3] * x + self._values[4] * y + self._values[5]


# System

class Activity(JavaObject):
    _java_name = "android.app.Activity"
    RESULT_OK = -1
    RESULT_CANCELED = 0
    RESULT_FIRST_USER = 1


class Window(JavaObject):
    _java_name = "android.view.Window"
    FEATURE_NO_TITLE = 1
    FEATURE_OPTIONS_PANEL = 0
    ID_ANDROID_CONTENT = 0x01020002


class _WindowLayoutParams(JavaObject):
    _java_name = "android.view.WindowManager$LayoutParams"
    MATCH_PARENT = -1
    WRAP_CONTENT = -2
    FLAG_DIM_BEHIND = 2
    FLAG_NOT_FOCUSABLE = 8
    FLAG_NOT_TOUCHABLE = 16
    FLAG_NOT_TOUCH_MODAL = 32
    FLAG_KEEP_SCREEN_ON = 128
    FLAG_LAYOUT_NO_LIMITS = 512
    FLAG_FULLSCREEN = 1024
    FLAG_SECURE = 8192
    FLAG_HARDWARE_ACCELERATED = 0x1000000
    FLAG_TRANSLUCENT_STATUS = 0x4000000
    FLAG_DRAWS_SYSTEM_BAR_BACKGROUNDS = -0x80000000
    TYPE_APPLICATION = 2
    TYPE_APPLICATION_PANEL = 1000
    TYPE_APPLICATION_OVERLAY = 2038
    SOFT_INPUT_STATE_HIDDEN = 2
    SOFT_INPUT_ADJUST_RESIZE = 16
    SOFT_INPUT_ADJUST_PAN = 32

    def __init__(self, *args):
        self.width = int(args[0]) if args else -1
        self.height = int(args[1]) if len(args) > 1 else -1
        self.flags = 0
        self.gravity = 0
        self.x = 0
        self.y = 0
        self.dimAmount = 0.0


class WindowManager(JavaObject):
    _java_name = "android.view.WindowManager"
    LayoutParams = _WindowLayoutParams

    def addView(self, view=None, params=None, *args):
        import android_views
        return android_views.show_overlay(view, params if params is not None else getattr(view, "_layout_params", None))

    def removeView(self, view=None, *args):
        import android_views
        return android_views.remove_overlay(view)

    def removeViewImmediate(self, view=None, *args):
        import android_views
        return android_views.remove_overlay(view)

    def updateViewLayout(self, view=None, params=None, *args):
        import android_views
        return android_views.update_overlay(view, params)


class KeyEvent(JavaObject):
    _java_name = "android.view.KeyEvent"
    ACTION_DOWN = 0
    ACTION_UP = 1
    ACTION_MULTIPLE = 2
    KEYCODE_BACK = 4
    KEYCODE_DPAD_UP = 19
    KEYCODE_DPAD_DOWN = 20
    KEYCODE_DPAD_LEFT = 21
    KEYCODE_DPAD_RIGHT = 22
    KEYCODE_VOLUME_UP = 24
    KEYCODE_VOLUME_DOWN = 25
    KEYCODE_TAB = 61
    KEYCODE_SPACE = 62
    KEYCODE_ENTER = 66
    KEYCODE_DEL = 67
    KEYCODE_ESCAPE = 111
    META_SHIFT_ON = 1
    META_CTRL_ON = 0x1000

    def __init__(self, action=0, code=0, *args):
        self._action = int(action)
        self._code = int(code)

    def getAction(self):
        return self._action

    def getKeyCode(self):
        return self._code


class ViewOutlineProvider(JavaObject):
    _java_name = "android.view.ViewOutlineProvider"
    BACKGROUND = "BACKGROUND"
    BOUNDS = "BOUNDS"
    PADDED_BOUNDS = "PADDED_BOUNDS"

    def getOutline(self, *args):
        return None


class AudioManager(JavaObject):
    _java_name = "android.media.AudioManager"
    STREAM_VOICE_CALL = 0
    STREAM_SYSTEM = 1
    STREAM_RING = 2
    STREAM_MUSIC = 3
    STREAM_ALARM = 4
    STREAM_NOTIFICATION = 5
    RINGER_MODE_SILENT = 0
    RINGER_MODE_VIBRATE = 1
    RINGER_MODE_NORMAL = 2
    AUDIOFOCUS_GAIN = 1
    AUDIOFOCUS_GAIN_TRANSIENT = 2
    AUDIOFOCUS_LOSS = -1
    AUDIOFOCUS_REQUEST_GRANTED = 1
    ADJUST_LOWER = -1
    ADJUST_SAME = 0
    ADJUST_RAISE = 1
    FLAG_SHOW_UI = 1

    def getRingerMode(self):
        return 2

    def getStreamVolume(self, *args):
        return 0

    def getStreamMaxVolume(self, *args):
        return 15

    def isMusicActive(self):
        return False

    def requestAudioFocus(self, *args):
        return 1

    def abandonAudioFocus(self, *args):
        return 1


class _NotificationBuilder(JavaObject):
    _java_name = "android.app.Notification$Builder"

    def __init__(self, *args):
        self._title = ""
        self._text = ""

    def setContentTitle(self, title):
        self._title = str(title or "")
        return self

    def setContentText(self, text):
        self._text = str(text or "")
        return self

    def __getattr__(self, item):
        import _compat
        return _compat.bean(self, "android.app.Notification$Builder", item)

    def build(self):
        result = Notification()
        result._title = self._title
        result._text = self._text
        return result


class Notification(JavaObject):
    _java_name = "android.app.Notification"
    Builder = _NotificationBuilder
    PRIORITY_LOW = -1
    PRIORITY_DEFAULT = 0
    PRIORITY_HIGH = 1
    PRIORITY_MAX = 2
    FLAG_ONGOING_EVENT = 2
    FLAG_AUTO_CANCEL = 16
    DEFAULT_ALL = -1
    DEFAULT_SOUND = 1
    DEFAULT_VIBRATE = 2
    VISIBILITY_PUBLIC = 1

    def __init__(self, *args):
        self._title = ""
        self._text = ""


class NotificationManager(JavaObject):
    _java_name = "android.app.NotificationManager"
    IMPORTANCE_NONE = 0
    IMPORTANCE_MIN = 1
    IMPORTANCE_LOW = 2
    IMPORTANCE_DEFAULT = 3
    IMPORTANCE_HIGH = 4
    IMPORTANCE_MAX = 5

    def notify(self, *args):
        notification = args[-1] if args else None
        title = str(getattr(notification, "_title", "") or "")
        text = str(getattr(notification, "_text", "") or "")
        message = (title + (": " if title and text else "") + text).strip()
        if message:
            from ui.bulletin import BulletinHelper
            BulletinHelper.show_info(message)

    def cancel(self, *args):
        return None

    def cancelAll(self):
        return None

    def createNotificationChannel(self, *args):
        return None

    def deleteNotificationChannel(self, *args):
        return None

    def areNotificationsEnabled(self):
        return True


class NotificationChannel(JavaObject):
    _java_name = "android.app.NotificationChannel"

    def __init__(self, channel_id="", name="", importance=3):
        self._id = channel_id
        self._name = name
        self._importance = importance

    def getId(self):
        return self._id


class PendingIntent(JavaObject):
    _java_name = "android.app.PendingIntent"
    FLAG_UPDATE_CURRENT = 0x8000000
    FLAG_IMMUTABLE = 0x4000000
    FLAG_MUTABLE = 0x2000000
    FLAG_ONE_SHOT = 0x40000000
    FLAG_CANCEL_CURRENT = 0x10000000

    def __init__(self, intent=None):
        self._intent = intent

    @staticmethod
    def getActivity(context, code, intent, flags=0, *args):
        return PendingIntent(intent)

    @staticmethod
    def getBroadcast(context, code, intent, flags=0, *args):
        return PendingIntent(intent)

    @staticmethod
    def getService(context, code, intent, flags=0, *args):
        return PendingIntent(intent)

    def send(self, *args):
        if self._intent is not None:
            _launch().startActivity(self._intent)

    def cancel(self):
        return None


class FileProvider(JavaObject):
    _java_name = "androidx.core.content.FileProvider"

    @staticmethod
    def getUriForFile(context, authority, file, *args):
        return _compat._Uri.fromFile(file)


class ContextCompat(JavaObject):
    _java_name = "androidx.core.content.ContextCompat"

    @staticmethod
    def getDrawable(context, res_id):
        return android_views.ColorDrawable(0)

    @staticmethod
    def getColor(context, res_id):
        return 0

    @staticmethod
    def checkSelfPermission(*args):
        return 0

    @staticmethod
    def startForegroundService(*args):
        return None


class LinkMovementMethod(JavaObject):
    _java_name = "android.text.method.LinkMovementMethod"
    _instance = None

    @staticmethod
    def getInstance():
        if LinkMovementMethod._instance is None:
            LinkMovementMethod._instance = LinkMovementMethod()
        return LinkMovementMethod._instance


class MediaScannerConnection(JavaObject):
    _java_name = "android.media.MediaScannerConnection"

    @staticmethod
    def scanFile(context, paths, mimes=None, callback=None):
        run = getattr(callback, "onScanCompleted", callback)
        if callable(run):
            for path in list(paths or []):
                try:
                    run(path, _compat._Uri.fromFile(path))
                except Exception:
                    pass


class _SettingsSecure(JavaObject):
    _java_name = "android.provider.Settings$Secure"
    ANDROID_ID = "android_id"

    @staticmethod
    def getString(resolver, key):
        if key == "android_id":
            import uuid
            return "%016x" % uuid.getnode()
        return None

    @staticmethod
    def getInt(resolver, key, default=0):
        return default


class _SettingsGlobal(_SettingsSecure):
    _java_name = "android.provider.Settings$Global"


class _SettingsSystem(_SettingsSecure):
    _java_name = "android.provider.Settings$System"


class Settings(JavaObject):
    _java_name = "android.provider.Settings"
    Secure = _SettingsSecure
    Global = _SettingsGlobal
    System = _SettingsSystem
    ACTION_SETTINGS = "android.settings.SETTINGS"
    ACTION_APPLICATION_DETAILS_SETTINGS = "android.settings.APPLICATION_DETAILS_SETTINGS"
    ACTION_MANAGE_OVERLAY_PERMISSION = "android.settings.action.MANAGE_OVERLAY_PERMISSION"
    ACTION_NOTIFICATION_POLICY_ACCESS_SETTINGS = "android.settings.NOTIFICATION_POLICY_ACCESS_SETTINGS"
    ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION = "android.settings.MANAGE_ALL_FILES_ACCESS_PERMISSION"

    @staticmethod
    def canDrawOverlays(*args):
        return True


class MediaStore(JavaObject):
    _java_name = "android.provider.MediaStore"
    ACTION_IMAGE_CAPTURE = "android.media.action.IMAGE_CAPTURE"
    ACTION_VIDEO_CAPTURE = "android.media.action.VIDEO_CAPTURE"
    EXTRA_OUTPUT = "output"


# Animators

class _AnimatorListener(JavaObject):
    _java_name = "android.animation.Animator$AnimatorListener"

    def onAnimationStart(self, *args):
        return None

    def onAnimationEnd(self, *args):
        return None

    def onAnimationCancel(self, *args):
        return None

    def onAnimationRepeat(self, *args):
        return None


class _AnimatorUpdateListener(JavaObject):
    _java_name = "android.animation.ValueAnimator$AnimatorUpdateListener"

    def onAnimationUpdate(self, *args):
        return None


def _call_listener(listener, name, animator):
    method = getattr(listener, name, None)
    if method is None and name == "onAnimationUpdate" and callable(listener):
        method = listener
    if callable(method):
        try:
            method(animator)
        except TypeError:
            method()


class Animator(JavaObject):
    _java_name = "android.animation.Animator"
    AnimatorListener = _AnimatorListener

    def __init__(self, values=None, target=None, prop=None):
        self._values = list(values or [0])
        self._target = target
        self._prop = prop
        self._update = []
        self._listeners = []
        self._duration = 300
        self._running = False
        self._animated = self._values[-1] if self._values else 0

    def setDuration(self, duration):
        self._duration = int(duration)
        return self

    def getDuration(self):
        return self._duration

    def setInterpolator(self, *args):
        return self

    def setStartDelay(self, *args):
        return self

    def setRepeatCount(self, *args):
        return self

    def setRepeatMode(self, *args):
        return self

    def addUpdateListener(self, listener):
        self._update.append(listener)

    def removeAllUpdateListeners(self):
        self._update = []

    def addListener(self, listener):
        self._listeners.append(listener)

    def removeListener(self, listener):
        if listener in self._listeners:
            self._listeners.remove(listener)

    def removeAllListeners(self):
        self._listeners = []

    def getAnimatedValue(self, *args):
        return self._animated

    def getAnimatedFraction(self):
        return 1.0

    def isRunning(self):
        return self._running

    def isStarted(self):
        return self._running

    def _apply_target(self):
        if self._target is None or not self._prop:
            return
        prop = str(self._prop)
        setter = getattr(self._target, "set" + prop[:1].upper() + prop[1:], None)
        if callable(setter):
            try:
                setter(self._animated)
            except Exception:
                pass

    def start(self):
        self._running = True
        for listener in list(self._listeners):
            _call_listener(listener, "onAnimationStart", self)
        self._animated = self._values[-1] if self._values else 0
        self._apply_target()
        for listener in list(self._update):
            _call_listener(listener, "onAnimationUpdate", self)
        self._running = False
        for listener in list(self._listeners):
            _call_listener(listener, "onAnimationEnd", self)

    def cancel(self):
        if self._running:
            self._running = False
            for listener in list(self._listeners):
                _call_listener(listener, "onAnimationCancel", self)

    def end(self):
        self._running = False

    def pause(self):
        return None

    def resume(self):
        return None


class AnimatorListenerAdapter(_AnimatorListener):
    _java_name = "android.animation.AnimatorListenerAdapter"


class ValueAnimator(Animator):
    _java_name = "android.animation.ValueAnimator"
    AnimatorUpdateListener = _AnimatorUpdateListener
    INFINITE = -1
    RESTART = 1
    REVERSE = 2

    @staticmethod
    def ofFloat(*values):
        return ValueAnimator(values)

    @staticmethod
    def ofInt(*values):
        return ValueAnimator(values)

    @staticmethod
    def ofArgb(*values):
        return ValueAnimator(values)

    def setFloatValues(self, *values):
        self._values = list(values)

    def setIntValues(self, *values):
        self._values = list(values)


class ObjectAnimator(ValueAnimator):
    _java_name = "android.animation.ObjectAnimator"

    @staticmethod
    def ofFloat(target, prop, *values):
        return ObjectAnimator(values, target, getattr(prop, "_name", prop))

    @staticmethod
    def ofInt(target, prop, *values):
        return ObjectAnimator(values, target, getattr(prop, "_name", prop))

    @staticmethod
    def ofArgb(target, prop, *values):
        return ObjectAnimator(values, target, getattr(prop, "_name", prop))


class AnimatorSet(Animator):
    _java_name = "android.animation.AnimatorSet"

    def __init__(self, *args):
        Animator.__init__(self)
        self._children = []

    def playTogether(self, *animators):
        if len(animators) == 1 and isinstance(animators[0], (list, tuple)):
            animators = animators[0]
        self._children.extend(animators)

    def playSequentially(self, *animators):
        self.playTogether(*animators)

    def start(self):
        self._running = True
        for listener in list(self._listeners):
            _call_listener(listener, "onAnimationStart", self)
        for child in list(self._children):
            try:
                child.start()
            except Exception:
                pass
        self._running = False
        for listener in list(self._listeners):
            _call_listener(listener, "onAnimationEnd", self)


# Widgets

class HorizontalScrollView(android_views.ScrollView):
    _java_name = "android.widget.HorizontalScrollView"


class NestedScrollView(android_views.ScrollView):
    _java_name = "androidx.core.widget.NestedScrollView"


class EditTextBoldCursor(android_views.EditText):
    _java_name = "org.telegram.ui.Components.EditTextBoldCursor"


class Button(android_views.Button):
    _java_name = "android.widget.Button"


class PluginSettingsActivity(JavaObject):
    _java_name = "com.exteragram.messenger.plugins.ui.PluginSettingsActivity"

    def __init__(self, plugin=None, *args):
        self.plugin = plugin

    def getParentActivity(self):
        import _compat
        return _compat._LaunchActivity.instance

    def getContext(self):
        return self.getParentActivity()

    def getResources(self):
        return self.getContext().getResources()

    def getCurrentAccount(self):
        return tgnet_bridge.current_account()

    def _exd_present(self):
        plugin_id = getattr(self.plugin, "id", None) or getattr(self.plugin, "getId", lambda: None)()
        if isinstance(plugin_id, str) and plugin_id:
            _extera = sys.modules["_extera"]
            _extera.open_plugin_settings(plugin_id)

    def onFragmentCreate(self):
        return True

    def onFragmentDestroy(self):
        return None


class _GridSpec(JavaObject):
    _java_name = "android.widget.GridLayout$Spec"

    def __init__(self, start=0, size=1, alignment=None, weight=0.0):
        self.start = int(start) if start is not None and start >= 0 else -1
        self.size = int(size or 1)
        self.alignment = alignment
        self.weight = float(weight or 0)


class _GridParams(android_views.LayoutParams):
    _java_name = "android.widget.GridLayout$LayoutParams"

    def __init__(self, row=None, column=None, *args):
        if isinstance(row, _GridSpec) or row is None:
            android_views.LayoutParams.__init__(self, -2, -2)
            self.rowSpec = row or _GridSpec(-1)
            self.columnSpec = column or _GridSpec(-1)
        else:
            android_views.LayoutParams.__init__(self, row, column, *args)
            self.rowSpec = _GridSpec(-1)
            self.columnSpec = _GridSpec(-1)


class GridLayout(android_views.LinearLayout):
    _java_name = "android.widget.GridLayout"
    UNDEFINED = -2147483648
    HORIZONTAL = 0
    VERTICAL = 1
    LayoutParams = _GridParams
    Spec = _GridSpec
    FILL = "fill"
    CENTER = "center"
    START = "start"
    END = "end"

    def __init__(self, context=None, *args):
        android_views.LinearLayout.__init__(self, context)
        self._columns = 0
        self._rows = 0

    @staticmethod
    def spec(start=-1, size=1, *rest):
        alignment = None
        weight = 0.0
        if not isinstance(size, int):
            alignment, size = size, 1
        for value in rest:
            if isinstance(value, float):
                weight = value
            else:
                alignment = value
        return _GridSpec(start, size, alignment, weight)

    def setColumnCount(self, count):
        self._columns = int(count)

    def getColumnCount(self):
        return self._columns

    def setRowCount(self, count):
        self._rows = int(count)

    def getRowCount(self):
        return self._rows

    def setUseDefaultMargins(self, value):
        return None

    def setAlignmentMode(self, value):
        return None

    def _exd_rows(self):
        cells = {}
        auto = 0
        columns = self._columns
        for entry in self._children:
            params = entry.get("params")
            row = getattr(getattr(params, "rowSpec", None), "start", -1)
            column = getattr(getattr(params, "columnSpec", None), "start", -1)
            if row is None or row < 0 or column is None or column < 0:
                width = columns or max(1, len(self._children))
                row, column = divmod(auto, width)
                auto += 1
            cells.setdefault(row, {})[column] = entry
        return [cells[r] for r in sorted(cells)]


class BackupImageView(android_views.ImageView):
    _java_name = "org.telegram.ui.Components.BackupImageView"


class ProgressBar(android_views.ProgressBar):
    _java_name = "android.widget.ProgressBar"


class LineProgressView(android_views.ProgressBar):
    _java_name = "org.telegram.ui.Components.LineProgressView"

    def setProgress(self, value, *args):
        android_views.ProgressBar.setProgress(self, int(float(value) * 100) if isinstance(value, float) else value)


# Plugins

class PluginsConstants(JavaObject):
    _java_name = "com.exteragram.messenger.plugins.PluginsConstants"
    PYTHON = "python"
    Xposed = "xposed"
    PLUGINS_EXT = ".plugin"


class AppEvent(JavaObject):
    _java_name = "com.exteragram.messenger.plugins.AppEvent"
    START = "START"
    STOP = "STOP"
    PAUSE = "PAUSE"
    RESUME = "RESUME"


class UItem(JavaObject):
    _java_name = "org.telegram.ui.Components.UItem"

    def __init__(self, kind="custom", *args):
        self.viewType = kind
        self.args = args
        self.text = next((a for a in args if isinstance(a, str)), None)
        self.view = next((a for a in args if isinstance(a, android_views.View)), None)
        self.checked = False
        self.enabled = True
        self.id = int(args[0]) if args and isinstance(args[0], int) and not isinstance(args[0], bool) else 0

    def setChecked(self, value):
        self.checked = bool(value)
        return self

    def setEnabled(self, value):
        self.enabled = bool(value)
        return self

    def pad(self, *args):
        self.padded = True
        return self

    def __getattr__(self, item):
        import exd_index
        name = UItem._java_name
        if item.startswith("set") and len(item) > 3 and exd_index.methods(name, item):
            key = item[3].lower() + item[4:]

            def setter(*args):
                self.__dict__[key] = args[0] if len(args) == 1 else args
                return self
            return setter
        found = exd_index.field(name, item)
        if found is not None:
            return {"boolean": False, "int": 0, "long": 0, "float": 0.0}.get(found[1][0])
        return JavaObject.__getattr__(self, item)


class _UItemFactory(JavaObject):
    _java_name = "org.telegram.ui.Components.UItem$UItemFactory"
    _registry = {}

    def __init__(self, *args):
        self._args = args

    @staticmethod
    def setup(factory):
        key = getattr(factory, "_java_name", None) or type(factory).__name__
        _UItemFactory._registry[key] = factory
        try:
            _UItemFactory._registry[type(factory)] = factory
        except TypeError:
            pass
        return factory

    @staticmethod
    def get(key):
        return _UItemFactory._registry.get(getattr(key, "_class", key)) or _UItemFactory._registry.get(
            getattr(key, "_name", None))


def _uitem_factory(kind):
    return staticmethod(lambda *args: UItem(kind, *args))


for _kind in ("Custom", "FullyCustom", "Shadow", "Button", "ButtonCheck", "Check", "Header",
              "SlideView", "ExteraExpandableSwitch", "RoundCheckbox", "Space", "Radio",
              "RadioButton", "Flicker", "Plugin", "TopView", "LargeShadow", "Switch",
              "IntSlideView", "Filter", "Order", "Settings", "SettingsCell"):
    setattr(UItem, "as" + _kind, _uitem_factory(_kind.lower()))
UItem.UItemFactory = _UItemFactory
UItem.ofFactory = staticmethod(lambda factory, *args: UItem("factory", _UItemFactory.get(factory) or factory, *args))


def _run_action(action):
    run = getattr(action, "run", action)
    if callable(run):
        run()


class ItemOptions(JavaObject):
    _java_name = "org.telegram.ui.Components.ItemOptions"

    def __init__(self, *args):
        self._items = []

    @staticmethod
    def makeOptions(*args):
        return ItemOptions(*args)

    def add(self, *args):
        text = next((a for a in args if isinstance(a, str)), "")
        action = next((a for a in reversed(args) if not isinstance(a, (str, int, float)) and (callable(a) or hasattr(a, "run"))), None)
        self._items.append((text, action))
        return self

    def addIf(self, condition, *args):
        if condition:
            self.add(*args)
        return self

    def show(self):
        items = [(t, a) for t, a in self._items if t]
        if items:
            from ui.alert import AlertDialogBuilder
            builder = AlertDialogBuilder(None)
            builder.set_items([t for t, _ in items], lambda dialog, index: _run_action(items[index][1]))
            builder.show()
        return self

    def __getattr__(self, item):
        import _compat
        return _compat.bean(self, "org.telegram.ui.Components.ItemOptions", item)


class PhotoViewer(JavaObject):
    _java_name = "org.telegram.ui.PhotoViewer"
    _instance = None

    def __init__(self):
        import exd_player
        self.parentActivity = self.parentFragment = None
        self.menuItem = exd_player.ActionBarMenuItem()
        self.actionBar = ActionBar()
        self._clearMedia()

    def _clearMedia(self):
        self.currentIndex = -1
        self.currentMessageObject = None
        self.currentDialogId = 0
        self.avatarsDialogId = 0
        self.imagesArr = exd_java.ArrayList()
        self.imagesArrMessages = exd_java.ArrayList()
        self.avatarsArr = exd_java.ArrayList()
        self.totalImagesCount = 0
        self._offset = self._loaded = 0
        self._playing = False
        self.isCurrentVideo = False
        self._fullscreen = False
        self._visible = False
        self._token = ""

    def setParentActivity(self, activity, *args):
        self.parentActivity = activity
        self.parentFragment = next((v for v in args if isinstance(v, tgnet_bridge.ChatActivity)), None)

    def getParentActivity(self):
        return self.parentActivity

    def getCurrentMessageObject(self):
        return self.currentMessageObject

    def getCurrentIndex(self):
        return self.currentIndex

    def getCurrentDialogId(self):
        return self.currentDialogId

    def getCurrentAccount(self):
        return tgnet_bridge.current_account()

    def _nativeIndex(self, index, message, data):
        index = max(0, int(index))
        offset = int(data.get("offset") or 0)
        loaded = max(index + 1, int(data.get("loaded") or 0))
        for items in (self.imagesArr, self.imagesArrMessages, self.avatarsArr):
            if self.currentDialogId != int(data.get("dialog_id") or 0):
                items.clear()
            shift = offset - self._offset
            if shift > 0:
                del items[:shift]
            elif shift < 0:
                items[:0] = [None] * min(-shift, loaded)
            del items[loaded:]
            if len(items) < loaded:
                items.extend([None] * (loaded - len(items)))
        self._offset, self._loaded = offset, loaded
        self.currentIndex = index
        self.totalImagesCount = max(index + 1, int(data.get("count") or 0))
        self.currentMessageObject = message
        self.currentDialogId = int(data.get("dialog_id") or 0)
        self.avatarsDialogId = self.currentDialogId if data.get("avatar") else 0
        self.isCurrentVideo = bool(data.get("video"))
        self._fullscreen = bool(data.get("fullscreen"))
        self._playing = bool(data.get("playing"))
        self._visible = True
        self._token = str(data.get("token") or "")
        self.avatarsArr[index] = None
        self.imagesArr[index] = self.imagesArrMessages[index] = message
        if self.avatarsDialogId and data.get("photo_id"):
            self.avatarsArr[index] = exd_java._tl("TL_photo", id=int(data["photo_id"]))

    def _command(self, action, value=0):
        import _extera
        if not self._visible or not self._token:
            return False
        _extera.media_view_action(self._token, action, int(value))
        return True

    def closePhoto(self, animated=True, fromEditMode=False):
        return self._command("close")

    def setImageIndex(self, index, *args):
        if int(index) < 0 or int(index) >= self._loaded:
            return False
        return self._command("index", index)

    def isPlaying(self):
        return bool(self.isCurrentVideo and self._visible and self.__dict__.get("_playing"))

    @staticmethod
    def isShowingImage(item):
        viewer = PhotoViewer._instance
        if viewer is None or not viewer._visible or item is None:
            return False
        current = viewer.currentMessageObject
        if isinstance(item, exd_java.MessageObject) and current is not None:
            return current.getId() == item.getId() and current.getDialogId() == item.getDialogId()
        if isinstance(item, str) and current is not None:
            return bool(item) and item == current.getFileName()
        return False

    @staticmethod
    def getInstance():
        if PhotoViewer._instance is None:
            PhotoViewer._instance = PhotoViewer()
        return PhotoViewer._instance

    @staticmethod
    def _shown():
        import _extera
        try:
            return bool(_extera.media_view_shown())
        except Exception:
            return False

    @staticmethod
    def hasInstance():
        return PhotoViewer._instance is not None

    def isVisible(self):
        return self._shown()

    def isOpenedFullScreenVideo(self):
        return self._visible and self.isCurrentVideo and self._fullscreen


class ActionBar(JavaObject):
    _java_name = "org.telegram.ui.ActionBar.ActionBar"

    def __init__(self, *args):
        self.title = ""
        self.subtitle = ""
        self.titleAnimated = False
        self.titleDuration = 0

    def setTitle(self, title):
        self.title = str(title or "")

    def setSubtitle(self, subtitle):
        self.subtitle = str(subtitle or "")

    def setTitleAnimated(self, title, animated, duration, interpolator=None):
        self.titleAnimated = bool(animated)
        self.titleDuration = int(duration)
        self.setTitle(title)

    def getTitle(self):
        return self.title

    def getSubtitle(self):
        return self.subtitle

    @staticmethod
    def getCurrentActionBarHeight(*args):
        return android_views.dp(56)


class CodeHighlighting(JavaObject):
    _java_name = "org.telegram.messenger.CodeHighlighting"

    @staticmethod
    def highlight(text, *args):
        return text


# Stubs

_STUB_NAMES = (
    "com.exteragram.messenger.plugins.ui.components.PluginCell",
    "com.exteragram.messenger.plugins.ui.components.templates.UniversalFragment",
    "com.exteragram.messenger.plugins.models.HeaderSetting",
    "org.telegram.ui.Cells.ChatMessageCell",
    "org.telegram.ui.Components.Premium.StarParticlesView",
    "org.telegram.ui.ActionBar.BaseFragment",
    "org.telegram.ui.ActionBar.ActionBarPopupWindow",
    "org.telegram.ui.Components.UniversalAdapter",
    "org.telegram.ui.Components.AvatarDrawable",
    "org.telegram.ui.Components.ShareAlert",
    "org.telegram.ui.Components.StickerImageView",
    "org.telegram.ui.Stories.recorder.ButtonWithCounterView",
    "org.telegram.ui.Gifts.GiftSheet",
    "org.telegram.ui.SettingsActivity",
    "org.telegram.ui.Components.AlertsCreator",
    "android.app.Dialog",
    "android.app.ActivityManager",
    "android.graphics.drawable.RippleDrawable",
    "com.exteragram.messenger.pillstack.core.PillRegistry",
    "com.exteragram.messenger.pillstack.core.PillStackConfig",
)


def _stub(name):
    short = name.rsplit(".", 1)[-1]
    cls = type(short, (JavaObject,), {"_java_name": name, "_exd_stub": True,
                                      "__init__": lambda self, *args, **kwargs: None})
    holder = {}

    def get_instance(*args):
        if "value" not in holder:
            holder["value"] = cls()
        return holder["value"]

    cls.getInstance = staticmethod(get_instance)
    return cls


_stubs = {name: _stub(name) for name in _STUB_NAMES}
class BadgeDTO(JavaObject):
    _java_name = "com.exteragram.messenger.api.dto.BadgeDTO"

    def __init__(self, documentId=0, text=None, *args):
        self.documentId = int(getattr(documentId, "longValue", lambda: documentId)() or 0)
        self.text = None if text is None else str(text)

    def getDocumentId(self):
        return self.documentId

    def getText(self):
        return self.text


class BadgeInfo(JavaObject):
    _java_name = "com.exteragram.messenger.badges.source.BadgeInfo"

    def __init__(self, badge=None, status=None, isLocal=False, *args):
        self.badge = badge
        self.status = status
        self.isLocal = bool(isLocal)

    def getBadge(self):
        return self.badge

    def getStatus(self):
        return self.status


class BadgesController(JavaObject):
    _java_name = "com.exteragram.messenger.badges.BadgesController"
    INSTANCE = None

    @staticmethod
    def getInstance():
        return BadgesController.INSTANCE

    def getBadge(self, peer=None, *args):
        import _extera
        ident = getattr(peer, "id", peer)
        try:
            ident = int(ident or 0)
        except (TypeError, ValueError):
            return None
        if not ident:
            return None
        is_user = type(peer).__name__.lower().find("chat") < 0 and type(peer).__name__.lower().find("channel") < 0
        native = getattr(_extera, "badge_info", None)
        try:
            raw = native(ident if is_user else -ident) if native else ""
        except Exception:
            raw = ""
        if not raw:
            return None
        document, _, text = str(raw).partition("|")
        return BadgeDTO(int(document or 0), text or None)

    def isBadgeOwner(self, peer=None, *args):
        return self.getBadge(peer) is not None


class ApiBadgeSource(JavaObject):
    _java_name = "com.exteragram.messenger.badges.source.ApiBadgeSource"
    INSTANCE = None

    def getBadge(self, peer=None, *args):
        return BadgesController.INSTANCE.getBadge(peer)


class MessageSendPreview(JavaObject):
    _java_name = "org.telegram.ui.MessageSendPreview"

    def __init__(self, *args):
        self.options = None

    def setItemOptions(self, options=None, *args):
        self.options = options

    def dismiss(self, *args):
        import exd_ui
        menu = exd_ui.find("Ui::PopupMenu")
        if menu is not None:
            menu.hide()


class PluginsActivity(JavaObject):
    _java_name = "com.exteragram.messenger.plugins.ui.PluginsActivity"

    def __init__(self, *args):
        self.arguments = args[0] if args else None

    def onFragmentCreate(self, *args):
        return True

    def _exd_present(self):
        import _extera
        _extera.open_url("tg://settings/extera/plugins")

    def createView(self, context=None, *args):
        return None


class MainTabsActivity(tgnet_bridge.DialogsActivity):
    _java_name = "org.telegram.ui.MainTabsActivity"

    def __new__(cls, *args, **kwargs):
        return object.__new__(cls)

    def __init__(self, *args):
        tgnet_bridge.DialogsActivity.__init__(self, 0)

    def getDialogsActivity(self):
        return self.__dict__.get("dialogsActivity") or tgnet_bridge.navigation.root()


class ChatUtils(JavaObject):
    _java_name = "com.exteragram.messenger.utils.ChatUtils"
    _instances = {}

    def __init__(self, account=0):
        self.account = int(account or 0)

    @classmethod
    def getInstance(cls, account=0):
        key = (cls, int(account or 0))
        if key not in ChatUtils._instances:
            ChatUtils._instances[key] = cls(account)
        return ChatUtils._instances[key]

    def getPathToMessage(self, message=None, *args):
        import exd_android
        owner = getattr(message, "messageOwner", message)
        return exd_android.FileLoader.getInstance(self.account).getPathToMessage(owner)

    def getMessageText(self, message=None, *args):
        owner = getattr(message, "messageOwner", message)
        text = getattr(message, "messageText", None)
        if text is None:
            text = owner.get("message") if isinstance(owner, dict) else getattr(owner, "message", "")
        return "" if text is None else str(text)

    def getDialogId(self, message=None, *args):
        getter = getattr(message, "getDialogId", None)
        return int(getter()) if callable(getter) else 0


class ChatsChatUtils(ChatUtils):
    _java_name = "com.exteragram.messenger.utils.chats.ChatUtils"


class _Gson:
    def toJson(self, value, *args):
        return json.dumps(value, ensure_ascii=False, default=lambda o: getattr(o, "__dict__", str(o)))

    def fromJson(self, text, *args):
        return json.loads(str(text or "null"))


class AppUtils(JavaObject):
    _java_name = "com.exteragram.messenger.utils.AppUtils"
    _gson = _Gson()

    @staticmethod
    def getGson():
        return AppUtils._gson

    @staticmethod
    def logInternal(*args):
        try:
            import extera_host
            extera_host.log(" ".join(str(part) for part in args))
        except Exception:
            pass

    @staticmethod
    def isAppInBackground(*args):
        return False


BadgesController.INSTANCE = BadgesController()
ApiBadgeSource.INSTANCE = ApiBadgeSource()
exd_java._register(ChatUtils, ChatsChatUtils, AppUtils, BadgeDTO, BadgeInfo, BadgesController, ApiBadgeSource,
                  MessageSendPreview, PluginsActivity,
                  MainTabsActivity)


# Install

for _patch in (_patch_theme, _patch_utilities, _patch_intent, _patch_preferences):
    try:
        _patch()
    except Exception as _error:
        print("exd_java_more2:", _patch.__name__, _error, file=sys.stderr)

exd_java.Thread.MIN_PRIORITY = 1
exd_java.Thread.NORM_PRIORITY = 5
exd_java.Thread.MAX_PRIORITY = 10

exd_java._register(
    TruncateAt, SharedPreferences, _Editor, _DisplayMetrics, MediaDataController,
    MessagesStorage, AccountInstance, NotificationsController, MediaController,
    _CropState, _PhotoEntry, ImageLocation, _Bulletin, BulletinFactory,
    HapticFeedbackConstants, Modifier, ReflectArray, SimpleDateFormat, URL,
    _HttpConnection, _TileMode, Shader, LinearGradient, RadialGradient, Rect,
    Matrix, Activity, Window, _WindowLayoutParams, WindowManager, KeyEvent,
    ViewOutlineProvider, AudioManager, NotificationManager, NotificationChannel,
    _NotificationBuilder, Notification, PendingIntent, FileProvider, ContextCompat,
    LinkMovementMethod, MediaScannerConnection, Settings, _SettingsSecure,
    _SettingsGlobal, _SettingsSystem, MediaStore, Animator, _AnimatorListener,
    _AnimatorUpdateListener, AnimatorListenerAdapter, ValueAnimator, ObjectAnimator,
    AnimatorSet, HorizontalScrollView, NestedScrollView, EditTextBoldCursor, Button,
    GridLayout, BackupImageView, ProgressBar, LineProgressView, PluginsConstants, PluginSettingsActivity,
    AppEvent, UItem, _UItemFactory, ItemOptions, PhotoViewer, ActionBar,
    CodeHighlighting, *_stubs.values())
