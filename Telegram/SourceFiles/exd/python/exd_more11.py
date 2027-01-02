import exd_java


def _set(name, **fields):
    cls = exd_java.lookup(name)
    if not isinstance(cls, type):
        return
    for key, value in fields.items():
        if not any(key in base.__dict__ for base in cls.__mro__):
            setattr(cls, key, value)


# Bitmap

def _is_recycled(self):
    return bool(self.__dict__.get("_recycled"))


def _pixel(self, x, y):
    image = getattr(self, "image", None)
    if image is None:
        return 0
    red, green, blue, alpha = image.convert("RGBA").getpixel((int(x), int(y)))
    value = (alpha << 24) | (red << 16) | (green << 8) | blue
    return value - (1 << 32) if value >= 1 << 31 else value


def _recycle(self):
    self._recycled = True


def _thread_chat(self):
    import _extera
    return bool(int(_extera.current_topic() or 0))


# Lists

def _sub_list(self, start, end):
    return exd_java.ArrayList(list(self)[int(start):int(end)])


# Classes

def _is_instance(self, value):
    return isinstance(value, self._class) if isinstance(getattr(self, "_class", None), type) else False


# Bars

def _bar_y(self):
    element = _header()
    return float(element.y) if element is not None else 0.0


def _header():
    import exd_ui
    return exd_ui.find("HistoryView::TopBarWidget")


# Message rows

def _row_y(self):
    return float(self.__dict__.get("_y", 0))


def install():
    import android_views
    if "isRecycled" not in android_views.Bitmap.__dict__:
        android_views.Bitmap.isRecycled = _is_recycled
    for name, method in (("getPixel", _pixel), ("recycle", _recycle)):
        if name not in android_views.Bitmap.__dict__:
            setattr(android_views.Bitmap, name, method)
    if "subList" not in exd_java.ArrayList.__dict__:
        exd_java.ArrayList.subList = _sub_list
    if "isInstance" not in exd_java.JavaClassInfo.__dict__:
        exd_java.JavaClassInfo.isInstance = _is_instance
    import extera_host
    extera_host._ChatMessageCell.getY = _row_y
    extera_host._ChatMessageCell.getTop = lambda self: int(self.getY())
    _set("org.telegram.ui.ActionBar.ActionBar", getY=_bar_y, getTop=lambda self: int(self.getY()))
    _set("org.telegram.ui.ChatActivity", currentEncryptedChat=None, pullingDownDrawable=None, searchingQuery=None,
         isThreadChat=_thread_chat, isTopic=property(_thread_chat))
    _set("org.telegram.messenger.UserObject",
         isBotForum=staticmethod(lambda user: bool(getattr(user, "bot_forum_view", False))))
    _set("org.telegram.ui.PhotoViewer", videoPlayer=None)
    _set("org.telegram.messenger.MessageObject", videoEditedInfo=None)
    _set("org.telegram.ui.Cells.ProfileSearchCell", allowBotOpenButton=False)
    _set("org.telegram.ui.CastSync", isActive=staticmethod(lambda: False))
    _set("org.telegram.ui.Components.FragmentContextView", fragment=property(lambda self: _fragment()))


def _fragment():
    import tgnet_bridge
    return tgnet_bridge.navigation.getLastFragment()
