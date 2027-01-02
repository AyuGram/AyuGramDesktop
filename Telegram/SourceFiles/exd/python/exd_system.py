import json
import os
import sys
import time

import _compat
import exd_java

_cache = [0.0, {}]
_volume_max = 15


def state(name=None, default=None):
    if time.monotonic() - _cache[0] > 0.25:
        native = getattr(sys.modules["_extera"], "system_state", None)
        _cache[1] = json.loads(native() or "{}") if native else {}
        _cache[0] = time.monotonic()
    if name is None:
        return _cache[1]
    if name not in _cache[1] and default is None:
        raise _compat.UnsupportedOperationException("system value %s is not available on desktop" % name)
    return _cache[1].get(name, default)


# Power

def _saving(self=None):
    return bool(state("battery_saving", False))


def _battery(self, ident):
    ident = int(ident)
    if ident == 4:
        level = int(state("battery"))
        return 100 if level < 0 else level
    if ident == 6:
        return 2 if state("charging", False) else 3
    raise _compat.UnsupportedOperationException("battery property %d is not available on desktop" % ident)


# Memory

def _memory(self, info):
    info.totalMem = int(state("memory_total"))
    info.availMem = int(state("memory_free"))
    info.threshold = info.totalMem // 20
    info.lowMemory = info.availMem < info.threshold


def _memory_class(self):
    return int(state("memory_total")) // (1 << 20)


class RunningAppProcessInfo(exd_java.JavaObject):
    _java_name = "android.app.ActivityManager$RunningAppProcessInfo"
    IMPORTANCE_FOREGROUND = 100
    IMPORTANCE_VISIBLE = 200
    IMPORTANCE_BACKGROUND = 400

    def __init__(self):
        self.pid = os.getpid()
        self.processName = "com.exteragram.messenger"
        self.importance = 100 if state("active", False) else 200


def _processes(self):
    return exd_java.ArrayList([RunningAppProcessInfo()])


# Audio

def _music_only(stream):
    if int(stream) != 3:
        raise _compat.UnsupportedOperationException("only the music stream is available on desktop")


def _get_volume(self, stream=3):
    _music_only(stream)
    return int(round(float(state("song_volume")) * _volume_max))


def _set_volume(self, stream, value, flags=0):
    _music_only(stream)
    sys.modules["_extera"].set_song_volume(max(0, min(_volume_max, int(value))) / _volume_max)
    _cache[0] = 0.0


def _adjust_volume(self, stream, direction, flags=0):
    _set_volume(self, stream, _get_volume(self, stream) + int(direction))


def _playing(self):
    raw = getattr(sys.modules["_extera"], "player_state", None)
    return bool(json.loads(raw() or "{}").get("playing")) if raw else False


# Network

def _online(self=None):
    native = getattr(sys.modules["_extera"], "connection_state", None)
    return int(native()) in (3, 5) if native else False


def _network_kind(self):
    return {"wifi": 1, "ethernet": 9}.get(state("transport", ""), -1)


def _network_name(self):
    return {"wifi": "WIFI", "ethernet": "ETHERNET"}.get(state("transport", ""), "UNKNOWN")


def _capability(self, value):
    value = int(value)
    if value in (12, 16):
        return _online()
    if value == 11:
        return state("transport", "") in ("wifi", "ethernet")
    return False


def _transport(self, value):
    return int(value) == {"wifi": 1, "ethernet": 3}.get(state("transport", ""), -1)


# Notifications

def _notifications(self=None):
    return bool(state("notifications", False))


def _locked(self=None):
    return bool(state("passcode", False))


def _foreground(self=None):
    return bool(state("active", False))


# Lite mode

_LITE = {1: 1 << 1, 2: 1 << 2, 4: 1 << 3, 8: 1 << 4, 16: 1 << 5, 128: 1 << 6, 512: 1 << 8, 1024: 1 << 7}


def _lite_value(*args):
    saving = int(state("power_saving", 0))
    value = 0x7FFF
    for flag, native in _LITE.items():
        if saving & native:
            value &= ~flag
    return value


def _lite(flag):
    return bool(_lite_value() & int(flag))


def _patch(name, **methods):
    cls = exd_java.lookup(name)
    if not isinstance(cls, type):
        return
    for key, value in methods.items():
        setattr(cls, key, value)


def install():
    _patch("android.os.PowerManager", isPowerSaveMode=_saving, isInteractive=lambda self: True)
    _patch("android.os.BatteryManager", getIntProperty=_battery, isCharging=lambda self: bool(state("charging", False)))
    _patch("android.app.ActivityManager", getMemoryInfo=_memory, getMemoryClass=_memory_class,
           getLargeMemoryClass=_memory_class, getRunningAppProcesses=_processes,
           isLowRamDevice=lambda self: _memory_class(self) < 2048, RunningAppProcessInfo=RunningAppProcessInfo)
    _patch("android.media.AudioManager", getStreamVolume=_get_volume, setStreamVolume=_set_volume,
           adjustStreamVolume=_adjust_volume, getStreamMaxVolume=lambda self, *args: _volume_max,
           getStreamMinVolume=lambda self, *args: 0, isMusicActive=_playing,
           getRingerMode=lambda self: 2 if _notifications() else 0)
    _patch("android.net.NetworkInfo", isAvailable=_online, isConnected=_online,
           isConnectedOrConnecting=lambda self: True, getType=_network_kind, getTypeName=_network_name)
    _patch("android.net.NetworkCapabilities", hasCapability=_capability, hasTransport=_transport)
    _patch("android.view.Display", getRefreshRate=lambda self: float(state("refresh_rate")))
    for name in ("android.app.NotificationManager", "androidx.core.app.NotificationManagerCompat"):
        _patch(name, areNotificationsEnabled=_notifications)
    _patch("android.app.KeyguardManager", isKeyguardLocked=_locked, isDeviceLocked=_locked)
    _patch("com.exteragram.messenger.utils.AppUtils", isAppInBackground=staticmethod(lambda *a: not _foreground()))
    _patch("org.telegram.messenger.LiteMode", isEnabled=staticmethod(_lite), isEnabledSetting=staticmethod(_lite),
           getValue=staticmethod(_lite_value), isPowerSaverApplied=staticmethod(lambda *a: _saving()))
    exd_java._CLASSES[RunningAppProcessInfo._java_name] = RunningAppProcessInfo
