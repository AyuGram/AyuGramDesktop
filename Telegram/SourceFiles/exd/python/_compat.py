import html
import importlib.abc
import importlib.machinery
import json
import re
import os
import sys
from html.parser import HTMLParser

import _extera


class _Hybrid:
    def __init__(self, fn):
        self.fn = fn

    def __get__(self, obj, owner):
        target = obj if obj is not None else owner
        return lambda *args, **kwargs: self.fn(target, *args, **kwargs)


# Absent

class UnsupportedOperationException(Exception):
    _java_name = "java.lang.UnsupportedOperationException"


class NoSuchMethodException(Exception):
    _java_name = "java.lang.NoSuchMethodException"


class NoSuchFieldException(Exception):
    _java_name = "java.lang.NoSuchFieldException"


def _dotted(name):
    return str(name).replace("$", ".")


def absent(name, item):
    return AttributeError("%s.%s is not available on desktop" % (_dotted(name), item))


def member(name, item):
    if item[:1].isupper() and not item.isupper():
        import exd_java
        import exd_index
        full = "%s$%s" % (name, item)
        found = exd_java.lookup(full)
        if found is not None:
            return found
        if exd_index.exists(full) or not exd_index.covers(name):
            return AndroidClass(full)
    if item[:1].isupper() or "_" in item:
        import exd_index
        known, value = exd_index.constant(name if "." in str(name) else exd_index.find(str(name)) or name, item)
        if known:
            return value
    raise absent(name, item)


class AndroidClass:
    def __init__(self, name):
        object.__setattr__(self, "_name", str(name))

    def getName(self):
        return self._name

    getTypeName = getName

    def getCanonicalName(self):
        return _dotted(self._name)

    def getSimpleName(self):
        return _dotted(self._name).rpartition(".")[2]

    def getPackageName(self):
        return self._name.rpartition(".")[0]

    def getClass(self):
        return self

    class_ = property(getClass)

    def getSuperclass(self):
        import exd_index
        import exd_java
        parent = exd_index.parent(self._name)
        if parent is None:
            return None
        found = exd_java.lookup(parent)
        return exd_java.JavaClassInfo(parent, found) if isinstance(found, type) else AndroidClass(parent)

    def getDeclaredMethod(self, name="", *types):
        return find_member(self._name, name, types)

    getMethod = getDeclaredMethod

    def getDeclaredField(self, name=""):
        return find_field(self._name, name)

    getField = getDeclaredField

    def getDeclaredConstructor(self, *types):
        return find_member(self._name, "<init>", types)

    getConstructor = getDeclaredConstructor

    def getDeclaredMethods(self):
        import exd_index
        entry = exd_index.get(self._name)
        return [AndroidMember(self._name, name, sample) for name, overloads in (entry["m"] if entry else {}).items()
                if name != "<init>" for sample in overloads]

    getMethods = getDeclaredMethods

    def getDeclaredConstructors(self):
        import exd_index
        entry = exd_index.get(self._name)
        return [AndroidMember(self._name, "<init>", sample) for sample in (entry["m"].get("<init>", ()) if entry else ())]

    getConstructors = getDeclaredConstructors

    def getDeclaredFields(self):
        import exd_index
        entry = exd_index.get(self._name)
        return [AndroidField(self._name, name, value) for name, value in (entry["f"] if entry else {}).items()]

    getFields = getDeclaredFields

    def getDeclaredClasses(self):
        import exd_index
        prefix = self._name + "$"
        return [AndroidClass(name) for name in exd_index._load()
                if name.startswith(prefix) and "$" not in name[len(prefix):]]

    def getModifiers(self):
        return 1

    def isInterface(self):
        import exd_index
        entry = exd_index.get(self._name)
        return bool(entry and entry["k"] == "i")

    def isInstance(self, value):
        return isinstance(value, self)

    def equals(self, other):
        return self == other

    def hashCode(self):
        return hash(self) & 0x7FFFFFFF

    def toString(self):
        return "class " + self._name

    def __getattr__(self, item):
        if item.startswith("__") and item.endswith("__") or item.startswith("_exd") or item == "_java_name":
            raise AttributeError(item)
        return member(self._name, item)

    def __setattr__(self, item, value):
        raise absent(self._name, item)

    def __call__(self, *args, **kwargs):
        raise UnsupportedOperationException("%s is not available on desktop" % _dotted(self._name))

    def __instancecheck__(self, obj):
        other = getattr(type(obj), "_java_name", None)
        return isinstance(other, str) and _dotted(other) == _dotted(self._name)

    def __subclasscheck__(self, cls):
        other = getattr(cls, "_java_name", None)
        return isinstance(other, str) and _dotted(other) == _dotted(self._name)

    def __mro_entries__(self, bases):
        return (object,)

    def __or__(self, other):
        return self

    __ror__ = __or__

    def __eq__(self, other):
        name = other._name if isinstance(other, AndroidClass) else other if isinstance(other, str) else None
        return name is not None and _dotted(name) == _dotted(self._name)

    def __hash__(self):
        return hash(_dotted(self._name))

    def __repr__(self):
        return "<class %s>" % self._name


class MissingClass(AndroidClass):
    def __bool__(self):
        return False


class AndroidMember:
    def __init__(self, owner, name, sample=None):
        self._owner = owner
        self._method = name
        self._sample = sample
        self._name = "%s.%s" % (owner, name)

    def getName(self):
        return self._owner if self._method == "<init>" else self._method

    def getDeclaringClass(self):
        return AndroidClass(self._owner)

    def getParameterTypes(self):
        if self._sample is None:
            raise UnsupportedOperationException("%s is not available on desktop" % self._name)
        import exd_java
        return [exd_java._type_info(name) for name in self._sample[0]]

    def getParameterCount(self):
        return len(self.getParameterTypes())

    def getReturnType(self):
        import exd_java
        return exd_java._type_info(self._sample[1]) if self._sample else None

    def getModifiers(self):
        return 9 if self._sample and self._sample[2] else 1

    def setAccessible(self, flag=True):
        return None

    def isAccessible(self):
        return True

    def _refuse(self, *args, **kwargs):
        raise UnsupportedOperationException("%s is not available on desktop" % _dotted(self._name))

    invoke = newInstance = __call__ = _refuse

    def __repr__(self):
        return "<android %s>" % self._name


class AndroidField(AndroidMember):
    def getType(self):
        import exd_java
        return exd_java._type_info(self._sample[0]) if self._sample else None

    def getModifiers(self):
        return 9 if self._sample and self._sample[1] else 1

    get = set = getInt = getLong = getBoolean = getFloat = setInt = setLong = setBoolean = setFloat = AndroidMember._refuse


_PRIMITIVE = {"boolean": False, "int": 0, "long": 0, "short": 0, "byte": 0, "float": 0.0, "double": 0.0}


def bean(target, owner, item):
    import exd_index
    if item.startswith("_"):
        raise AttributeError(item)
    found = exd_index.methods(owner, item)
    if found is None:
        raise absent(owner, item)
    values = target.__dict__.setdefault("_exd_bean", {})
    sample = found[1][0]
    if item.startswith(("set", "add", "put")) and sample[0]:
        own = {_dotted(owner).rpartition(".")[2], _dotted(found[0]).rpartition(".")[2]}
        chain = _dotted(sample[1]).rpartition(".")[2] in own

        def store(*args):
            values[item[3:]] = args[0] if len(args) == 1 else args
            return target if chain else None
        return store
    if item.startswith(("get", "is", "has")) and not sample[0]:
        key = item[2:] if item.startswith("is") else item[3:]
        if key in values:
            return lambda: values[key]
        if sample[1] in _PRIMITIVE:
            raise UnsupportedOperationException("%s.%s is not available on desktop" % (_dotted(owner), item))
        return lambda: None
    raise absent(owner, item)


def _wanted(types):
    result = []
    for value in types:
        if isinstance(value, (list, tuple)):
            result.extend(_wanted(value))
            continue
        name = getattr(value, "_java_name", None) or getattr(value, "_name", None) or getattr(value, "__name__", None)
        result.append(_dotted(name or value).rpartition(".")[2])
    return result


def find_member(owner, name, types=()):
    import exd_index
    name = str(name)
    import base_plugin
    found = exd_index.methods(owner, name)
    known = (_dotted(owner).rpartition(".")[2], name) in base_plugin._VIRTUAL_HOOKS
    if found is None:
        if not known and exd_index.covers(owner) and exd_index.complete(owner):
            raise NoSuchMethodException("%s.%s" % (_dotted(owner), name))
        return AndroidMember(owner, name)
    wanted = _wanted(types)
    samples = found[1]
    chosen = next((s for s in samples if [_dotted(t).rpartition(".")[2] for t in s[0]] == wanted), None)
    return AndroidMember(owner if known else found[0], name, chosen or samples[0])


def find_field(owner, name):
    import exd_index
    name = str(name)
    found = exd_index.field(owner, name)
    if found is None and exd_index.covers(owner) and exd_index.complete(owner):
        raise NoSuchFieldException("%s.%s" % (_dotted(owner), name))
    return AndroidField(found[0] if found else owner, name, found[1] if found else None)


# Shims

def _open_url(url):
    _extera.open_url(str(url))
    return True


class _Toast:
    LENGTH_SHORT = 0
    LENGTH_LONG = 1

    def __init__(self, text):
        self._text = str(text)

    @staticmethod
    def makeText(context, text, duration=0):
        return _Toast(text)

    def show(self):
        _extera.toast(self._text)


class _Uri:
    _java_name = "android.net.Uri"

    def __init__(self, value):
        self._value = str(value)

    @staticmethod
    def parse(value):
        return _Uri(value)

    @staticmethod
    def fromFile(file):
        path = file.getAbsolutePath() if hasattr(file, "getAbsolutePath") else str(file)
        return _Uri("file:///" + str(path).replace("\\", "/").lstrip("/"))

    def getPath(self):
        import exd_picker
        return exd_picker.uri_path(self)

    def getLastPathSegment(self):
        return os.path.basename(self.getPath())

    def getScheme(self):
        return self._value.split(":", 1)[0] if ":" in self._value else ""

    def getHost(self):
        import urllib.parse
        return urllib.parse.urlsplit(self._value).hostname

    def getQueryParameter(self, name):
        import urllib.parse
        values = urllib.parse.parse_qs(urllib.parse.urlsplit(self._value).query).get(str(name))
        return values[0] if values else None

    def toString(self):
        return self._value

    def __str__(self):
        return self._value


class _UrlText(str):
    getScheme = property(lambda self: _Uri(self).getScheme)
    getHost = property(lambda self: _Uri(self).getHost)
    getPath = property(lambda self: _Uri(self).getPath)
    getQueryParameter = property(lambda self: _Uri(self).getQueryParameter)
    getLastPathSegment = property(lambda self: _Uri(self).getLastPathSegment)

    def toString(self):
        return str(self)


class _Intent:
    _java_name = "android.content.Intent"
    ACTION_MAIN = "android.intent.action.MAIN"
    ACTION_VIEW = "android.intent.action.VIEW"
    ACTION_SEND = "android.intent.action.SEND"
    ACTION_SEND_MULTIPLE = "android.intent.action.SEND_MULTIPLE"
    ACTION_GET_CONTENT = "android.intent.action.GET_CONTENT"
    ACTION_OPEN_DOCUMENT = "android.intent.action.OPEN_DOCUMENT"
    ACTION_OPEN_DOCUMENT_TREE = "android.intent.action.OPEN_DOCUMENT_TREE"
    ACTION_CREATE_DOCUMENT = "android.intent.action.CREATE_DOCUMENT"
    ACTION_PICK = "android.intent.action.PICK"
    CATEGORY_OPENABLE = "android.intent.category.OPENABLE"
    EXTRA_ALLOW_MULTIPLE = "android.intent.extra.ALLOW_MULTIPLE"
    EXTRA_MIME_TYPES = "android.intent.extra.MIME_TYPES"
    EXTRA_TEXT = "android.intent.extra.TEXT"
    EXTRA_STREAM = "android.intent.extra.STREAM"
    FLAG_GRANT_READ_URI_PERMISSION = 1
    FLAG_GRANT_WRITE_URI_PERMISSION = 2
    FLAG_GRANT_PERSISTABLE_URI_PERMISSION = 64
    FLAG_GRANT_PREFIX_URI_PERMISSION = 128
    FLAG_ACTIVITY_NO_ANIMATION = 0x00010000
    FLAG_ACTIVITY_REORDER_TO_FRONT = 0x00020000
    FLAG_ACTIVITY_RESET_TASK_IF_NEEDED = 0x00200000
    FLAG_ACTIVITY_EXCLUDE_FROM_RECENTS = 0x00800000
    ACTION_MEDIA_BUTTON = "android.intent.action.MEDIA_BUTTON"
    ACTION_MEDIA_SCANNER_SCAN_FILE = "android.intent.action.MEDIA_SCANNER_SCAN_FILE"
    EXTRA_KEY_EVENT = "android.intent.extra.KEY_EVENT"

    @staticmethod
    def makeRestartActivityTask(component=None, *args):
        return _Intent("restart")
    FLAG_ACTIVITY_NEW_TASK = 0x10000000

    def __init__(self, action=None, uri=None, *args):
        from exd_java import Bundle
        source = action if isinstance(action, _Intent) else None
        self.action = source.action if source else action
        self.uri = source.uri if source else uri
        self._flags = source._flags if source else 0
        self._type = source._type if source else None
        self._categories = set(source._categories) if source else set()
        self._extras = Bundle(source._extras) if source else Bundle()
        self._clip = source._clip if source else None

    @_Hybrid
    def getClass(target):
        import exd_java
        cls = target if isinstance(target, type) else type(target)
        return exd_java.JavaClassInfo(cls._java_name, cls)

    def addFlags(self, flags):
        self._flags |= int(flags)
        return self

    def setFlags(self, flags):
        self._flags = int(flags)
        return self

    def getFlags(self):
        return self._flags

    def getType(self):
        return self._type

    def getDataString(self):
        return str(self.uri) if self.uri is not None else None

    def getExtras(self):
        from exd_java import Bundle
        return Bundle(self._extras) if self._extras else None

    def hasExtra(self, key):
        return str(key) in self._extras

    def removeExtra(self, key):
        self._extras.pop(str(key), None)

    def getBooleanExtra(self, key, fallback):
        return self._extras.getBoolean(str(key), fallback)

    def getIntExtra(self, key, fallback):
        return self._extras.getInt(str(key), fallback)

    getLongExtra = getIntExtra

    def setData(self, uri):
        object.__setattr__(self, "uri", uri)
        return self

    def setAction(self, action):
        object.__setattr__(self, "action", action)
        return self

    def setType(self, mime):
        object.__setattr__(self, "_type", mime)
        return self

    def addCategory(self, category):
        self._categories.add(str(category))
        return self

    def hasCategory(self, category):
        return str(category) in self._categories

    def removeCategory(self, category):
        self._categories.discard(str(category))

    def getCategories(self):
        from exd_java import HashSet
        return HashSet(self._categories) if self._categories else None

    def putExtra(self, key, value=None):
        self._extras[str(key)] = value
        return self

    def getData(self):
        return self.__dict__.get("uri")

    def getAction(self):
        return self.__dict__.get("action")

    def getClipData(self):
        clip = self.__dict__.get("_clip")
        if not clip:
            return None
        return _ClipData(clip)

    def getStringExtra(self, key):
        return self._extras.getString(str(key))


def _plugin_files_dir(kind="files"):
    import exd_java
    import file_utils
    try:
        import extera_host
        plugin_id = extera_host.current_plugin_id()
    except Exception:
        plugin_id = None
    if kind == "cache":
        path = file_utils.get_plugin_cache_dir(plugin_id) if plugin_id else None
    else:
        path = file_utils.get_plugin_dir(plugin_id) if plugin_id else None
    if not path:
        import tempfile
        path = os.path.join(tempfile.gettempdir(), "exdesktop_plugins")
        os.makedirs(path, exist_ok=True)
    return exd_java.File(path)


class _ClipItem:
    def __init__(self, uri):
        self._uri = uri

    def getUri(self):
        return self._uri


class _ClipData:
    def __init__(self, uris):
        self._uris = list(uris)

    def getItemCount(self):
        return len(self._uris)

    def getItemAt(self, index):
        return _ClipItem(self._uris[int(index)])


class _Context:
    _java_name = "android.content.Context"

    def __init__(self, name="Context"):
        self._name = name

    @_Hybrid
    def getClass(target):
        import exd_java
        cls = target if isinstance(target, type) else type(target)
        return exd_java.JavaClassInfo(cls._java_name, cls)

    def __getattr__(self, item):
        if item.startswith("_"):
            raise AttributeError(item)
        raise absent(type(self)._java_name, item)

    def getContentResolver(self, *args):
        import exd_picker
        return exd_picker.ContentResolver()

    def startActivityForResult(self, intent, request_code=0, *args):
        import exd_picker
        if exd_picker.start_for_result(intent, request_code, self):
            return None
        uri = getattr(intent, "uri", None)
        if uri is not None:
            _open_url(uri)
        return None

    def startActivity(self, intent, *args):
        import exd_picker
        if exd_picker.start_for_result(intent, 0, self):
            return None
        uri = getattr(intent, "uri", None)
        if uri is not None:
            _open_url(uri)

    def getFilesDir(self, *args):
        return _plugin_files_dir()

    def getFilesDirFixed(self, *args):
        return _plugin_files_dir()

    def getExternalFilesDir(self, *args):
        return _plugin_files_dir()

    def getCacheDir(self, *args):
        return _plugin_files_dir("cache")

    def getExternalCacheDir(self, *args):
        return _plugin_files_dir("cache")

    def getDataDir(self, *args):
        return _plugin_files_dir()

    def getPackageName(self, *args):
        return "com.exteragram.messenger"

    def getParentActivity(self):
        return self


_CLASS_NAMES = {}


def _class_name(owner, default):
    for base in owner.__mro__:
        name = base.__dict__.get("_java_name") or _CLASS_NAMES.get(base)
        if isinstance(name, str) and name:
            return name
    return default


class _ClassAccessor:
    def __init__(self, name):
        self.name = name

    def __get__(self, obj, owner):
        def getter(*args):
            import exd_java
            return exd_java.JavaClassInfo(_class_name(owner, self.name), owner)
        return getter


def _attach_class_getters(exd_java):
    import inspect
    import tgnet_bridge
    for cls in (tgnet_bridge.ConnectionsManager, tgnet_bridge.MessagesController, tgnet_bridge.UserConfig):
        exd_java._CLASSES.setdefault(cls._java_name, cls)
    for name, cls in exd_java._CLASSES.items():
        if isinstance(cls, type):
            _CLASS_NAMES.setdefault(cls, name)
    for module, shims in SHIMS.items():
        for name, cls in shims.items():
            if isinstance(cls, type) and cls.__module__ != "builtins":
                _CLASS_NAMES.setdefault(cls, module + "." + name)
    for name, cls in list(exd_java._CLASSES.items()):
        if not isinstance(cls, type):
            continue
        try:
            inspect.getattr_static(cls, "getClass")
            continue
        except AttributeError:
            pass
        try:
            setattr(cls, "getClass", _ClassAccessor(getattr(cls, "_java_name", None) or name))
        except Exception:
            pass
    targets = [cls for cls in exd_java._CLASSES.values() if isinstance(cls, type)]
    for shims in SHIMS.values():
        for value in shims.values():
            klass = value if isinstance(value, type) else type(value)
            if klass.__module__ not in ("builtins",) and klass is not AndroidClass and not klass.__dict__.get("_exd_stub"):
                targets.append(klass)
    for cls in set(targets):
        if "_java_name" in vars(cls) and "class_" not in vars(cls):
            name = vars(cls)["_java_name"]
            if isinstance(name, str):
                cls.class_ = exd_java.JavaClassInfo(name, cls)
        try:
            inspect.getattr_static(cls, "getClass")
        except AttributeError:
            try:
                name = cls.__dict__.get("_java_name") or cls.__name__.lstrip("_")
                setattr(cls, "getClass", _ClassAccessor(name))
            except Exception:
                pass
        for method in _REFLECTION:
            try:
                inspect.getattr_static(cls, method)
                continue
            except AttributeError:
                pass
            try:
                setattr(cls, method, exd_java.JavaObject.__dict__[method])
            except Exception:
                pass


_REFLECTION = ("getDeclaredMethod", "getMethod", "getDeclaredField", "getField", "getDeclaredConstructor",
               "getDeclaredConstructors", "getDeclaredMethods", "getMethods", "getDeclaredFields")


_BROWSER_EXTERNAL = [True]


class _Browser:
    _java_name = "org.telegram.messenger.browser.Browser"

    @_Hybrid
    def getClass(target):
        import exd_java
        return exd_java.JavaClassInfo(_Browser._java_name, _Browser)

    @staticmethod
    def openUrl(context, url, *args):
        if not _BROWSER_EXTERNAL[0]:
            _BROWSER_EXTERNAL[0] = True
            return None
        return _open_url(str(getattr(url, "toString", lambda: url)()))

    @staticmethod
    def openInTelegramBrowser(context, url, *args):
        _Browser.openUrl(context, url)
        return True

    @staticmethod
    def openInExternalBrowser(context, url, *args):
        return _open_url(str(getattr(url, "toString", lambda: url)()))

    @staticmethod
    def openInExternalApp(context, url, *args):
        _open_url(str(getattr(url, "toString", lambda: url)()))
        return True

    @staticmethod
    def isInternalUrl(url, *args):
        text = str(getattr(url, "toString", lambda: url)())
        return text.startswith(("tg://", "https://t.me/", "http://t.me/", "https://telegram.me/"))

    @staticmethod
    def isTelegraphUrl(url, *args):
        return "telegra.ph/" in str(url)


class ClassMeta(type):
    def __getattr__(cls, item):
        if item.startswith("__") and item.endswith("__") or item.startswith("_exd") or item == "_java_name":
            raise AttributeError(item)
        return member(cls.__dict__.get("_java_name") or cls.__name__, item)


class _ApplicationLoader(metaclass=ClassMeta):
    applicationContext = _Context("applicationContext")

    @staticmethod
    def getFilesDirFixed(*args):
        return _plugin_files_dir()

    @staticmethod
    def getCacheDirFixed(*args):
        return _plugin_files_dir("cache")


class _LaunchActivity(_Context):
    _java_name = "org.telegram.ui.LaunchActivity"

    @property
    def actionBarLayout(self):
        import tgnet_bridge
        return tgnet_bridge.navigation

    def getIntent(self):
        import extera_host
        return getattr(extera_host._plugin_local, "intent", None) or _Intent(_Intent.ACTION_MAIN)


_LaunchActivity.instance = _LaunchActivity("LaunchActivity")


_UI_PENDING = {}


class _AndroidUtilities(metaclass=ClassMeta):
    _java_name = "org.telegram.messenger.AndroidUtilities"

    @staticmethod
    def addToClipboard(text):
        _extera.copy(str(text))
        return True

    @staticmethod
    def runOnUIThread(runnable, delay=0):
        run = getattr(runnable, "run", runnable)
        key = id(runnable)
        token = object()
        _UI_PENDING.setdefault(key, []).append(token)

        def call():
            tokens = _UI_PENDING.get(key)
            if not tokens or token not in tokens:
                return
            tokens.remove(token)
            if not tokens:
                _UI_PENDING.pop(key, None)
            run()

        _extera.run_on_main(call, int(delay or 0))

    @staticmethod
    def dp(value):
        import android_views
        return android_views.dp(value)

    @staticmethod
    def displaySize():
        import android_views
        return android_views.displaySize


class _LocaleController(metaclass=ClassMeta):
    _java_name = "org.telegram.messenger.LocaleController"

    @staticmethod
    def getString(*args):
        for value in args:
            if isinstance(value, str):
                return value
        return ""

    @staticmethod
    def formatString(*args):
        return ""


def _jarray(kind, values):
    if isinstance(values, int) and not isinstance(values, bool):
        default = None
        if kind in (int, float):
            default = kind()
        elif kind is bool:
            default = False
        return [default] * values
    return list(values)


def _dynamic_proxy(*interfaces):
    bases = tuple(i for i in interfaces if isinstance(i, type))
    if not bases:
        return object
    for candidate in (bases, bases[:1]):
        try:
            return type("DynamicProxy", candidate, {})
        except TypeError:
            continue
    return object


def _widget_shims():
    import android_views
    return {
        "android.widget": {
            "LinearLayout": android_views.LinearLayout,
            "FrameLayout": android_views.FrameLayout,
            "ScrollView": android_views.ScrollView,
            "TextView": android_views.TextView,
            "EditText": android_views.EditText,
            "ImageView": android_views.ImageView,
            "Button": android_views.Button,
            "CompoundButton": android_views.CompoundButton,
            "CheckBox": android_views.CheckBox,
            "Switch": android_views.Switch,
            "SeekBar": android_views.SeekBar,
            "ProgressBar": android_views.ProgressBar,
            "View": android_views.View,
            "Toast": _Toast,
        },
        "android.view": {
            "View": android_views.View,
            "Gravity": android_views.Gravity,
        },
        "android.graphics": {
            "Bitmap": android_views.Bitmap,
            "Canvas": android_views.Canvas,
            "Paint": android_views.Paint,
            "RectF": android_views.RectF,
            "Typeface": android_views.Typeface,
        },
        "android.graphics.drawable": {
            "GradientDrawable": android_views.GradientDrawable,
            "ColorDrawable": android_views.ColorDrawable,
            "BitmapDrawable": android_views.BitmapDrawable,
            "Drawable": android_views.Drawable,
            "LayerDrawable": android_views.LayerDrawable,
        },
        "android.text": {
            "TextWatcher": android_views.TextWatcher,
        },
        "android.view.animation": {
            "DecelerateInterpolator": android_views.DecelerateInterpolator,
            "OvershootInterpolator": android_views.OvershootInterpolator,
        },
        "org.telegram.ui.Components": {
            "LayoutHelper": android_views.LayoutHelper,
        },
        "org.telegram.ui.ActionBar": {
            "BottomSheet": android_views.BottomSheet,
            "AlertDialog": android_views.AlertDialog,
            "Theme": android_views.Theme,
        },
        "org.telegram.ui": {
            "Theme": android_views.Theme,
        },
    }


SHIMS = {
    "android.widget": {"Toast": _Toast},
    "android.net": {"Uri": _Uri},
    "android.content": {"Intent": _Intent},
    "org.telegram.messenger.browser": {"Browser": _Browser},
    "org.telegram.messenger": {
        "ApplicationLoader": _ApplicationLoader,
        "AndroidUtilities": _AndroidUtilities,
        "LocaleController": _LocaleController,
    },
    "org.telegram.ui": {"LaunchActivity": _LaunchActivity},
    "org.telegram.tgnet": {},
    "org.telegram.tgnet.tl": {},
    "java": {
        "jclass": lambda name: AndroidClass(str(name)),
        "dynamic_proxy": _dynamic_proxy,
        "jarray": lambda kind: (lambda values: _jarray(kind, values)),
        "cast": lambda kind, value: value,
        "jint": int,
        "jlong": int,
        "jboolean": bool,
        "jfloat": float,
        "jdouble": float,
    },
}

ROOTS = ("java", "android", "androidx", "org", "com", "kotlin", "dalvik",
         "de", "me", "io")


class _JavaPackage(type(sys)):
    def __getattr__(self, item):
        if item.startswith("__") and item.endswith("__") or not item[:1].isupper():
            raise AttributeError(item)
        import exd_index
        import exd_java
        name = self.__name__ + "." + item
        value = exd_java.lookup(name)
        if value is None:
            if exd_index.covers(name) and not exd_index.exists(name):
                raise AttributeError("class %s not found" % name)
            value = AndroidClass(name)
        setattr(self, item, value)
        return value


def java_class(name):
    import exd_index
    import exd_java
    name = str(name)
    found = exd_java.lookup(name)
    if found is not None:
        return found
    if exd_index.covers(name) and not exd_index.exists(name):
        import exd_context
        raise exd_context.ClassNotFoundException(name)
    return AndroidClass(name)


class _Finder(importlib.abc.MetaPathFinder, importlib.abc.Loader):
    def find_spec(self, fullname, path, target=None):
        root = fullname.split(".")[0]
        if root not in ROOTS:
            return None
        if fullname != root and root in ("com", "io", "me", "de") \
                and not fullname.startswith(
                    ("com.exteragram", "com.google.android", "com.chaquo",
                     "de.robv", "me.", "io.")):
            return None
        return importlib.machinery.ModuleSpec(fullname, self, is_package=True)

    def create_module(self, spec):
        module = _JavaPackage(spec.name)
        module.__path__ = []
        for key, value in SHIMS.get(spec.name, {}).items():
            setattr(module, key, value)
        return module

    def exec_module(self, module):
        pass


def install():
    if not any(isinstance(f, _Finder) for f in sys.meta_path):
        import android_views
        for module, shims in _widget_shims().items():
            SHIMS.setdefault(module, {}).update(shims)
        import tgnet_bridge
        tgnet_bridge.install(SHIMS)
        import exd_java
        import exd_java_more
        import exd_java_more2
        import exd_java_more3
        import exd_java_more4
        import exd_java_more5
        _Browser.Progress = exd_java_more5._BrowserProgress
        exd_java.install(SHIMS)
        import exd_android
        exd_android.install(SHIMS)
        import exd_xposed
        exd_xposed.install(SHIMS)
        import exd_webview
        exd_webview.install(SHIMS)
        import exd_context
        exd_context.install(SHIMS)
        import exd_pickers
        exd_pickers.install(SHIMS)
        import exd_misc
        exd_misc.install(SHIMS)
        import exd_view_ext
        exd_view_ext.install(SHIMS)
        import exd_player
        exd_player.install(SHIMS)
        import exd_profile
        exd_profile.install(SHIMS)
        import exd_fields
        exd_fields.install()
        import exd_database
        exd_database.install()
        import exd_system
        exd_system.install()
        import exd_more6
        exd_more6.install()
        import exd_more7
        exd_more7.install()
        import exd_more8
        exd_more8.install()
        import exd_gifts
        exd_gifts.install()
        import exd_more9
        exd_more9.install()
        import exd_more10
        exd_more10.install()
        SHIMS["java"]["jclass"] = java_class
        _attach_class_getters(exd_java)
        android = SHIMS.setdefault("org.telegram.messenger", {})["AndroidUtilities"]
        android.displaySize = android_views.displaySize
        android.density = android_views.density()
        import exd_more11
        exd_more11.install()
        import exd_absent
        exd_absent.mark()
        sys.meta_path.append(_Finder())
    if sys.platform == "win32" and "fcntl" not in sys.modules:
        sys.modules["fcntl"] = _fcntl_module()


def _fcntl_module():
    module = type(sys)("fcntl")
    for index, name in enumerate(
            ("LOCK_SH", "LOCK_EX", "LOCK_NB", "LOCK_UN", "F_GETFL", "F_SETFL",
             "F_GETFD", "F_SETFD", "FD_CLOEXEC")):
        setattr(module, name, 1 << index)
    module.flock = lambda *args, **kwargs: None
    module.lockf = lambda *args, **kwargs: None
    module.fcntl = lambda *args, **kwargs: 0
    module.ioctl = lambda *args, **kwargs: 0
    return module


# Send params

class SendMessageParams:
    def __init__(self, peer=None, message="", reply_to=0):
        self.peer = peer
        self.message = message
        self.caption = None
        self.entities = []
        self.replyToMsg = _reply_message(peer, reply_to) if reply_to else None
        self.replyToTopMsg = None
        self.replyQuote = None
        self.replyQuoteOffset = None
        self.replyQuoteLength = None
        self.replyMarkup = None
        self.params = None
        self.notify = True
        self.scheduleDate = 0
        self.searchLinks = True
        self.photo = None
        self.document = None
        self.path = None


def _reply_message(peer, ident):
    import exd_java
    dialog = to_dialog_id(peer)
    data = {}
    try:
        data = json.loads(_extera.message_info(dialog, int(ident)) or "{}")
    except (AttributeError, PermissionError, TypeError, ValueError):
        pass
    return exd_java.message_object(data or {"id": int(ident), "dialog_id": dialog}, 0)


# Formatting

def format_text(text, parse_mode):
    from text_formatting import parse_text
    mode = (parse_mode or "").lower()
    if mode not in ("html", "markdown"):
        return text, []
    key = "message"
    parsed = parse_text(str(text or ""), mode, is_caption=False)
    return parsed.get(key, str(text)), parsed.get("entities") or []


def to_dialog_id(peer):
    try:
        return int(peer)
    except Exception:
        value = getattr(peer, "user_id", None) or getattr(peer, "channel_id", None) \
            or getattr(peer, "chat_id", None)
        return int(value or 0)


def send(peer, text, parse_mode=None, reply_to=0):
    plain, entities = format_text(str(text or ""), parse_mode)
    _extera.send_message(
        to_dialog_id(peer), plain, json.dumps(entities), int(reply_to or 0))
