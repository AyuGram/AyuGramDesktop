import os
import time

import exd_java
from exd_java import JavaObject, File

_START = time.monotonic()


# Process

class Process(JavaObject):
    _java_name = "android.os.Process"
    THREAD_PRIORITY_DEFAULT = 0
    THREAD_PRIORITY_LOWEST = 19
    THREAD_PRIORITY_BACKGROUND = 10
    THREAD_PRIORITY_FOREGROUND = -2
    THREAD_PRIORITY_DISPLAY = -4
    THREAD_PRIORITY_URGENT_DISPLAY = -8
    THREAD_PRIORITY_AUDIO = -16
    SYSTEM_UID = 1000

    @staticmethod
    def myPid():
        return os.getpid()

    @staticmethod
    def myTid():
        import threading
        return threading.get_native_id()

    @staticmethod
    def myUid():
        return 10000

    @staticmethod
    def killProcess(pid):
        return None

    @staticmethod
    def sendSignal(pid, signal):
        return None

    @staticmethod
    def setThreadPriority(*args):
        return None

    @staticmethod
    def getThreadPriority(tid=0):
        return 0

    @staticmethod
    def getStartElapsedRealtime():
        return int(_START * 1000)

    @staticmethod
    def getElapsedCpuTime():
        return int(time.process_time() * 1000)

    @staticmethod
    def is64Bit():
        return True


# Environment

def _known_folder(name):
    home = os.path.expanduser("~")
    candidates = {
        "Download": "Downloads",
        "Movies": "Videos",
        "Pictures": "Pictures",
        "Music": "Music",
        "Documents": "Documents",
        "DCIM": "Pictures",
    }
    folder = os.path.join(home, candidates.get(name, name))
    return folder


class Environment(JavaObject):
    _java_name = "android.os.Environment"
    DIRECTORY_DOWNLOADS = "Download"
    DIRECTORY_MOVIES = "Movies"
    DIRECTORY_PICTURES = "Pictures"
    DIRECTORY_MUSIC = "Music"
    DIRECTORY_DOCUMENTS = "Documents"
    DIRECTORY_DCIM = "DCIM"
    DIRECTORY_PODCASTS = "Podcasts"
    DIRECTORY_RINGTONES = "Ringtones"
    DIRECTORY_ALARMS = "Alarms"
    DIRECTORY_NOTIFICATIONS = "Notifications"
    DIRECTORY_SCREENSHOTS = "Screenshots"
    MEDIA_MOUNTED = "mounted"

    @staticmethod
    def getExternalStoragePublicDirectory(kind):
        return File(_known_folder(str(kind)))

    @staticmethod
    def getExternalStorageDirectory():
        return File(os.path.expanduser("~"))

    @staticmethod
    def getDataDirectory():
        base = os.environ.get("APPDATA") or os.path.expanduser("~")
        return File(base)

    @staticmethod
    def getDownloadCacheDirectory():
        import tempfile
        return File(tempfile.gettempdir())

    @staticmethod
    def getRootDirectory():
        return File(os.path.abspath(os.sep))

    @staticmethod
    def getExternalStorageState(*args):
        return "mounted"

    @staticmethod
    def isExternalStorageManager(*args):
        return True


# Colors

class ColorStateList(JavaObject):
    _java_name = "android.content.res.ColorStateList"

    def __init__(self, states=None, colors=None):
        values = list(colors or [])
        self._color = values[-1] if values else 0

    @staticmethod
    def valueOf(color):
        result = ColorStateList()
        result._color = int(color)
        return result

    def getDefaultColor(self):
        return self._color

    def getColorForState(self, state, default=0):
        return self._color

    def isStateful(self):
        return False

    def withAlpha(self, alpha):
        return ColorStateList.valueOf((int(alpha) << 24) | (self._color & 0xFFFFFF))


# Text

class Spanned(JavaObject):
    _java_name = "android.text.Spanned"
    SPAN_INCLUSIVE_EXCLUSIVE = 17
    SPAN_INCLUSIVE_INCLUSIVE = 18
    SPAN_EXCLUSIVE_EXCLUSIVE = 33
    SPAN_EXCLUSIVE_INCLUSIVE = 34
    SPAN_PARAGRAPH = 51
    SPAN_POINT_MARK = 17
    SPAN_MARK_POINT = 34


class SpannableString(Spanned):
    _java_name = "android.text.SpannableString"

    def __init__(self, text=""):
        self._text = str(text) if text is not None else ""
        self._spans = list(text._spans) if isinstance(text, SpannableString) else []

    @staticmethod
    def valueOf(text):
        return SpannableString(text)

    def setSpan(self, span, start, end, flags=0):
        if not 0 <= int(start) <= int(end) <= self.length():
            raise IndexError("span outside text")
        self.removeSpan(span)
        self._spans.append((span, int(start), int(end), int(flags)))

    def removeSpan(self, span):
        self._spans = [s for s in self._spans if s[0] is not span]

    def getSpans(self, start=0, end=None, kind=None):
        end = self.length() if end is None else int(end)
        if isinstance(kind, exd_java.JavaClassInfo):
            kind = kind._class
        return [span for span, left, right, _ in self._spans
                if left <= end and right >= start
                and (start == end or left == right or (left < end and right > start))
                and (kind is None or (isinstance(kind, type) and isinstance(span, kind)))]

    def getSpanFlags(self, span):
        return next((s[3] for s in self._spans if s[0] is span), 0)

    def getSpanStart(self, span):
        return next((s[1] for s in self._spans if s[0] is span), -1)

    def getSpanEnd(self, span):
        return next((s[2] for s in self._spans if s[0] is span), -1)

    def length(self):
        return len(self._text.encode("utf-16-le", "surrogatepass")) // 2

    def charAt(self, index):
        return self.subSequence(int(index), int(index) + 1).toString()

    def subSequence(self, start, end):
        start, end = int(start), int(end)
        if not 0 <= start <= end <= self.length():
            raise IndexError("range outside text")
        raw = self._text.encode("utf-16-le", "surrogatepass")
        result = SpannableString(raw[2 * start:2 * end].decode("utf-16-le", "surrogatepass"))
        for span, left, right, flags in self._spans:
            if right > start and left < end:
                result.setSpan(span, max(start, left) - start, min(end, right) - start, flags)
        return result

    def toString(self):
        return self._text

    def __str__(self):
        return self._text

    def __len__(self):
        return len(self._text)


class SpannableStringBuilder(SpannableString):
    _java_name = "android.text.SpannableStringBuilder"

    @staticmethod
    def valueOf(text):
        return SpannableStringBuilder(text)

    def append(self, text, *args):
        start = self.length()
        if len(args) == 2 and not isinstance(args[0], int):
            self.replace(start, start, text)
            self.setSpan(args[0], start, self.length(), args[1])
            return self
        return self.replace(start, start, text, *args)

    def insert(self, where, text, *args):
        return self.replace(where, where, text, *args)

    def replace(self, start, end, text, *args):
        start, end = int(start), int(end)
        if not 0 <= start <= end <= self.length():
            raise IndexError("range outside text")
        if len(args) == 2:
            text = SpannableString(text).subSequence(*args)
        replacement = SpannableString(text)
        raw = self._text.encode("utf-16-le", "surrogatepass")
        extra = str(replacement).encode("utf-16-le", "surrogatepass")
        self._text = (raw[:start * 2] + extra + raw[end * 2:]).decode("utf-16-le", "surrogatepass")
        length = len(extra) // 2
        delta = length - (end - start)

        def shift(index, point):
            if index < start:
                return index
            if index > end:
                return index + delta
            if end > start and index in (start, end):
                return start if index == start else start + length
            return start + length if point else start

        old, self._spans = self._spans, []
        for span, left, right, flags in old:
            left = shift(left, (flags & 0xf0) == 0x20)
            right = shift(right, (flags & 0x0f) == 2)
            if left < right or (left == right and flags & 0x33 != 0x21):
                self._spans.append((span, left, right, flags))
        for span, left, right, flags in replacement._spans:
            self.setSpan(span, start + left, start + right, flags)
        return self

    def delete(self, start, end):
        return self.replace(start, end, "")

    def clear(self):
        self._text = ""
        self._spans = []

    def clearSpans(self):
        self._spans = []


class _Span(JavaObject):
    def __init__(self, *args):
        self._args = args

    def updateDrawState(self, *args):
        return None


class ForegroundColorSpan(_Span):
    _java_name = "android.text.style.ForegroundColorSpan"

    def getForegroundColor(self):
        return int(self._args[0]) if self._args else 0


class BackgroundColorSpan(_Span):
    _java_name = "android.text.style.BackgroundColorSpan"

    def getBackgroundColor(self):
        return int(self._args[0]) if self._args else 0


class StyleSpan(_Span):
    _java_name = "android.text.style.StyleSpan"

    def getStyle(self):
        return int(self._args[0]) if self._args else 0


class RelativeSizeSpan(_Span):
    _java_name = "android.text.style.RelativeSizeSpan"


class AbsoluteSizeSpan(_Span):
    _java_name = "android.text.style.AbsoluteSizeSpan"


class UnderlineSpan(_Span):
    _java_name = "android.text.style.UnderlineSpan"


class StrikethroughSpan(_Span):
    _java_name = "android.text.style.StrikethroughSpan"


class ClickableSpan(_Span):
    _java_name = "android.text.style.ClickableSpan"

    def onClick(self, view):
        return None


class URLSpan(_Span):
    _java_name = "android.text.style.URLSpan"

    def getURL(self):
        return str(self._args[0]) if self._args else ""


def apply_entities(text, entities):
    if not isinstance(text, SpannableString):
        return False
    from exd_java_more5 import QuoteSpan
    constructors = {
        "TL_messageEntityBold": lambda: StyleSpan(1),
        "TL_messageEntityItalic": lambda: StyleSpan(2),
        "TL_messageEntityStrike": StrikethroughSpan,
        "TL_messageEntityUnderline": UnderlineSpan,
        "TL_messageEntityBlockquote": QuoteSpan,
    }
    added = False
    for entity in entities or ():
        make = constructors.get(type(entity).__name__)
        if make is None:
            continue
        start = int(entity.offset)
        end = start + int(entity.length)
        if not 0 <= start < end <= text.length():
            continue
        span = make()
        if isinstance(span, QuoteSpan):
            span.collapsed = bool(getattr(entity, "collapsed", False))
        text.setSpan(span, start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
        added = True
    return added


def text_entities(text):
    if not isinstance(text, SpannableString):
        return []
    from exd_java_more5 import QuoteSpan
    result = []
    for span, start, end, _ in text._spans:
        if not 0 <= start < end <= text.length():
            continue
        entry = {"offset": start, "length": end - start}
        if isinstance(span, QuoteSpan):
            entry.update(type="blockquote", collapsed=bool(vars(span).get("collapsed")))
        elif isinstance(span, StyleSpan):
            for bit, name in ((1, "bold"), (2, "italic")):
                if span.getStyle() & bit:
                    result.append(dict(entry, type=name))
            continue
        elif isinstance(span, UnderlineSpan):
            entry["type"] = "underline"
        elif isinstance(span, StrikethroughSpan):
            entry["type"] = "strike"
        else:
            continue
        result.append(entry)
    return sorted(result, key=lambda item: (item["offset"], -item["length"]))


class TypefaceSpan(_Span):
    _java_name = "android.text.style.TypefaceSpan"


class ImageSpan(_Span):
    _java_name = "android.text.style.ImageSpan"


class ReplacementSpan(_Span):
    _java_name = "android.text.style.ReplacementSpan"


# Dialogs

class DialogObject(JavaObject):
    _java_name = "org.telegram.messenger.DialogObject"

    @staticmethod
    def isUserDialog(dialog_id):
        return int(dialog_id) > 0

    @staticmethod
    def isChatDialog(dialog_id):
        return int(dialog_id) < 0

    @staticmethod
    def isEncryptedDialog(dialog_id):
        return False

    @staticmethod
    def isFolderDialogId(dialog_id):
        return 0 < int(dialog_id) < 8

    @staticmethod
    def getEncryptedChatId(dialog_id):
        return 0

    @staticmethod
    def makeEncryptedDialogId(chat_id):
        return 0

    @staticmethod
    def getFolderId(dialog_id):
        return 0

    @staticmethod
    def isChannel(dialog):
        peer = getattr(dialog, "peer", None)
        return bool(getattr(peer, "channel_id", 0))

    @staticmethod
    def getDialogId(dialog):
        return int(getattr(dialog, "id", 0) or 0)

    @staticmethod
    def getPeerDialogId(peer):
        if peer is None:
            return 0
        user_id = getattr(peer, "user_id", 0) or 0
        if user_id:
            return int(user_id)
        chat_id = getattr(peer, "chat_id", 0) or 0
        if chat_id:
            return -int(chat_id)
        channel_id = getattr(peer, "channel_id", 0) or 0
        return -int(channel_id)

    @staticmethod
    def getLastMessageOrDraftDate(dialog, draft=None):
        draft_date = int(getattr(draft, "date", 0) or 0)
        return max(int(getattr(dialog, "last_message_date", 0) or 0), draft_date)

    @staticmethod
    def getEmojiStatusDocumentId(status):
        return int(getattr(status, "document_id", 0) or 0)

    @staticmethod
    def getEmojiStatusUntil(status):
        return int(getattr(status, "until", 0) or 0)


exd_java._register(
    Process, Environment, ColorStateList, Spanned, SpannableString,
    SpannableStringBuilder, ForegroundColorSpan, BackgroundColorSpan,
    StyleSpan, RelativeSizeSpan, AbsoluteSizeSpan, UnderlineSpan,
    StrikethroughSpan, ClickableSpan, URLSpan, TypefaceSpan, ImageSpan,
    ReplacementSpan, DialogObject)
