import io
import struct
import zipfile

import android_views
import exd_java
import exd_java_more2
import exd_java_more3
from exd_java import JavaObject


def _to_bytes(value):
    return exd_java_more3._to_bytes(value)


# Animation

class ArgbEvaluator(JavaObject):
    _java_name = "android.animation.ArgbEvaluator"
    _instance = None

    @staticmethod
    def getInstance():
        if ArgbEvaluator._instance is None:
            ArgbEvaluator._instance = ArgbEvaluator()
        return ArgbEvaluator._instance

    def evaluate(self, fraction, start, end):
        return exd_java_more3.ColorUtils.blendARGB(int(start), int(end), float(fraction))


def _bezier(t, p1, p2):
    u = 1.0 - t
    return 3 * u * u * t * p1 + 3 * u * t * t * p2 + t ** 3


class CubicBezierInterpolator(JavaObject):
    _java_name = "org.telegram.ui.Components.CubicBezierInterpolator"

    def __init__(self, x1=0.25, y1=0.1, x2=0.25, y2=1.0):
        self._points = (float(x1), float(y1), float(x2), float(y2))

    def getInterpolation(self, value):
        x1, y1, x2, y2 = self._points
        x = min(1.0, max(0.0, float(value)))
        low, high = 0.0, 1.0
        t = x
        for _ in range(30):
            current = _bezier(t, x1, x2)
            if abs(current - x) < 1e-5:
                break
            if current < x:
                low = t
            else:
                high = t
            t = (low + high) / 2.0
        return _bezier(t, y1, y2)


for _name, _points in (("DEFAULT", (0.25, 0.1, 0.25, 1.0)), ("EASE_OUT", (0, 0, 0.58, 1)),
                       ("EASE_OUT_QUINT", (0.23, 1, 0.32, 1)), ("EASE_IN", (0.42, 0, 1, 1)),
                       ("EASE_BOTH", (0.42, 0, 0.58, 1)), ("EASE_OUT_BACK", (0.34, 1.56, 0.64, 1)),
                       ("EASE_IN_OUT_QUAD", (0.455, 0.03, 0.515, 0.955))):
    setattr(CubicBezierInterpolator, _name, CubicBezierInterpolator(*_points))


# Collections

class LongSparseArray(JavaObject):
    _java_name = "androidx.collection.LongSparseArray"

    def __init__(self, *args):
        self._data = {}

    def _keys(self):
        return sorted(self._data)

    def put(self, key, value):
        self._data[int(key)] = value

    def get(self, key, default=None):
        return self._data.get(int(key), default)

    def remove(self, key, *expected):
        key = int(key)
        if expected:
            if key not in self._data or self._data[key] != expected[0]:
                return False
            del self._data[key]
            return True
        self._data.pop(key, None)

    def append(self, key, value):
        self.put(key, value)

    def putAll(self, other):
        for index in range(other.size()):
            self.put(other.keyAt(index), other.valueAt(index))

    def putIfAbsent(self, key, value):
        old = self.get(key)
        if old is None:
            self.put(key, value)
        return old

    def replace(self, key, *values):
        key = int(key)
        if len(values) == 2:
            if key not in self._data or self._data[key] != values[0]:
                return False
            self.put(key, values[1])
            return True
        old = self.get(key)
        if key in self._data:
            self.put(key, values[0])
        return old

    def removeAt(self, index):
        self.delete(self.keyAt(index))

    def removeAtRange(self, index, size):
        if index < 0:
            raise IndexError(index)
        for key in self._keys()[index:index + max(0, size)]:
            del self._data[key]

    def setValueAt(self, index, value):
        self.put(self.keyAt(index), value)

    def indexOfValue(self, value):
        return next((i for i, k in enumerate(self._keys()) if self._data[k] is value), -1)

    def containsValue(self, value):
        return self.indexOfValue(value) >= 0

    def clone(self):
        result = type(self)()
        result._data.update(self._data)
        return result

    def toString(self):
        return "{" + ", ".join(f"{k}={self._data[k]}" for k in self._keys()) + "}"

    def delete(self, key):
        self._data.pop(int(key), None)

    def size(self):
        return len(self._data)

    def keyAt(self, index):
        if int(index) < 0:
            raise IndexError(index)
        return self._keys()[int(index)]

    def valueAt(self, index):
        return self._data[self.keyAt(index)]

    def indexOfKey(self, key):
        keys = self._keys()
        return keys.index(int(key)) if int(key) in self._data else -1

    def containsKey(self, key):
        return int(key) in self._data

    def clear(self):
        self._data.clear()

    def isEmpty(self):
        return not self._data


class AndroidLongSparseArray(LongSparseArray):
    _java_name = "android.util.LongSparseArray"


class SparseArray(LongSparseArray):
    _java_name = "android.util.SparseArray"


class SparseIntArray(SparseArray):
    _java_name = "android.util.SparseIntArray"
    _convert = int

    def put(self, key, value):
        super().put(key, self._convert(value))

    def get(self, key, default=0):
        return self._convert(super().get(key, default))

    def indexOfValue(self, value):
        return next((i for i, k in enumerate(self._keys()) if self._data[k] == value), -1)


class SparseBooleanArray(SparseIntArray):
    _java_name = "android.util.SparseBooleanArray"
    _convert = bool


class SparseLongArray(SparseIntArray):
    _java_name = "android.util.SparseLongArray"


class Consumer(JavaObject):
    _java_name = "androidx.core.util.Consumer"

    def accept(self, *args):
        return None


class ExoConsumer(Consumer):
    _java_name = "com.google.android.exoplayer2.util.Consumer"


class JavaConsumer(Consumer):
    _java_name = "java.util.function.Consumer"


# Android

class InputMethodManager(JavaObject):
    _java_name = "android.view.inputmethod.InputMethodManager"
    SHOW_IMPLICIT = 1
    SHOW_FORCED = 2
    HIDE_IMPLICIT_ONLY = 1
    HIDE_NOT_ALWAYS = 2

    def showSoftInput(self, *args):
        return True

    def hideSoftInputFromWindow(self, *args):
        return True

    def toggleSoftInput(self, *args):
        return None

    def isActive(self, *args):
        return True


class PixelFormat(JavaObject):
    _java_name = "android.graphics.PixelFormat"
    UNKNOWN = 0
    TRANSLUCENT = -3
    TRANSPARENT = -2
    OPAQUE = -1
    RGBA_8888 = 1
    RGB_565 = 4


class _AudioAttributesBuilder(JavaObject):
    _java_name = "android.media.AudioAttributes$Builder"

    def __init__(self, *args):
        self._result = AudioAttributes()

    def __getattr__(self, item):
        import _compat
        return _compat.bean(self, "android.media.AudioAttributes$Builder", item)

    def build(self):
        return self._result


class AudioAttributes(JavaObject):
    _java_name = "android.media.AudioAttributes"
    Builder = _AudioAttributesBuilder
    CONTENT_TYPE_UNKNOWN = 0
    CONTENT_TYPE_SPEECH = 1
    CONTENT_TYPE_MUSIC = 2
    CONTENT_TYPE_MOVIE = 3
    CONTENT_TYPE_SONIFICATION = 4
    USAGE_UNKNOWN = 0
    USAGE_MEDIA = 1
    USAGE_VOICE_COMMUNICATION = 2
    USAGE_ALARM = 4
    USAGE_NOTIFICATION = 5
    USAGE_ASSISTANCE_SONIFICATION = 13
    USAGE_GAME = 14


class AndroidStyle(JavaObject):
    _java_name = "android.R$style"
    Theme_Black_NoTitleBar = 0x01030007
    Theme_Black_NoTitleBar_Fullscreen = 0x01030008
    Theme_DeviceDefault_Dialog_Alert = 0x010302d1
    Theme_Translucent_NoTitleBar = 0x0103000f
    Theme_Material_Dialog_Alert = 0x01030226
    Animation_Dialog = 0x01030002
    Animation_Toast = 0x01030004


class ColorMatrix(JavaObject):
    _java_name = "android.graphics.ColorMatrix"

    def __init__(self, values=None):
        self._values = [float(v) for v in values] if values else [
            1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0]

    def reset(self):
        ColorMatrix.__init__(self)

    def set(self, values):
        self._values = [float(v) for v in getattr(values, "_values", values)]

    def getArray(self):
        return list(self._values)

    def setSaturation(self, sat):
        sat = float(sat)
        inv = 1 - sat
        r, g, b = 0.213 * inv, 0.715 * inv, 0.072 * inv
        self._values = [r + sat, g, b, 0, 0, r, g + sat, b, 0, 0, r, g, b + sat, 0, 0, 0, 0, 0, 1, 0]

    def setScale(self, rs, gs, bs, a_s):
        self._values = [rs, 0, 0, 0, 0, 0, gs, 0, 0, 0, 0, 0, bs, 0, 0, 0, 0, 0, a_s, 0]

    def postConcat(self, other):
        a = self._values
        b = other._values
        out = [0.0] * 20
        for row in range(4):
            for col in range(5):
                value = sum(b[row * 5 + k] * a[k * 5 + col] for k in range(4))
                if col == 4:
                    value += b[row * 5 + 4]
                out[row * 5 + col] = value
        self._values = out

    def preConcat(self, other):
        copy = ColorMatrix(other._values)
        copy.postConcat(self)
        self._values = copy._values


class ColorMatrixColorFilter(JavaObject):
    _java_name = "android.graphics.ColorMatrixColorFilter"

    def __init__(self, matrix=None):
        self._values = getattr(matrix, "_values", matrix)


class BitmapShader(exd_java_more2.Shader):
    _java_name = "android.graphics.BitmapShader"


class StateListDrawable(JavaObject):
    _java_name = "android.graphics.drawable.StateListDrawable"

    def __init__(self, *args):
        self._states = []

    def addState(self, states, drawable):
        self._states.append((list(states or []), drawable))

    def _data(self):
        for states, drawable in self._states:
            if not states and hasattr(drawable, "_data"):
                return drawable._data()
        for _, drawable in self._states:
            if hasattr(drawable, "_data"):
                return drawable._data()
        return {"kind": "flat", "color": 0}


class TextPaint(android_views.Paint):
    _java_name = "android.text.TextPaint"


class BuildConfig(JavaObject):
    _java_name = "org.telegram.messenger.BuildConfig"
    APPLICATION_ID = "com.exteragram.messenger"
    BUILD_TYPE = "release"
    DEBUG = False
    VERSION_CODE = 0
    VERSION_NAME = "desktop"


class _ViewConfigurationInstance(JavaObject):
    _java_name = "android.view.ViewConfiguration"

    def getScaledTouchSlop(self):
        return android_views.dp(8)

    def getScaledDoubleTapSlop(self):
        return android_views.dp(100)

    def getScaledMinimumFlingVelocity(self):
        return android_views.dp(50)

    def getScaledMaximumFlingVelocity(self):
        return android_views.dp(8000)

    def getScaledPagingTouchSlop(self):
        return android_views.dp(16)


class ViewConfiguration(JavaObject):
    _java_name = "android.view.ViewConfiguration"
    _instance = _ViewConfigurationInstance()

    @staticmethod
    def get(*args):
        return ViewConfiguration._instance

    @staticmethod
    def getLongPressTimeout():
        return 500

    @staticmethod
    def getTapTimeout():
        return 100

    @staticmethod
    def getDoubleTapTimeout():
        return 300

    @staticmethod
    def getKeyRepeatTimeout():
        return 500


class PackageManager(JavaObject):
    _java_name = "android.content.pm.PackageManager"
    PERMISSION_GRANTED = 0
    PERMISSION_DENIED = -1
    GET_META_DATA = 128
    GET_ACTIVITIES = 1
    MATCH_DEFAULT_ONLY = 0x10000
    FEATURE_CAMERA = "android.hardware.camera"

    def checkPermission(self, *args):
        return 0

    def hasSystemFeature(self, *args):
        return False

    def getInstalledPackages(self, *args):
        return exd_java.ArrayList()

    def getInstalledApplications(self, *args):
        return exd_java.ArrayList()

    def queryIntentActivities(self, *args):
        return exd_java.ArrayList()

    def getLaunchIntentForPackage(self, *args):
        return None


class HttpsURLConnection(exd_java_more2._HttpConnection):
    _java_name = "javax.net.ssl.HttpsURLConnection"


class BufferedInputStream(JavaObject):
    _java_name = "java.io.BufferedInputStream"

    def __init__(self, source, *args):
        self._source = source

    def read(self, *args):
        return self._source.read(*args)

    def available(self):
        available = getattr(self._source, "available", None)
        return available() if callable(available) else 0

    def readAllBytes(self):
        reader = getattr(self._source, "readAllBytes", None)
        if callable(reader):
            return reader()
        data = self._source.read()
        return data if isinstance(data, (bytes, bytearray)) else b""

    def skip(self, count):
        skip = getattr(self._source, "skip", None)
        return skip(count) if callable(skip) else 0

    def close(self):
        close = getattr(self._source, "close", None)
        if callable(close):
            close()


class BufferedOutputStream(JavaObject):
    _java_name = "java.io.BufferedOutputStream"

    def __init__(self, target, *args):
        self._target = target

    def write(self, *args):
        return self._target.write(*args)

    def flush(self):
        flush = getattr(self._target, "flush", None)
        if callable(flush):
            flush()

    def close(self):
        self.flush()
        close = getattr(self._target, "close", None)
        if callable(close):
            close()


class ZipEntry(JavaObject):
    _java_name = "java.util.zip.ZipEntry"

    def __init__(self, name):
        self._name = str(getattr(name, "_name", name))
        self._size = -1
        self._time = 0

    def getName(self):
        return self._name

    def isDirectory(self):
        return self._name.endswith("/")

    def getSize(self):
        return self._size

    def setTime(self, value):
        self._time = int(value)

    def getTime(self):
        return self._time


class ZipOutputStream(JavaObject):
    _java_name = "java.util.zip.ZipOutputStream"
    DEFLATED = 8
    STORED = 0

    def __init__(self, target, *args):
        self._target = target
        self._buffer = io.BytesIO()
        self._zip = zipfile.ZipFile(self._buffer, "w", zipfile.ZIP_DEFLATED)
        self._entry = None
        self._data = b""

    def putNextEntry(self, entry):
        self.closeEntry()
        self._entry = entry
        self._data = b""

    def write(self, data, offset=0, length=None):
        if isinstance(data, int):
            self._data += bytes([data & 0xFF])
            return
        chunk = _to_bytes(data)
        end = len(chunk) if length is None else int(offset) + int(length)
        self._data += chunk[int(offset):end]

    def closeEntry(self):
        if self._entry is not None:
            self._zip.writestr(self._entry.getName(), self._data)
            self._entry = None
            self._data = b""

    def setLevel(self, *args):
        return None

    def setMethod(self, *args):
        return None

    def finish(self):
        self.closeEntry()

    def close(self):
        self.closeEntry()
        self._zip.close()
        self._target.write(self._buffer.getvalue())
        close = getattr(self._target, "close", None)
        if callable(close):
            close()


class ZipInputStream(JavaObject):
    _java_name = "java.util.zip.ZipInputStream"

    def __init__(self, source, *args):
        reader = getattr(source, "readAllBytes", None)
        data = reader() if callable(reader) else source.read()
        self._zip = zipfile.ZipFile(io.BytesIO(_to_bytes(data)))
        self._names = self._zip.namelist()
        self._index = -1
        self._current = io.BytesIO()

    def getNextEntry(self):
        self._index += 1
        if self._index >= len(self._names):
            return None
        name = self._names[self._index]
        self._current = io.BytesIO(self._zip.read(name))
        entry = ZipEntry(name)
        entry._size = len(self._current.getvalue())
        return entry

    def read(self, buffer=None, offset=0, length=None):
        if buffer is None:
            value = self._current.read(1)
            return value[0] if value else -1
        size = len(buffer) if length is None else int(length)
        chunk = self._current.read(size)
        if not chunk:
            return -1
        for i, value in enumerate(chunk):
            buffer[int(offset) + i] = value - 256 if value > 127 else value
        return len(chunk)

    def readAllBytes(self):
        return self._current.read()

    def closeEntry(self):
        return None

    def close(self):
        self._zip.close()


class ClassLoader(JavaObject):
    _java_name = "java.lang.ClassLoader"

    @staticmethod
    def getSystemClassLoader():
        return ClassLoader()

    def loadClass(self, name, *args):
        found = exd_java.lookup(str(name))
        if found is None:
            raise LookupError("ClassNotFoundException: " + str(name))
        return found


class _DexClassLoader(ClassLoader):
    _java_name = "dalvik.system.BaseDexClassLoader"

    def __init__(self, *args, **kwargs):
        self._args = args

    def loadClass(self, name, *args):
        found = exd_java.lookup(str(name))
        if found is None:
            error = exd_java.lookup("java.lang.ClassNotFoundException")
            if not (isinstance(error, type) and issubclass(error, BaseException)):
                error = LookupError
            raise error(
                "%s: Android code (DEX) is not supported on desktop" % name)
        return found

    def findClass(self, name):
        return self.loadClass(name)


class BaseDexClassLoader(_DexClassLoader):
    _java_name = "dalvik.system.BaseDexClassLoader"


class InMemoryDexClassLoader(_DexClassLoader):
    _java_name = "dalvik.system.InMemoryDexClassLoader"


class DexClassLoader(_DexClassLoader):
    _java_name = "dalvik.system.DexClassLoader"


class PathClassLoader(_DexClassLoader):
    _java_name = "dalvik.system.PathClassLoader"


class SerializedData(JavaObject):
    _java_name = "org.telegram.tgnet.SerializedData"

    def __init__(self, data=None, *args):
        if isinstance(data, int) and not isinstance(data, bool):
            data = None
        self._buffer = io.BytesIO(_to_bytes(data) if data is not None else b"")
        self._out = data is None

    def writeInt32(self, value):
        self._buffer.write(struct.pack("<i", int(value)))

    def writeInt64(self, value):
        self._buffer.write(struct.pack("<q", int(value)))

    def writeBool(self, value):
        self.writeInt32(-1720552011 if value else -1132882121)

    def writeDouble(self, value):
        self._buffer.write(struct.pack("<d", float(value)))

    def writeByteArray(self, data):
        data = _to_bytes(data)
        if len(data) <= 253:
            header = bytes([len(data)])
        else:
            header = bytes([254]) + struct.pack("<I", len(data))[:3]
        padding = (4 - (len(header) + len(data)) % 4) % 4
        self._buffer.write(header + data + b"\x00" * padding)

    def writeString(self, value):
        self.writeByteArray(str(value or "").encode("utf-8"))

    def writeBytes(self, data):
        self._buffer.write(_to_bytes(data))

    def readInt32(self, *args):
        return struct.unpack("<i", self._buffer.read(4))[0]

    def readInt64(self, *args):
        return struct.unpack("<q", self._buffer.read(8))[0]

    def readBool(self, *args):
        return self.readInt32() == -1720552011

    def readDouble(self, *args):
        return struct.unpack("<d", self._buffer.read(8))[0]

    def readByteArray(self, *args):
        first = self._buffer.read(1)[0]
        if first <= 253:
            size = first
            header = 1
        else:
            size = struct.unpack("<I", self._buffer.read(3) + b"\x00")[0]
            header = 4
        data = self._buffer.read(size)
        self._buffer.read((4 - (header + size) % 4) % 4)
        return data

    def readString(self, *args):
        return self.readByteArray().decode("utf-8", errors="replace")

    def toByteArray(self):
        return self._buffer.getvalue()

    def length(self):
        return len(self._buffer.getvalue())

    def remaining(self):
        return len(self._buffer.getvalue()) - self._buffer.tell()

    def getPosition(self):
        return self._buffer.tell()

    def cleanup(self):
        return None


class ProfileStatus(JavaObject):
    _java_name = "com.exteragram.messenger.api.model.ProfileStatus"
    NONE = "NONE"
    DEVELOPER = "DEVELOPER"
    SUPPORTER = "SUPPORTER"
    MODERATOR = "MODERATOR"
    TRANSLATOR = "TRANSLATOR"


class ExifInterface(JavaObject):
    _java_name = "android.media.ExifInterface"
    ORIENTATION_NORMAL = 1
    ORIENTATION_ROTATE_90 = 6
    ORIENTATION_ROTATE_180 = 3
    ORIENTATION_ROTATE_270 = 8
    TAG_ORIENTATION = "Orientation"
    TAG_DATETIME = "DateTime"
    TAG_DATETIME_ORIGINAL = "DateTimeOriginal"
    TAG_DATETIME_DIGITIZED = "DateTimeDigitized"
    TAG_MAKE = "Make"
    TAG_MODEL = "Model"
    TAG_SOFTWARE = "Software"
    TAG_ARTIST = "Artist"
    TAG_COPYRIGHT = "Copyright"
    TAG_IMAGE_DESCRIPTION = "ImageDescription"
    TAG_USER_COMMENT = "UserComment"
    TAG_GPS_LATITUDE = "GPSLatitude"
    TAG_GPS_LATITUDE_REF = "GPSLatitudeRef"
    TAG_GPS_LONGITUDE = "GPSLongitude"
    TAG_GPS_LONGITUDE_REF = "GPSLongitudeRef"
    TAG_GPS_ALTITUDE = "GPSAltitude"
    TAG_IMAGE_WIDTH = "ImageWidth"
    TAG_IMAGE_LENGTH = "ImageLength"

    def __init__(self, path=None, *args):
        self._attributes = {}
        self._path = None
        source = getattr(path, "getAbsolutePath", lambda: path)() if path is not None else None
        try:
            from PIL import Image, ExifTags
            if isinstance(source, str):
                self._path = source
                image = Image.open(source)
            else:
                data = source.read() if hasattr(source, "read") else None
                image = Image.open(io.BytesIO(data)) if data else None
            if image is not None:
                exif = image.getexif()
                names = ExifTags.TAGS
                for key, value in exif.items():
                    self._attributes[str(names.get(key, key))] = value
                for key, value in exif.get_ifd(0x8825).items():
                    self._attributes[str(ExifTags.GPSTAGS.get(key, key))] = value
                self._attributes.setdefault("ImageWidth", image.width)
                self._attributes.setdefault("ImageLength", image.height)
        except Exception:
            pass

    def getAttribute(self, tag):
        value = self._attributes.get(str(tag))
        return None if value is None else str(value)

    def hasAttribute(self, tag):
        return str(tag) in self._attributes

    def getRotationDegrees(self):
        return {6: 90, 3: 180, 8: 270}.get(self.getAttributeInt(ExifInterface.TAG_ORIENTATION, 1), 0)

    def getAttributeInt(self, tag, default=0):
        try:
            return int(self._attributes.get(str(tag), default))
        except Exception:
            return default

    def setAttribute(self, tag, value):
        self._attributes[str(tag)] = value

    def saveAttributes(self):
        from PIL import ExifTags, Image
        numbers = {name: key for key, name in ExifTags.TAGS.items()}
        with Image.open(self._path) as image:
            exif, kind = image.getexif(), image.format
            for name, value in self._attributes.items():
                key = numbers.get(name)
                if key is None or name in ("ImageWidth", "ImageLength", "ExifOffset", "GPSInfo"):
                    continue
                exif[key] = int(value) if str(value).isdigit() else value
            image.load()
            image.save(self._path, kind, exif=exif)

    def getLatLong(self, *args):
        def value(key, ref):
            raw = self._attributes.get(key)
            if not raw:
                return None
            try:
                degrees, minutes, seconds = (float(part) for part in raw)
            except Exception:
                return None
            result = degrees + minutes / 60.0 + seconds / 3600.0
            return -result if str(self._attributes.get(ref, "")).upper() in ("S", "W") else result
        lat = value("GPSLatitude", "GPSLatitudeRef")
        lon = value("GPSLongitude", "GPSLongitudeRef")
        if lat is None or lon is None:
            return None
        if args and isinstance(args[0], list) and len(args[0]) >= 2:
            args[0][0], args[0][1] = lat, lon
            return True
        return [lat, lon]


class _Element(JavaObject):
    _java_name = "android.renderscript.Element"
    U8_4 = staticmethod(lambda *args: _Element())
    U8 = staticmethod(lambda *args: _Element())
    RGBA_8888 = staticmethod(lambda *args: _Element())


def _bitmap_blur(bitmap, radius):
    image = getattr(bitmap, "image", None)
    if image is not None:
        from PIL import ImageFilter
        bitmap.image = image.filter(ImageFilter.GaussianBlur(max(1, float(radius or 1))))
        return bitmap
    ops = getattr(bitmap, "ops", None)
    if not isinstance(ops, list):
        return bitmap
    ops.append({"op": "blur", "radius": max(1, int(round(float(radius or 1))))})
    if hasattr(bitmap, "_rendered"):
        bitmap._rendered = False
    return bitmap


class ImageDecoder(JavaObject):
    _java_name = "android.graphics.ImageDecoder"

    class Source:
        def __init__(self, data=None, path=None):
            self.data = data
            self.path = path

    @staticmethod
    def createSource(*args):
        target = args[-1] if args else None
        if isinstance(target, (bytes, bytearray)):
            return ImageDecoder.Source(data=bytes(target))
        path = getattr(target, "getAbsolutePath", None)
        if callable(path):
            return ImageDecoder.Source(path=path())
        path = getattr(target, "getPath", None)
        if callable(path):
            return ImageDecoder.Source(path=path())
        if hasattr(target, "array"):
            return ImageDecoder.Source(data=bytes(target.array()))
        return ImageDecoder.Source(path=str(target)) if target is not None else ImageDecoder.Source()

    @staticmethod
    def decodeBitmap(source, *args):
        from PIL import Image
        import exd_android
        image = Image.open(io.BytesIO(source.data)) if source.data else Image.open(source.path)
        image.load()
        return exd_android.image_bitmap(image.convert("RGBA"))

    @staticmethod
    def decodeDrawable(source, *args):
        bitmap = ImageDecoder.decodeBitmap(source)
        return android_views.BitmapDrawable(None, bitmap)


class RenderScript(JavaObject):
    _java_name = "android.renderscript.RenderScript"

    @staticmethod
    def create(*args):
        return RenderScript()

    def destroy(self):
        return None

    def finish(self):
        return None


class Allocation(JavaObject):
    _java_name = "android.renderscript.Allocation"
    USAGE_SCRIPT = 1
    USAGE_SHARED = 128
    MipmapControl = type("MipmapControl", (), {"MIPMAP_NONE": 0})

    def __init__(self, bitmap=None, *args):
        self.bitmap = bitmap
        self.image = getattr(bitmap, "image", None)
        self.ops = list(getattr(bitmap, "ops", None) or [])

    @staticmethod
    def createFromBitmap(rs=None, bitmap=None, *args):
        return Allocation(bitmap)

    @staticmethod
    def createTyped(rs=None, type_=None, *args):
        return Allocation(None)

    def getType(self):
        return self

    def copyTo(self, bitmap):
        if self.image is not None and hasattr(bitmap, "image"):
            bitmap.image = self.image.copy()
            return bitmap
        if hasattr(bitmap, "ops"):
            bitmap.ops = list(self.ops)
            if hasattr(bitmap, "_rendered"):
                bitmap._rendered = False
        return bitmap

    def copyFrom(self, bitmap):
        self.bitmap = bitmap
        self.ops = list(getattr(bitmap, "ops", None) or [])

    def destroy(self):
        return None


class ScriptIntrinsicBlur(JavaObject):
    _java_name = "android.renderscript.ScriptIntrinsicBlur"

    def __init__(self):
        self.radius = 5.0
        self.input = None

    @staticmethod
    def create(*args):
        return ScriptIntrinsicBlur()

    def setRadius(self, radius):
        self.radius = float(radius)

    def setInput(self, allocation):
        self.input = allocation

    def forEach(self, output):
        source = self.input if isinstance(self.input, Allocation) else None
        if source is not None and source.image is not None:
            from PIL import ImageFilter
            output.image = source.image.filter(ImageFilter.GaussianBlur(max(1.0, self.radius)))
            return
        ops = source.ops if source is not None else []
        output.ops = list(ops) + [{"op": "blur", "radius": max(1, int(round(self.radius)))}]

    def destroy(self):
        return None


class RenderEffect(JavaObject):
    _java_name = "android.graphics.RenderEffect"

    def __init__(self, radius=0.0):
        self.radius = float(radius)

    @staticmethod
    def createBlurEffect(radius_x=0.0, radius_y=0.0, *args):
        return RenderEffect(max(float(radius_x or 0), float(radius_y or 0)))

    @staticmethod
    def createChainEffect(outer=None, inner=None):
        return RenderEffect(max(getattr(outer, "radius", 0.0), getattr(inner, "radius", 0.0)))

    @staticmethod
    def createColorFilterEffect(*args):
        return RenderEffect(0.0)

    @staticmethod
    def createOffsetEffect(*args):
        return RenderEffect(0.0)


class TableRow(android_views.LinearLayout):
    _java_name = "android.widget.TableRow"
    LayoutParams = android_views.LayoutParams


class TableLayout(android_views.LinearLayout):
    _java_name = "android.widget.TableLayout"
    LayoutParams = android_views.LayoutParams


class _FilterTab(JavaObject):
    _java_name = "org.telegram.ui.Components.FilterTabsView$Tab"

    def __init__(self, ident, title, emoticon="", noanimate=False):
        self.id = int(ident)
        self.title = str(title or "")
        self.emoticon = str(emoticon or "")
        self.noanimate = bool(noanimate)
        self.isDefault = self.isLocked = False
        self.counter = 0


class _TabsDelegate(JavaObject):
    _java_name = "org.telegram.ui.Components.FilterTabsView$FilterTabsViewDelegate"

    def __init__(self, owner):
        self.owner = owner

    def getTabCounter(self, ident):
        return self.owner._counts.get(int(ident), 0)

    def onPageSelected(self, tab, forward):
        if tab and not tab.isLocked and self.owner.selectedTabId != tab.id:
            self.owner.selectTabWithId(tab.id, 1.0)


class FilterTabsView(android_views.FrameLayout):
    _java_name = "org.telegram.ui.Components.FilterTabsView"
    Tab = _FilterTab

    def __init__(self, context=None, *args):
        super().__init__(context)
        self.tabs = exd_java.ArrayList()
        self.positionToStableId = SparseIntArray()
        self.positionToId = SparseIntArray()
        self.idToPosition = SparseIntArray()
        self.positionToCount = SparseIntArray()
        self.delegate = None
        self._signature = None
        self._counts = {}
        self._editing = False
        self.removeTabs()

    def _event(self, name, args, fn):
        import extera_host
        return extera_host._run_virtual(
            "filter_tab", self, "FilterTabsView." + name, list(args),
            original=lambda p: fn(*p.args), always_original=True, exact=True)[0].getResult()

    def bindFilters(self, filters, animated=False, force=False):
        if self.delegate is None:
            self._event("setDelegate", (_TabsDelegate(self),), self.setDelegate)
        signature = tuple((f.id, f.name, f.emoticon, f.locked) for f in filters)
        if force or signature != self._signature:
            self._event("removeTabs", (), self.removeTabs)
            self._signature = signature
            for i, f in enumerate(filters):
                self._event("addTab", (i, f.id, f.name, f.emoticon, exd_java.ArrayList(),
                                       False, f.id == 0, f.locked), self.addTab)
            self._event("finishAddingTabs", (bool(animated),), self.finishAddingTabs)
        for f in filters:
            pos = self.positionForStableId(f.id)
            if pos < 0:
                continue
            self._counts[self.tabs[pos].id] = f.unreadCount
            if f.selected:
                self._select(self.tabs[pos].id, 1.0, False)

        self._event("checkTabsCounter", (), self.checkTabsCounter)

    def setDelegate(self, delegate):
        self.delegate = delegate

    def checkTabsCounter(self):
        for tab in tuple(self.tabs):
            self.notifyTabCounterChanged(tab.id)

    def notifyTabCounterChanged(self, ident):
        pos = self.idToPosition.get(int(ident), -1)
        if pos < 0 or self.delegate is None:
            return
        count = max(0, int(self.delegate.getTabCounter(ident)))
        self.tabs[pos].counter = count
        self.positionToCount.put(pos, count)

    def nativeCounter(self, stable, count):
        pos = self.positionForStableId(stable)
        if pos < 0:
            return count
        tab = self.tabs[pos]
        self._counts[tab.id] = count
        self._event("notifyTabCounterChanged", (tab.id,), self.notifyTabCounterChanged)
        return tab.counter

    def removeTabs(self):
        self.tabs.clear()
        self._counts.clear()
        for mapping in (self.positionToStableId, self.positionToId, self.idToPosition,
                        self.positionToCount):
            mapping.clear()
        self.selectedTabId = self.previousId = -1
        self.currentPosition = self.previousPosition = 0
        self._signature = None
        self.stopAnimatingIndicator()

    def addTab(self, ident, stable, title, icon="", entities=None, noanimate=False,
               default=False, locked=False):
        ident = int(ident)
        pos = len(self.tabs)
        tab = _FilterTab(ident, title, icon, noanimate)
        tab.isDefault, tab.isLocked = bool(default), bool(locked)
        self.tabs.add(tab)
        self.idToPosition.put(ident, pos)
        self.positionToId.put(pos, ident)
        self.positionToStableId.put(pos, int(stable))
        if not pos and self.selectedTabId == -1:
            self.selectedTabId = ident
        if self.selectedTabId == ident:
            self.currentPosition = pos

    def finishAddingTabs(self, animated=False):
        self.requestLayout()
        self.invalidate()

    def getTabsCount(self):
        return len(self.tabs)

    def getTab(self, position):
        return self.tabs[int(position)] if 0 <= int(position) < len(self.tabs) else None

    def positionForStableId(self, stable):
        return next((i for i in range(len(self.tabs))
                     if self.positionToStableId.get(i, -1) == int(stable)), -1)

    def getCurrentStableId(self):
        return self.positionToStableId.get(self.currentPosition, -1)

    def getCurrentTabId(self):
        return self.selectedTabId

    def getFirstTabId(self):
        return self.positionToId.get(0, -1)

    def getLastTabId(self):
        return self.positionToId.get(len(self.tabs) - 1, -1)

    def getDefaultTabId(self):
        return next((t.id for t in self.tabs if t.isDefault), -1)

    def getNextPageId(self, forward):
        return self.positionToId.get(self.currentPosition + (1 if forward else -1), -1)

    def isEmpty(self):
        return not self.tabs

    def isLocked(self, ident):
        tab = self.getTab(self.idToPosition.get(int(ident), -1))
        return bool(tab and tab.isLocked)

    def isFirstTabSelected(self):
        return not self.tabs or self.selectedTabId == self.getFirstTabId()

    isFirstTab = isFirstTabSelected

    def currentTabIsDefault(self):
        return bool(self.tabs and self.getDefaultTabId() == self.selectedTabId)

    def resetTabId(self):
        self.selectedTabId = -1

    def selectFirstTab(self):
        if self.tabs:
            self.scrollToTab(self.tabs[0], 0)

    def selectLastTab(self):
        if self.tabs:
            self.scrollToTab(self.tabs[-1], len(self.tabs) - 1)

    def scrollToTab(self, tab, position):
        if tab is None or tab.id == self.selectedTabId:
            return
        forward = self.currentPosition < int(position)
        if not tab.isLocked:
            self.selectTabWithId(tab.id, 1.0)
        if self.delegate is not None:
            self.delegate.onPageSelected(tab, forward and not tab.isLocked)

    def nativeSelection(self, stable):
        pos = self.positionForStableId(stable)
        if pos >= 0:
            self._event("scrollToTab", (self.tabs[pos].id, pos), lambda *values: None)
            self._event("selectTabWithId", (self.tabs[pos].id, 1.0),
                        lambda ident, progress: self._select(ident, progress, False))

    def selectTabWithId(self, ident, progress):
        self._select(ident, progress, True)

    def _select(self, ident, progress, send):
        pos = self.idToPosition.get(int(ident), -1)
        if pos < 0 or self.tabs[pos].isLocked:
            return
        progress = min(1.0, max(0.0, float(progress)))
        self.animatingIndicatorProgress = progress
        self.manualScrollingToPosition = pos if 0 < progress < 1 else -1
        self.manualScrollingToId = int(ident) if 0 < progress < 1 else -1
        if progress >= 1 and self.selectedTabId != int(ident):
            self.previousPosition, self.previousId = self.currentPosition, self.selectedTabId
            self.currentPosition, self.selectedTabId = pos, int(ident)
            if send:
                import _extera
                _extera.select_dialog_filter(self.getCurrentStableId())
        self.invalidate()

    def isAnimatingIndicator(self):
        return self.manualScrollingToPosition >= 0

    def stopAnimatingIndicator(self):
        self.manualScrollingToPosition = self.manualScrollingToId = -1
        self.animatingIndicatorProgress = 0.0

    def setIsEditing(self, editing):
        self._editing = bool(editing)

    def isEditing(self):
        return self._editing


# Stubs

_STUB_NAMES = (
    "org.telegram.ui.Components.EditTextCaption",
    "org.telegram.ui.Components.CheckBox2",
    "org.telegram.ui.Cells.ChatActionCell",
    "com.exteragram.messenger.pillstack.ui.PillStackPreferencesActivity",
    "android.view.Surface",
    "org.telegram.ui.Stories.DarkThemeResourceProvider",
    "org.telegram.ui.Components.ChatAttachAlertPhotoLayoutPreview",
    "com.exteragram.messenger.plugins.models.CustomSetting",
    "com.exteragram.messenger.plugins.models.CustomSetting$Factory",
    "org.telegram.ui.ContentPreviewViewer$1",
    "org.telegram.ui.Components.Reactions.ReactionsLayoutInBubble",
    "org.telegram.ui.Components.Reactions.ReactionsLayoutInBubble$VisibleReaction",
    "org.telegram.ui.Components.UniversalRecyclerView",
    "org.telegram.messenger.DownloadController",
    "org.telegram.ui.ArticleViewer$WindowView",
    "org.telegram.ui.Cells.HeaderCell",
    "android.app.ProgressDialog",
    "org.telegram.ui.Components.ColorPicker",
    "org.telegram.ui.Components.ColorPicker$ColorPickerDelegate",
)


def _stub(name):
    short = name.rsplit(".", 1)[-1].split("$")[-1]
    cls = type(short, (JavaObject,), {"_java_name": name, "_exd_stub": True})
    holder = {}

    def get_instance(*args):
        if "value" not in holder:
            holder["value"] = cls()
        return holder["value"]

    cls.getInstance = staticmethod(get_instance)
    return cls


_stubs = {name: _stub(name) for name in _STUB_NAMES}
_stubs["com.exteragram.messenger.plugins.models.CustomSetting"].Factory = _stubs[
    "com.exteragram.messenger.plugins.models.CustomSetting$Factory"]
_stubs["org.telegram.ui.Components.Reactions.ReactionsLayoutInBubble"].VisibleReaction = _stubs[
    "org.telegram.ui.Components.Reactions.ReactionsLayoutInBubble$VisibleReaction"]
_stubs["org.telegram.ui.Components.ColorPicker"].ColorPickerDelegate = _stubs[
    "org.telegram.ui.Components.ColorPicker$ColorPickerDelegate"]


exd_java._register(
    FilterTabsView, _FilterTab, _TabsDelegate, ArgbEvaluator, CubicBezierInterpolator, LongSparseArray, AndroidLongSparseArray, SparseArray, SparseIntArray, SparseBooleanArray, SparseLongArray,
    Consumer, ExoConsumer, JavaConsumer, InputMethodManager, PixelFormat, _AudioAttributesBuilder,
    AudioAttributes, AndroidStyle, ColorMatrix, ColorMatrixColorFilter, BitmapShader,
    StateListDrawable, TextPaint, BuildConfig, ViewConfiguration, PackageManager,
    HttpsURLConnection, BufferedInputStream, BufferedOutputStream, ZipEntry, ZipOutputStream,
    ZipInputStream, ClassLoader, BaseDexClassLoader, InMemoryDexClassLoader, DexClassLoader, PathClassLoader, SerializedData, ProfileStatus, ExifInterface, _Element,
    RenderScript, Allocation, ScriptIntrinsicBlur, RenderEffect, ImageDecoder, TableRow, TableLayout, *_stubs.values())
