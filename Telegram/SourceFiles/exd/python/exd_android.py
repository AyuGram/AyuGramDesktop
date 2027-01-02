import io
import os
import random
import string
import threading
import time
import zlib

import _extera
from exd_java import JavaObject, _LenientJavaMeta


# Helpers

def _host():
    import extera_host
    return extera_host


def _log(text):
    try:
        _host().log(str(text))
    except Exception:
        pass


def _plugin_dir(*parts):
    import _compat
    return os.path.join(os.fspath(_compat._plugin_files_dir()), *parts)


def _path_of(value):
    if value is None:
        return ""
    getter = getattr(value, "getAbsolutePath", None) or getattr(value, "getPath", None)
    if callable(getter):
        return str(getter())
    return os.fspath(value) if isinstance(value, os.PathLike) else str(value)


def _to_bytes(data):
    if data is None:
        return b""
    if isinstance(data, (bytes, bytearray, memoryview)):
        return bytes(data)
    if isinstance(data, str):
        return data.encode("utf-8")
    return bytes(int(x) & 0xFF for x in data)


# Context

class ClipData(JavaObject):
    _java_name = "android.content.ClipData"

    def __init__(self, label="", text=""):
        self.label = str(label or "")
        self.text = "" if text is None else str(text)

    @staticmethod
    def newPlainText(label, text):
        return ClipData(label, text)

    @staticmethod
    def newUri(resolver=None, label="", uri=None):
        return ClipData(label, str(uri or ""))

    @staticmethod
    def newRawUri(label="", uri=None):
        return ClipData(label, str(uri or ""))

    @staticmethod
    def newHtmlText(label, text, html=None):
        return ClipData(label, text)

    def getItemCount(self):
        return 1

    def getItemAt(self, index=0):
        return _ClipItem(self.text)

    def getDescription(self):
        return self


class _ClipItem(JavaObject):
    _java_name = "android.content.ClipData$Item"

    def __init__(self, text):
        self._text = text

    def getText(self):
        return self._text

    def coerceToText(self, *args):
        return self._text


class ClipboardManager(JavaObject):
    _java_name = "android.content.ClipboardManager"
    _last = [None]

    def setPrimaryClip(self, clip):
        text = getattr(clip, "text", None)
        if text is None:
            text = str(clip)
        ClipboardManager._last[0] = ClipData("", text)
        _extera.copy(str(text))

    def setText(self, text):
        self.setPrimaryClip(ClipData("", text))

    def getPrimaryClip(self):
        return ClipboardManager._last[0]

    def hasPrimaryClip(self):
        return ClipboardManager._last[0] is not None

    def getText(self):
        clip = ClipboardManager._last[0]
        return clip.text if clip else None

    def addPrimaryClipChangedListener(self, *args):
        return None

    def removePrimaryClipChangedListener(self, *args):
        return None


class _Vibrator(JavaObject):
    _java_name = "android.os.Vibrator"

    def vibrate(self, *args):
        return None

    def hasVibrator(self):
        return False

    def cancel(self):
        return None


class _ServiceStub:
    def __getattr__(self, item):
        raise AttributeError(item)


_CONTEXT_CONSTANTS = {
    "CLIPBOARD_SERVICE": "clipboard",
    "WINDOW_SERVICE": "window",
    "ACTIVITY_SERVICE": "activity",
    "INPUT_METHOD_SERVICE": "input_method",
    "WIFI_SERVICE": "wifi",
    "TELEPHONY_SERVICE": "phone",
    "VIBRATOR_SERVICE": "vibrator",
    "NOTIFICATION_SERVICE": "notification",
    "AUDIO_SERVICE": "audio",
    "CONNECTIVITY_SERVICE": "connectivity",
    "POWER_SERVICE": "power",
    "LAYOUT_INFLATER_SERVICE": "layout_inflater",
    "DOWNLOAD_SERVICE": "download",
    "MODE_PRIVATE": 0,
    "MODE_APPEND": 32768,
}


def get_system_service(name):
    name = str(name)
    if name == "clipboard":
        return ClipboardManager()
    if name == "vibrator":
        return _Vibrator()
    import _compat
    return None


def _context_class():
    import _compat

    Context = _compat._Context

    for key, value in _CONTEXT_CONSTANTS.items():
        setattr(Context, key, value)
    _compat._Context.getSystemService = lambda self, name, *args: get_system_service(name)
    _compat._Context.getApplicationContext = lambda self, *args: _compat._ApplicationLoader.applicationContext
    return Context


# Resources

class _ResId(str):
    def __int__(self):
        return zlib.crc32(self.encode()) & 0x7FFFFFFF

    def __index__(self):
        return int(self)


class _ResGroup:
    def __init__(self, kind):
        self._kind = kind

    def __getattr__(self, item):
        if item.startswith("__"):
            raise AttributeError(item)
        return _ResId(item)


class R(JavaObject):
    _java_name = "org.telegram.messenger.R"
    drawable = _ResGroup("drawable")
    raw = _ResGroup("raw")
    string = _ResGroup("string")
    id = _ResGroup("id")
    style = _ResGroup("style")
    attr = _ResGroup("attr")
    color = _ResGroup("color")
    dimen = _ResGroup("dimen")
    layout = _ResGroup("layout")
    plurals = _ResGroup("plurals")
    array = _ResGroup("array")
    bool = _ResGroup("bool")
    integer = _ResGroup("integer")
    anim = _ResGroup("anim")
    font = _ResGroup("font")


# Notifications

_NOTIFICATION_NAMES = (
    "didReceiveNewMessages", "messagesDidLoad", "fileLoaded", "fileLoadFailed", "fileLoadProgressChanged",
    "updateInterfaces", "emojiLoaded", "messagesDeleted", "dialogsNeedReload", "mainUserInfoChanged",
    "didUpdateConnectionState", "messagesRead", "messageReceivedByServer", "messageSendError",
    "chatInfoDidLoad", "userInfoDidLoad", "closeChats", "notificationsSettingsUpdated", "reloadInterface",
    "didReplacedPhotoInMemCache", "stickersDidLoad", "recentDocumentsDidLoad", "updateMessageMedia",
    "messagePlayingDidStart", "messagePlayingDidReset", "messagePlayingPlayStateChanged",
    "messagePlayingProgressDidChanged", "chatDidCreated", "contactsDidLoad", "privacyRulesUpdated",
    "appDidLogout", "botKeyboardDidLoad", "replaceMessagesObjects", "historyCleared", "dialogDeleted",
    "updateTranscriptionLock", "themeListUpdated", "didSetNewTheme", "needSetDayNightTheme",
    "currentUserPremiumStatusChanged", "pluginsLoaded", "pluginSettingsChanged",
)


class _NotificationMeta(_LenientJavaMeta):
    def __getattr__(cls, item):
        if item.startswith("__"):
            raise AttributeError(item)
        return 1000 + (zlib.crc32(item.encode()) & 0xFFFF)


class NotificationCenterDelegate(JavaObject):
    _java_name = "org.telegram.messenger.NotificationCenter$NotificationCenterDelegate"

    def didReceivedNotification(self, notification_id, account, *args):
        pass


def _owner_of(delegate):
    try:
        return vars(delegate).get("_extera_plugin_id")
    except TypeError:
        return None


class NotificationCenter(JavaObject, metaclass=_NotificationMeta):
    _java_name = "org.telegram.messenger.NotificationCenter"
    NotificationCenterDelegate = NotificationCenterDelegate
    _centers = {}

    @staticmethod
    def getInstance(account=0):
        try:
            account = int(account or 0)
        except Exception:
            account = 0
        center = NotificationCenter._centers.get(account)
        if center is None:
            center = NotificationCenter._centers[account] = _Center(account)
        return center

    @staticmethod
    def getGlobalInstance():
        return NotificationCenter.getInstance(-1)

    def addObserver(self, delegate, notification_id):
        _host().add_observer(delegate, int(notification_id), self.account)

    def removeObserver(self, delegate, notification_id):
        _host().remove_observer(delegate, int(notification_id), self.account)

    def hasObservers(self, notification_id):
        return bool(_host().observers_for(self.account, notification_id))

    def postNotificationName(self, notification_id, *args):
        self.postNotificationNameInternal(notification_id, False, *args)

    def postNotificationNameInternal(self, notification_id, allowDuringAnimation, *args):
        event = int(notification_id)
        if not allowDuringAnimation and any(event not in allowed for _, allowed in self._animations.values()):
            self._delayed.append((_host().owner_now(), event, args))
            return
        post(event, self.account, *args)

    def postNotificationNameOnUIThread(self, notification_id, *args):
        notification_id = int(notification_id)
        _extera.run_on_main(lambda: self.postNotificationName(notification_id, *args), 0)

    def isAnimationInProgress(self, *args):
        return bool(self._animations)

    def setAnimationInProgress(self, oldIndex=0, allowedNotifications=None, *args):
        owner = _host().owner_now()
        old = self._animations.get(int(oldIndex or 0))
        if old and old[0] == owner:
            del self._animations[int(oldIndex)]
        self._next_token += 1
        self._animations[self._next_token] = (owner, frozenset(map(int, allowedNotifications or ())))
        return self._next_token

    def onAnimationFinish(self, token):
        token = int(token)
        entry = self._animations.get(token)
        if entry and entry[0] == _host().owner_now():
            del self._animations[token]
            self._flush()

    def doOnIdle(self, runnable):
        if self.isAnimationInProgress():
            self._idle.append((_host().owner_now(), runnable))
        else:
            _later(runnable if callable(runnable) else runnable.run)

    def removeDelayed(self, runnable):
        self._idle[:] = [(o, task) for o, task in self._idle if task is not runnable]

    def _clear_owner(self, owner):
        self._animations = {k: v for k, v in self._animations.items() if v[0] != owner}
        self._idle[:] = [(o, task) for o, task in self._idle if o != owner]
        self._delayed[:] = [entry for entry in self._delayed if entry[0] != owner]
        self._flush()

    def _flush(self):
        if self._animations:
            return
        delayed, self._delayed = self._delayed, []
        idle, self._idle = self._idle, []
        for owner, event, args in delayed:
            with _host()._plugin_context(owner):
                self.postNotificationName(event, *args)
        for owner, task in idle:
            with _host()._plugin_context(owner):
                self.doOnIdle(task)


class _Center(NotificationCenter):
    _java_name = "org.telegram.messenger.NotificationCenter"

    def __init__(self, account):
        self.account = account
        self._next_token = 0
        self._animations = {}
        self._delayed = []
        self._idle = []


for _index, _name in enumerate(_NOTIFICATION_NAMES, start=1):
    setattr(NotificationCenter, _name, _index)


NATIVE_EVENTS = {
    NotificationCenter.messagesDeleted: "messages_deleted",
    NotificationCenter.didSetNewTheme: "theme_changed",
    NotificationCenter.messagePlayingDidStart: "player_progress",
    NotificationCenter.messagePlayingDidReset: "player_progress",
    NotificationCenter.messagePlayingProgressDidChanged: "player_progress",
    NotificationCenter.messagePlayingPlayStateChanged: "player_progress",
}
MESSAGE_EVENTS = frozenset((NotificationCenter.didReceiveNewMessages, NotificationCenter.messagesDeleted,
                            NotificationCenter.messagesDidLoad, NotificationCenter.messagePlayingDidStart,
                            NotificationCenter.mediaDidLoad, NotificationCenter.mediaCountDidLoad,
                            NotificationCenter.mediaCountsDidLoad, NotificationCenter.musicDidLoad,
                            NotificationCenter.messagePlayingProgressDidChanged))


def post(notification_id, account, *args):
    import inspect
    import client_utils
    host = _host()
    if account >= 0 and notification_id in (
            NotificationCenter.mediaDidLoad, NotificationCenter.musicDidLoad,
            NotificationCenter.messagePlayingDidStart, NotificationCenter.messagePlayingDidReset,
            NotificationCenter.messagePlayingPlayStateChanged, NotificationCenter.messagePlayingProgressDidChanged):
        try:
            player = host._media_controller(account)
            host._run_virtual("player_notification", player, "MediaController.didReceivedNotification",
                              [notification_id, account, list(args)], account=account,
                              original=lambda p: player.didReceivedNotification(*p.args),
                              always_original=True, exact=True)
        except Exception as error:
            _log("player notification %d failed: %r" % (notification_id, error))
    if account >= 0 and notification_id not in MESSAGE_EVENTS:
        import exd_hook_sites
        import tgnet_bridge
        exd_hook_sites.local("center_event", account=account, chat=tgnet_bridge.navigation.chat,
                             values=[notification_id, account, list(args)])
    for plugin_id, delegate in host.observers_for(account, notification_id):
        if plugin_id and notification_id in MESSAGE_EVENTS and not host._perm(plugin_id, "messages.read"):
            continue
        try:
            with host._plugin_context(plugin_id), client_utils.hook_scope(account):
                callback = delegate.didReceivedNotification
                values = args
                if isinstance(delegate, client_utils.NotificationCenterDelegate):
                    values = (list(args),)
                else:
                    try:
                        inspect.signature(callback).bind(notification_id, account, *args)
                    except TypeError:
                        values = (list(args),)
                    except ValueError:
                        pass
                callback(notification_id, account, *values)
        except Exception as e:
            _log("notification %d delegate failed: %r" % (notification_id, e))


def post_new_message(account, update, message):
    import exd_java
    dialog_id = int((update or {}).get("dialog_id") or 0)
    NotificationCenter.getInstance(account).postNotificationName(
        NotificationCenter.didReceiveNewMessages, dialog_id, exd_java.ArrayList([message]), False)


# Files

def _later(fn):
    try:
        _extera.run_on_main(fn, 0)
    except Exception:
        fn()


class FileLoadOperation(JavaObject):
    _java_name = "org.telegram.messenger.FileLoadOperation"
    STATE_IDLE = 0
    STATE_DOWNLOADING = 1
    STATE_FAILED = 2
    STATE_FINISHED = 3
    STATE_CANCELLED = 4

    def __init__(self, loader, document, parent, target, priority):
        self.loader = loader
        self.document = document
        self.parentObject = parent if parent is not None else document
        self.target = target
        self.name = loader.getAttachFileName(document)
        self.path = target.getAbsolutePath()
        self.owner = _host().owner_now()
        self.key = (self.owner, self.name)
        self.priority = int(priority)
        self.state = self.STATE_IDLE
        self.downloadedBytes = 0
        self.totalBytesCount = int(getattr(document, "size", 0) or 0)
        self._deadline = 0
        self._last_report = -1

    def getCurrentFile(self):
        return self.target

    def getState(self):
        return self.state

    def getPriority(self):
        return self.priority

    def setPriority(self, priority):
        self.priority = int(priority)
        self.loader._pump(self.owner)

    def getDownloadedLengthFromOffset(self, offset, length):
        return max(0, min(int(length), self.downloadedBytes - int(offset)))

    def getCurrentDownloadProgress(self):
        if self.state == self.STATE_FINISHED:
            return 1.0
        return min(1.0, self.downloadedBytes / max(1, self.totalBytesCount))

    def _notify(self, event, *args):
        NotificationCenter.getInstance(self.loader.account).postNotificationName(event, self.name, *args)

    def _report(self):
        if self.downloadedBytes != self._last_report:
            self._last_report = self.downloadedBytes
            self._notify(NotificationCenter.fileLoadProgressChanged, self.downloadedBytes, self.totalBytesCount)

    def _finish(self, state):
        if self.loader._loading.get(self.key) is not self:
            return
        self.state = state
        self.loader._loading.pop(self.key, None)
        try:
            if state == self.STATE_FINISHED:
                self.downloadedBytes = self.totalBytesCount or os.path.getsize(self.path)
                self._report()
                self._notify(NotificationCenter.fileLoaded, self.target)
            else:
                self._notify(NotificationCenter.fileLoadFailed, int(state == self.STATE_CANCELLED))
        finally:
            self.loader._pump(self.owner)

    def cancel(self, *args):
        if self.state == self.STATE_DOWNLOADING:
            shared = any(op is not self and op.document.id == self.document.id
                         and op.state == self.STATE_DOWNLOADING for op in self.loader._loading.values())
            if not shared:
                _extera.document_state(int(self.document.id), 1)
        self._finish(self.STATE_CANCELLED)

    def start(self):
        if self.state != self.STATE_IDLE or self.loader._loading.get(self.key) is not self:
            return False
        self.state = self.STATE_DOWNLOADING
        try:
            if os.path.isfile(self.path) and os.path.getsize(self.path) == self.totalBytesCount > 0:
                _later(lambda: self._finish(self.STATE_FINISHED))
                return True
            if not _extera.download_document(int(self.document.id), self.path):
                self._finish(self.STATE_FAILED)
                return False
            self._deadline = time.monotonic() + 900
            _extera.run_on_main(self._poll, 250)
            return True
        except Exception as error:
            _log("download start failed: %r" % error)
            self._finish(self.STATE_FAILED)
            return False

    def _poll(self):
        if self.loader._loading.get(self.key) is not self:
            return
        with _host()._plugin_context(self.owner):
            try:
                info = _extera.document_progress(int(self.document.id))
                if not info or time.monotonic() >= self._deadline:
                    self._finish(self.STATE_FAILED)
                    return
                offset, size, active, cancelled = info
                self.totalBytesCount = int(size or self.totalBytesCount)
                self.downloadedBytes = max(self.downloadedBytes, int(offset))
                if not active and os.path.isfile(self.path):
                    actual = os.path.getsize(self.path)
                    if actual > 0 and (not self.totalBytesCount or actual == self.totalBytesCount):
                        self._finish(self.STATE_FINISHED)
                        return
                if cancelled:
                    self._finish(self.STATE_CANCELLED)
                    return
                self._report()
                _extera.run_on_main(self._poll, 250)
            except Exception as error:
                _log("download observation failed: %r" % error)
                self._finish(self.STATE_FAILED)


class FileLoader(JavaObject):
    _java_name = "org.telegram.messenger.FileLoader"
    PRIORITY_LOW = 0
    PRIORITY_NORMAL_UP = 1
    PRIORITY_NORMAL = 2
    PRIORITY_HIGH = 3
    PRIORITY_STREAM = 4
    MEDIA_DIR_IMAGE = 0
    MEDIA_DIR_AUDIO = 1
    MEDIA_DIR_VIDEO = 2
    MEDIA_DIR_DOCUMENT = 3
    MEDIA_DIR_CACHE = 4
    MEDIA_DIR_FILES = 5
    MEDIA_DIR_STORIES = 6
    IMAGE_TYPE_LOTTIE = 1
    IMAGE_TYPE_ANIMATION = 2
    IMAGE_TYPE_SVG = 3
    _instances = {}

    def __init__(self, account=0):
        self.account = account
        self._loading = {}
        self._pumping = set()

    @staticmethod
    def getInstance(account=0):
        try:
            account = int(account or 0)
        except Exception:
            account = 0
        loader = FileLoader._instances.get(account)
        if loader is None:
            loader = FileLoader._instances[account] = FileLoader(account)
        return loader

    @staticmethod
    def getDirectory(kind=4):
        import exd_java
        path = _plugin_dir("cache")
        os.makedirs(path, exist_ok=True)
        return exd_java.File(path)

    @staticmethod
    def getAttachFileName(obj, ext=None, *args):
        ident = getattr(obj, "id", None) or getattr(getattr(obj, "location", None), "local_id", None) or 0
        dc = getattr(obj, "dc_id", 0) or 0
        if isinstance(ext, str):
            return "%s_%s%s" % (dc, ident, ext)
        mime = getattr(obj, "mime_type", None)
        if isinstance(mime, str) or FileLoader.getDocumentFileName(obj):
            name = FileLoader.getDocumentFileName(obj)
            suffix = ""
            if "." in name:
                suffix = "." + name.rsplit(".", 1)[-1]
            if len(suffix) <= 1:
                suffix = FileLoader.getExtensionByMimeType(mime)
            return "%s_%s%s" % (dc, ident, suffix)
        return "%s_%s.jpg" % (dc, ident)

    @staticmethod
    def getExtensionByMimeType(mime):
        known = {
            "video/mp4": ".mp4",
            "video/x-matroska": ".mkv",
            "audio/ogg": ".ogg",
            "image/webp": ".webp",
            "application/x-tgsticker": ".tgs",
            "video/webm": ".webm",
        }
        mime = str(mime or "").lower()
        if mime in known:
            return known[mime]
        import mimetypes
        return mimetypes.guess_extension(mime) or ""

    @staticmethod
    def getDocumentFileName(document):
        if document is None:
            return ""
        name = getattr(document, "file_name", None)
        if isinstance(name, str) and name:
            return name
        for attribute in list(getattr(document, "attributes", None) or []):
            value = getattr(attribute, "file_name", None)
            if isinstance(value, str) and value:
                return value
        return ""

    @staticmethod
    def getClosestPhotoSizeWithSize(sizes, side, by_min_side=False, *args):
        best = None
        best_value = 0
        for size in list(sizes or []):
            width = int(getattr(size, "w", 0) or 0)
            height = int(getattr(size, "h", 0) or 0)
            value = min(width, height) if by_min_side else max(width, height)
            if best is None or (best_value < side and value > best_value) or (value >= side and value < best_value):
                best, best_value = size, value
        return best

    @staticmethod
    def getFileExtension(file):
        name = _path_of(file)
        return name.rsplit(".", 1)[-1] if "." in name else ""

    @staticmethod
    def fixFileName(name):
        return "".join(c for c in str(name or "") if c not in '<>:"/\\|?*')

    def getPathToAttach(self, obj=None, *args):
        import exd_java
        local = getattr(obj, "_exd_path", None)
        if local:
            return exd_java.File(str(local))
        return exd_java.File(FileLoader.getDirectory(), FileLoader.getAttachFileName(obj))

    def getPathToMessage(self, message=None, *args):
        media = getattr(message, "media", None)
        document = getattr(media, "document", None) or getattr(media, "photo", None)
        return self.getPathToAttach(document or message)



    @staticmethod
    def _document_of(obj):
        for _ in range(4):
            if obj is None:
                return None
            if getattr(obj, "document", None) is not None:
                obj = obj.document
                continue
            media = getattr(obj, "media", None)
            if media is not None and getattr(media, "document", None) is not None:
                obj = media.document
                continue
            owner = getattr(obj, "messageOwner", None)
            if owner is not None:
                obj = owner
                continue
            break
        try:
            return obj if int(getattr(obj, "id", 0) or 0) else None
        except Exception:
            return None

    def _pump(self, owner):
        if owner in self._pumping:
            return
        self._pumping.add(owner)
        try:
            while True:
                jobs = [op for op in self._loading.values() if op.owner == owner]
                if sum(op.state == op.STATE_DOWNLOADING for op in jobs) >= 3:
                    return
                waiting = [op for op in jobs if op.state == op.STATE_IDLE]
                if not waiting:
                    return
                op = max(waiting, key=lambda entry: entry.priority)
                with _host()._plugin_context(owner):
                    op.start()
                if op.state == op.STATE_IDLE:
                    return
        finally:
            self._pumping.discard(owner)

    def _clear_owner(self, owner):
        for key, op in list(self._loading.items()):
            if key[0] == owner:
                op.state = op.STATE_CANCELLED
                self._loading.pop(key, None)

    def loadFile(self, obj=None, parent=None, priority=2, *args):
        document = self._document_of(obj)
        if document is None:
            return
        name = self.getAttachFileName(document)
        key = (_host().owner_now(), name)
        if key in self._loading:
            self._loading[key].setPriority(priority)
            return
        target = self.getPathToAttach(document)
        op = FileLoadOperation(self, document, parent, target, priority)
        self._loading[key] = op
        self._pump(op.owner)

    def getFileLoadOperation(self, value):
        if not isinstance(value, str):
            document = self._document_of(value)
            if document is None:
                return None
            value = self.getAttachFileName(document)
        return self._loading.get((_host().owner_now(), value))

    def changePriority(self, priority, value, *args):
        if not isinstance(priority, int):
            priority, value = value, priority
        operation = self.getFileLoadOperation(value)
        if operation is not None:
            operation.setPriority(priority)

    def cancelLoadFile(self, obj=None, *args):
        operation = self.getFileLoadOperation(obj)
        if operation is not None:
            operation.cancel()

    def isLoadingFile(self, name=None, *args):
        return self.getFileLoadOperation(name) is not None

    def getFileProgress(self, name):
        operation = self.getFileLoadOperation(name)
        return operation.getCurrentDownloadProgress() if operation else None

    def getBufferedProgressFromPosition(self, position, file_name, *args):
        progress = self.getFileProgress(file_name)
        if progress is None:
            return 0.0
        return max(0.0, progress - max(0.0, float(position)))


class FileOutputStream(JavaObject):
    _java_name = "java.io.FileOutputStream"

    def __init__(self, target, append=False):
        self._path = _path_of(target)
        folder = os.path.dirname(self._path)
        if folder:
            os.makedirs(folder, exist_ok=True)
        self._file = open(self._path, "ab" if append else "wb")

    def write(self, data, offset=0, length=None):
        if isinstance(data, int) and length is None and offset == 0:
            self._file.write(bytes([data & 0xFF]))
            return
        chunk = _to_bytes(data)
        if length is not None:
            chunk = chunk[int(offset):int(offset) + int(length)]
        self._file.write(chunk)

    def flush(self):
        self._file.flush()

    def close(self):
        self._file.close()

    def getFD(self):
        return self

    def sync(self):
        self._file.flush()

    def __enter__(self):
        return self

    def __exit__(self, *args):
        self.close()


class FileInputStream(JavaObject):
    _java_name = "java.io.FileInputStream"

    def __init__(self, target):
        self._file = open(_path_of(target), "rb")

    def read(self, buffer=None, offset=0, length=None):
        if buffer is None:
            value = self._file.read(1)
            return value[0] if value else -1
        size = len(buffer) - int(offset) if length is None else int(length)
        chunk = self._file.read(size)
        if not chunk:
            return -1
        for index, value in enumerate(chunk):
            buffer[int(offset) + index] = value
        return len(chunk)

    def readAllBytes(self):
        return self._file.read()

    def readBytes(self):
        return self._file.read()

    def available(self):
        position = self._file.tell()
        end = self._file.seek(0, 2)
        self._file.seek(position)
        return end - position

    def skip(self, count):
        self._file.seek(int(count), 1)
        return int(count)

    def close(self):
        self._file.close()

    def __enter__(self):
        return self

    def __exit__(self, *args):
        self.close()


class ByteArrayOutputStream(JavaObject):
    _java_name = "java.io.ByteArrayOutputStream"

    def __init__(self, size=32):
        self._buffer = io.BytesIO()

    def write(self, data, offset=0, length=None):
        if isinstance(data, int) and length is None and offset == 0:
            self._buffer.write(bytes([data & 0xFF]))
            return
        chunk = _to_bytes(data)
        if length is not None:
            chunk = chunk[int(offset):int(offset) + int(length)]
        self._buffer.write(chunk)

    def toByteArray(self):
        return self._buffer.getvalue()

    def size(self):
        return len(self._buffer.getvalue())

    def reset(self):
        self._buffer = io.BytesIO()

    def toString(self, *args):
        return self._buffer.getvalue().decode("utf-8", "replace")

    def flush(self):
        return None

    def close(self):
        return None


class ByteArrayInputStream(FileInputStream):
    _java_name = "java.io.ByteArrayInputStream"

    def __init__(self, data, offset=0, length=None):
        chunk = _to_bytes(data)
        if length is not None:
            chunk = chunk[int(offset):int(offset) + int(length)]
        self._file = io.BytesIO(chunk)


# Bitmaps

def _image_bitmap_class():
    import android_views

    class ImageBitmap(android_views.Bitmap):
        def __init__(self, image):
            android_views.Bitmap.__init__(self, image.width, image.height)
            self.image = image
            self._recycled = False

        def getWidth(self):
            return self.width

        def getHeight(self):
            return self.height

        def getByteCount(self):
            return self.width * self.height * 4

        def compress(self, fmt, quality, stream):
            name = str(fmt or "PNG").upper()
            kind = "JPEG" if "JP" in name else "WEBP" if "WEBP" in name else "PNG"
            buffer = io.BytesIO()
            image = self.image.convert("RGB") if kind == "JPEG" else self.image
            image.save(buffer, kind, quality=int(quality or 90))
            stream.write(buffer.getvalue())
            return True

        def recycle(self):
            self._recycled = True

        def isRecycled(self):
            return self._recycled

        def copy(self, *args):
            return ImageBitmap(self.image.copy())

        def getPixel(self, x, y):
            r, g, b, a = self.image.convert("RGBA").getpixel((int(x), int(y)))
            return (a << 24) | (r << 16) | (g << 8) | b

    return ImageBitmap


_IMAGE_BITMAP = []


def image_bitmap(image):
    if not _IMAGE_BITMAP:
        _IMAGE_BITMAP.append(_image_bitmap_class())
    return _IMAGE_BITMAP[0](image)


class BitmapFactory(JavaObject):
    _java_name = "android.graphics.BitmapFactory"

    class Options:
        def __init__(self):
            self.inJustDecodeBounds = False
            self.inSampleSize = 1
            self.inPreferredConfig = None
            self.inMutable = False
            self.outWidth = -1
            self.outHeight = -1
            self.outMimeType = None

    @staticmethod
    def _decode(source, options=None):
        try:
            from PIL import Image
            image = Image.open(source)
            image.load()
        except Exception:
            return None
        if options is not None:
            options.outWidth, options.outHeight = image.size
            options.outMimeType = "image/" + str(image.format or "png").lower()
            if getattr(options, "inJustDecodeBounds", False):
                return None
            sample = int(getattr(options, "inSampleSize", 1) or 1)
            if sample > 1:
                image = image.resize((max(1, image.width // sample), max(1, image.height // sample)))
        return image_bitmap(image)

    @staticmethod
    def decodeFile(path, options=None):
        return BitmapFactory._decode(_path_of(path), options)

    @staticmethod
    def decodeByteArray(data, offset=0, length=None, options=None):
        chunk = _to_bytes(data)
        if length is not None:
            chunk = chunk[int(offset):int(offset) + int(length)]
        return BitmapFactory._decode(io.BytesIO(chunk), options)

    @staticmethod
    def decodeStream(stream, *args):
        options = args[-1] if args and isinstance(args[-1], BitmapFactory.Options) else None
        reader = getattr(stream, "readAllBytes", None) or getattr(stream, "read", None)
        data = reader() if callable(reader) else stream
        return BitmapFactory._decode(io.BytesIO(_to_bytes(data)), options)

    @staticmethod
    def decodeResource(*args):
        return None


def _patch_bitmap():
    import android_views
    bitmap = android_views.Bitmap

    class CompressFormat:
        PNG = "PNG"
        JPEG = "JPEG"
        WEBP = "WEBP"
        WEBP_LOSSY = "WEBP"
        WEBP_LOSSLESS = "WEBP"

    bitmap.CompressFormat = CompressFormat
    if not hasattr(bitmap, "getWidth"):
        bitmap.getWidth = lambda self: self.width
        bitmap.getHeight = lambda self: self.height

    def create_scaled(source, width, height, *args):
        image = getattr(source, "image", None)
        if image is not None:
            return image_bitmap(image.resize((max(1, int(width)), max(1, int(height)))))
        return bitmap(width, height)

    bitmap.createScaledBitmap = staticmethod(create_scaled)


# Constants

class InputType(JavaObject):
    _java_name = "android.text.InputType"
    TYPE_NULL = 0
    TYPE_CLASS_TEXT = 1
    TYPE_CLASS_NUMBER = 2
    TYPE_CLASS_PHONE = 3
    TYPE_CLASS_DATETIME = 4
    TYPE_TEXT_FLAG_CAP_CHARACTERS = 4096
    TYPE_TEXT_FLAG_CAP_WORDS = 8192
    TYPE_TEXT_FLAG_CAP_SENTENCES = 16384
    TYPE_TEXT_FLAG_AUTO_CORRECT = 32768
    TYPE_TEXT_FLAG_AUTO_COMPLETE = 65536
    TYPE_TEXT_FLAG_MULTI_LINE = 131072
    TYPE_TEXT_FLAG_IME_MULTI_LINE = 262144
    TYPE_TEXT_FLAG_NO_SUGGESTIONS = 524288
    TYPE_TEXT_VARIATION_NORMAL = 0
    TYPE_TEXT_VARIATION_URI = 16
    TYPE_TEXT_VARIATION_EMAIL_ADDRESS = 32
    TYPE_TEXT_VARIATION_PERSON_NAME = 96
    TYPE_TEXT_VARIATION_PASSWORD = 128
    TYPE_TEXT_VARIATION_VISIBLE_PASSWORD = 144
    TYPE_TEXT_VARIATION_WEB_EDIT_TEXT = 160
    TYPE_NUMBER_FLAG_SIGNED = 4096
    TYPE_NUMBER_FLAG_DECIMAL = 8192
    TYPE_NUMBER_VARIATION_PASSWORD = 16


class DialogInterface(JavaObject):
    _java_name = "android.content.DialogInterface"
    BUTTON_POSITIVE = -1
    BUTTON_NEGATIVE = -2
    BUTTON_NEUTRAL = -3

    class OnClickListener:
        def onClick(self, dialog, which):
            pass

    class OnDismissListener:
        def onDismiss(self, dialog):
            pass

    class OnCancelListener:
        def onCancel(self, dialog):
            pass

    class OnShowListener:
        def onShow(self, dialog):
            pass

    class OnKeyListener:
        def onKey(self, dialog, code, event):
            return False

    class OnMultiChoiceClickListener:
        def onClick(self, dialog, which, checked):
            pass


class PorterDuff(JavaObject):
    _java_name = "android.graphics.PorterDuff"

    class Mode:
        CLEAR = "CLEAR"
        SRC = "SRC"
        DST = "DST"
        SRC_OVER = "SRC_OVER"
        DST_OVER = "DST_OVER"
        SRC_IN = "SRC_IN"
        DST_IN = "DST_IN"
        SRC_OUT = "SRC_OUT"
        DST_OUT = "DST_OUT"
        SRC_ATOP = "SRC_ATOP"
        DST_ATOP = "DST_ATOP"
        XOR = "XOR"
        DARKEN = "DARKEN"
        LIGHTEN = "LIGHTEN"
        MULTIPLY = "MULTIPLY"
        SCREEN = "SCREEN"
        ADD = "ADD"
        OVERLAY = "OVERLAY"


class PorterDuffColorFilter(JavaObject):
    _java_name = "android.graphics.PorterDuffColorFilter"

    def __init__(self, color=0, mode=None):
        self.color = int(color or 0)
        self.mode = mode

    def getColor(self):
        return self.color

    def getMode(self):
        return self.mode


class PorterDuffXfermode(PorterDuffColorFilter):
    _java_name = "android.graphics.PorterDuffXfermode"

    def __init__(self, mode=None):
        PorterDuffColorFilter.__init__(self, 0, mode)


class _LenientConfigMeta(_LenientJavaMeta):
    def __getattr__(cls, item):
        import _compat
        return _compat.member("com.exteragram.messenger.ExteraConfig", item)


class ExteraConfig(JavaObject, metaclass=_LenientConfigMeta):
    _java_name = "com.exteragram.messenger.ExteraConfig"
    pluginsSafeMode = False
    pluginsEngine = True
    pluginsDevMode = False
    inAppVibration = True
    avatarCorners = 0

    @staticmethod
    def getStringValue(key=None, default=""):
        return default

    @staticmethod
    def getAvatarCorners(size=56, *args):
        try:
            return float(size) / 2.0
        except Exception:
            return 28.0

    @staticmethod
    def getExtendedFramesPerSecond(*args):
        return 60


# Utilities

class Callback(JavaObject):
    _java_name = "org.telegram.messenger.Utilities$Callback"

    def __init__(self, function=None):
        self._function = function

    def run(self, *args):
        if self._function is not None:
            return self._function(*args)
        return None

    def __call__(self, *args):
        return self.run(*args)


# Each worker keeps the sandbox identity inherited at thread creation.
class _QueueWorker:
    def __init__(self, key):
        import threading
        self.key = key
        self.pending = []
        self.closed = False
        self.serial = 0
        self.wake = threading.Condition(_queue_lock)
        self.thread = threading.Thread(target=self.run, name=str(key[0].name), daemon=True)

    def run(self):
        import client_utils
        import extera_host
        from android_utils import safe_call
        try:
            while True:
                with self.wake:
                    if self.closed:
                        return
                    if not self.pending:
                        if not self.wake.wait(timeout=5) and not self.pending:
                            self.close()
                            return
                        continue
                    wait = self.pending[0][0] - _monotonic()
                    if wait > 0:
                        self.wake.wait(min(wait, 3600))
                        continue
                    _, _, runnable, account = _heapq.heappop(self.pending)
                with extera_host._plugin_context(self.key[1]), client_utils.hook_scope(account):
                    safe_call(runnable if callable(runnable) else runnable.run)
                del runnable
        finally:
            with self.wake:
                self.close()

    def close(self):
        self.closed = True
        self.pending.clear()
        if _workers.get(self.key) is self:
            del _workers[self.key]
        self.wake.notify_all()


import heapq as _heapq
from threading import RLock as _QueueLock
from time import monotonic as _monotonic
_queue_lock = _QueueLock()
_workers = {}


def _clear_queues(owner):
    with _queue_lock:
        for key, worker in list(_workers.items()):
            if key[1] == owner:
                worker.close()


class _DispatchQueue(JavaObject):
    _java_name = "org.telegram.messenger.DispatchQueue"

    def __init__(self, name):
        self.name = str(name)

    def _key(self):
        import extera_host
        return self, extera_host.owner_now()

    def postRunnable(self, runnable, delay=0):
        import client_utils
        if not callable(runnable) and not callable(getattr(runnable, "run", None)):
            return False
        key = self._key()
        with _queue_lock:
            due = _monotonic() + max(0, float(delay or 0)) / 1000
            worker = _workers.get(key)
            if worker is None:
                worker = _QueueWorker(key)
                worker.thread.start()
                _workers[key] = worker
            worker.serial += 1
            _heapq.heappush(worker.pending, (due, worker.serial, runnable, client_utils.get_hook_account()))
            worker.wake.notify()
        return True

    def cancelRunnable(self, runnable):
        key = self._key()
        with _queue_lock:
            worker = _workers.get(key)
            if worker:
                worker.pending[:] = [job for job in worker.pending if job[2] is not runnable]
                _heapq.heapify(worker.pending)
                worker.wake.notify()

    def cleanupQueue(self):
        key = self._key()
        with _queue_lock:
            worker = _workers.get(key)
            if worker:
                worker.pending.clear()
                worker.wake.notify()

    def isAlive(self):
        key = self._key()
        with _queue_lock:
            worker = _workers.get(key)
            return worker is not None and worker.thread.is_alive()


def _patch_utilities():
    import client_utils
    import exd_java
    utilities = exd_java.Utilities
    utilities.Callback = Callback
    for suffix in ("0", "2", "3", "4", "5", "Return", "2Return", "3Return"):
        setattr(utilities, "Callback" + suffix, Callback)
    for name in ("stageQueue", "globalQueue", "searchQueue", "pluginsQueue", "phoneBookQueue",
                 "themeQueue", "externalNetworkQueue", "videoPlayerQueue"):
        setattr(utilities, name, client_utils.get_queue_by_name(name))
    utilities.dp = staticmethod(lambda value: __import__("android_views").dp(value))
    utilities.generateRandomString = staticmethod(
        lambda length=16: "".join(random.choice(string.ascii_letters + string.digits) for _ in range(int(length))))
    utilities.clamp = staticmethod(lambda value, top, bottom: max(bottom, min(top, value)))
    utilities.isNullOrEmpty = staticmethod(lambda value: not value)


# Sending

class SendMessageParams(JavaObject):
    _java_name = "org.telegram.messenger.SendMessagesHelper$SendMessageParams"

    def __init__(self):
        self.message = None
        self.peer = 0
        self.replyToMsg = None
        self.replyToTopMsg = None
        self.entities = None
        self.document = None
        self.photo = None
        self.path = None
        self.caption = None
        self.notify = True
        self.scheduleDate = 0

    @staticmethod
    def of(*args, **kwargs):
        params = SendMessageParams()
        values = list(args)
        if values and isinstance(values[0], str):
            params.message = values[0]
            params.peer = values[1] if len(values) > 1 else 0
            params.replyToMsg = values[2] if len(values) > 2 else None
            params.replyToTopMsg = values[3] if len(values) > 3 else None
            entities = values[6] if len(values) > 6 else None
            params.entities = entities
        elif values:
            first = values[0]
            if getattr(first, "sizes", None) is not None:
                params.photo = first
            else:
                params.document = first
            for value in values[1:]:
                if isinstance(value, str) and params.path is None and os.path.sep in value:
                    params.path = value
                elif isinstance(value, int) and not isinstance(value, bool) and not params.peer:
                    params.peer = value
        for key, value in kwargs.items():
            setattr(params, key, value)
        return params


def _peer_id(value):
    if hasattr(value, "getDialogId"):
        return int(value.getDialogId())
    try:
        return int(value or 0)
    except Exception:
        return 0


def _reply(value):
    if value is None:
        return None
    getter = getattr(value, "getId", None)
    return value if getter is None else value


class _SendHelper(JavaObject):
    _java_name = "org.telegram.messenger.SendMessagesHelper"

    def __init__(self, account=0):
        self.account = self.currentAccount = account

    def sendMessage(self, params, *args):
        import client_utils
        if isinstance(params, str):
            return client_utils.send_text(_peer_id(args[0] if args else 0), params, account=self.account)
        peer = _peer_id(getattr(params, "peer", 0))
        if not peer:
            return None
        if getattr(params, "message", None):
            return client_utils.send_text(peer, params.message, _reply(getattr(params, "replyToMsg", None)),
                                          account=self.account)
        path = getattr(params, "path", None)
        if path and os.path.exists(path):
            return client_utils.send_document(peer, path, getattr(params, "caption", None), account=self.account)
        return None

    def sendSticker(self, *args):
        return None

    def sendReaction(self, *args):
        return None


class SendMessagesHelper(JavaObject):
    _java_name = "org.telegram.messenger.SendMessagesHelper"
    SendMessageParams = SendMessageParams
    _instances = {}

    @staticmethod
    def getInstance(account=0):
        try:
            account = int(account or 0)
        except Exception:
            account = 0
        helper = SendMessagesHelper._instances.get(account)
        if helper is None:
            helper = SendMessagesHelper._instances[account] = _SendHelper(account)
        return helper

    @staticmethod
    def sendMessage(params, *args):
        return SendMessagesHelper.getInstance(0).sendMessage(params, *args)

    @staticmethod
    def prepareSendingDocument(*args):
        import client_utils
        path = next((a for a in args if isinstance(a, str) and os.path.exists(a)), None)
        strings = [a for a in args if isinstance(a, str) and a != path]
        caption = strings[1] if len(strings) > 1 else None
        dialog = next((a for a in args if isinstance(a, int) and not isinstance(a, bool) and abs(a) > 1000), 0)
        if path and dialog:
            return client_utils.send_document(dialog, path, caption)
        return None

    @staticmethod
    def prepareSendingPhoto(*args):
        import client_utils
        path = next((a for a in args if isinstance(a, str) and os.path.exists(a)), None)
        dialog = next((a for a in args if isinstance(a, int) and not isinstance(a, bool) and abs(a) > 1000), 0)
        if path and dialog:
            return client_utils.send_photo(dialog, path)
        return None

    @staticmethod
    def prepareSendingMedia(*args):
        import client_utils
        dialog = next((a for a in args if isinstance(a, int) and not isinstance(a, bool) and abs(a) > 1000), 0)
        infos = next((a for a in args if isinstance(a, (list, tuple)) or (
            hasattr(a, "size") and hasattr(a, "get") and not isinstance(a, (str, dict)))), None)
        if not dialog or infos is None:
            return None
        try:
            items = list(infos) if isinstance(infos, (list, tuple)) else [infos.get(i) for i in range(int(infos.size()))]
        except Exception:
            return None
        for info in items:
            path = getattr(info, "path", None)
            if not isinstance(path, str) or not path:
                uri = getattr(info, "uri", None)
                getter = getattr(uri, "getPath", None)
                path = getter() if callable(getter) else (uri if isinstance(uri, str) else None)
            if not isinstance(path, str) or not os.path.exists(path):
                continue
            caption = getattr(info, "caption", None)
            caption = str(caption) if caption is not None else None
            extension = os.path.splitext(path)[1].lower()
            if extension in (".jpg", ".jpeg", ".png", ".webp", ".bmp"):
                client_utils.send_photo(dialog, path, caption or "")
            elif extension in (".mp4", ".mov", ".mkv", ".webm", ".avi"):
                client_utils.send_video(dialog, path, caption or "")
            else:
                client_utils.send_document(dialog, path, caption or "")
        return None


# Plugins

class Plugin(JavaObject):
    _java_name = "com.exteragram.messenger.plugins.Plugin"

    def __init__(self, record):
        self._record = record
        info = record.info()
        self.id = info.get("id")
        self.name = info.get("name")
        self.version = info.get("version")
        self.author = info.get("author")
        self.description = info.get("description")
        self.icon = info.get("icon")
        self.enabled = bool(info.get("enabled"))
        self.error = info.get("error")

    def getId(self):
        return self.id

    def getName(self):
        return self.name

    def getVersion(self):
        return self.version

    def getAuthor(self):
        return self.author

    def getDescription(self):
        return self.description

    def getIcon(self):
        return self.icon

    def isEnabled(self):
        return self.enabled

    def hasError(self):
        return bool(self.error)

    def getError(self):
        return self.error

    def setError(self, value=None):
        self.error = None if value is None else str(value)

    def setEnabled(self, value):
        PluginsController.getInstance().setPluginEnabled(self.id, bool(value))


class PluginsController(JavaObject):
    _java_name = "com.exteragram.messenger.plugins.PluginsController"
    _instance = None

    @staticmethod
    def getInstance():
        if PluginsController._instance is None:
            PluginsController._instance = PluginsController()
        return PluginsController._instance

    @property
    def plugins(self):
        import exd_java
        return exd_java.HashMap({key: Plugin(record) for key, record in _host()._records.items()})

    @property
    def pluginsDir(self):
        import exd_java
        return exd_java.File(_host().PLUGINS_DIR)

    def getPluginsDir(self):
        return self.pluginsDir

    @staticmethod
    def openPluginSettings(plugin_id, *args):
        _extera.open_plugin_settings(str(plugin_id))

    def getPlugin(self, plugin_id):
        record = _host()._records.get(str(plugin_id))
        return Plugin(record) if record else None

    def getPlugins(self):
        return self.plugins

    def isPluginEnabled(self, plugin_id):
        return bool(_host().is_enabled(str(plugin_id)))

    def isPluginPinned(self, *args):
        return False

    def setPluginEnabled(self, plugin_id, enabled=True, *args):
        host = _host()
        result = host._set_enabled_core({"id": str(plugin_id), "enabled": bool(enabled)})
        if not host._HOST_CALL.get("setPluginEnabled"):
            try:
                _extera.plugins_changed()
            except Exception:
                pass
        callback = args[-1] if args else None
        run = getattr(callback, "run", callback)
        if callable(run):
            run(bool(result))
        return result

    def loadPluginSettings(self, plugin_id=None, *args):
        import extera_host
        ids = [plugin_id] if plugin_id else [r.id for r in extera_host._records.values() if r.instance]
        for value in ids:
            try:
                extera_host.reload_settings(str(value))
            except Exception:
                pass

    def getPluginSetting(self, plugin_id, key, default=None):
        import plugin_settings
        try:
            return plugin_settings.get_setting(str(plugin_id), key, default)
        except Exception:
            return default

    def getPluginSettingString(self, plugin_id, key, default=None):
        value = self.getPluginSetting(plugin_id, key, default)
        return None if value is None else str(value)

    def getPluginSettingInt(self, plugin_id, key, default=0):
        try:
            return int(self.getPluginSetting(plugin_id, key, default))
        except (TypeError, ValueError):
            return int(default or 0)

    def getPluginSettingBoolean(self, plugin_id, key, default=False):
        value = self.getPluginSetting(plugin_id, key, default)
        if isinstance(value, str):
            return value.lower() in ("1", "true", "yes", "on")
        return bool(value)

    def setPluginSetting(self, plugin_id, key, value=None, *args):
        import extera_host
        import plugin_settings
        if str(plugin_id) != str(extera_host.current_plugin_id() or extera_host.owner_now() or ""):
            return False
        plugin_settings.set_setting(str(plugin_id), key, value)
        return True

    def hasPluginSettingsPreferences(self, plugin_id, *args):
        import plugin_settings
        try:
            return bool(plugin_settings.get_all_settings(str(plugin_id)))
        except Exception:
            return False

    def getPluginPath(self, plugin_id, *args):
        import extera_host
        record = extera_host._records.get(str(plugin_id))
        return record.path if record is not None else None

    def runOnPluginsQueue(self, runnable, *args):
        import client_utils
        client_utils.run_on_queue(getattr(runnable, "run", runnable))

    def reloadPlugin(self, plugin_id, *args):
        import extera_host
        record = extera_host._records.get(str(plugin_id))
        if record is None:
            return False
        extera_host._deactivate(record)
        extera_host._activate(record)
        return record.instance is not None

    def getEngines(self, *args):
        return exd_java.ArrayList([PythonPluginsEngine])

    def getPluginEngine(self, *args):
        return PythonPluginsEngine

    def showInstallDialog(self, fragment=None, target=None, *args):
        path = install_path(target if target is not None else fragment)
        if path:
            try:
                _extera.install_file(path)
            except Exception:
                pass

    def getEngine(self):
        return PythonPluginsEngine


_Controller = PluginsController


def install_path(target):
    if target is None:
        return ""
    if isinstance(target, str):
        return target
    for name in ("path", "filePath", "file_path"):
        value = getattr(target, name, None)
        if isinstance(value, str) and value:
            return value
    for name in ("getPath", "getAbsolutePath", "getFilePath"):
        getter = getattr(target, name, None)
        if callable(getter):
            try:
                value = getter()
            except Exception:
                continue
            if isinstance(value, str) and value:
                return value
    return ""


class InstallPluginBottomSheet(JavaObject):
    _java_name = "com.exteragram.messenger.plugins.ui.components.InstallPluginBottomSheet"

    class PluginInstallParams(JavaObject):
        _java_name = "com.exteragram.messenger.plugins.ui.components.InstallPluginBottomSheet$PluginInstallParams"

        def __init__(self, path=None, *args):
            self.path = str(path or "")
            self.filePath = self.path

        def getPath(self):
            return self.path

    def __init__(self, *args):
        self._params = None
        for value in args:
            if install_path(value):
                self._params = value

    def show(self):
        path = install_path(self._params)
        if path:
            _extera.install_file(path)


class PythonPluginsEngine(JavaObject):
    _java_name = "com.exteragram.messenger.plugins.PythonPluginsEngine"

    @staticmethod
    def getInstance():
        return PythonPluginsEngine

    @staticmethod
    def getPlugin(plugin_id):
        return PluginsController.getInstance().getPlugin(plugin_id)

    @staticmethod
    def isInitialized():
        return True

    @staticmethod
    def sharePlugin(plugin_id: str = None):
        record = _host()._records.get(str(plugin_id))
        path = getattr(record, "path", "") if record is not None else ""
        if path:
            _extera.share_plugin(str(path))

    @staticmethod
    def unloadPlugin(plugin_id=None, *args):
        host = _host()
        record = host._records.get(str(plugin_id))
        if record is not None:
            host._deactivate_core(record)
        callback = args[-1] if args else None
        run = getattr(callback, "run", callback)
        if callable(run):
            try:
                run(record is not None)
            except TypeError:
                run()
        return None

    @staticmethod
    def loadPlugin(plugin_id=None, *args):
        host = _host()
        record = host._records.get(str(plugin_id))
        if record is not None and record.instance is None:
            host._activate_core(record)
        callback = args[-1] if args else None
        run = getattr(callback, "run", callback)
        if callable(run):
            try:
                run(record is not None and record.instance is not None)
            except TypeError:
                run()
        return None

    @staticmethod
    def loadPluginFromFile(path=None, *args):
        host = _host()
        info = None
        try:
            import plugin_guard
            report = plugin_guard.scan(str(path))
            dangerous = [f for f in report.get("findings") or () if str(f.get("level")).upper() in ("CRITICAL", "HIGH")]
            if dangerous:
                _log("loadPluginFromFile refused %s: %s" % (path, ", ".join(f.get("rule", "?") for f in dangerous)))
            else:
                info = host._install({"path": str(path)})
                try:
                    _extera.plugins_changed()
                except Exception:
                    pass
        except Exception as e:
            _log("loadPluginFromFile failed: %r" % (e,))
        callback = args[-1] if args else None
        run = getattr(callback, "run", callback)
        if callable(run):
            try:
                run(None if info else "install failed")
            except TypeError:
                run()
        return None

    @staticmethod
    def isPluginActive(plugin_id):
        record = _host()._records.get(str(plugin_id))
        return bool(record is not None and record.instance is not None)


# Install

def install(shims):
    import android_views
    import base_plugin
    import client_utils
    _patch_bitmap()
    _patch_utilities()
    context = _context_class()
    group = android_views.ViewGroup
    group.LayoutParams = android_views.LayoutParams
    group.MarginLayoutParams = android_views.LayoutParams
    entries = {
        "android.content": {"Context": context, "ClipData": ClipData, "ClipboardManager": ClipboardManager,
                            "DialogInterface": DialogInterface},
        "android.text": {"InputType": InputType},
        "android.view": {"ViewGroup": group},
        "android.graphics": {"BitmapFactory": BitmapFactory, "PorterDuff": PorterDuff,
                             "PorterDuffColorFilter": PorterDuffColorFilter,
                             "PorterDuffXfermode": PorterDuffXfermode},
        "java.io": {"FileOutputStream": FileOutputStream, "FileInputStream": FileInputStream,
                    "ByteArrayOutputStream": ByteArrayOutputStream, "ByteArrayInputStream": ByteArrayInputStream},
        "org.telegram.messenger": {"R": R, "NotificationCenter": NotificationCenter, "FileLoader": FileLoader,
                                   "FileLoadOperation": FileLoadOperation,
                                   "SendMessagesHelper": SendMessagesHelper, "DispatchQueue": _DispatchQueue},
        "com.exteragram.messenger": {"ExteraConfig": ExteraConfig},
        "com.exteragram.messenger.plugins": {"PluginsController": PluginsController, "Plugin": Plugin,
                                             "PythonPluginsEngine": PythonPluginsEngine},
    }
    for module, values in entries.items():
        shims.setdefault(module, {}).update(values)
    java = shims.setdefault("java", {})
    java.setdefault("jbyte", int)
    java.setdefault("jshort", int)
    java.setdefault("jchar", str)
    client_utils.get_notification_center = lambda account=None: NotificationCenter.getInstance(account or 0)
    client_utils.get_send_messages_helper = lambda account=None: SendMessagesHelper.getInstance(account or 0)
    client_utils.get_file_loader = lambda account=None: FileLoader.getInstance(account or 0)
    try:
        import exd_java
        for values in entries.values():
            for value in values.values():
                name = getattr(value, "_java_name", None)
                if name and name not in exd_java._CLASSES:
                    exd_java._CLASSES[name] = value
    except Exception:
        pass
