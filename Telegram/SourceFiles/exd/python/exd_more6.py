import os
import stat
import sys
import threading

import _compat
import exd_java
import exd_java_more2
import tgnet_bridge
from exd_java import ArrayList, JavaObject


# Java

def _writable(self, value=True, owner_only=True):
    path = self.getAbsolutePath()
    if not os.path.exists(path):
        return False
    mode = os.stat(path).st_mode
    os.chmod(path, mode | stat.S_IWRITE if value else mode & ~stat.S_IWRITE)
    return True


class AtomicIntegerArray(JavaObject):
    _java_name = "java.util.concurrent.atomic.AtomicIntegerArray"

    def __init__(self, value):
        self._values = [0] * value if isinstance(value, int) else [int(v) for v in value]
        self._lock = threading.Lock()

    def length(self):
        return len(self._values)

    def get(self, index):
        return self._values[index]

    def set(self, index, value):
        with self._lock:
            self._values[index] = int(value)

    def addAndGet(self, index, delta):
        with self._lock:
            self._values[index] += int(delta)
            return self._values[index]

    def getAndAdd(self, index, delta):
        return self.addAndGet(index, delta) - int(delta)

    def incrementAndGet(self, index):
        return self.addAndGet(index, 1)

    def decrementAndGet(self, index):
        return self.addAndGet(index, -1)

    def getAndIncrement(self, index):
        return self.addAndGet(index, 1) - 1

    def getAndSet(self, index, value):
        with self._lock:
            old, self._values[index] = self._values[index], int(value)
            return old

    def compareAndSet(self, index, expect, value):
        with self._lock:
            if self._values[index] != expect:
                return False
            self._values[index] = int(value)
            return True


_LANGUAGES = ("aa ab ae af ak am an ar as av ay az ba be bg bh bi bm bn bo br bs ca ce ch co cr cs cu cv cy da de dv dz "
              "ee el en eo es et eu fa ff fi fj fo fr fy ga gd gl gn gu gv ha he hi ho hr ht hu hy hz ia id ie ig ii ik "
              "io is it iu ja jv ka kg ki kj kk kl km kn ko kr ks ku kv kw ky la lb lg li ln lo lt lu lv mg mh mi mk ml "
              "mn mr ms mt my na nb nd ne ng nl nn no nr nv ny oc oj om or os pa pi pl ps pt qu rm rn ro ru rw sa sc sd "
              "se sg si sk sl sm sn so sq sr ss st su sv sw ta te tg th ti tk tl tn to tr ts tt tw ty ug uk ur uz ve vi "
              "vo wa wo xh yi yo za zh zu").split()


class DateTimeFormatter(JavaObject):
    _java_name = "java.time.format.DateTimeFormatter"

    def __init__(self, pattern):
        self._format = exd_java_more2.SimpleDateFormat(pattern)

    @staticmethod
    def ofPattern(pattern, *args):
        return DateTimeFormatter(str(pattern))

    def withZone(self, zone):
        self._zone = zone
        return self

    def withLocale(self, locale):
        return self

    def format(self, value):
        moment = getattr(value, "_moment", None)
        if moment is not None:
            return self._format._template.format(**exd_java_more2._fields(moment))
        getter = getattr(value, "toEpochMilli", None)
        return self._format.format(getter() if callable(getter) else value)


class Platform(JavaObject):
    _java_name = "com.chaquo.python.Python$Platform"

    def getApplication(self):
        return _compat._ApplicationLoader.applicationContext


# Context

def _folder(name):
    def read(self, *args):
        base = _compat._plugin_files_dir("cache" if "cache" in name else "files")
        path = os.path.join(base.getAbsolutePath(), name) if name else base.getAbsolutePath()
        os.makedirs(path, exist_ok=True)
        return exd_java.File(path)
    return read


def _database_path(self, name):
    folder = _folder("databases")(self)
    return exd_java.File(os.path.join(folder.getAbsolutePath(), str(name)))


_receivers = {}


def _battery_intent():
    import exd_system
    level = int(exd_system.state("battery", -1))
    intent = _compat._Intent("android.intent.action.BATTERY_CHANGED")
    charging = bool(exd_system.state("charging", False))
    intent.putExtra("level", 100 if level < 0 else level)
    intent.putExtra("scale", 100)
    intent.putExtra("status", 2 if charging else 3)
    intent.putExtra("plugged", 1 if charging else 0)
    intent.putExtra("present", level >= 0)
    return intent


def _register(self, receiver, intents, *args):
    actions = list(getattr(intents, "_actions", ()))
    if receiver is not None:
        import extera_host
        _receivers[id(receiver)] = (receiver, set(actions), extera_host.owner_now())
    if "android.intent.action.BATTERY_CHANGED" in actions:
        return _battery_intent()
    return None


def _unregister(self, receiver):
    if _receivers.pop(id(receiver), None) is None:
        raise ValueError("Receiver not registered")


def broadcast(intent):
    import extera_host
    for receiver, actions, owner in list(_receivers.values()):
        if intent.getAction() in actions:
            with extera_host._plugin_context(owner):
                receiver.onReceive(_compat._ApplicationLoader.applicationContext, intent)


_lifecycle = []


def _register_lifecycle(self, callbacks):
    if callbacks not in _lifecycle:
        _lifecycle.append(callbacks)


def _unregister_lifecycle(self, callbacks):
    if callbacks in _lifecycle:
        _lifecycle.remove(callbacks)


def lifecycle(resumed):
    activity = _compat._LaunchActivity.instance
    for callbacks in list(_lifecycle):
        for name in ("onActivityStarted", "onActivityResumed") if resumed else ("onActivityPaused", "onActivityStopped"):
            method = getattr(callbacks, name, None)
            if callable(method):
                try:
                    method(activity)
                except Exception as error:
                    import extera_host
                    extera_host.log("%s failed: %r" % (name, error))


# Player

class AudioInfo(JavaObject):
    _java_name = "org.telegram.messenger.audioinfo.AudioInfo"

    def __init__(self, message):
        self._message = message
        self._path = None

    def _file(self):
        if self._path is None:
            import exd_android
            file = exd_android.FileLoader.getInstance(self._message.currentAccount).getPathToMessage(
                self._message.messageOwner)
            self._path = file.getAbsolutePath() if file is not None else ""
        return self._path

    def _meta(self, key):
        path = self._file()
        if not path or not os.path.exists(path):
            return None
        retriever = exd_java.lookup("android.media.MediaMetadataRetriever")()
        retriever.setDataSource(path)
        return retriever.extractMetadata(key)

    def getTitle(self):
        return self._message.getMusicTitle()

    def getArtist(self):
        return self._message.getMusicAuthor()

    def getAlbum(self):
        return self._meta(1)

    def getDuration(self):
        return int(float(self._message.getDuration() or 0) * 1000)

    def getCoverFile(self):
        raise _compat.absent(self._java_name, "getCoverFile")


def _audio_info(self):
    message = self.getPlayingMessageObject()
    return AudioInfo(message) if message is not None and message.isMusic() else None


# Fragment

def _finishing(self):
    return bool(getattr(self, "_destroyed", False))


def _reply_quote(self):
    import exd_fields
    import exd_player
    data = exd_player._cursor(self.getDialogId())
    text = str(data.get("reply_quote") or "")
    message = self.getReplyingMessageObject() if text else None
    return exd_fields.ReplyQuote(message, text, int(data.get("reply_quote_offset") or 0)) if message is not None else None


def _printing(self, dialog_id, topic_id=0, recent=False):
    return tgnet_bridge.peer_info(int(dialog_id)).get("typing") or None


# Message

def _apply_text(self, text=None):
    if text is not None:
        self.messageOwner.message = str(text)
    self.messageText = self.messageOwner.message


def _link_description(self):
    page = (self._media_data or {}).get("webpage") or {}
    return page.get("description") or None


# Python

class Python(exd_java.JavaObject):
    _java_name = "com.chaquo.python.Python"
    _instance = None

    @staticmethod
    def getInstance():
        if Python._instance is None:
            Python._instance = Python()
        return Python._instance

    @staticmethod
    def getPlatform():
        return Platform()

    @staticmethod
    def isStarted():
        return True

    def getModule(self, name):
        import importlib
        return importlib.import_module(str(name))


# Settings

def _enter_watch(self, watcher):
    self.getEditField().addTextChangedListener(watcher)


def install():
    files = exd_java.File
    files.setWritable = _writable
    files.setReadOnly = lambda self: _writable(self, False)
    locale = exd_java.Locale
    locale.getISOLanguages = staticmethod(lambda: list(_LANGUAGES))
    for value in (AtomicIntegerArray, DateTimeFormatter, Platform, AudioInfo):
        exd_java._CLASSES[value._java_name] = value
    exd_java._CLASSES[Python._java_name] = Python
    _compat.SHIMS.setdefault("com.chaquo.python", {})["Python"] = Python

    context = _compat._Context
    context.getCodeCacheDir = _folder("code_cache")
    context.getNoBackupFilesDir = _folder("no_backup")
    context.getExternalMediaDirs = lambda self: [_folder("media")(self)]
    context.getDatabasePath = _database_path
    context.getPackageCodePath = lambda self: sys.executable
    context.getBaseContext = lambda self: _compat._ApplicationLoader.applicationContext
    context.registerReceiver = _register
    context.unregisterReceiver = _unregister
    context.registerActivityLifecycleCallbacks = _register_lifecycle
    context.unregisterActivityLifecycleCallbacks = _unregister_lifecycle

    exd_java_more2.MediaController.getAudioInfo = _audio_info
    for cls in (tgnet_bridge.ChatActivity, exd_java.lookup("org.telegram.ui.ActionBar.BaseFragment")):
        cls.finishing = property(_finishing)
        if "isFinishing" not in vars(cls):
            cls.isFinishing = _finishing
        cls.isInPreviewMode = lambda self: bool(self.__dict__.get("_exd_preview"))
        cls.inPreviewMode = property(lambda self: self.isInPreviewMode())
        cls.getResourceProvider = lambda self: self.__dict__.get("resourceProvider")
        cls.resourceProvider = None
    tgnet_bridge.ChatActivity.dialog_id = property(lambda self: self._dialog_id)
    tgnet_bridge.ChatActivity.getReplyQuote = _reply_quote
    tgnet_bridge.DialogsActivity.folderId = property(lambda self: self.getFolderId())
    controller = tgnet_bridge.MessagesController
    controller.getPrintingString = _printing

    message = exd_java.MessageObject
    message.applyNewText = _apply_text
    message.resetLayout = lambda self: None
    message.linkDescription = property(_link_description)
    message.eventId = 0
    message.localName = message.localUserName = message.customName = None

    import exd_player
    exd_player.ChatActivityEnterView.addTextChangedListener = _enter_watch
    exd_player.ActionBarMenuSubItem.textView = property(lambda self: self)
