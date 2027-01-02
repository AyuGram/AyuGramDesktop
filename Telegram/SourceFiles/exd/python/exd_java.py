import base64 as _b64
import locale as _locale
import os
import random as _random
import struct
import threading
import time
import uuid as _uuid

import tl_runtime

_language = None


def set_language(code):
    global _language
    _language = (str(code or "").split("-")[0].split("_")[0].lower()) or None


def language():
    if _language:
        return _language
    try:
        name = (_locale.getlocale()[0] or "").lower()
    except Exception:
        name = ""
    for prefix, code in (("ru", "ru"), ("russian", "ru"), ("uk", "uk"), ("ukrainian", "uk"),
                         ("be", "be"), ("kk", "kk"), ("de", "de"), ("german", "de"),
                         ("es", "es"), ("spanish", "es"), ("fr", "fr"), ("french", "fr"),
                         ("it", "it"), ("pt", "pt"), ("tr", "tr"), ("pl", "pl")):
        if name.startswith(prefix):
            return code
    return "en"


class hybridmethod:
    def __init__(self, fn):
        self.fn = fn

    def __get__(self, obj, owner):
        target = obj if obj is not None else owner
        return lambda *args, **kwargs: self.fn(target, *args, **kwargs)


def _java_name_of(target):
    cls = target if isinstance(target, type) else type(target)
    for klass in getattr(cls, "__mro__", ()):
        value = klass.__dict__.get("_java_name")
        if isinstance(value, str):
            return value
    return cls.__name__


def _missing(name, types=()):
    import _compat
    owner, _, item = str(name).rpartition(".")
    return _compat.find_member(owner, item, types)


def _field_or_missing(cls, owner, name):
    if isinstance(cls, type):
        import inspect
        try:
            inspect.getattr_static(cls, name)
            return ShimField(cls, name)
        except AttributeError:
            pass
        if name in {field._method for field in shim_fields(cls)}:
            return ShimField(cls, name)
    import _compat
    return _compat.find_field(owner, name)


class JavaClassInfo:
    def __init__(self, name, python_class=None):
        self._name = name
        self._class = python_class

    def getName(self):
        return self._name

    def getSimpleName(self):
        return self._name.split(".")[-1].split("$")[-1]

    def getCanonicalName(self):
        return self._name.replace("$", ".")

    def isInstance(self, value):
        return self._class is not None and isinstance(value, self._class)

    def newInstance(self, *args):
        return self._class(*args) if self._class else None

    def getSuperclass(self):
        if self._class is None:
            return None
        for base in self._class.__mro__[1:]:
            name = base.__dict__.get("_java_name")
            if name and name != self._name:
                return JavaClassInfo(name, base)
        return None

    def getDeclaredMethods(self):
        return shim_methods(self._class, True)

    def getDeclaredFields(self):
        return shim_fields(self._class, declared=True)

    def getMethods(self):
        return shim_methods(self._class)

    def getFields(self):
        return shim_fields(self._class)

    def getDeclaredMethod(self, name, *args):
        return shim_method(self._class, name) or _missing("%s.%s" % (self._name, name))

    def getMethod(self, name, *args):
        return self.getDeclaredMethod(name, *args)

    def getDeclaredField(self, name):
        return _field_or_missing(self._class, self._name, name)

    def getField(self, name):
        return _field_or_missing(self._class, self._name, name)

    def getDeclaredConstructors(self):
        return [ShimConstructor(self._class)] if isinstance(self._class, type) else []

    def getConstructors(self):
        return self.getDeclaredConstructors()

    def getDeclaredConstructor(self, *args):
        if isinstance(self._class, type):
            return ShimConstructor(self._class)
        return _missing("%s.<init>" % self._name)

    def getConstructor(self, *args):
        return self.getDeclaredConstructor(*args)

    def isAssignableFrom(self, other):
        other_cls = getattr(other, "_class", other)
        return isinstance(self._class, type) and isinstance(other_cls, type) and issubclass(other_cls, self._class)

    def cast(self, value):
        return value

    def getModifiers(self):
        return 1

    def getClass(self):
        return self

    def isInterface(self):
        return False

    def isArray(self):
        return self._name.startswith("[") or self._name.endswith("[]")

    def getComponentType(self):
        if not self.isArray():
            return None
        component = self._name[1:] if self._name.startswith("[") else self._name[:-2]
        if component.startswith("L") and component.endswith(";"):
            component = component[1:-1].replace("/", ".")
        component = {"I": "int", "J": "long", "F": "float", "D": "double", "S": "short",
                     "B": "byte", "C": "char", "Z": "boolean"}.get(component, component)
        return _type_info(component)

    def getTypeName(self):
        return self.getComponentType().getTypeName() + "[]" if self.isArray() else self._name

    def getPackageName(self):
        return self._name.rpartition(".")[0]

    def getEnclosingClass(self):
        outer, separator, _ = self._name.rpartition("$")
        return _type_info(outer) if separator else None

    getDeclaringClass = getEnclosingClass

    def isMemberClass(self):
        return "$" in self._name and not self._name.rsplit("$", 1)[1].isdigit()

    def isAnonymousClass(self):
        return "$" in self._name and self._name.rsplit("$", 1)[1].isdigit()

    def isPrimitive(self):
        return self._name in ("int", "long", "boolean", "float", "double", "short", "byte", "char", "void")

    def getClassLoader(self):
        if self.isPrimitive():
            return None
        import exd_context
        return exd_context._LOADER

    def getInterfaces(self):
        if not isinstance(self._class, type):
            return []
        return [_type_info(cls) for cls in self._class.__bases__
                if cls is not object and vars(cls).get("_java_name") and
                (vars(cls).get("_exd_interface") or cls != self._class.__base__)]

    def equals(self, other):
        return isinstance(other, JavaClassInfo) and other._name == self._name

    def __eq__(self, other):
        if isinstance(other, JavaClassInfo):
            return other._name == self._name
        if isinstance(other, str):
            return other == self._name
        return isinstance(other, type) and other is self._class

    def __hash__(self):
        return hash(self._name)

    def __call__(self, *args, **kwargs):
        if self._class is None:
            raise TypeError("class %s is not available on desktop" % self._name)
        return self._class(*args, **kwargs)

    def __getattr__(self, item):
        if item.startswith("__") or self._class is None:
            raise AttributeError(item)
        return getattr(self._class, item)

    def __repr__(self):
        return "<class %s>" % self._name


class _LenientJavaMeta(type):
    def __getattr__(cls, item):
        if (item.startswith("__") and item.endswith("__")) or item == "_java_name" or item.startswith("_exd"):
            raise AttributeError(item)
        import _compat
        return _compat.member(_java_name_of(cls), item)


class JavaObject(metaclass=_LenientJavaMeta):
    def __getattr__(self, item):
        if item.startswith("__") and item.endswith("__"):
            raise AttributeError(item)
        import _compat
        raise _compat.absent(_java_name_of(self), item)

    @hybridmethod
    def getClass(target):
        cls = target if isinstance(target, type) else type(target)
        return JavaClassInfo(getattr(cls, "_java_name", cls.__name__), cls)

    @hybridmethod
    def isInstance(target, value):
        cls = target if isinstance(target, type) else type(target)
        return isinstance(value, str) if cls.__name__ == "String" else isinstance(value, cls)

    @hybridmethod
    def getDeclaredMethod(target, name, *args):
        cls = target if isinstance(target, type) else type(target)
        return shim_method(cls, name) or _missing("%s.%s" % (_java_name_of(target), name))

    @hybridmethod
    def getMethod(target, name, *args):
        cls = target if isinstance(target, type) else type(target)
        return shim_method(cls, name) or _missing("%s.%s" % (_java_name_of(target), name))

    @hybridmethod
    def getDeclaredField(target, name):
        cls = target if isinstance(target, type) else type(target)
        return _field_or_missing(cls, _java_name_of(target), name)

    @hybridmethod
    def getField(target, name):
        cls = target if isinstance(target, type) else type(target)
        return _field_or_missing(cls, _java_name_of(target), name)

    @hybridmethod
    def getDeclaredConstructor(target, *args):
        cls = target if isinstance(target, type) else type(target)
        return ShimConstructor(cls)

    @hybridmethod
    def getDeclaredConstructors(target):
        cls = target if isinstance(target, type) else type(target)
        return [ShimConstructor(cls)]

    @hybridmethod
    def getDeclaredMethods(target):
        return shim_methods(target if isinstance(target, type) else type(target), True)

    @hybridmethod
    def getMethods(target):
        return shim_methods(target if isinstance(target, type) else type(target))

    @hybridmethod
    def getDeclaredFields(target):
        return shim_fields(target if isinstance(target, type) else type(target))

    def hashCode(self):
        return hash(self) & 0x7FFFFFFF

    def equals(self, other):
        return self == other

    def toString(self):
        return str(self)


# Lang

class Object(JavaObject):
    _java_name = "java.lang.Object"


class Runnable(JavaObject):
    _java_name = "java.lang.Runnable"

    def __init__(self, fn=None):
        self._fn = fn

    def run(self):
        if self._fn:
            self._fn()


class Integer(JavaObject):
    _java_name = "java.lang.Integer"
    MAX_VALUE = 2147483647
    MIN_VALUE = -2147483648
    SIZE = 32
    TYPE = "int"

    def __new__(cls, value=0):
        return int(value)

    @staticmethod
    def valueOf(value, radix=10):
        return int(value, radix) if isinstance(value, str) else int(value)

    @staticmethod
    def parseInt(value, radix=10):
        return int(str(value).strip(), radix)

    @staticmethod
    def toString(value=0, radix=10):
        if radix == 16:
            return format(int(value) & 0xFFFFFFFF, "x") if int(value) < 0 else format(int(value), "x")
        return str(int(value))

    @staticmethod
    def toHexString(value):
        return format(int(value) & 0xFFFFFFFF, "x")

    @staticmethod
    def toBinaryString(value):
        return format(int(value) & 0xFFFFFFFF, "b")

    @staticmethod
    def compare(a, b):
        return (a > b) - (a < b)

    @staticmethod
    def max(a, b):
        return max(a, b)

    @staticmethod
    def min(a, b):
        return min(a, b)

    @staticmethod
    def signum(value):
        return (value > 0) - (value < 0)


class Long(Integer):
    _java_name = "java.lang.Long"
    MAX_VALUE = 9223372036854775807
    MIN_VALUE = -9223372036854775808
    SIZE = 64
    TYPE = "long"

    @staticmethod
    def parseLong(value, radix=10):
        return int(str(value).strip(), radix)

    @staticmethod
    def toHexString(value):
        return format(int(value) & 0xFFFFFFFFFFFFFFFF, "x")


class Short(Integer):
    _java_name = "java.lang.Short"
    TYPE = "short"


class Byte(Integer):
    _java_name = "java.lang.Byte"
    TYPE = "byte"


class Float(JavaObject):
    _java_name = "java.lang.Float"
    TYPE = "float"
    MAX_VALUE = 3.4028235e38
    MIN_VALUE = 1.4e-45

    def __new__(cls, value=0.0):
        return float(value)

    @staticmethod
    def valueOf(value):
        return float(value)

    @staticmethod
    def parseFloat(value):
        return float(str(value).strip())

    @staticmethod
    def compare(a, b):
        return (a > b) - (a < b)


class Double(Float):
    _java_name = "java.lang.Double"
    TYPE = "double"

    @staticmethod
    def parseDouble(value):
        return float(str(value).strip())


class Boolean(JavaObject):
    _java_name = "java.lang.Boolean"
    TRUE = True
    FALSE = False
    TYPE = "boolean"

    def __new__(cls, value=False):
        return bool(value)

    @staticmethod
    def valueOf(value):
        if isinstance(value, str):
            return value.strip().lower() == "true"
        return bool(value)

    @staticmethod
    def parseBoolean(value):
        return str(value).strip().lower() == "true"

    @staticmethod
    def toString(value=False):
        return "true" if value else "false"


class Character(JavaObject):
    _java_name = "java.lang.Character"
    TYPE = "char"

    @staticmethod
    def isDigit(c):
        return str(c).isdigit()

    @staticmethod
    def isLetter(c):
        return str(c).isalpha()

    @staticmethod
    def isLetterOrDigit(c):
        return str(c).isalnum()

    @staticmethod
    def isWhitespace(c):
        return str(c).isspace()

    @staticmethod
    def isUpperCase(c):
        return str(c).isupper()

    @staticmethod
    def isLowerCase(c):
        return str(c).islower()

    @staticmethod
    def toUpperCase(c):
        return str(c).upper()

    @staticmethod
    def toLowerCase(c):
        return str(c).lower()


class String(JavaObject):
    _java_name = "java.lang.String"
    CASE_INSENSITIVE_ORDER = None

    def __new__(cls, value="", *args):
        if isinstance(value, (bytes, bytearray)):
            encoding = args[0] if args and isinstance(args[0], str) else "utf-8"
            return bytes(value).decode(encoding, "replace")
        if isinstance(value, (list, tuple)):
            return "".join(str(c) for c in value)
        return str(value)

    @staticmethod
    def valueOf(value):
        if isinstance(value, bool):
            return "true" if value else "false"
        if value is None:
            return "null"
        return str(value)

    @staticmethod
    def format(pattern, *args):
        text = str(pattern)
        for spec in ("%d", "%s", "%f"):
            text = text.replace("%1$" + spec[1], spec)
        try:
            return text % tuple(args)
        except Exception:
            return text

    @staticmethod
    def join(separator, values):
        return str(separator).join(str(v) for v in values)


class StringBuilder(JavaObject):
    _java_name = "java.lang.StringBuilder"

    def __init__(self, value=""):
        self._parts = [str(value)] if value not in ("", None) and not isinstance(value, int) else []

    def append(self, value):
        self._parts.append("true" if value is True else "false" if value is False else str(value))
        return self

    def length(self):
        return len(self.toString())

    def setLength(self, size):
        text = self.toString()[:size]
        self._parts = [text]

    def insert(self, index, value):
        text = self.toString()
        self._parts = [text[:index] + str(value) + text[index:]]
        return self

    def reverse(self):
        self._parts = [self.toString()[::-1]]
        return self

    def toString(self):
        return "".join(self._parts)

    __str__ = toString


class System(JavaObject):
    _java_name = "java.lang.System"
    _start = time.monotonic()

    class out:
        @staticmethod
        def println(value=""):
            _log("System.out: %s" % value)

        print = println

    err = out

    @staticmethod
    def currentTimeMillis():
        return int(time.time() * 1000)

    @staticmethod
    def nanoTime():
        return time.monotonic_ns()

    @staticmethod
    def getProperty(name, default=None):
        values = {
            "os.name": "Windows" if os.name == "nt" else os.uname().sysname,
            "line.separator": "\n",
            "file.separator": os.sep,
            "user.language": language(),
            "java.vm.name": "exDesktop",
            "http.agent": "exDesktop",
        }
        values.update(System._properties)
        return values.get(str(name), default)

    _properties = {}

    @staticmethod
    def setProperty(name, value):
        previous = System.getProperty(name)
        System._properties[str(name)] = None if value is None else str(value)
        return previous

    @staticmethod
    def clearProperty(name):
        return System._properties.pop(str(name), None)

    @staticmethod
    def arraycopy(src, src_pos, dest, dest_pos, length):
        dest[dest_pos:dest_pos + length] = src[src_pos:src_pos + length]

    @staticmethod
    def gc():
        return None

    @staticmethod
    def exit(code=0):
        raise PermissionError("System.exit is not available to plugins")

    @staticmethod
    def identityHashCode(value):
        return id(value) & 0x7FFFFFFF


class Thread(JavaObject):
    _java_name = "java.lang.Thread"

    def __init__(self, target=None, name=None, *args):
        if isinstance(target, str) and name is None:
            target, name = None, target
        run = getattr(target, "run", target)
        self._target = run
        self._thread = threading.Thread(target=run or self.run, name=name, daemon=True)

    def start(self):
        self._thread.start()

    def run(self):
        target = self.__dict__.get("_target")
        if callable(target):
            return target()
        return None

    def join(self, timeout=None):
        self._thread.join(timeout / 1000 if timeout else None)

    def setDaemon(self, value):
        if not self._thread.is_alive():
            self._thread.daemon = bool(value)

    def setName(self, name):
        self._thread.name = str(name)

    def interrupt(self):
        self._interrupted = True

    def isInterrupted(self):
        return bool(self.__dict__.get("_interrupted"))

    def isAlive(self):
        return self._thread.is_alive()

    @staticmethod
    def sleep(millis, nanos=0):
        time.sleep(max(0, int(millis)) / 1000.0)

    @staticmethod
    def currentThread():
        return _CurrentThread()


class StackTraceElement(JavaObject):
    _java_name = "java.lang.StackTraceElement"

    def __init__(self, cls, method, file=None, line=-1):
        self._values = (str(cls), str(method), file, int(line))

    def getClassName(self):
        return self._values[0]

    def getMethodName(self):
        return self._values[1]

    def getFileName(self):
        return self._values[2]

    def getLineNumber(self):
        return self._values[3]

    def toString(self):
        return "%s.%s(%s:%d)" % self._values


class _CurrentThread(JavaObject):
    def getStackTrace(self):
        import sys
        result = []
        frame = sys._getframe(1)
        while frame is not None and len(result) < 64:
            code = frame.f_code
            result.append(StackTraceElement(frame.f_globals.get("__name__", ""), code.co_name,
                                            code.co_filename.replace("\\", "/").rpartition("/")[2], frame.f_lineno))
            frame = frame.f_back
        return result

    def getName(self):
        return threading.current_thread().name

    def getId(self):
        return threading.get_ident()

    def isInterrupted(self):
        return False


class Math(JavaObject):
    _java_name = "java.lang.Math"
    PI = 3.141592653589793
    E = 2.718281828459045

    @staticmethod
    def max(a, b):
        return max(a, b)

    @staticmethod
    def min(a, b):
        return min(a, b)

    @staticmethod
    def abs(a):
        return abs(a)

    @staticmethod
    def round(a):
        return int(a + 0.5) if a >= 0 else -int(-a + 0.5)

    @staticmethod
    def floor(a):
        import math
        return float(math.floor(a))

    @staticmethod
    def ceil(a):
        import math
        return float(math.ceil(a))

    @staticmethod
    def sqrt(a):
        import math
        return math.sqrt(a)

    @staticmethod
    def pow(a, b):
        return float(a) ** b

    @staticmethod
    def random():
        return _random.random()

    @staticmethod
    def sin(a):
        import math
        return math.sin(a)

    @staticmethod
    def cos(a):
        import math
        return math.cos(a)


def _is_java_class(obj):
    if isinstance(obj, JavaClassInfo):
        return True
    if isinstance(obj, type):
        return bool(getattr(obj, "_java_name", None)) or issubclass(obj, JavaObject)
    import _compat
    return isinstance(obj, _compat.AndroidClass)


class _ClassMeta(_LenientJavaMeta):
    def __instancecheck__(cls, obj):
        return _is_java_class(obj) or type.__instancecheck__(cls, obj)


class _ObjectMeta(_LenientJavaMeta):
    def __instancecheck__(cls, obj):
        if obj is None:
            return False
        return isinstance(obj, (JavaObject, JavaClassInfo, list, dict, str, int, float, bool, set))             or hasattr(type(obj), "_java_name") or type.__instancecheck__(cls, obj)


class JavaClass(JavaObject, metaclass=_ClassMeta):
    _java_name = "java.chaquopy.JavaClass"


class ChaquopyJavaObject(JavaObject, metaclass=_ObjectMeta):
    _java_name = "java.chaquopy.JavaObject"


class Class(JavaObject, metaclass=_ClassMeta):
    _java_name = "java.lang.Class"

    @staticmethod
    def forName(name, *args):
        found = lookup(str(name))
        if isinstance(found, type):
            return JavaClassInfo(getattr(found, "_java_name", str(name)), found)
        if found is not None:
            return found
        import _compat
        return _compat.java_class(name)


# Util

def _functional(fn, method, *args):
    callback = fn if callable(fn) else getattr(fn, method)
    return callback(*args)


def _copy_array(values, target):
    items = list(values)
    if target is None or len(target) < len(items):
        return items
    for index, value in enumerate(items):
        target[index] = value
    if len(target) > len(items):
        target[len(items)] = None
    return target


class ArrayList(tl_runtime.ArrayList, JavaObject):
    _java_name = "java.util.ArrayList"

    def __init__(self, values=None):
        super().__init__(() if values is None or isinstance(values, int) else values)

    def addAll(self, *args):
        index, values = (len(self), args[0]) if len(args) == 1 else args
        if not 0 <= index <= len(self):
            raise IndexError(index)
        values = list(values)
        self[index:index] = values
        return bool(values)

    def lastIndexOf(self, value):
        return next((i for i in reversed(range(len(self))) if self[i] == value), -1)

    def clone(self):
        return type(self)(self)

    def toArray(self, target=None):
        return _copy_array(self, target)

    def containsAll(self, values):
        return all(v in self for v in values)

    def removeIf(self, predicate):
        before = len(self)
        self[:] = [v for v in self if not _functional(predicate, "test", v)]
        return len(self) != before

    def removeAll(self, values):
        return self.removeIf(lambda v: v in values)

    def retainAll(self, values):
        return self.removeIf(lambda v: v not in values)

    def replaceAll(self, operator):
        self[:] = [_functional(operator, "apply", v) for v in self]

    def forEach(self, action):
        for value in self:
            _functional(action, "accept", value)

    def sort(self, comparator=None, **kwargs):
        if comparator is not None:
            import functools
            kwargs["key"] = functools.cmp_to_key(lambda a, b: _functional(comparator, "compare", a, b))
        list.sort(self, **kwargs)

    def listIterator(self, index=0):
        return _Iterator(self, index, mutable=True)

    def remove(self, value):
        if isinstance(value, int) and not isinstance(value, bool) and 0 <= value < len(self):
            return self.pop(value)
        try:
            list.remove(self, value)
            return True
        except ValueError:
            return False

    def indexOf(self, value):
        try:
            return self.index(value)
        except ValueError:
            return -1

    def iterator(self):
        return self.listIterator()

    def stream(self):
        return list(self)


LinkedList = ArrayList
Vector = ArrayList
CopyOnWriteArrayList = ArrayList


class _Iterator:
    def __init__(self, values, index=0, mutable=False):
        if not 0 <= index <= len(values):
            raise IndexError(index)
        self._values = values
        self._index = index
        self._last = None
        self._mutable = mutable

    def hasNext(self):
        return self._index < len(self._values)

    def hasPrevious(self):
        return self._index > 0

    def nextIndex(self):
        return self._index

    def previousIndex(self):
        return self._index - 1

    def next(self):
        if not self.hasNext():
            raise StopIteration
        self._last = self._index
        self._index += 1
        return self._values[self._last]

    def previous(self):
        if not self.hasPrevious():
            raise StopIteration
        self._index -= 1
        self._last = self._index
        return self._values[self._index]

    def remove(self):
        if not self._mutable or self._last is None:
            raise RuntimeError("No mutable current element")
        del self._values[self._last]
        if self._last < self._index:
            self._index -= 1
        self._last = None

    def set(self, value):
        if not self._mutable or self._last is None:
            raise RuntimeError("No mutable current element")
        self._values[self._last] = value

    def add(self, value):
        if not self._mutable:
            raise RuntimeError("Read-only iterator")
        self._values.insert(self._index, value)
        self._index += 1
        self._last = None

    def forEachRemaining(self, consumer):
        for item in self:
            _functional(consumer, "accept", item)

    def __iter__(self):
        return self

    __next__ = next


class _Entry:
    def __init__(self, key, value, mapping=None):
        self._key = key
        self._value = value
        self._mapping = mapping

    def getKey(self):
        return self._key

    def getValue(self):
        return self._mapping.get(self._key, self._value) if self._mapping is not None else self._value

    def setValue(self, value):
        previous = self.getValue()
        self._value = value
        if self._mapping is not None:
            self._mapping[self._key] = value
        return previous


class _MapValues:
    def __init__(self, mapping):
        self._mapping = mapping

    def __iter__(self):
        return iter(dict.values(self._mapping))

    def __len__(self):
        return len(self._mapping)

    def size(self):
        return len(self)

    def isEmpty(self):
        return not self._mapping

    def contains(self, value):
        return value in self

    def iterator(self):
        return _Iterator(list(self))

    def toArray(self, target=None):
        if target is None or len(target) < len(self):
            return list(self)
        for index, value in enumerate(self):
            target[index] = value
        if len(target) > len(self):
            target[len(self)] = None
        return target

    def remove(self, value):
        for key, item in self._mapping.items():
            if item == value:
                del self._mapping[key]
                return True
        return False

    def clear(self):
        self._mapping.clear()


class HashMap(dict, JavaObject):
    _java_name = "java.util.HashMap"

    @staticmethod
    def newKeySet(*args):
        return HashSet()

    def __init__(self, values=None):
        super().__init__(values if isinstance(values, dict) else {})

    def put(self, key, value):
        old = dict.get(self, key)
        self[key] = value
        return old

    def get(self, key, default=None):
        return dict.get(self, key, default)

    def getOrDefault(self, key, default):
        return dict.get(self, key, default)

    def containsKey(self, key):
        return key in self

    def containsValue(self, value):
        return value in self.values()

    def remove(self, key, *expected):
        if expected:
            if key not in self or self[key] != expected[0]:
                return False
            del self[key]
            return True
        return self.pop(key, None)

    def size(self):
        return len(self)

    def isEmpty(self):
        return len(self) == 0

    def keySet(self):
        return HashSet(self.keys())

    def values(self):
        return _MapValues(self)

    def entrySet(self):
        return ArrayList([_Entry(k, v, self) for k, v in self.items()])

    def putAll(self, other):
        self.update(other)

    def putIfAbsent(self, key, value):
        old = self.get(key)
        if old is None:
            self[key] = value
        return old

    def replace(self, key, *args):
        if len(args) == 2:
            if key not in self or self[key] != args[0]:
                return False
            self[key] = args[1]
            return True
        return self.put(key, args[0]) if key in self else None

    def compute(self, key, fn):
        value = _functional(fn, "apply", key, self.get(key))
        if value is None:
            self.pop(key, None)
        else:
            self[key] = value
        return value

    def computeIfAbsent(self, key, fn):
        if self.get(key) is None:
            value = _functional(fn, "apply", key)
            if value is not None:
                self[key] = value
        return self.get(key)

    def computeIfPresent(self, key, fn):
        return self.compute(key, fn) if self.get(key) is not None else None

    def merge(self, key, value, fn):
        if self.get(key) is None:
            self[key] = value
            return value
        return self.compute(key, lambda k, old: _functional(fn, "apply", old, value))

    def forEach(self, action):
        for key, value in self.items():
            _functional(action, "accept", key, value)

    def replaceAll(self, fn):
        for key, value in self.items():
            self[key] = _functional(fn, "apply", key, value)

    def clone(self):
        return type(self)(self)


LinkedHashMap = HashMap
TreeMap = HashMap
ConcurrentHashMap = HashMap
Hashtable = HashMap


class HashSet(set, JavaObject):
    _java_name = "java.util.HashSet"

    def __init__(self, values=None):
        super().__init__(values if values is not None and not isinstance(values, int) else ())

    def toArray(self, *args):
        return list(self)

    def add(self, value):
        if value in self:
            return False
        set.add(self, value)
        return True

    def contains(self, value):
        return value in self

    def remove(self, value):
        if value in self:
            set.discard(self, value)
            return True
        return False

    def size(self):
        return len(self)

    def isEmpty(self):
        return len(self) == 0

    def iterator(self):
        return _Iterator(list(self))

    def addAll(self, values):
        size = len(self)
        self.update(values)
        return size != len(self)

    def removeAll(self, values):
        size = len(self)
        self.difference_update(values)
        return size != len(self)

    def retainAll(self, values):
        size = len(self)
        self.intersection_update(values)
        return size != len(self)

    def containsAll(self, values):
        return self.issuperset(values)

    def clone(self):
        return type(self)(self)


LinkedHashSet = HashSet
TreeSet = HashSet


class Locale(JavaObject):
    _java_name = "java.util.Locale"

    def __init__(self, language_code="en", country="", variant=""):
        self._language = str(language_code or "en").lower()
        self._country = str(country or "").upper()

    def getLanguage(self):
        return self._language

    def getCountry(self):
        return self._country

    def getDisplayLanguage(self, *args):
        return self._language

    def toLanguageTag(self):
        return self._language + ("-" + self._country if self._country else "")

    def toString(self):
        return self._language + ("_" + self._country if self._country else "")

    __str__ = toString

    @staticmethod
    def getDefault():
        return Locale(language())

    @staticmethod
    def forLanguageTag(tag):
        parts = str(tag).replace("_", "-").split("-")
        return Locale(parts[0], parts[1] if len(parts) > 1 else "")


Locale.ENGLISH = Locale("en")
Locale.US = Locale("en", "US")
Locale.ROOT = Locale("")
Locale.GERMAN = Locale("de")
Locale.FRENCH = Locale("fr")


class Date(JavaObject):
    _java_name = "java.util.Date"

    def __init__(self, millis=None):
        self._millis = int(time.time() * 1000) if millis is None else int(millis)

    def getTime(self):
        return self._millis

    def toString(self):
        return time.strftime("%a %b %d %H:%M:%S %Y", time.localtime(self._millis / 1000))

    __str__ = toString


class Calendar(JavaObject):
    _java_name = "java.util.Calendar"
    ERA, YEAR, MONTH, WEEK_OF_YEAR, WEEK_OF_MONTH, DATE, DAY_OF_MONTH, DAY_OF_YEAR, DAY_OF_WEEK = 0, 1, 2, 3, 4, 5, 5, 6, 7
    AM_PM, HOUR, HOUR_OF_DAY, MINUTE, SECOND, MILLISECOND = 9, 10, 11, 12, 13, 14
    SUNDAY, MONDAY, TUESDAY, WEDNESDAY, THURSDAY, FRIDAY, SATURDAY = 1, 2, 3, 4, 5, 6, 7

    def __init__(self, millis=None):
        self._millis = int(time.time() * 1000) if millis is None else int(millis)

    @staticmethod
    def getInstance(*args):
        return Calendar()

    def _parts(self):
        import datetime
        return datetime.datetime.fromtimestamp(self._millis / 1000)

    def get(self, field):
        value = self._parts()
        if field == 1:
            return value.year
        if field == 2:
            return value.month - 1
        if field == 5:
            return value.day
        if field == 6:
            return value.timetuple().tm_yday
        if field == 7:
            return (value.isoweekday() % 7) + 1
        if field == 10:
            return value.hour % 12
        if field == 11:
            return value.hour
        if field == 12:
            return value.minute
        if field == 13:
            return value.second
        if field == 14:
            return value.microsecond // 1000
        if field == 9:
            return 0 if value.hour < 12 else 1
        if field == 3:
            return value.isocalendar()[1]
        return 0

    def set(self, *args):
        import datetime
        value = self._parts()
        if len(args) == 2:
            field, amount = args
            names = {1: "year", 2: "month", 5: "day", 11: "hour", 12: "minute", 13: "second"}
            if field in names:
                amount = amount + 1 if field == 2 else amount
                value = value.replace(**{names[field]: int(amount)})
            elif field == 14:
                value = value.replace(microsecond=int(amount) * 1000)
        elif len(args) >= 3:
            parts = list(args) + [0] * (6 - len(args))
            value = datetime.datetime(int(parts[0]), int(parts[1]) + 1, int(parts[2]), int(parts[3]),
                                      int(parts[4]), int(parts[5]))
        self._millis = int(value.timestamp() * 1000)

    def add(self, field, amount):
        seconds = {5: 86400, 6: 86400, 7: 86400, 3: 604800, 4: 604800, 11: 3600, 10: 3600, 12: 60, 13: 1}
        if field in seconds:
            self._millis += int(amount) * seconds[field] * 1000
        elif field == 14:
            self._millis += int(amount)
        elif field in (1, 2):
            value = self._parts()
            months = value.month - 1 + int(amount) * (12 if field == 1 else 1)
            year = value.year + months // 12
            import calendar as _calendar
            day = min(value.day, _calendar.monthrange(year, months % 12 + 1)[1])
            self._millis = int(value.replace(year=year, month=months % 12 + 1, day=day).timestamp() * 1000)

    def getTimeInMillis(self):
        return self._millis

    def setTimeInMillis(self, millis):
        self._millis = int(millis)

    def getTime(self):
        return Date(self._millis)

    def setTime(self, date):
        self._millis = int(date.getTime() if hasattr(date, "getTime") else date)


class Random(JavaObject):
    _java_name = "java.util.Random"

    def __init__(self, seed=None):
        self._random = _random.Random(seed)

    def nextInt(self, bound=None):
        if bound is None:
            return self._random.randint(-2147483648, 2147483647)
        return self._random.randrange(int(bound))

    def nextLong(self):
        return self._random.randint(-(1 << 63), (1 << 63) - 1)

    def nextBoolean(self):
        return self._random.random() < 0.5

    def nextFloat(self):
        return self._random.random()

    def nextDouble(self):
        return self._random.random()


class UUID(JavaObject):
    _java_name = "java.util.UUID"

    def __init__(self, value=None):
        self._value = value or _uuid.uuid4()

    @staticmethod
    def randomUUID():
        return UUID()

    @staticmethod
    def fromString(text):
        return UUID(_uuid.UUID(str(text)))

    def toString(self):
        return str(self._value)

    __str__ = toString


class Collections(JavaObject):
    _java_name = "java.util.Collections"

    @staticmethod
    def newSetFromMap(mapping=None):
        return HashSet()

    @staticmethod
    def emptyList():
        return ArrayList()

    @staticmethod
    def emptyMap():
        return HashMap()

    @staticmethod
    def singletonList(value):
        return ArrayList([value])

    @staticmethod
    def sort(values, comparator=None):
        if comparator is None:
            values.sort()
        else:
            import functools
            compare = getattr(comparator, "compare", comparator)
            values.sort(key=functools.cmp_to_key(compare))

    @staticmethod
    def reverse(values):
        values.reverse()

    @staticmethod
    def shuffle(values):
        _random.shuffle(values)

    @staticmethod
    def unmodifiableList(values):
        return ArrayList(values)

    @staticmethod
    def synchronizedList(values):
        return values

    @staticmethod
    def synchronizedMap(values):
        return values


class Arrays(JavaObject):
    _java_name = "java.util.Arrays"

    @staticmethod
    def asList(*values):
        if len(values) == 1 and isinstance(values[0], (list, tuple)):
            return ArrayList(list(values[0]))
        return ArrayList(list(values))

    @staticmethod
    def toString(values):
        return "[" + ", ".join(str(v) for v in values) + "]"

    @staticmethod
    def fill(values, value):
        for i in range(len(values)):
            values[i] = value

    @staticmethod
    def copyOf(values, length):
        result = list(values[:length])
        result += [0] * (length - len(result))
        return result

    @staticmethod
    def sort(values):
        values.sort()


# IO

class File(JavaObject):
    _java_name = "java.io.File"
    separator = os.sep
    pathSeparator = os.pathsep

    def __init__(self, parent, child=None):
        base = parent.getPath() if isinstance(parent, File) else os.fspath(parent) if parent is not None else ""
        self._path = os.path.join(base, str(child)) if child is not None else str(base)

    def __fspath__(self):
        return self._path

    def getPath(self):
        return self._path

    def getAbsolutePath(self):
        return os.path.abspath(self._path)

    def getCanonicalPath(self):
        return os.path.realpath(self._path)

    def getAbsoluteFile(self):
        return File(self.getAbsolutePath())

    def getName(self):
        return os.path.basename(self._path)

    def getParent(self):
        return os.path.dirname(self._path)

    def getParentFile(self):
        return File(os.path.dirname(self._path))

    def exists(self):
        return os.path.exists(self._path)

    def isFile(self):
        return os.path.isfile(self._path)

    def isDirectory(self):
        return os.path.isdir(self._path)

    def canRead(self):
        return os.access(self._path, os.R_OK)

    def canWrite(self):
        return os.access(self._path, os.W_OK)

    def length(self):
        try:
            return os.path.getsize(self._path)
        except OSError:
            return 0

    def lastModified(self):
        try:
            return int(os.path.getmtime(self._path) * 1000)
        except OSError:
            return 0

    def mkdirs(self):
        try:
            os.makedirs(self._path, exist_ok=True)
            return True
        except OSError:
            return False

    def mkdir(self):
        try:
            os.mkdir(self._path)
            return True
        except OSError:
            return False

    def delete(self):
        try:
            if os.path.isdir(self._path):
                os.rmdir(self._path)
            else:
                os.remove(self._path)
            return True
        except OSError:
            return False

    def createNewFile(self):
        if os.path.exists(self._path):
            return False
        with open(self._path, "w"):
            pass
        return True

    def renameTo(self, other):
        try:
            os.replace(self._path, os.fspath(other))
            return True
        except OSError:
            return False

    def list(self):
        try:
            return os.listdir(self._path)
        except OSError:
            return None

    def listFiles(self, *args):
        names = self.list()
        if names is None:
            return None
        return [File(self._path, name) for name in names]

    def toURI(self):
        return "file:///" + self.getAbsolutePath().replace(os.sep, "/")

    def toString(self):
        return self._path

    __str__ = toString

    def __eq__(self, other):
        return isinstance(other, File) and os.path.normcase(self.getAbsolutePath()) == os.path.normcase(other.getAbsolutePath())

    def __hash__(self):
        return hash(os.path.normcase(self.getAbsolutePath()))


# Nio

class ByteOrder(JavaObject):
    _java_name = "java.nio.ByteOrder"

    def __init__(self, name):
        self._name = name

    def toString(self):
        return self._name

    @staticmethod
    def nativeOrder():
        return ByteOrder.LITTLE_ENDIAN


ByteOrder.BIG_ENDIAN = ByteOrder("BIG_ENDIAN")
ByteOrder.LITTLE_ENDIAN = ByteOrder("LITTLE_ENDIAN")


class ByteBuffer(JavaObject):
    _java_name = "java.nio.ByteBuffer"

    def __init__(self, data):
        self._data = bytearray(data)
        self._position = 0
        self._limit = len(self._data)
        self._order = ">"

    @staticmethod
    def wrap(data, offset=0, length=None):
        buffer = ByteBuffer(bytes(data))
        buffer._position = int(offset)
        if length is not None:
            buffer._limit = int(offset) + int(length)
        return buffer

    @staticmethod
    def allocate(size):
        return ByteBuffer(bytes(int(size)))

    allocateDirect = allocate

    def order(self, value=None):
        if value is None:
            return ByteOrder.BIG_ENDIAN if self._order == ">" else ByteOrder.LITTLE_ENDIAN
        self._order = "<" if value is ByteOrder.LITTLE_ENDIAN else ">"
        return self

    def _read(self, fmt, index=None):
        size = struct.calcsize(fmt)
        start = self._position if index is None else int(index)
        value = struct.unpack_from(self._order + fmt, self._data, start)[0]
        if index is None:
            self._position += size
        return value

    def _write(self, fmt, value, index=None):
        size = struct.calcsize(fmt)
        start = self._position if index is None else int(index)
        struct.pack_into(self._order + fmt, self._data, start, value)
        if index is None:
            self._position += size
        return self

    def get(self, index=None, offset=0, length=None):
        if isinstance(index, (bytearray, list)):
            for i in range(int(offset), len(index) if length is None else int(offset) + int(length)):
                value = self._read("b")
                index[i] = value & 0xFF if isinstance(index, bytearray) else value
            return self
        return self._read("b", index)

    def getInt(self, index=None):
        return self._read("i", index)

    def getLong(self, index=None):
        return self._read("q", index)

    def getShort(self, index=None):
        return self._read("h", index)

    def getFloat(self, index=None):
        return self._read("f", index)

    def getDouble(self, index=None):
        return self._read("d", index)

    def put(self, value, *args):
        if isinstance(value, (bytes, bytearray, list)):
            data = bytes(bytearray(v & 0xFF for v in value)) if isinstance(value, list) else bytes(value)
            if len(args) == 2:
                data = data[int(args[0]):int(args[0]) + int(args[1])]
            self._data[self._position:self._position + len(data)] = data
            self._position += len(data)
            return self
        return self._write("b", ((int(value) + 128) % 256) - 128)

    def putInt(self, value, *args):
        return self._write("i", int(value))

    def putLong(self, value, *args):
        return self._write("q", int(value))

    def putShort(self, value, *args):
        return self._write("h", int(value))

    def putFloat(self, value, *args):
        return self._write("f", float(value))

    def putDouble(self, value, *args):
        return self._write("d", float(value))

    def array(self):
        return bytes(self._data)

    def position(self, value=None):
        if value is None:
            return self._position
        self._position = int(value)
        return self

    def limit(self, value=None):
        if value is None:
            return self._limit
        self._limit = int(value)
        return self

    def capacity(self):
        return len(self._data)

    def remaining(self):
        return self._limit - self._position

    def hasRemaining(self):
        return self._position < self._limit

    def flip(self):
        self._limit = self._position
        self._position = 0
        return self

    def rewind(self):
        self._position = 0
        return self

    def clear(self):
        self._position = 0
        self._limit = len(self._data)
        return self


# Android

class Color(JavaObject):
    _java_name = "android.graphics.Color"
    BLACK = -16777216
    DKGRAY = -12303292
    GRAY = -7829368
    LTGRAY = -3355444
    WHITE = -1
    RED = -65536
    GREEN = -16711936
    BLUE = -16776961
    YELLOW = -256
    CYAN = -16711681
    MAGENTA = -65281
    TRANSPARENT = 0
    _names = {"black": BLACK, "white": WHITE, "red": RED, "green": GREEN, "blue": BLUE,
              "yellow": YELLOW, "cyan": CYAN, "magenta": MAGENTA, "gray": GRAY, "grey": GRAY,
              "darkgray": DKGRAY, "lightgray": LTGRAY, "transparent": TRANSPARENT}

    @staticmethod
    def _signed(value):
        value &= 0xFFFFFFFF
        return value - (1 << 32) if value >= (1 << 31) else value

    @staticmethod
    def argb(a, r, g, b):
        if isinstance(a, float):
            a, r, g, b = (int(round(x * 255)) for x in (a, r, g, b))
        return Color._signed((int(a) & 255) << 24 | (int(r) & 255) << 16 | (int(g) & 255) << 8 | (int(b) & 255))

    @staticmethod
    def rgb(r, g, b):
        return Color.argb(255, r, g, b)

    @staticmethod
    def alpha(color):
        return (int(color) >> 24) & 255

    @staticmethod
    def red(color):
        return (int(color) >> 16) & 255

    @staticmethod
    def green(color):
        return (int(color) >> 8) & 255

    @staticmethod
    def blue(color):
        return int(color) & 255

    @staticmethod
    def parseColor(text):
        value = str(text).strip()
        if value.startswith("#"):
            digits = value[1:]
            if len(digits) == 6:
                return Color._signed(0xFF000000 | int(digits, 16))
            if len(digits) == 8:
                return Color._signed(int(digits, 16))
            if len(digits) == 3:
                r, g, b = (int(c * 2, 16) for c in digits)
                return Color.rgb(r, g, b)
            raise ValueError("Unknown color")
        lowered = value.lower()
        if lowered in Color._names:
            return Color._names[lowered]
        raise ValueError("Unknown color")

    @staticmethod
    def valueOf(color):
        return int(color)

    @staticmethod
    def luminance(color):
        r, g, b = Color.red(color) / 255, Color.green(color) / 255, Color.blue(color) / 255
        return 0.2126 * r + 0.7152 * g + 0.0722 * b

    @staticmethod
    def colorToHSV(color, hsv):
        import colorsys
        h, s, v = colorsys.rgb_to_hsv(Color.red(color) / 255, Color.green(color) / 255, Color.blue(color) / 255)
        hsv[0], hsv[1], hsv[2] = h * 360, s, v

    @staticmethod
    def HSVToColor(*args):
        import colorsys
        alpha, hsv = (255, args[0]) if len(args) == 1 else (args[0], args[1])
        r, g, b = colorsys.hsv_to_rgb(hsv[0] / 360, hsv[1], hsv[2])
        return Color.argb(alpha, int(r * 255), int(g * 255), int(b * 255))


class _BuildVersion(JavaObject):
    _java_name = "android.os.Build$VERSION"
    SDK_INT = 34
    RELEASE = "14"
    CODENAME = "REL"
    INCREMENTAL = "exdesktop"


class _BuildCodes(JavaObject):
    _java_name = "android.os.Build$VERSION_CODES"
    LOLLIPOP = 21
    M = 23
    N = 24
    O = 26
    P = 28
    Q = 29
    R = 30
    S = 31
    TIRAMISU = 33
    UPSIDE_DOWN_CAKE = 34


class Build(JavaObject):
    _java_name = "android.os.Build"
    VERSION = _BuildVersion
    VERSION_CODES = _BuildCodes
    MODEL = "exDesktop"
    MANUFACTURER = "exDesktop"
    BRAND = "exDesktop"
    DEVICE = "desktop"
    PRODUCT = "exDesktop"
    HARDWARE = "desktop"
    BOARD = "desktop"
    FINGERPRINT = "exDesktop/desktop"
    SUPPORTED_ABIS = ["x86_64"]
    SUPPORTED_32_BIT_ABIS = []
    SUPPORTED_64_BIT_ABIS = ["x86_64"]
    CPU_ABI = "x86_64"
    CPU_ABI2 = ""
    SOC_MODEL = "desktop"
    SOC_MANUFACTURER = "exDesktop"
    ID = "exDesktop"
    TYPE = "user"
    TAGS = "release-keys"
    USER = "exdesktop"
    HOST = "exdesktop"
    DISPLAY = "exDesktop"
    BOOTLOADER = "unknown"
    RADIO = "unknown"
    SERIAL = "unknown"


class Looper(JavaObject):
    _java_name = "android.os.Looper"
    _main = None

    @staticmethod
    def getMainLooper():
        if Looper._main is None:
            Looper._main = Looper()
        return Looper._main

    @staticmethod
    def myLooper():
        if threading.current_thread() is threading.main_thread():
            return Looper.getMainLooper()
        return None

    @staticmethod
    def prepare():
        return None

    def getThread(self):
        return _CurrentThread()


class Handler(JavaObject):
    _java_name = "android.os.Handler"

    def __init__(self, looper=None, callback=None):
        self._callback = callback
        self._queue()

    def _queue(self):
        values = self.__dict__
        if "_pending" not in values:
            values["_pending"] = []
            values["_lock"] = threading.Lock()
        return values["_pending"], values["_lock"]

    def post(self, runnable):
        return self.postDelayed(runnable, 0)

    def postAtFrontOfQueue(self, runnable):
        return self.postDelayed(runnable, 0)

    def postDelayed(self, runnable, delay=0, *args):
        import android_utils
        if not isinstance(delay, (int, float)) and args:
            delay = args[0]
        run = getattr(runnable, "run", runnable)
        pending, lock = self._queue()
        entry = [runnable, False]
        with lock:
            pending.append(entry)

        def fire():
            with lock:
                if entry in pending:
                    pending.remove(entry)
            if not entry[1]:
                run()

        android_utils.run_on_ui_thread(fire, int(delay or 0))
        return True

    def removeCallbacks(self, runnable=None, *args):
        pending, lock = self._queue()
        with lock:
            for entry in list(pending):
                if runnable is None or entry[0] is runnable or entry[0] == runnable:
                    entry[1] = True
                    pending.remove(entry)
        return None

    def removeCallbacksAndMessages(self, token=None, *args):
        pending, lock = self._queue()
        with lock:
            for entry in pending:
                entry[1] = True
            pending.clear()
        return None

    def hasCallbacks(self, runnable):
        pending, lock = self._queue()
        with lock:
            return any(entry[0] is runnable for entry in pending)

    def sendEmptyMessage(self, *args):
        return True


class Bundle(HashMap):
    _java_name = "android.os.Bundle"

    def getBoolean(self, key, default=False):
        value = self.get(key)
        return value if isinstance(value, bool) else default

    def getInt(self, key, default=0):
        value = self.get(key)
        return value if type(value) is int else default

    getLong = getInt

    def getString(self, key, default=None):
        value = self.get(key)
        return value if isinstance(value, str) else default

    def __getattr__(self, item):
        import exd_index
        if exd_index.methods("android.os.Bundle", item) is None:
            raise AttributeError(item)
        if item.startswith("put"):
            return lambda key, value=None: self.put(key, value)
        if item.startswith("get"):
            return lambda key, default=None: dict.get(self, key, default)
        raise AttributeError(item)


class SystemClock(JavaObject):
    _java_name = "android.os.SystemClock"

    @staticmethod
    def elapsedRealtime():
        return int(time.monotonic() * 1000)

    @staticmethod
    def uptimeMillis():
        return int(time.monotonic() * 1000)

    @staticmethod
    def sleep(millis):
        time.sleep(millis / 1000)


class TypedValue(JavaObject):
    _java_name = "android.util.TypedValue"
    COMPLEX_UNIT_PX = 0
    COMPLEX_UNIT_DIP = 1
    COMPLEX_UNIT_SP = 2
    COMPLEX_UNIT_PT = 3
    COMPLEX_UNIT_IN = 4
    COMPLEX_UNIT_MM = 5

    @staticmethod
    def applyDimension(unit, value, metrics=None):
        try:
            import android_views
            density = float(android_views.density())
        except Exception:
            density = 1.0
        if unit in (1, 2):
            return float(value) * density
        if unit == 3:
            return float(value) * density * 160 / 72
        if unit == 4:
            return float(value) * density * 160
        if unit == 5:
            return float(value) * density * 160 / 25.4
        return float(value)


class MotionEvent(JavaObject):
    _java_name = "android.view.MotionEvent"
    ACTION_DOWN = 0
    ACTION_UP = 1
    ACTION_MOVE = 2
    ACTION_CANCEL = 3
    ACTION_OUTSIDE = 4
    ACTION_POINTER_DOWN = 5
    ACTION_POINTER_UP = 6
    ACTION_HOVER_MOVE = 7
    ACTION_SCROLL = 8
    ACTION_HOVER_ENTER = 9
    ACTION_HOVER_EXIT = 10
    ACTION_MASK = 255

    def __init__(self, action=0, x=0.0, y=0.0, down_time=0, event_time=0, meta_state=0):
        self._action = int(action)
        self._x = float(x)
        self._y = float(y)
        self._down = int(down_time)
        self._time = int(event_time)
        self._meta = int(meta_state)

    @staticmethod
    def obtain(down_time=0, event_time=0, action=0, x=0.0, y=0.0, *args):
        if isinstance(down_time, MotionEvent):
            source = down_time
            copy = MotionEvent(source._action, source._x, source._y, source._down, source._time, source._meta)
            copy._raw = (source.getRawX(), source.getRawY())
            return copy
        meta = args[-1] if args and isinstance(args[-1], int) else 0
        return MotionEvent(action, x, y, down_time, event_time, meta)

    def getAction(self):
        return self._action

    def getActionMasked(self):
        return self._action & 255

    def getActionIndex(self):
        return (self._action >> 8) & 255

    def getX(self, *args):
        return self._x

    def getY(self, *args):
        return self._y

    def getRawX(self, *args):
        return self.__dict__.get("_raw", (self._x, self._y))[0]

    def getRawY(self, *args):
        return self.__dict__.get("_raw", (self._x, self._y))[1]

    def getDownTime(self):
        return self._down

    def getEventTime(self):
        return self._time

    def getMetaState(self):
        return self._meta

    def getPointerCount(self):
        return 1

    def getPointerId(self, index=0):
        return 0

    def setAction(self, action):
        self._action = int(action)

    def setLocation(self, x, y):
        self._x, self._y = float(x), float(y)

    def offsetLocation(self, dx, dy):
        self._x += float(dx)
        self._y += float(dy)

    def recycle(self):
        return None


class Log(JavaObject):
    _java_name = "android.util.Log"

    @staticmethod
    def _write(level, tag, message, *args):
        _log("%s/%s: %s" % (level, tag, message))
        return 0

    @staticmethod
    def d(tag, message="", *args):
        return Log._write("D", tag, message)

    @staticmethod
    def i(tag, message="", *args):
        return Log._write("I", tag, message)

    @staticmethod
    def w(tag, message="", *args):
        return Log._write("W", tag, message)

    @staticmethod
    def e(tag, message="", *args):
        return Log._write("E", tag, message)

    @staticmethod
    def v(tag, message="", *args):
        return Log._write("V", tag, message)


class Base64(JavaObject):
    _java_name = "android.util.Base64"
    DEFAULT = 0
    NO_PADDING = 1
    NO_WRAP = 2
    CRLF = 4
    URL_SAFE = 8
    NO_CLOSE = 16

    @staticmethod
    def encodeToString(data, flags=0, *args):
        raw = bytes(data) if not isinstance(data, str) else data.encode()
        text = (_b64.urlsafe_b64encode if flags & 8 else _b64.b64encode)(raw).decode()
        if flags & 1:
            text = text.rstrip("=")
        if not flags & 2:
            text = "\n".join(text[i:i + 76] for i in range(0, len(text), 76)) + "\n"
        return text

    @staticmethod
    def encode(data, flags=0):
        return Base64.encodeToString(data, flags).encode()

    @staticmethod
    def decode(data, flags=0):
        text = data.decode() if isinstance(data, (bytes, bytearray)) else str(data)
        text = "".join(text.split())
        text += "=" * (-len(text) % 4)
        return (_b64.urlsafe_b64decode if flags & 8 or "-" in text or "_" in text else _b64.b64decode)(text)


class TextUtils(JavaObject):
    _java_name = "android.text.TextUtils"

    @staticmethod
    def isEmpty(value):
        return value is None or len(str(value)) == 0

    @staticmethod
    def join(separator, values):
        return str(separator).join(str(v) for v in values)

    @staticmethod
    def equals(a, b):
        return a == b

    @staticmethod
    def htmlEncode(value):
        import html
        return html.escape(str(value))


# Telegram

class UserObject(JavaObject):
    _java_name = "org.telegram.messenger.UserObject"

    @staticmethod
    def _get(user, name, default=None):
        if user is None:
            return default
        if isinstance(user, dict):
            return user.get(name, default)
        return getattr(user, name, default)

    @staticmethod
    def isReplyUser(user):
        value = user if isinstance(user, int) else UserObject._get(user, "id", 0)
        try:
            return int(value or 0) in (708513, 1271266957)
        except (TypeError, ValueError):
            return False

    @staticmethod
    def getUserName(user):
        from base_plugin import _partial, _literal
        method = "UserObject.getUserName"
        def read(key):
            return _partial(method, "read", "User." + key, None, user, (),
                            lambda: UserObject._get(user, key, "")) or ""
        first, last = read("first_name"), read("last_name")
        return (str(first) + " " + str(last)).strip() or _literal(method, "Deleted Account")

    @staticmethod
    def getFirstName(user, *args):
        return str(UserObject._get(user, "first_name", "") or UserObject.getUserName(user))

    @staticmethod
    def getPublicUsername(user, *args):
        return UserObject._get(user, "username")

    @staticmethod
    def isUserSelf(user):
        import tgnet_bridge
        return int(UserObject._get(user, "id", 0) or 0) == tgnet_bridge.self_id()

    @staticmethod
    def isDeleted(user):
        return bool(UserObject._get(user, "deleted", False))

    @staticmethod
    def isBot(user):
        return bool(UserObject._get(user, "bot", False))

    @staticmethod
    def isPremium(user):
        return bool(UserObject._get(user, "premium", False))

    @staticmethod
    def getEmojiStatusDocumentId(user):
        status = UserObject._get(user, "emoji_status")
        return int(getattr(status, "document_id", 0) or 0) if status is not None else 0


class ChatObject(JavaObject):
    _java_name = "org.telegram.messenger.ChatObject"
    ACTION_PIN = 0
    ACTION_CHANGE_INFO = 1
    ACTION_BLOCK_USERS = 2
    ACTION_INVITE = 3
    ACTION_ADD_ADMINS = 4
    ACTION_POST = 5
    ACTION_SEND = 6
    ACTION_SEND_MEDIA = 7
    ACTION_DELETE_MESSAGES = 13

    @staticmethod
    def _rights(chat, name):
        rights = ChatObject._get(chat, "admin_rights")
        return bool(ChatObject._get(rights, name, False)) if rights is not None else False

    @staticmethod
    def _banned(chat, name):
        for key in ("banned_rights", "default_banned_rights"):
            rights = ChatObject._get(chat, key)
            if rights is not None and ChatObject._get(rights, name, False):
                return True
        return False

    @staticmethod
    def isCreator(chat, *args):
        return bool(ChatObject._get(chat, "creator", False))

    @staticmethod
    def hasAdminRights(chat, *args):
        return ChatObject.isCreator(chat) or ChatObject._get(chat, "admin_rights") is not None

    @staticmethod
    def isPublic(chat, *args):
        username = ChatObject._get(chat, "username")
        usernames = ChatObject._get(chat, "usernames") or ()
        return bool(username) or bool(len(usernames) if hasattr(usernames, "__len__") else 0)

    @staticmethod
    def isMonoForum(chat, *args):
        return bool(ChatObject._get(chat, "monoforum", False))

    @staticmethod
    def isDiscussionGroup(chat, *args):
        return bool(ChatObject._get(chat, "megagroup", False) and ChatObject._get(chat, "has_link", False))

    @staticmethod
    def canPost(chat, *args):
        if ChatObject.isChannelAndNotMegaGroup(chat):
            return ChatObject.isCreator(chat) or ChatObject._rights(chat, "post_messages")
        return ChatObject.canWriteToChat(chat)

    @staticmethod
    def canWriteToChat(chat, *args):
        if chat is None or ChatObject._get(chat, "left", False) or ChatObject._get(chat, "kicked", False):
            return False
        if ChatObject.isChannelAndNotMegaGroup(chat):
            return ChatObject.isCreator(chat) or ChatObject._rights(chat, "post_messages")
        return ChatObject.isCreator(chat) or ChatObject.hasAdminRights(chat) or not ChatObject._banned(chat, "send_messages")

    @staticmethod
    def canPinMessages(chat, *args):
        return ChatObject.isCreator(chat) or ChatObject._rights(chat, "pin_messages") or (
            not ChatObject.isChannelAndNotMegaGroup(chat) and not ChatObject._banned(chat, "pin_messages"))

    @staticmethod
    def canSendPhoto(chat, *args):
        return ChatObject.canWriteToChat(chat) and not ChatObject._banned(chat, "send_photos")

    @staticmethod
    def canSendMusic(chat, *args):
        return ChatObject.canWriteToChat(chat) and not ChatObject._banned(chat, "send_audios")

    @staticmethod
    def canUserDoAdminAction(chat, action=0, *args):
        if ChatObject.isCreator(chat):
            return True
        names = {0: "pin_messages", 1: "change_info", 2: "ban_users", 3: "invite_users", 4: "add_admins",
                 5: "post_messages", 13: "delete_messages"}
        return ChatObject._rights(chat, names.get(int(action), ""))

    @staticmethod
    def canUserDoAction(chat, action=0, *args):
        if ChatObject.canUserDoAdminAction(chat, action):
            return True
        names = {0: "pin_messages", 1: "change_info", 3: "invite_users", 6: "send_messages", 7: "send_media"}
        name = names.get(int(action))
        return bool(name) and not ChatObject._banned(chat, name)

    @staticmethod
    def _get(chat, name, default=None):
        if chat is None:
            return default
        if isinstance(chat, dict):
            return chat.get(name, default)
        return getattr(chat, name, default)

    @staticmethod
    def isChannel(chat, *args):
        return bool(ChatObject._get(chat, "broadcast", False) or ChatObject._get(chat, "megagroup", False)
                    or type(chat).__name__.startswith("TL_channel"))

    @staticmethod
    def isChannelAndNotMegaGroup(chat, *args):
        return bool(ChatObject._get(chat, "broadcast", False))

    @staticmethod
    def isMegagroup(chat, *args):
        return bool(ChatObject._get(chat, "megagroup", False))

    @staticmethod
    def isForum(chat, *args):
        return bool(ChatObject._get(chat, "forum", False))

    @staticmethod
    def canSendMessages(chat):
        return True

    @staticmethod
    def hasAdminRights(chat):
        return bool(ChatObject._get(chat, "admin_rights") or ChatObject._get(chat, "creator", False))

    @staticmethod
    def getPublicUsername(chat, *args):
        return ChatObject._get(chat, "username")


class BuildVars(JavaObject):
    _java_name = "org.telegram.messenger.BuildVars"
    DEBUG_VERSION = False
    DEBUG_PRIVATE_VERSION = False
    LOGS_ENABLED = False
    BUILD_VERSION = 67000
    BUILD_VERSION_STRING = "13.2.2"
    APP_ID = 0
    APP_HASH = ""
    isStandaloneApp = staticmethod(lambda: True)
    isBetaApp = staticmethod(lambda: False)
    isHuaweiStoreApp = staticmethod(lambda: False)


class FileLog(JavaObject):
    _java_name = "org.telegram.messenger.FileLog"

    @staticmethod
    def d(message):
        _log("FileLog: %s" % message)

    @staticmethod
    def e(message, *args):
        _log("FileLog error: %s" % message)

    w = d


class Utilities(JavaObject):
    _java_name = "org.telegram.messenger.Utilities"
    random = Random()

    @staticmethod
    def parseInt(value):
        import re
        match = re.search(r"-?\d+", str(value or ""))
        return int(match.group(0)) if match else 0

    @staticmethod
    def parseLong(value):
        return Utilities.parseInt(value)

    @staticmethod
    def stackBlurBitmap(bitmap, radius=1, *args):
        import exd_java_more4
        exd_java_more4._bitmap_blur(bitmap, radius)

    @staticmethod
    def blurBitmap(bitmap, radius=1, *args):
        import exd_java_more4
        exd_java_more4._bitmap_blur(bitmap, radius)

    @staticmethod
    def MD5(text):
        import hashlib
        return hashlib.md5(str(text).encode()).hexdigest()

    @staticmethod
    def bytesToHex(data):
        return bytes(data).hex()

    @staticmethod
    def hexToBytes(text):
        return bytes.fromhex(str(text))

    @staticmethod
    def clamp(value, top, bottom):
        return max(bottom, min(top, value))


_LANGUAGE_NAMES = {
    "en": ("English", "English"), "ru": ("Русский", "Russian"), "uk": ("Українська", "Ukrainian"),
    "be": ("Беларуская", "Belarusian"), "kk": ("Қазақша", "Kazakh"), "de": ("Deutsch", "German"),
    "es": ("Español", "Spanish"), "fr": ("Français", "French"), "it": ("Italiano", "Italian"),
    "pt": ("Português", "Portuguese"), "tr": ("Türkçe", "Turkish"), "pl": ("Polski", "Polish"),
    "ar": ("العربية", "Arabic"), "fa": ("فارسی", "Persian"), "uz": ("O'zbek", "Uzbek"),
}


class _LocaleInfo(JavaObject):
    def __init__(self, code):
        self.shortName = self.langCode = code
        self.pluralLangCode = code
        self.baseLangCode = ""
        self.serverIndex = 0
        self.pathToFile = "unofficial"
        self.name, self.nameEnglish = _LANGUAGE_NAMES.get(code, (code, code))
        self.isRtl = code in ("ar", "he", "fa", "ur")

    def isLocal(self):
        return False

    def isUnofficial(self):
        return False

    def isBuiltIn(self):
        return True

    def getLangCode(self):
        return self.shortName.replace("_", "-")

    def getBaseLangCode(self):
        return self.baseLangCode.replace("_", "-")

    def getPluralLangCode(self):
        return self.pluralLangCode

    def getKey(self):
        return self.shortName


class LocaleController(JavaObject):
    _java_name = "org.telegram.messenger.LocaleController"
    isRTL = False
    _instance = None

    @staticmethod
    def getInstance():
        if LocaleController._instance is None:
            LocaleController._instance = LocaleController()
        return LocaleController._instance

    def getCurrentLocale(self):
        return Locale(language())

    def getCurrentLocaleInfo(self):
        return _LocaleInfo(language())

    @property
    def currentLocale(self):
        return Locale(*language().replace("_", "-").split("-")[:2])

    @property
    def currentLocaleInfo(self):
        return self.getCurrentLocaleInfo()

    def getLanguageOverride(self):
        return language()

    def getSystemLocaleStringIso639(self):
        return language()

    @staticmethod
    def getLocaleStringIso639():
        return language()

    def applyLanguage(self, info=None, *args):
        code = info if isinstance(info, str) else None
        for attr in ("shortName", "pluralLangCode"):
            if code:
                break
            value = getattr(info, attr, None) if info is not None else None
            code = value if isinstance(value, str) and value else None
        if code:
            set_language(code)
        return None

    @staticmethod
    def formatShortNumber(number, rounded=None):
        from base_plugin import _literal
        sign = -1 if number < 0 else 1
        value = abs(int(number))
        divisor = 1
        suffix = ""
        for unit in ("K", "M", "B"):
            if value < divisor * 1000:
                break
            divisor *= 1000
            suffix = unit
        tenths = value * 10 // divisor
        if rounded is not None and len(rounded):
            rounded[0] = sign * (tenths * divisor // 10)
        whole, fraction = divmod(tenths, 10)
        text = ("-" if sign < 0 else "") + str(whole)
        if fraction:
            text += "." + str(fraction)
        return text + (_literal("LocaleController.formatShortNumber", suffix) if suffix else "")

    def recreateFormatters(self, *args):
        return None

    @staticmethod
    def getString(*args):
        for value in args:
            if isinstance(value, str):
                return value
        return ""

    @staticmethod
    def formatString(*args):
        texts = [a for a in args if isinstance(a, str)]
        if not texts:
            return ""
        pattern = texts[-1] if len(texts) > 1 else texts[0]
        rest = args[args.index(pattern) + 1:]
        try:
            return String.format(pattern, *rest)
        except Exception:
            return pattern

    @staticmethod
    def getPluralString(key, count):
        return str(key)

    @staticmethod
    def formatPluralString(key, count, *args):
        return "%s %s" % (count, key)

    @staticmethod
    def getCurrentLanguageName():
        return language()


def _log(message):
    try:
        import extera_host
        extera_host.log(message)
    except Exception:
        pass


# Messages

class _PeerRef(JavaObject):
    _java_name = "org.telegram.tgnet.TLRPC$Peer"

    def __init__(self, dialog_id):
        dialog_id = int(dialog_id or 0)
        self.user_id = dialog_id if dialog_id > 0 else 0
        self.chat_id = -dialog_id if dialog_id < 0 else 0
        self.channel_id = -dialog_id if dialog_id < 0 else 0


_ENTITY_TL = {
    "bold": "TL_messageEntityBold", "italic": "TL_messageEntityItalic", "underline": "TL_messageEntityUnderline",
    "strikethrough": "TL_messageEntityStrike", "code": "TL_messageEntityCode", "pre": "TL_messageEntityPre",
    "blockquote": "TL_messageEntityBlockquote", "spoiler": "TL_messageEntitySpoiler", "url": "TL_messageEntityUrl",
    "text_link": "TL_messageEntityTextUrl", "email": "TL_messageEntityEmail", "hashtag": "TL_messageEntityHashtag",
    "cashtag": "TL_messageEntityCashtag", "mention": "TL_messageEntityMention",
    "mention_name": "TL_messageEntityMentionName", "custom_emoji": "TL_messageEntityCustomEmoji",
    "bot_command": "TL_messageEntityBotCommand", "phone": "TL_messageEntityPhone",
    "bank_card": "TL_messageEntityBankCard",
}


def _tl(name, **fields):
    import tl_runtime
    cls = tl_runtime.lookup(name)
    if cls is None:
        return None
    obj = cls()
    for key, value in fields.items():
        setattr(obj, key, value)
    return obj


def _peer(dialog_id, kind=None):
    peer = _peer_object(dialog_id, kind)
    for field in ("user_id", "chat_id", "channel_id"):
        if not hasattr(peer, field) or getattr(peer, field) is None:
            try:
                setattr(peer, field, 0)
            except Exception:
                pass
    return peer


def _peer_object(dialog_id, kind=None):
    dialog_id = int(dialog_id or 0)
    if dialog_id > 0:
        return _tl("TL_peerUser", user_id=dialog_id) or _PeerRef(dialog_id)
    if dialog_id < 0 and kind == "chat":
        return _tl("TL_peerChat", chat_id=-dialog_id) or _PeerRef(dialog_id)
    if dialog_id < 0:
        return _tl("TL_peerChannel", channel_id=-dialog_id) or _PeerRef(dialog_id)
    return _PeerRef(0)


def _entity(data):
    name = _ENTITY_TL.get(str(data.get("type") or ""))
    entity = _tl(name, offset=int(data.get("offset") or 0), length=int(data.get("length") or 0)) if name else None
    if entity is None:
        return None
    extra = str(data.get("data") or "")
    if name == "TL_messageEntityTextUrl":
        entity.url = extra
    elif name == "TL_messageEntityPre":
        entity.language = extra
    elif name == "TL_messageEntityCustomEmoji":
        entity.document_id = int(extra) if extra.isdigit() else 0
    elif name == "TL_messageEntityMentionName":
        head = extra.split(".")[0]
        entity.user_id = int(head) if head.isdigit() else 0
    return entity


def _media(data):
    if not data:
        return None
    kind = "webpage" if data.get("webpage") else str(data.get("type") or "")
    if kind == "photo":
        photo = _tl("TL_photo", id=int(data.get("photo_id") or 0))
        return _tl("TL_messageMediaPhoto", photo=photo)
    if kind in ("document", "audio", "voice", "video", "round", "gif", "sticker"):
        attributes = ArrayList()
        seconds = float(data.get("duration_ms") or 0) / 1000.0
        name = str(data.get("file_name") or "")
        if name:
            attributes.add(_tl("TL_documentAttributeFilename", file_name=name))
        if kind in ("audio", "voice"):
            attributes.add(_tl("TL_documentAttributeAudio", voice=kind == "voice", duration=seconds,
                               title=data.get("title") or None, performer=data.get("performer") or None))
        elif kind in ("video", "round"):
            attributes.add(_tl("TL_documentAttributeVideo", round_message=kind == "round", duration=seconds,
                               w=int(data.get("width") or 0), h=int(data.get("height") or 0)))
        elif kind == "gif":
            attributes.add(_tl("TL_documentAttributeAnimated"))
        elif kind == "sticker":
            attributes.add(_tl("TL_documentAttributeSticker", alt=str(data.get("emoji") or "")))
        document = _tl("TL_document", id=int(data.get("document_id") or 0), mime_type=str(data.get("mime") or ""),
                       size=int(data.get("size") or 0),
                       attributes=ArrayList([a for a in attributes if a is not None]))
        return _tl("TL_messageMediaDocument", document=document, video=kind == "video", round=kind == "round",
                   voice=kind == "voice")
    if kind == "webpage":
        page = data.get("webpage") or {}
        return _tl("TL_messageMediaWebPage", webpage=_tl(
            "TL_webPage", url=str(page.get("url") or ""), title=str(page.get("title") or ""),
            site_name=str(page.get("site") or ""), description=str(page.get("description") or "")))
    if kind == "poll":
        return _tl("TL_messageMediaPoll")
    if kind == "contact":
        return _tl("TL_messageMediaContact")
    if kind == "geo":
        return _tl("TL_messageMediaGeo")
    return None


class _MessageOwner(JavaObject):
    _java_name = "org.telegram.tgnet.TLRPC$TL_message"

    def __init__(self, data):
        self.id = int(data.get("id") or 0)
        self.message = str(data.get("text") or "")
        self.date = int(data.get("date") or 0)
        self.out = bool(data.get("out"))
        self.dialog_id = int(data.get("dialog_id") or 0)
        self.peer_id = _peer(self.dialog_id, data.get("peer_type"))
        self.from_id = _peer(int(data.get("sender_id") or 0), data.get("sender_type"))
        self.entities = ArrayList([e for e in (_entity(x) for x in data.get("entities") or ()) if e is not None])
        self.unread = bool(data.get("unread", not self.out))
        self.media_unread = bool(data.get("media_unread"))
        self.mentioned = bool(data.get("mentioned"))
        self.from_scheduled = bool(data.get("from_scheduled"))
        self.send_state = 2 if data.get("send_error") else 1 if data.get("sending") else 0
        self.destroyTime = int(data.get("destroy_at") or 0)
        self.noforwards = data.get("can_forward") is False
        self.ttl = int((data.get("media") or {}).get("ttl_seconds") or 0)
        self.media = _media(data.get("media"))
        if self.media is not None:
            self.media.spoiler = bool((data.get("media") or {}).get("spoiler"))
            self.media.ttl_seconds = self.ttl
        self.post = bool(data.get("post"))
        self.pinned = bool(data.get("pinned"))
        self.views = int(data.get("views") or 0)
        self.edit_date = int(data.get("edit_date") or 0)
        self.grouped_id = int(data.get("group_id") or 0)
        self.via_bot_id = int(data.get("via_bot_id") or 0)
        reply = int(data.get("reply_to") or 0)
        self.reply_to = _tl("TL_messageReplyHeader", reply_to_msg_id=reply) if reply else None
        self.fwd_from = None
        if data.get("fwd_date") or data.get("fwd_from_id"):
            self.fwd_from = _tl("TL_messageFwdHeader", date=int(data.get("fwd_date") or 0),
                                from_id=_peer(int(data.get("fwd_from_id") or 0)),
                                channel_post=int(data.get("fwd_msg_id") or 0))
        self.action = _tl("TL_messageActionEmpty") if data.get("service") else None
        self.reply_markup = _tl("TL_replyInlineMarkup") if data.get("has_markup") else None
        self.reactions = _tl("TL_messageReactions") if data.get("has_reactions") else None
        self.flags = 0
        self._exd_data = data


class MessageObject(JavaObject):
    POSITION_FLAG_LEFT = 1
    POSITION_FLAG_RIGHT = 2
    POSITION_FLAG_TOP = 4
    POSITION_FLAG_BOTTOM = 8
    TYPE_TEXT = 0
    TYPE_PHOTO = 1
    TYPE_VOICE = 2
    TYPE_VIDEO = 3
    TYPE_GEO = 4
    TYPE_ROUND_VIDEO = 5
    TYPE_GIF = 8
    TYPE_FILE = 9
    TYPE_DATE = 10
    TYPE_ACTION_PHOTO = 11
    TYPE_CONTACT = 12
    TYPE_STICKER = 13
    TYPE_MUSIC = 14
    TYPE_ANIMATED_STICKER = 15
    TYPE_PHONE_CALL = 16
    TYPE_POLL = 17
    TYPE_EMOJIS = 19
    TYPE_STORY = 23
    _java_name = "org.telegram.messenger.MessageObject"
    TYPE_TEXT = 0
    TYPE_PHOTO = 1
    TYPE_VOICE = 2
    TYPE_VIDEO = 3
    TYPE_GEO = 4
    TYPE_ROUND_VIDEO = 5
    TYPE_GIF = 8
    TYPE_FILE = 9
    TYPE_DATE = 10
    TYPE_CONTACT = 12
    TYPE_STICKER = 13
    TYPE_MUSIC = 14
    TYPE_ANIMATED_STICKER = 15
    TYPE_POLL = 17
    _TYPES = {"photo": 1, "voice": 2, "video": 3, "geo": 4, "round": 5, "gif": 8, "document": 9, "contact": 12,
              "sticker": 13, "audio": 14, "poll": 17}

    def __init__(self, account=0, owner=None, *args):
        if isinstance(owner, dict):
            owner = _MessageOwner(owner)
        self.currentAccount = int(account or 0) if isinstance(account, int) else 0
        self.messageOwner = owner if owner is not None else _MessageOwner({})
        data = getattr(self.messageOwner, "_exd_data", {}) or {}
        self._media_data = data.get("media") or {}
        if self._media_data.get("webpage"):
            self._media_data = dict(self._media_data, type="webpage")
        text = getattr(self.messageOwner, "message", "") or ""
        has_media = bool(self._media_data) and self._media_data.get("type") not in ("webpage",)
        self.messageText = String(text)
        self.caption = String(text) if has_media and text else None
        if data.get("service"):
            self.type = self.TYPE_DATE
        else:
            self.type = self._TYPES.get(self._media_data.get("type"), self.TYPE_TEXT)
        self.contentType = 0
        self.audioProgress = 0.0
        self.audioProgressSec = 0
        self.audioPlayerDuration = int(float(self._media_data.get("duration_ms") or 0) / 1000)
        self.replyMessageObject = None
        self.replyMarkup = getattr(self.messageOwner, "reply_markup", None)
        self.forceUpdate = False

    def _kind(self):
        return self._media_data.get("type")

    def getId(self):
        return self.messageOwner.id

    def getRealId(self):
        return self.messageOwner.id

    def getDialogId(self):
        return self.messageOwner.dialog_id

    def getChatId(self):
        dialog = self.getDialogId()
        return -dialog if dialog < 0 else 0

    def isOut(self):
        return bool(self.messageOwner.out)

    def isOutOwner(self):
        return bool(self.messageOwner.out)

    def getFromChatId(self):
        data = getattr(self.messageOwner, "_exd_data", {}) or {}
        return int(data.get("sender_id") or 0)

    def getSenderId(self):
        return self.getFromChatId()

    def isFromUser(self):
        return self.getFromChatId() > 0

    def isFromChannel(self):
        data = getattr(self.messageOwner, "_exd_data", {}) or {}
        return data.get("sender_type") == "channel"

    def isFromGroup(self):
        return self.getDialogId() < 0 and not self.isPost()

    def isPost(self):
        return bool(getattr(self.messageOwner, "post", False))

    def _wire(self, field, fallback=None):
        owner = self.messageOwner
        return (vars(owner).get("_exd_data") or {}).get(field, fallback)

    def isSent(self):
        return not self.isSending() and not self.isSendError()

    def isSending(self):
        return vars(self.messageOwner).get("send_state", 0) == 1

    def isSendError(self):
        return vars(self.messageOwner).get("send_state", 0) == 2

    def isScheduled(self):
        return bool(self._wire("scheduled", vars(self.messageOwner).get("scheduled")))

    def isFromScheduled(self):
        return bool(vars(self.messageOwner).get("from_scheduled"))

    def isUnread(self):
        return bool(vars(self.messageOwner).get("unread", False))

    def setIsRead(self):
        self.messageOwner.unread = False

    def isContentUnread(self):
        return bool(vars(self.messageOwner).get("media_unread", False))

    def setContentIsRead(self):
        self.messageOwner.media_unread = False

    def hasUnreadReactions(self):
        return bool(self._wire("unread_reaction"))

    def isMentioned(self):
        return bool(vars(self.messageOwner).get("mentioned"))

    def getUnreadFlags(self):
        return (0 if self.isUnread() else 1) | (0 if self.isContentUnread() else 2)

    def setUnreadFlags(self, flags):
        self.messageOwner.unread = not (int(flags) & 1)
        self.messageOwner.media_unread = not (int(flags) & 2)

    def generateCaption(self):
        if not self.isMediaEmpty() and self.caption is None and self.messageText:
            self.caption = self.messageText

    def applyEntities(self):
        import exd_java_more
        entities = getattr(self.messageOwner, "entities", None)
        if not entities:
            return False
        field = "caption" if self.caption is not None else "messageText"
        text = getattr(self, field)
        if not isinstance(text, exd_java_more.SpannableString):
            text = exd_java_more.SpannableString(str(text or ""))
        added = self.addEntitiesToText(text, entities)
        if added:
            setattr(self, field, text)
        return added

    def updateTranslation(self, force=False):
        translation = getattr(self.messageOwner, "translatedText", None)
        value = getattr(translation, "text", translation)
        if not isinstance(value, str) or not value:
            return False
        if not force and str(self.messageText) == value:
            return False
        self.messageText = String(value)
        if self.caption is not None:
            self.caption = self.messageText
        self.translated = True
        return True

    def generateLayout(self, user=None):
        from exd_java_more5 import StaticLayout
        width = int(self.__dict__.get("generatedWithMinSize") or 420)
        layout = StaticLayout(self.messageText, None, width)
        self.textHeight = layout.getHeight()
        count = layout.getLineCount()
        self.linesCount = count
        self.textWidth = max((int(layout.getLineWidth(i)) for i in range(count)), default=0)
        self.lastLineWidth = int(layout.getLineWidth(count - 1)) if count else 0
        block = JavaObject()
        block.textLayout = layout
        block.textYOffset = 0.0
        block.charactersOffset = 0
        block.charactersEnd = len(str(self.messageText).encode("utf-16-le")) // 2
        block.height = self.textHeight
        self.textLayoutBlocks = ArrayList([block])

    def getMessageText(self):
        from base_plugin import _partial
        return _partial("MessageObject.getMessageText", "read", "MessageObject.messageText",
                        self, self, (), lambda: self.messageText)

    def isMediaEmpty(self):
        return not self._media_data or self._kind() in ("webpage",)

    def isWebpage(self):
        return self._kind() == "webpage"

    def isPhoto(self):
        return self._kind() == "photo"

    def isVideo(self):
        return self._kind() == "video"

    def isGif(self):
        return self._kind() == "gif"

    def isVoice(self):
        return self._kind() == "voice"

    def isRoundVideo(self):
        return self._kind() == "round"

    def isMusic(self):
        return self._kind() == "audio"

    def isSticker(self):
        return self._kind() == "sticker"

    @staticmethod
    def isStickerDocument(document):
        return MessageObject._doc_has(document, "Sticker") or (
            MessageObject._doc_mime(document) in ("image/webp", "application/x-tgsticker", "video/webm")
            and MessageObject._doc_has(document, ""))

    @staticmethod
    def _doc_attributes(document):
        if document is None:
            return ()
        attributes = document.get("attributes") if isinstance(document, dict) else getattr(document, "attributes", None)
        return list(attributes or ())

    @staticmethod
    def _doc_has(document, part):
        for attribute in MessageObject._doc_attributes(document):
            name = attribute.get("_") if isinstance(attribute, dict) else type(attribute).__name__
            if part in str(name or ""):
                return True
        return False

    @staticmethod
    def _doc_mime(document):
        if document is None:
            return ""
        value = document.get("mime_type") if isinstance(document, dict) else getattr(document, "mime_type", "")
        return str(value or "")

    @staticmethod
    def _doc_flag(document, attr_part, flag):
        for attribute in MessageObject._doc_attributes(document):
            name = attribute.get("_") if isinstance(attribute, dict) else type(attribute).__name__
            if attr_part in str(name or ""):
                value = attribute.get(flag) if isinstance(attribute, dict) else getattr(attribute, flag, False)
                if value:
                    return True
        return False

    @staticmethod
    def isAnimatedStickerDocument(document, *args):
        return MessageObject._doc_mime(document) == "application/x-tgsticker" and MessageObject._doc_has(document, "Sticker")

    @staticmethod
    def isVideoStickerDocument(document, *args):
        return MessageObject._doc_mime(document) == "video/webm" and MessageObject._doc_has(document, "Sticker")

    @staticmethod
    def isRoundVideoDocument(document, *args):
        return MessageObject._doc_flag(document, "Video", "round_message")

    @staticmethod
    def isVideoDocument(document, *args):
        return (MessageObject._doc_has(document, "Video") and not MessageObject.isRoundVideoDocument(document)
                and not MessageObject._doc_has(document, "Animated") and not MessageObject._doc_has(document, "Sticker"))

    @staticmethod
    def isVoiceDocument(document, *args):
        return MessageObject._doc_flag(document, "Audio", "voice")

    @staticmethod
    def isMusicDocument(document, *args):
        return MessageObject._doc_has(document, "Audio") and not MessageObject.isVoiceDocument(document)

    @staticmethod
    def isGifDocument(document, *args):
        return MessageObject._doc_has(document, "Animated") or MessageObject._doc_mime(document) == "image/gif"

    @staticmethod
    def _owner_of(message):
        return getattr(message, "messageOwner", message)

    @staticmethod
    def isForwardedMessage(message, *args):
        owner = MessageObject._owner_of(message)
        return (owner.get("fwd_from") if isinstance(owner, dict) else getattr(owner, "fwd_from", None)) is not None

    @staticmethod
    def isMusicMessage(message, *args):
        owner = MessageObject._owner_of(message)
        media = owner.get("media") if isinstance(owner, dict) else getattr(owner, "media", None)
        document = media.get("document") if isinstance(media, dict) else getattr(media, "document", None)
        return MessageObject.isMusicDocument(document)

    @staticmethod
    def addEntitiesToText(text, entities=None, *args):
        import exd_java_more
        return exd_java_more.apply_entities(text, entities)


    def isAnimatedSticker(self):
        return self.isSticker() and "tgsticker" in str(self._media_data.get("mime") or "")

    def isVideoSticker(self):
        return self.isSticker() and "webm" in str(self._media_data.get("mime") or "")

    def isAnyKindOfSticker(self):
        return self.isSticker()

    def isDocument(self):
        return self._kind() == "document"

    def isPoll(self):
        return self._kind() == "poll"

    def isContact(self):
        return self._kind() == "contact"

    def isLocation(self):
        return self._kind() == "geo"

    def isService(self):
        return self.type == self.TYPE_DATE

    def isSecretMedia(self):
        return bool(self._wire("ttl_covered") or self._media_data.get("single_view")
                    or int(self._media_data.get("ttl_seconds") or 0) > 0)

    def isViewOnce(self):
        return bool(self._media_data.get("single_view"))

    def needDrawBluredPreview(self):
        return self.isSecretMedia() or self.hasMediaSpoilers() and not self.__dict__.get("isMediaSpoilersRevealed")

    def hasMediaSpoilers(self):
        return bool(self._media_data.get("spoiler"))

    def getMediaWidth(self):
        return int(self._media_data.get("width") or 0)

    def getMediaHeight(self):
        return int(self._media_data.get("height") or 0)

    def getFileExtension(self):
        return os.path.splitext(self.getDocumentName())[1].lstrip(".").upper()

    def getPhoto(self):
        media = self.getMedia()
        return getattr(media, "photo", None) if media is not None else None

    def getReplyMessageObject(self):
        if self.replyMessageObject is None and self.getReplyMsgId():
            import exd_java_more2
            storage = exd_java_more2.MessagesStorage.getInstance(self.currentAccount)
            self.replyMessageObject = storage.getMessageObject(self.getDialogId(), self.getReplyMsgId())
        return self.replyMessageObject

    def getDocument(self):
        media = self.messageOwner.media
        return getattr(media, "document", None) if media is not None else None

    def getMedia(self, *args):
        return self.messageOwner.media

    def getMediaType(self):
        return self.type

    def getDuration(self):
        return float(self._media_data.get("duration_ms") or 0) / 1000.0

    def getSize(self):
        return int(self._media_data.get("size") or 0)

    def getFileName(self):
        return str(self._media_data.get("file_name") or "")

    def getDocumentName(self):
        from exd_android import FileLoader
        return FileLoader.getDocumentFileName(self.getDocument()) or self.getFileName()

    def getMimeType(self):
        return str(self._media_data.get("mime") or "")

    def getMusicTitle(self, *args):
        title = self._media_data.get("title")
        if title:
            return str(title)
        name = self.getFileName()
        return name.rsplit(".", 1)[0] if name else "Unknown"

    def getMusicAuthor(self, *args):
        return str(self._media_data.get("performer") or "")

    def getStickerEmoji(self):
        return self._media_data.get("emoji") or None

    def isForwarded(self):
        return self.messageOwner.fwd_from is not None

    def getForwardedFromId(self):
        data = getattr(self.messageOwner, "_exd_data", {}) or {}
        return int(data.get("fwd_from_id") or 0)

    def isReply(self):
        return self.messageOwner.reply_to is not None

    def getReplyMsgId(self):
        reply = self.messageOwner.reply_to
        return int(getattr(reply, "reply_to_msg_id", 0) or 0) if reply is not None else 0

    def getReplyTopMsgId(self, *args):
        data = getattr(self.messageOwner, "_exd_data", {}) or {}
        return int(data.get("topic_id") or 0)

    def getTopicId(self, *args):
        data = getattr(self.messageOwner, "_exd_data", {}) or {}
        return int(data.get("topic_id") or 0)

    def hasValidReplyMessageObject(self):
        return self.replyMessageObject is not None

    def isEdited(self):
        return bool(getattr(self.messageOwner, "edit_date", 0))

    def isPinned(self):
        return bool(getattr(self.messageOwner, "pinned", False))

    def getGroupId(self):
        return int(getattr(self.messageOwner, "grouped_id", 0) or 0)

    getGroupIdForUse = getGroupId

    def hasValidGroupId(self):
        return self.getGroupId() != 0

    def getViaBotId(self):
        return int(getattr(self.messageOwner, "via_bot_id", 0) or 0)

    def getVoiceTranscription(self):
        import exd_java_more2
        value = vars(self.messageOwner).get("voiceTranscription")
        if value is None:
            storage = exd_java_more2.MessagesStorage.getInstance(self.currentAccount)
            value = storage.getVoiceTranscription(self.getDialogId(), self.getId())
        return value

    def isVoiceTranscriptionOpen(self):
        import exd_java_more2
        value = vars(self.messageOwner).get("voiceTranscriptionOpen")
        if value is None:
            storage = exd_java_more2.MessagesStorage.getInstance(self.currentAccount)
            value = storage.isVoiceTranscriptionOpen(self.getDialogId(), self.getId())
        return bool(value)

    def canForwardMessage(self):
        return bool(self._wire("can_forward", not self.isService() and not self.isSecretMedia()
                               and not vars(self.messageOwner).get("noforwards")))

    def canEditMessage(self, *args):
        return bool(self._wire("can_edit", self.isOut() and not self.isService() and self.isSent()))

    def canEditMedia(self):
        return bool(self._wire("can_edit_media", False))

    def canDeleteMessage(self, *args):
        return bool(self._wire("can_delete", self.isOut() and not self.isService()))

    def canDeleteForAll(self, *args):
        return bool(self._wire("can_delete_everyone", False))

    def needDrawShareButton(self):
        return self.isPost()

    def getChatMode(self):
        return 0

    def equals(self, other):
        return isinstance(other, MessageObject) and other.getId() == self.getId() \
            and other.getDialogId() == self.getDialogId()


def message_object(data, account=0):
    return MessageObject(account, _MessageOwner(data or {}))


# Registry

_CLASSES = {}


def _register(*classes):
    for cls in classes:
        name = getattr(cls, "_java_name", None)
        if name:
            _CLASSES[name] = cls


_register(Object, Runnable, Integer, Long, Short, Byte, Float, Double, Boolean, Character, String,
          StringBuilder, System, Thread, Math, Class, ArrayList, HashMap, HashSet, Locale, Date,
          Random, UUID, Collections, Arrays, File, Calendar, ByteOrder, ByteBuffer, Color, _BuildVersion,
          _BuildCodes, Build, Looper, Handler, Bundle, SystemClock, TypedValue, MotionEvent, Log,
          Base64, TextUtils, UserObject, ChatObject, BuildVars, FileLog, Utilities, LocaleController,
          MessageObject)
for _alias, _cls in (("java.util.LinkedList", ArrayList), ("java.util.List", ArrayList),
                     ("java.util.Vector", ArrayList), ("java.util.LinkedHashMap", HashMap),
                     ("java.util.TreeMap", HashMap), ("java.util.Map", HashMap),
                     ("java.util.concurrent.ConcurrentHashMap", HashMap), ("java.util.Hashtable", HashMap),
                     ("java.util.LinkedHashSet", HashSet), ("java.util.TreeSet", HashSet),
                     ("java.util.Set", HashSet), ("java.util.concurrent.CopyOnWriteArrayList", ArrayList),
                     ("java.lang.Number", Integer), ("java.lang.CharSequence", String),
                     ("java.util.GregorianCalendar", Calendar)):
    _CLASSES[_alias] = _cls


_REFLECTION_NAMES = frozenset((
    "getClass", "getDeclaredMethod", "getMethod", "getDeclaredField", "getField", "getDeclaredConstructor",
    "getDeclaredMethods", "getDeclaredFields", "getMethods", "getFields", "getDeclaredConstructors",
    "getConstructors", "getInterfaces", "getName", "getSimpleName", "getCanonicalName", "getSuperclass",
    "getClassLoader", "isInstance", "hashCode", "equals", "toString", "mro"))


_TYPE_NAMES = {
    bool: "boolean", int: "int", float: "double", str: "java.lang.String", bytes: "[B",
    list: "java.util.List", dict: "java.util.Map", set: "java.util.Set",
    object: "java.lang.Object", type(None): "void"
}
_TYPE_CLASSES = {name: cls for cls, name in _TYPE_NAMES.items()}
_TYPE_CLASSES.update({"long": int, "short": int, "byte": int, "char": str, "float": float})


def _type_info(value):
    import inspect
    if isinstance(value, JavaClassInfo):
        return value
    if value is inspect.Parameter.empty:
        value = object
    if isinstance(value, str):
        name = {"bool": "boolean", "str": "java.lang.String", "None": "void",
                "object": "java.lang.Object", "bytes": "[B"}.get(value, value)
        return JavaClassInfo(name, _TYPE_CLASSES.get(name) or _CLASSES.get(name))
    if value is None:
        value = type(None)
    if not isinstance(value, type):
        value = getattr(value, "__origin__", None) or type(value)
    return JavaClassInfo(_TYPE_NAMES.get(value) or _java_name_of(value), value)


def _member_signature(member):
    import inspect
    if isinstance(member, ShimConstructor):
        func = _SHIM_ORIGINALS.get((member._cls, "<init>")) or member._cls.__init__
        kind = "method"
    else:
        func, kind = member._func()
    try:
        signature = inspect.signature(func)
    except (ValueError, TypeError):
        return None, None
    params = list(signature.parameters.values())
    if kind in ("method", "class") and params:
        params = params[1:]
    return params, signature.return_annotation


def _param_info(param):
    import inspect
    if param.annotation is not inspect.Parameter.empty:
        return _type_info(param.annotation)
    if type(param.default) in (int, bool, str, float):
        return _type_info(type(param.default))
    return _type_info(object)


def _member_params(member):
    import inspect
    params, _ = _member_signature(member)
    return [_param_info(p) for p in params or () if p.kind in (
        inspect.Parameter.POSITIONAL_ONLY, inspect.Parameter.POSITIONAL_OR_KEYWORD)]


def matches_signature(member, requested, best=False):
    import inspect
    params, _ = _member_signature(member)
    if params is None:
        return best or not requested
    positional = [p for p in params if p.kind in (p.POSITIONAL_ONLY, p.POSITIONAL_OR_KEYWORD)]
    variadic = any(p.kind == p.VAR_POSITIONAL for p in params)
    minimum = sum(p.default is inspect.Parameter.empty for p in positional)
    if len(requested) < minimum or (not variadic and len(requested) > len(positional)):
        return False
    for p, supplied in zip(positional, requested):
        if p.annotation is inspect.Parameter.empty:
            continue
        expected = _param_info(p)
        if supplied is None:
            if expected.isPrimitive():
                return False
            continue
        actual = _type_info(supplied)
        if actual == expected or expected.getName() == "java.lang.Object":
            continue
        if best and expected.isAssignableFrom(actual):
            continue
        if best and actual.getName() in ("byte", "short", "int", "long", "float", "double"):
            numeric = ("byte", "short", "int", "long", "float", "double")
            if expected.getName() in numeric and numeric.index(actual.getName()) <= numeric.index(expected.getName()):
                continue
        return False
    return True


def _signature_count(func, kind):
    import inspect
    try:
        params = list(inspect.signature(func).parameters.values())
    except (TypeError, ValueError):
        return 0
    if kind in ("method", "class") and params:
        params = params[1:]
    return sum(1 for p in params if p.kind in (p.POSITIONAL_ONLY, p.POSITIONAL_OR_KEYWORD))


def _raw_kind(cls, name):
    import inspect
    try:
        raw = inspect.getattr_static(cls, name)
    except AttributeError:
        return None, None
    if isinstance(raw, staticmethod):
        return raw.__func__, "static"
    if isinstance(raw, classmethod):
        return raw.__func__, "class"
    return raw, "method"


class ShimMember:
    _modifiers = 1

    def setAccessible(self, value=True):
        self._accessible = bool(value)

    def isAccessible(self, *args):
        return self.__dict__.get("_accessible", True)

    def trySetAccessible(self):
        self.setAccessible(True)
        return self.isAccessible()

    def getModifiers(self, *args):
        return self._modifiers

    def getDeclaringClass(self, *args):
        return _type_info(self._cls)

    def isSynthetic(self, *args):
        return False

    def isVarArgs(self, *args):
        return False

    def getAnnotations(self, *args):
        return []

    def hashCode(self):
        return hash((self._cls, self._method)) & 0x7FFFFFFF

    def equals(self, other):
        return self == other

    def __eq__(self, other):
        return isinstance(other, ShimMember) and other._cls is self._cls and other._method == self._method

    def __hash__(self):
        return hash((self._cls, self._method))

    def toString(self):
        return self._java_name

    def getClass(self):
        return JavaClassInfo(type(self)._java_name, type(self))


class ShimMethod(ShimMember):
    _java_name = "java.lang.reflect.Method"

    def __init__(self, cls, name):
        self._cls = cls
        self._method = name
        self._java_name = "%s.%s" % (getattr(cls, "_java_name", cls.__name__), name)

    def _func(self):
        original = _SHIM_ORIGINALS.get((self._cls, self._method))
        if original is not None:
            if isinstance(original, staticmethod):
                return original.__func__, "static"
            if isinstance(original, classmethod):
                return original.__func__, "class"
            return original, "method"
        return _raw_kind(self._cls, self._method)

    def getName(self, *args):
        return self._method

    def getParameterCount(self, *args):
        func, kind = self._func()
        return _signature_count(func, kind) if func is not None else 0

    def getParameterTypes(self, *args):
        return _member_params(self)

    def getGenericParameterTypes(self, *args):
        return self.getParameterTypes()

    def getReturnType(self, *args):
        params, annotation = _member_signature(self)
        return _type_info(annotation if params is not None else object)

    getGenericReturnType = getReturnType

    def getModifiers(self, *args):
        func, kind = self._func()
        return 9 if kind in ("static", "class") else 1

    def isVarArgs(self, *args):
        import inspect
        func, _ = self._func()
        try:
            return any(p.kind == p.VAR_POSITIONAL for p in inspect.signature(func).parameters.values())
        except (TypeError, ValueError):
            return False

    def invoke(self, target=None, *args):
        if len(args) == 1 and isinstance(args[0], (list, tuple)) and self.getParameterCount() != 1:
            args = tuple(args[0])
        owner = target if target is not None else self._cls
        return getattr(owner, self._method)(*args)

    def invokeOriginal(self, target=None, *args):
        func, kind = self._func()
        if func is None:
            return None
        if kind == "static":
            return func(*args)
        if kind == "class":
            return func(self._cls, *args)
        return func(target, *args)

    def __repr__(self):
        return "<method %s>" % self._java_name


class ShimConstructor(ShimMember):
    _java_name = "java.lang.reflect.Constructor"

    def __init__(self, cls):
        self._cls = cls
        self._method = "<init>"
        self._java_name = "%s.<init>" % getattr(cls, "_java_name", cls.__name__)

    def getName(self, *args):
        return getattr(self._cls, "_java_name", self._cls.__name__)

    def getParameterCount(self, *args):
        init = _SHIM_ORIGINALS.get((self._cls, "<init>")) or self._cls.__init__
        return _signature_count(init, "method")

    def getParameterTypes(self, *args):
        return _member_params(self)

    def invokeOriginal(self, target=None, *args):
        if target is None:
            target = self._cls.__new__(self._cls)
        if not isinstance(target, self._cls):
            raise TypeError("Constructor receiver is not an instance of the declaring class")
        init = _SHIM_ORIGINALS.get((self._cls, "<init>"), vars(self._cls).get("__init__"))
        if init is None:
            super(self._cls, target).__init__(*args)
        else:
            init(target, *args)
        return target

    def newInstance(self, *args):
        if len(args) == 1 and isinstance(args[0], (list, tuple)) and self.getParameterCount() != 1:
            args = tuple(args[0])
        return self._cls(*args)

    def __repr__(self):
        return "<constructor %s>" % self._java_name


class ShimField(ShimMember):
    _java_name = "java.lang.reflect.Field"

    def __init__(self, cls, name):
        self._cls = cls
        self._method = str(name)
        self._java_name = "%s.%s" % (getattr(cls, "_java_name", getattr(cls, "__name__", "?")), name)

    def getName(self, *args):
        return self._method

    def getType(self, *args):
        import inspect
        try:
            value = inspect.getattr_static(self._cls, self._method)
        except AttributeError:
            value = None
        if isinstance(value, bool):
            return JavaClassInfo("boolean", bool)
        if isinstance(value, int):
            return JavaClassInfo("int", int)
        if isinstance(value, float):
            return JavaClassInfo("float", float)
        if isinstance(value, str):
            return JavaClassInfo("java.lang.String", str)
        return JavaClassInfo("java.lang.Object", object)

    def get(self, target=None):
        import exd_xposed
        return exd_xposed.get_field(target if target is not None else self._cls, self._method)

    def set(self, target, value):
        import exd_xposed
        exd_xposed.set_field(target if target is not None else self._cls, self._method, value)

    def __getattr__(self, item):
        if item.startswith("get") and len(item) > 3 and item[3:] in (
                "Int", "Long", "Boolean", "Float", "Double", "Short", "Byte", "Char"):
            return self.get
        if item.startswith("set") and len(item) > 3 and item[3:] in (
                "Int", "Long", "Boolean", "Float", "Double", "Short", "Byte", "Char"):
            return self.set
        raise AttributeError(item)

    def __repr__(self):
        return "<field %s>" % self._java_name


_SHIM_HOOKS = {}
_SHIM_ORIGINALS = {}
_SHIM_INHERITED = set()
_SHIM_COUNTER = [0]


def _reflection_default(cls, name):
    if name not in _REFLECTION_NAMES:
        return False
    for base in cls.__mro__:
        if name in base.__dict__:
            value = base.__dict__[name]
            return base.__name__ in ("JavaObject", "Stub", "object") or isinstance(value, hybridmethod)                 or getattr(getattr(value, "__func__", value), "_exd_default", False)
    return True


def shim_method(cls, name):
    if not isinstance(cls, type) or not name or not isinstance(name, str):
        return None
    if (cls, name) in _SHIM_ORIGINALS:
        return ShimMethod(cls, name)
    if name.startswith("_") or _reflection_default(cls, name):
        return None
    func, kind = _raw_kind(cls, name)
    if func is None or not callable(func) or isinstance(func, type) or getattr(func, "_exd_default", False):
        return None
    return ShimMethod(cls, name)


def shim_methods(cls, declared=False):
    if not isinstance(cls, type):
        return []
    names = []
    seen = set()
    for base in cls.__mro__:
        if base is object or base.__name__ in ("JavaObject", "Stub"):
            continue
        if declared and base is not cls and getattr(base, "_java_name", None) != getattr(cls, "_java_name", None):
            continue
        for name in list(base.__dict__):
            if name in seen:
                continue
            seen.add(name)
            if shim_method(cls, name) is not None:
                names.append(name)
    return [ShimMethod(cls, n) for n in names]


def _instance_fields(cls):
    import dis
    import inspect
    fields = set(vars(cls).get("__annotations__", {}))
    slots = vars(cls).get("__slots__", ())
    fields.update((slots,) if isinstance(slots, str) else slots)
    init = _SHIM_ORIGINALS.get((cls, "<init>")) or vars(cls).get("__init__")
    if inspect.isfunction(init) and init.__code__.co_argcount:
        receiver = init.__code__.co_varnames[0]
        previous = None
        for op in dis.get_instructions(init):
            if (op.opname == "STORE_ATTR" and previous and previous.opname == "LOAD_FAST"
                    and previous.argval == receiver):
                fields.add(op.argval)
            previous = op
    return fields


def shim_fields(cls, declared=False):
    if not isinstance(cls, type):
        return []
    result = {}
    for base in (cls,) if declared else cls.__mro__:
        if base is object or base.__name__ in ("JavaObject", "Stub"):
            continue
        names = _instance_fields(base)
        for name, value in vars(base).items():
            if not callable(value) and not isinstance(value, (staticmethod, classmethod, hybridmethod)):
                names.add(name)
        for name in sorted(names):
            if not name.startswith("_") and name not in result:
                result[name] = ShimField(base, name)
    return list(result.values())


def _constructor_dispatch(cls):
    key = (cls, "<init>")
    original = cls.__dict__.get("__init__")
    _SHIM_ORIGINALS[key] = original
    member = ShimConstructor(cls)

    def init(self, *args, **kwargs):
        import base_plugin
        import exd_xposed
        param = base_plugin.MethodHookParam(member, self, list(args))

        def call_original(p):
            if original is not None:
                original(self, *p.args, **kwargs)
            else:
                super(cls, self).__init__(*p.args, **kwargs)
            return None

        exd_xposed.run(list(_SHIM_HOOKS.get(key, ())), param, call_original)

    init._exd_shim = True
    cls.__init__ = init


def _shim_dispatch(cls, name):
    import inspect
    if name == "<init>":
        _constructor_dispatch(cls)
        return
    raw = inspect.getattr_static(cls, name)
    kind = "static" if isinstance(raw, staticmethod) else "class" if isinstance(raw, classmethod) else "method"
    original = raw.__func__ if kind != "method" else raw
    _SHIM_ORIGINALS[(cls, name)] = raw
    if name not in vars(cls):
        _SHIM_INHERITED.add((cls, name))
    method = ShimMethod(cls, name)

    def call(*args, **kwargs):
        import base_plugin
        import exd_xposed
        if kind == "method":
            this, params = (args[0] if args else None), list(args[1:])
        else:
            this, params = None, list(args)
        param = base_plugin.MethodHookParam(method, this, params)

        def call_original(p):
            if kind == "method":
                return original(this, *p.args, **kwargs)
            if kind == "class":
                return original(cls, *p.args, **kwargs)
            return original(*p.args, **kwargs)

        return exd_xposed.run(list(_SHIM_HOOKS.get((cls, name), ())), param, call_original)

    call._exd_shim = True
    try:
        call.__name__ = name
    except Exception:
        pass
    if kind in ("static", "class"):
        setattr(cls, name, staticmethod(call))
    else:
        setattr(cls, name, call)


def _refresh_view_hooks(cls, name):
    import sys
    ext = sys.modules.get("exd_view_ext")
    if ext is not None and hasattr(ext, "refresh_hooks"):
        ext.refresh_hooks(cls, name)


def hook_shim(cls, name, plugin_id, handler, priority=50):
    if name != "<init>" and shim_method(cls, name) is None and (cls, name) not in _SHIM_ORIGINALS:
        return None
    if name == "<init>" and not isinstance(cls, type):
        return None
    key = (cls, name)
    if key not in _SHIM_ORIGINALS:
        _shim_dispatch(cls, name)
        _refresh_view_hooks(cls, name)
    _SHIM_COUNTER[0] += 1
    hook_id = "exd_shim_%d" % _SHIM_COUNTER[0]
    _SHIM_HOOKS.setdefault(key, []).append({
        "id": hook_id, "plugin": plugin_id, "handler": handler,
        "priority": int(priority if isinstance(priority, int) else 50)})
    return hook_id


def has_shim_hooks(cls, name):
    return bool(_SHIM_HOOKS.get((cls, name)))


def _restore(key):
    if not _SHIM_HOOKS.get(key) and key in _SHIM_ORIGINALS:
        _SHIM_HOOKS.pop(key, None)
        original = _SHIM_ORIGINALS.pop(key)
        try:
            if key[1] == "<init>":
                if original is None:
                    del key[0].__init__
                else:
                    key[0].__init__ = original
            else:
                if key in _SHIM_INHERITED:
                    _SHIM_INHERITED.discard(key)
                    delattr(key[0], key[1])
                else:
                    setattr(key[0], key[1], original)
                _refresh_view_hooks(*key)
        except Exception:
            pass


def unhook_shim(hook_id=None, plugin_id=None):
    for key in list(_SHIM_HOOKS):
        _SHIM_HOOKS[key] = [e for e in _SHIM_HOOKS[key]
                            if not ((hook_id and e["id"] == hook_id) or (plugin_id and e["plugin"] == plugin_id))]
        _restore(key)


def _ensure_reflection(cls, name):
    if cls.__dict__.get("_exd_reflection"):
        return
    try:
        if issubclass(cls, JavaObject):
            return
    except TypeError:
        return
    def label(owner):
        for base in owner.__mro__:
            if base is cls:
                break
            own = base.__dict__.get("_java_name")
            if isinstance(own, str) and own:
                return own
        return name

    defaults = {
        "getDeclaredMethods": lambda owner, *a: shim_methods(owner, True),
        "getMethods": lambda owner, *a: shim_methods(owner),
        "getDeclaredFields": lambda owner, *a: shim_fields(owner),
        "getFields": lambda owner, *a: shim_fields(owner),
        "getDeclaredConstructors": lambda owner, *a: [ShimConstructor(owner)],
        "getInterfaces": lambda owner, *a: [],
        "getDeclaredMethod": lambda owner, method="", *a: shim_method(owner, method)
        or _missing("%s.%s" % (label(owner), method)),
        "getMethod": lambda owner, method="", *a: shim_method(owner, method)
        or _missing("%s.%s" % (label(owner), method)),
        "getDeclaredField": lambda owner, field="", *a: _field_or_missing(owner, label(owner), field),
        "getField": lambda owner, field="", *a: _field_or_missing(owner, label(owner), field),
        "getDeclaredConstructor": lambda owner, *a: ShimConstructor(owner),
        "getName": lambda owner, *a: label(owner),
        "getSimpleName": lambda owner, *a: label(owner).split(".")[-1].split("$")[-1],
        "getCanonicalName": lambda owner, *a: label(owner).replace("$", "."),
        "getSuperclass": lambda owner, *a: None,
        "getClassLoader": lambda owner, *a: JavaClassInfo(name, owner).getClassLoader(),
        "isInstance": lambda owner, value=None, *a: isinstance(value, owner),
    }
    for value in defaults.values():
        try:
            value._exd_default = True
        except Exception:
            pass
    for key, value in defaults.items():
        named = key in ("getName", "getSimpleName", "getCanonicalName", "getDeclaredMethod", "getMethod",
                        "getDeclaredField", "getField", "getDeclaredConstructor", "isInstance")
        inherited = any(key in base.__dict__ and not base.__dict__.get("_exd_reflection")
                        for base in cls.__mro__[1:] if base is not object)
        if key not in cls.__dict__ and (named or not inherited):
            try:
                setattr(cls, key, classmethod(value))
            except Exception:
                pass
    if not hasattr(cls, "_java_name"):
        try:
            cls._java_name = name
        except Exception:
            pass
    try:
        cls._exd_reflection = True
    except Exception:
        pass


def lookup(name):
    name = str(name)
    cls = _CLASSES.get(name)
    if cls is not None:
        return cls
    try:
        import _compat
        module, _, attr = name.rpartition(".")
        outer, _, inner = attr.partition("$")
        value = _compat.SHIMS.get(module, {}).get(attr)
        if value is None:
            value = _compat.SHIMS.get(module, {}).get(outer)
            if value is not None and inner:
                value = getattr(value, inner, None)
        if isinstance(value, type):
            _ensure_reflection(value, name)
            return value
        if value is not None:
            return value
    except Exception:
        pass
    return None


def install(shims):
    original = tl_runtime.TLObject.getClass

    def tl_get_class(target):
        if isinstance(target, type):
            return tl_runtime._ClassInfo(target.__name__)
        return original(target)

    tl_runtime.TLObject.getClass = hybridmethod(tl_get_class)

    def class_info_getattr(self, item):
        if item.startswith("__") and item.endswith("__"):
            raise AttributeError(item)
        import _compat
        raise _compat.absent(self.getName(), item)

    if not hasattr(tl_runtime._ClassInfo, "__getattr__"):
        tl_runtime._ClassInfo.__getattr__ = class_info_getattr
    for name, cls in _CLASSES.items():
        if "$" in name:
            module, _, attr = name.rpartition(".")
            shims.setdefault(module, {})[attr] = cls
            continue
        module, _, attr = name.rpartition(".")
        current = shims.setdefault(module, {})
        if attr not in current or attr in ("LocaleController", "ArrayList"):
            current[attr] = cls
