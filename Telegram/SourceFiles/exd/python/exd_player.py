import sys
import android_views
import exd_java
from exd_java import JavaObject

_state = {"alert": None}


# Menu

class ActionBarMenuSubItem(android_views.TextView):
    _java_name = "org.telegram.ui.ActionBar.ActionBarMenuSubItem"

    def __init__(self, context=None, *args):
        super().__init__(context)
        self.item_id = 0
        self.icon = 0
        self.shown = True
        self.checked = False

    def setTextAndIcon(self, text, icon=0, *args):
        self.setText(text)
        self.icon = icon

    def setIcon(self, icon):
        self.icon = icon

    def setChecked(self, value):
        self.checked = bool(value)

    def setVisibility(self, value):
        super().setVisibility(value)
        self.shown = int(value) == 0

    def getTextView(self):
        return self

    def setColors(self, *args):
        pass

    def setSelectorColor(self, *args):
        pass

    def setItemHeight(self, *args):
        pass

    def openSwipeBack(self):
        pass


class ActionBarMenuItem(android_views.View):
    _java_name = "org.telegram.ui.ActionBar.ActionBarMenuItem"

    def __init__(self, context=None, *args):
        super().__init__(context)
        self._items = []
        self.popupLayout = self
        self._delegate = None
        self._listener = None
        self._expanded = False

    def _find(self, item_id):
        for item in self._items:
            if item.item_id == int(item_id):
                return item
        return None

    def addSubItem(self, item_id, icon=0, text=None, *args):
        if text is None and not isinstance(icon, int):
            icon, text = 0, icon
        item = self._find(item_id) or ActionBarMenuSubItem()
        item.item_id = int(item_id)
        item.setTextAndIcon("" if text is None else str(text), icon)
        if item not in self._items:
            import extera_host
            item._parent = self
            item._menu_owner = extera_host.owner_now()
            self._items.append(item)
        return item

    lazilyAddSubItem = addSubItem
    addSwipeBackItem = addSubItem

    def addItem(self, item_id=0, icon=0, *args):
        return self.addSubItem(item_id, icon, *args[:1])

    def addColoredGap(self, *args):
        return android_views.View()

    def addDivider(self, *args):
        return android_views.View()

    def getSubItem(self, item_id):
        return self._find(item_id)

    def setSubItemShown(self, item_id, shown):
        item = self._find(item_id)
        if item is not None:
            item.shown = bool(shown)

    def setSubItemVisibility(self, item_id, shown):
        self.setSubItemShown(item_id, shown)

    def showSubItem(self, item_id, *args):
        self.setSubItemShown(item_id, True)

    def hideSubItem(self, item_id):
        self.setSubItemShown(item_id, False)

    def isSubItemVisible(self, item_id):
        item = self._find(item_id)
        return bool(item and item.shown)

    def findViewWithTag(self, tag):
        return next((item for item in self._items if item.getTag() == tag), None)

    def getChildCount(self):
        return len(self._items)

    def getChildAt(self, index):
        return self._items[index] if 0 <= index < len(self._items) else None

    def removeView(self, child):
        if child in self._items:
            self._items.remove(child)
            child._parent = None
            with android_views._lock:
                android_views._views.pop(child._id, None)
                android_views._owners.pop(child._id, None)

    def removeAllSubItems(self):
        for item in list(self._items):
            self.removeView(item)

    def hasSubMenu(self):
        return bool(self._items)

    def toggleSubMenu(self, *args):
        if self._expanded:
            self.closeSubMenu()
        else:
            self._expanded = bool(self._visible())
        return self._expanded

    def closeSubMenu(self):
        if self._expanded:
            self._expanded = False
            if self._listener is not None:
                android_views.call_listener(self._listener, "onDismiss")

    def isSubMenuShowing(self):
        return self._expanded

    def setDelegate(self, delegate):
        self._delegate = delegate

    def setOnMenuDismiss(self, listener):
        self._listener = listener

    def setShowSubmenuByMove(self, *args):
        pass

    def setSubMenuOpenSide(self, *args):
        pass

    def setIcon(self, *args):
        pass

    def setIconColor(self, *args):
        pass

    def getPopupLayout(self):
        return self

    def _visible(self):
        return [item for item in self._items if item.shown]

    def _clicked(self, item_id):
        item = self._find(item_id)
        if item is not None and item._click is not None:
            android_views.call_listener(item._click, "onClick", item)
        delegate = self._delegate
        if delegate is not None:
            android_views.call_listener(delegate, "onItemClick", int(item_id))


# Player

class AudioPlayerAlert(JavaObject):
    _java_name = "org.telegram.ui.Components.AudioPlayerAlert"

    def __init__(self, context=None, resources_provider=None, *args):
        self.parentActivity = context
        self.optionsButton = ActionBarMenuItem(context)
        self.menuItem = self.optionsButton
        self.playbackSpeedButton = ActionBarMenuItem(context)
        self.titleTextView = android_views.TextView(context)
        self.authorTextView = android_views.TextView(context)
        self._shown = False
        self.currentMessageObject = None
        self.playingMessageObject = None
        self.currentAccount = 0
        self.positionMs = 0
        self.durationMs = 0
        self.audioProgress = 0.0
        self.seekBar = android_views.SeekBar(context)
        self.seekBar.setMax(10000)
        self._track = {}

    def onSubItemClick(self, item_id, *args):
        self.optionsButton._clicked(int(item_id))

    def updateTitle(self, animated=False, *args):
        message = self.currentMessageObject
        title = self._track.get("title")
        artist = self._track.get("performer")
        if title is None or artist is None:
            if message is None:
                import client_utils
                message = client_utils.get_media_controller().getPlayingMessageObject()
            if message is not None:
                title = message.getMusicTitle()
                artist = message.getMusicAuthor()
        from base_plugin import _partial
        for index, (view, value) in enumerate(((self.titleTextView, title), (self.authorTextView, artist))):
            _partial("AudioPlayerAlert.updateTitle", "call", "TextView.setText",
                     self, view, (value or "",), view.setText, index)

    def updateProgress(self, message=None, *args):
        message = message if message is not None else self.currentMessageObject
        if message is not None:
            self.audioProgress = max(0.0, min(1.0, float(message.audioProgress)))
        else:
            self.audioProgress = min(1.0, self.positionMs / max(1, self.durationMs))
        self.seekBar.setProgress(round(self.audioProgress * 10000))

    def show(self):
        self._shown = True
        _state["alert"] = self

    def dismiss(self):
        self.optionsButton.closeSubMenu()
        self._shown = False
        if _state["alert"] is self:
            _state["alert"] = None

    def isShowing(self):
        return self._shown

    def getContainer(self):
        return self.optionsButton

    def didReceivedNotification(self, event, account, *args):
        from exd_android import NotificationCenter as Center
        if account != self.currentAccount:
            return
        if event == Center.messagePlayingProgressDidChanged:
            self.updateProgress(self.currentMessageObject)
        elif event == Center.messagePlayingDidStart:
            self.updateTitle(False)
        elif event == Center.messagePlayingDidReset:
            self.positionMs = self.durationMs = 0
            self.currentMessageObject = self.playingMessageObject = None
            self._track = {}
            self.updateProgress()


class ExpressiveStateDrawable(android_views.Drawable):
    _java_name = "com.exteragram.messenger.player.ui.ExpressiveStateDrawable"

    def __init__(self, radius=0, color=0):
        self.radius = float(radius)
        self.color = int(color)
        self.pressProgress = 0.0

    def getPressProgress(self):
        return self.pressProgress

    def getCornerRadius(self):
        return self.radius * (1.0 - 0.2 * self.pressProgress)

    def setCornerRadius(self, value):
        self.radius = max(0.0, float(value))

    def setColor(self, color):
        self.color = int(color)

    def _data(self):
        return {"kind": "round", "color": self.color, "radius": self.getCornerRadius()}


class PlayerCoverView(android_views.ImageView):
    _java_name = "com.exteragram.messenger.player.ui.PlayerCoverView"

    def __init__(self, context=None):
        super().__init__(context)
        self.shape = ExpressiveStateDrawable()
        self.setBackground(self.shape)

    def setCornerRadius(self, radius):
        self.shape.setCornerRadius(radius)

    def getCornerRadius(self):
        return self.shape.getCornerRadius()


class PlayerLayout(android_views.FrameLayout):
    _java_name = "com.exteragram.messenger.player.MusicPlayerSheet$PlayerLayout"

    def __init__(self, context, owner):
        super().__init__(context)
        self.sheet = owner
        setattr(self, "this$0", owner)
        self._rects = {}
        self._attached = False
        self._touch_target = None

    def isAttachedToWindow(self):
        return self._attached

    def onAttachedToWindow(self):
        self._attached = True

    def onDetachedFromWindow(self):
        self._attached = False
        self._touch_target = None

    def layoutModeSegments(self):
        for label, view in (("speed", self.sheet.speedButton), ("lyrics", self.sheet.lyricsButton)):
            if label in self._rects:
                self._place(view, self._rects[label])

    @staticmethod
    def _place(view, rect):
        x, y, w, h = map(int, rect)
        view.setMeasuredDimension(w, h)
        view.layout(x, y, x + w, y + h)

    def onLayout(self, changed, left, top, right, bottom):
        super().onLayout(changed, left, top, right, bottom)
        for label, view in (("cover", self.sheet.coverView), ("title", self.sheet.titleTextView),
                            ("author", self.sheet.authorTextView), ("seek", self.sheet.seekBar)):
            if label in self._rects:
                self._place(view, self._rects[label])
        self.layoutModeSegments()

    def dispatchTouchEvent(self, event):
        action = event.getActionMasked()
        x, y = event.getX(), event.getY()
        if action == 0:
            self._touch_target = None
        targets = ([self._touch_target] if self._touch_target is not None else
                   [entry["view"] for entry in reversed(self._children)] if action == 0 else [])
        try:
            for view in targets:
                if view.getVisibility() != 0:
                    continue
                left = view.getLeft() + view.getTranslationX()
                top = view.getTop() + view.getTranslationY()
                if action == 0 and not (left <= x < left + view.getWidth() and top <= y < top + view.getHeight()):
                    continue
                local = exd_java.MotionEvent.obtain(event)
                local.offsetLocation(-left, -top)
                if view.dispatchTouchEvent(local):
                    self._touch_target = view
                    return True
                if self._touch_target is view:
                    return True
            return super().dispatchTouchEvent(event)
        finally:
            if action in (1, 3):
                self._touch_target = None


class MusicPlayerSheet(AudioPlayerAlert):
    _java_name = "com.exteragram.messenger.player.MusicPlayerSheet"

    instance = None
    PlayerLayout = PlayerLayout

    def __init__(self, context=None, resources_provider=None, *args):
        super().__init__(context, resources_provider, *args)
        self.playerLayout = PlayerLayout(context, self)
        self.coverView = PlayerCoverView(context)
        self.speedButton = self.playbackSpeedButton
        self.lyricsButton = android_views.ImageView(context)
        self.lyricsButton.setBackground(ExpressiveStateDrawable(android_views.dp(16)))
        self._owned_views = (self.coverView, self.titleTextView, self.authorTextView,
                             self.seekBar, self.speedButton, self.lyricsButton)
        for view in self._owned_views:
            self.playerLayout.addView(view)
        self._dismissed = False
        self._down_time = 0
        self._last_frame = None

    def getContext(self):
        return self.parentActivity

    def getContainer(self):
        return self.playerLayout

    def getWindowView(self):
        return self.playerLayout

    def isDismissed(self):
        return self._dismissed

    def show(self):
        super().show()
        self._dismissed = False
        MusicPlayerSheet.instance = self
        if not self.playerLayout.isAttachedToWindow():
            self.playerLayout.onAttachedToWindow()

    def dismiss(self):
        if self._dismissed:
            return
        self._dismissed = True
        try:
            self.playerLayout.onDetachedFromWindow()
        finally:
            if MusicPlayerSheet.instance is self:
                MusicPlayerSheet.instance = None
            super().dismiss()

    def dispatchTouchEvent(self, event):
        if self._dismissed:
            return False
        return self.playerLayout.dispatchTouchEvent(event)

    def nativeTouch(self, data):
        action = int(data["event"])
        now = exd_java.SystemClock.uptimeMillis()
        if action == 0:
            self._down_time = now
        event = exd_java.MotionEvent(action, data["x"], data["y"], self._down_time, now)
        event._raw = (float(data["globalX"]), float(data["globalY"]))
        return bool(self.dispatchTouchEvent(event))

    def nativeLayout(self, data):
        self._last_frame = data
        root = self.playerLayout
        root._rects = data["rects"]
        self.coverView.setCornerRadius(data["radius"])
        self._exd_laid_out = True
        w, h = int(data["width"]), int(data["height"])
        root.setMeasuredDimension(w, h)
        root.layout(0, 0, w, h)
        self.applyTransitions()
        import exd_hook_sites
        exd_hook_sites.local("player_layout", account=self.currentAccount, sheet=self)

    def applyTransitions(self):
        self.seekBar.setProgress(round(self.audioProgress * 10000))
        self.coverView.setTag(self.currentMessageObject)
        self.lyricsButton.setEnabled(self.currentMessageObject is not None)

    def bindMessage(self, message):
        self.currentMessageObject = self.playingMessageObject = message
        if message is not None:
            self.currentAccount = message.currentAccount
        self.updateHeader()

    def updateHeader(self):
        import extera_host
        from base_plugin import _partial
        def update(animated):
            return extera_host._run_virtual(
                "player_title", self, "AudioPlayerAlert.updateTitle", [animated],
                original=lambda param: self.updateTitle(*param.args),
                account=self.currentAccount, always_original=True)[0].getResult()
        _partial("MusicPlayerSheet.updateHeader", "call", "AudioPlayerAlert.updateTitle",
                 self, self, (False,), update)

    def showMenu(self, *args):
        if not self.optionsButton.isSubMenuShowing():
            self.optionsButton.toggleSubMenu()
        return self.optionsButton

    def getPlayingMessageObject(self):
        return self.currentMessageObject

    def presentation(self):
        import exd_android
        import extera_host
        radius = self.coverView.getCornerRadius()
        known = radius > 0 or self.__dict__.get("_exd_laid_out", False)
        result = {"coverRadius": radius if known else -1,
                  "coverVisible": self.coverView.getVisibility() == 0}
        for key, label in (("title", self.titleTextView), ("performer", self.authorTextView)):
            result[key] = str(label.getText()) if label.getVisibility() == 0 else ""
            color = label._props.get("color")
            if isinstance(color, int):
                result[key + "_color"] = color & 0xffffffff
        center = exd_android.NotificationCenter.getInstance(self.currentAccount)
        result["watch"] = (center.hasObservers(center.messagePlayingProgressDidChanged)
                           or any(exd_java.has_shim_hooks(cls, method)
                                  for cls in (MusicPlayerSheet, AudioPlayerAlert)
                                  for method in ("updateProgress", "didReceivedNotification"))
                           or any(r.instance and r.instance.__dict__.get("_exd_virtual_player_progress")
                                  for r in extera_host._records.values()))
        return result


class TranscribeButton(JavaObject):
    _java_name = "org.telegram.ui.Components.TranscribeButton"

    def __init__(self, cell=None, message=None, *args):
        self.parent = cell
        self.messageObject = message if message is not None else (
            cell.getMessageObject() if callable(getattr(cell, "getMessageObject", None)) else None)

    def getMessageObject(self):
        return self.messageObject

    def onTap(self):
        return None

    def isOpen(self):
        return False

    def isLoading(self):
        return False

    def setOpen(self, *args):
        pass

    def setLoading(self, *args):
        pass

    @staticmethod
    def isTranscribing(message=None):
        return False

    @staticmethod
    def canTranscribeTrial(message=None):
        return True


# Compose

def _compose_log(error):
    try:
        import extera_host
        extera_host.log("compose field failed: %r" % (error,))
    except Exception:
        pass


def _compose_get():
    try:
        _extera = sys.modules["_extera"]
        return str(_extera.compose_get() or "")
    except Exception as error:
        _compose_log(error)
        return ""


def _compose_set(text, append=False):
    try:
        _extera = sys.modules["_extera"]
        _extera.compose_set(str(text), 1 if append else 0)
        return True
    except Exception as error:
        _compose_log(error)
        return False


def _units(text):
    return len(str(text).encode("utf-16-le", "surrogatepass")) // 2


def _substring(text, start, end):
    raw = str(text).encode("utf-16-le", "surrogatepass")
    if not 0 <= start <= end <= len(raw) // 2:
        raise IndexError("invalid UTF-16 range")
    return raw[2 * start:2 * end].decode("utf-16-le", "surrogatepass")


def _cursor(dialog_id=0):
    import json
    native = getattr(sys.modules["_extera"], "compose_cursor", None)
    state = json.loads(native() or "{}") if native else {}
    if dialog_id and int(state.get("dialog_id") or 0) != int(dialog_id):
        return {}
    return state


def _edit_field(op, **data):
    import json
    native = getattr(sys.modules["_extera"], "compose_edit", None)
    if native is None:
        return False
    return bool(native(json.dumps(dict(data, op=op))))


class _Editable(JavaObject):
    _java_name = "android.text.Editable"

    def __init__(self, text, dialog_id=0):
        self._dialog_id = dialog_id
        self._text = str(text)

    def toString(self):
        return self._text

    def length(self):
        return _units(self._text)

    def charAt(self, index):
        return _substring(self._text, int(index), int(index) + 1)

    def subSequence(self, start, end):
        return _substring(self._text, int(start), int(end))

    def append(self, text, *args):
        return self.insert(self.length(), text, *args)

    def insert(self, where, text, *args):
        return self.replace(where, where, text, *args)

    def replace(self, start, end, text, *args):
        start, end = int(start), int(end)
        value = _substring(text, int(args[0]), int(args[1])) if len(args) >= 2 else str(text)
        if not 0 <= start <= end <= self.length():
            raise IndexError("invalid UTF-16 range")
        result = self.subSequence(0, start) + value + self.subSequence(end, self.length())
        if _edit_field("replace", dialog_id=self._dialog_id, start=start, end=end, text=value, expected=self._text):
            self._text = result
        else:
            raise RuntimeError("compose field is unavailable or the draft has changed")
        return self

    def delete(self, start, end):
        return self.replace(start, end, "")

    def clear(self):
        self.delete(0, self.length())

    def __str__(self):
        return self._text

    def __len__(self):
        return self.length()


_active_edits = {}


def _changed_range(old, new):
    start = 0
    while start < min(len(old), len(new)) and old[start] == new[start]:
        start += 1
    old_end, new_end = len(old), len(new)
    while old_end > start and new_end > start and old[old_end - 1] == new[new_end - 1]:
        old_end -= 1
        new_end -= 1
    return _units(old[:start]), _units(old[start:old_end]), _units(new[start:new_end])


def forget_watchers(owner):
    for edit in list(_active_edits.values()):
        edit._compose_watchers[:] = [(pid, w) for pid, w in edit._compose_watchers if pid != owner]
        if not edit._compose_watchers:
            _active_edits.pop(edit._id, None)


def compose_changed(fragment):
    import extera_host
    view = fragment.getChatActivityEnterView()
    field = view.getEditField()
    text = _compose_get()
    previous = field._previous
    field._previous = text
    targets = [field]
    for other in list(_active_edits.values()):
        if other is not field and other._dialog_id in (0, fragment.getDialogId()):
            targets.append(other)
    for edit in targets:
        old = previous if edit is field else edit._previous
        edit._previous = text
        if old != text:
            edit._notify_change(old, text)
    if text != previous:
        start, removed, inserted = _changed_range(previous, text)
        extera_host._run_virtual("compose_text", view, "ChatActivityEnterView.onTextChanged",
                                 [_Editable(text, fragment.getDialogId()), start, removed, inserted],
                                 original=lambda p: view.onTextChanged(*p.args), always_original=True)
    extera_host._run_virtual("compose_changed", view, "ChatActivityEnterView.checkSendButton",
                             [True], original=lambda p: view.checkSendButton(*p.args), always_original=True)


class EditTextCaption(android_views.EditText):
    _java_name = "org.telegram.ui.Components.EditTextCaption"

    def __init__(self, context=None, *args):
        super().__init__(context)
        self._dialog_id = 0
        self._previous = ""
        self._compose_watchers = []

    def addTextChangedListener(self, watcher):
        import extera_host
        owner = extera_host.owner_now()
        if watcher is None or (owner and not extera_host._perm(owner, "messages.read", True, "TextWatcher")):
            return
        if not self._compose_watchers:
            self._previous = _compose_get()
        if not any(o == owner and w is watcher for o, w in self._compose_watchers):
            self._compose_watchers.append((owner, watcher))
        _active_edits[self._id] = self
        extera_host.sync_ui_hooks()

    def removeTextChangedListener(self, watcher):
        import extera_host
        owner = extera_host.owner_now()
        self._compose_watchers[:] = [(o, w) for o, w in self._compose_watchers
                                     if o != owner or w is not watcher]
        if not self._compose_watchers:
            _active_edits.pop(self._id, None)
            extera_host.sync_ui_hooks()

    def _notify_change(self, old, new):
        import extera_host
        from android_utils import safe_call
        start, removed, inserted = _changed_range(old, new)
        current = _Editable(new, self._dialog_id)
        phases = (("beforeTextChanged", (_Editable(old, self._dialog_id), start, removed, inserted)),
                  ("onTextChanged", (current, start, removed, inserted)),
                  ("afterTextChanged", (current,)))
        for method, args in phases:
            for owner, watcher in tuple(self._compose_watchers):
                if owner and not extera_host._perm(owner, "messages.read"):
                    continue
                with extera_host._plugin_context(owner):
                    callback = getattr(watcher, method, None)
                    if callable(callback):
                        safe_call(callback, *args)

    def onTextContextMenuItem(self, action):
        action = int(action)
        if action == 16908319:
            return self.selectAll()
        if action in (16908320, 16908321):
            selection = _cursor(self._dialog_id)
            text = self.getSelectedText()
            if not text:
                return False
            sys.modules["_extera"].copy(text)
            if action == 16908320:
                self.getText().delete(selection["start"], selection["end"])
            return True
        return False

    def performMenuAction(self, action):
        return self.onTextContextMenuItem(action)

    def getText(self):
        text = _compose_get() if not self._dialog_id or _cursor(self._dialog_id) else ""
        return _Editable(text, self._dialog_id)

    getEditableText = getText

    def setText(self, text, *args):
        value = "" if text is None else str(text)
        native = getattr(sys.modules["_extera"], "compose_edit", None)
        if native is None:
            return _compose_set(value)
        current = self.getText()
        if str(current) != value:
            current.replace(0, current.length(), value)

    def append(self, text, *args):
        self.getText().append(text, *args)

    def length(self):
        return self.getText().length()

    def getSelectionStart(self):
        return int(_cursor(self._dialog_id).get("start", -1))

    def getSelectionEnd(self):
        return int(_cursor(self._dialog_id).get("end", -1))

    def getSelectedText(self):
        cursor = _cursor(self._dialog_id)
        if cursor.get("start") == cursor.get("end"):
            return None
        return self.getText().subSequence(cursor["start"], cursor["end"])

    def setSelection(self, start, end=None):
        return _edit_field("select", dialog_id=self._dialog_id, start=int(start), end=int(start if end is None else end))

    def selectAll(self):
        return self.setSelection(0, self.length())

    def extendSelection(self, index):
        return self.setSelection(max(0, self.getSelectionStart()), index)

    def requestFocus(self, *args):
        return _edit_field("focus", dialog_id=self._dialog_id)

    def clearFocus(self):
        return _edit_field("blur", dialog_id=self._dialog_id)

    def hasFocus(self):
        return bool(_cursor(self._dialog_id).get("focused"))

    isFocused = hasFocus

    def getCaption(self):
        return _cursor(self._dialog_id).get("hint")

    def setCaption(self, text, *args):
        return _edit_field("hint", dialog_id=self._dialog_id, text=str(text or ""))

    setHint = setCaption
    getHint = getCaption

    def isAttachedToWindow(self):
        return bool(_cursor(self._dialog_id).get("visible"))


class _ComposeButton(android_views.View):
    def __init__(self, enter, record=False):
        super().__init__(None)
        self._enter = enter
        self._record = record

    def _state(self):
        return _cursor(self._enter.getDialogId())

    def getLocationOnScreen(self, location):
        state = self._state()
        location[0] = int(state.get("button_x", 0))
        location[1] = int(state.get("button_y", 0))

    def getWidth(self):
        return int(self._state().get("button_w", 0))

    getMeasuredWidth = getWidth

    def getHeight(self):
        return int(self._state().get("button_h", 0))

    getMeasuredHeight = getHeight

    def isShown(self):
        state = self._state()
        return bool(state.get("button_visible") and state.get("record") == self._record)

    def getVisibility(self):
        return 0 if self.isShown() else 8

    def isEnabled(self):
        state = self._state()
        return bool(state.get("button_enabled") and state.get("button_visible")
                    and state.get("record" if self._record else "can_submit"))

    def performClick(self):
        if not self.isEnabled():
            return False
        if self.hasOnClickListeners():
            return super().performClick()
        return not self._record and self._enter.onSendButtonPressed()


class ChatActivityEnterView(android_views.View):
    _java_name = "org.telegram.ui.Components.ChatActivityEnterView"

    def __init__(self, fragment=None, *args):
        super().__init__(None)
        self._fragment = fragment
        self._edit = EditTextCaption(None)
        self._edit._dialog_id = fragment.getDialogId() if fragment is not None else 0
        self.messageEditText = self._edit
        self.parentFragment = fragment
        self._can_send = False
        self.sendButton = _ComposeButton(self)
        self.audioVideoButtonContainer = _ComposeButton(self, True)

    def onTextChanged(self, text, start, before, count):
        self._edit._previous = str(text)
        self._can_send = bool(str(text).strip())

    def getDialogId(self):
        return self._edit._dialog_id

    def getCursorPosition(self):
        return self._edit.getSelectionEnd()

    def setCursorPosition(self, position):
        return self._edit.setSelection(position)

    def replaceWithText(self, start, length, text, *args):
        self._edit.getText().replace(int(start), int(start) + int(length), text)

    def getSelectionLength(self):
        return max(0, self._edit.getSelectionEnd() - self._edit.getSelectionStart())

    def getEditField(self):
        return self._edit

    getEditText = getEditField

    def getFieldText(self):
        text = str(self._edit.getText())
        return text if text else None

    def setFieldText(self, text, *args):
        self._edit.setText(text)

    def hasText(self):
        return bool(str(self._edit.getText()).strip())

    def getParentFragment(self):
        return self._fragment

    def _message(self, key):
        import json
        import _extera
        import tgnet_bridge
        state = _cursor(self.getDialogId())
        mid = int(state.get(key) or 0)
        dialog = int((state.get("reply_dialog") if key == "reply" else 0)
                     or state.get("dialog_id") or 0)
        if not mid or not dialog:
            return None
        data = json.loads(_extera.message_info(dialog, mid) or "{}")
        return exd_java.message_object(data or {"id": mid, "dialog_id": dialog},
                                       tgnet_bridge.current_account())

    def getReplyingMessageObject(self):
        return self._message("reply")

    def getEditingMessageObject(self):
        return self._message("editing")

    def isEditingMessage(self):
        return bool(_cursor(self.getDialogId()).get("editing"))

    def setReplyingMessageObject(self, message, quote=None, previous=None):
        if message is not None and int(message.getDialogId()) != self.getDialogId():
            return False
        return _edit_field("reply", dialog_id=self.getDialogId(),
                           id=int(message.getId()) if message is not None else 0)

    def isInScheduleMode(self):
        return bool(_cursor(self.getDialogId()).get("scheduled"))

    def openKeyboard(self):
        return self._edit.requestFocus()

    def closeKeyboard(self):
        return self._edit.clearFocus()

    def hidePopup(self, *args):
        return _edit_field("hide_popup", dialog_id=self.getDialogId())

    def getSendButton(self):
        return self.sendButton

    def isAttachedToWindow(self):
        return self._edit.isAttachedToWindow()

    def onSendButtonPressed(self, *args):
        text = self.getFieldText()
        if not text or not text.strip() or not self.sendButton.isEnabled():
            return False
        return _edit_field("submit", dialog_id=self.getDialogId(), expected=text)

    def checkSendButton(self, *args):
        self._can_send = self.hasText()
        return self._can_send

    def updateScheduleButton(self, *args):
        return _edit_field("refresh_send", dialog_id=self.getDialogId())


# Dialogs

class _HeaderText(android_views.TextView):
    def __init__(self, context, size):
        super().__init__(context)
        self.setTextSize(size)
        self.textPaint = self.getPaint()
        self.rightDrawable = None
        self.leftDrawable = None
        self.rightDrawableOutside = False
        self.scrolling = False
        self._native_width = None

    def setScrolling(self, enabled):
        self.scrolling = bool(enabled)
        self.setSingleLine(True)

    def setRightDrawableOutside(self, value):
        self.rightDrawableOutside = bool(value)

    def getTextWidth(self):
        if self._native_width is not None:
            return self._native_width
        return int(self.textPaint.measureText(str(self.getText() or "")))

    def getTextHeight(self):
        return self.getMeasuredHeight()

    def getRightDrawable(self):
        return self.rightDrawable

    def getLeftDrawable(self):
        return self.leftDrawable


class _AvatarView(android_views.ImageView):
    _java_name = "org.telegram.ui.Components.BackupImageView"

    def __init__(self, container, context=None):
        super().__init__(context)
        self._container = container
        self._receiver = None

    def getImageReceiver(self):
        import exd_java_more5
        import exd_more7
        peer = self._container.avatarPeer
        if self._receiver is None or self._receiver._peer is not peer:
            receiver = self._receiver = exd_java_more5.ImageReceiver(self)
            receiver._peer = peer
            if peer is not None:
                receiver.setImageBitmap(exd_more7.peer_bitmap(peer, android_views.dp(42)))
        return self._receiver


class ChatAvatarContainer(android_views.FrameLayout):
    _java_name = "org.telegram.ui.Components.ChatAvatarContainer"

    def __init__(self, context=None, fragment=None, *args):
        super().__init__(context)
        self.fragment = self.parentFragment = fragment
        self.dialog_id = fragment.getDialogId() if fragment is not None else 0
        self.currentAccount = fragment.currentAccount if fragment is not None else 0
        self.occupyStatusBar = False
        self.avatarImageView = _AvatarView(self, context)
        self.titleTextView = _HeaderText(context, 16)
        self.subtitleTextView = _HeaderText(context, 14)
        self.lastSubtitle = ""
        self.onlineCount = 0
        self.topic = None
        self.avatarPeer = None
        self._native = {}
        self._previous = None
        self._fields = (self.titleTextView, self.subtitleTextView, self.avatarImageView)
        for view in self._fields:
            self.addView(view)
        self._native_header = fragment is not None
        if self._native_header:
            with android_views._lock:
                for view in (self, *self._fields):
                    android_views._views.pop(view._id, None)
                    android_views._owners.pop(view._id, None)

    def getChatSubtitle(self, *args):
        return self.subtitleTextView.getText()

    def setChatAvatar(self, chat):
        self.avatarPeer = chat
        self.avatarImageView.setTag(chat)

    def setUserAvatar(self, user, animated=False):
        self.avatarPeer = user
        self.avatarImageView.setTag(user)

    def setTopic(self, topic):
        self.topic = topic
        self.avatarImageView.setTag(topic)

    def checkAndUpdateAvatar(self):
        if self.parentFragment is None:
            return
        if self.dialog_id < 0:
            self.setChatAvatar(self.parentFragment.getCurrentChat())
        else:
            self.setUserAvatar(self.parentFragment.getCurrentUser())

    def updateOnlineCount(self):
        import tgnet_bridge
        full = tgnet_bridge.get_chat_full(abs(self.dialog_id)) if self.dialog_id < 0 else None
        self.onlineCount = int(getattr(full, "online_count", 0) or 0) if full else 0

    def updateSubtitle(self, animated=False):
        self.setSubtitle(self._native.get("subtitleText", self.getChatSubtitle()))

    def onAvatarClick(self):
        return bool(self.avatarImageView.performClick())

    def setSubtitle(self, text, *args):
        self.lastSubtitle = self.getChatSubtitle()
        self.subtitleTextView.setText(text or "")

    def getTitle(self):
        return self.titleTextView.getText()

    def setTitle(self, text, *args):
        self.titleTextView.setText(text or "")

    title = property(getTitle, setTitle)
    subtitle = property(getChatSubtitle, setSubtitle)

    def getSubtitleTextView(self):
        return self.subtitleTextView

    def getTitleTextView(self):
        return self.titleTextView

    def getAvatarImageView(self):
        return self.avatarImageView

    def getLastSubtitle(self):
        return self.lastSubtitle

    def getChatActivity(self):
        return self.parentFragment

    def getDialogId(self):
        return self.dialog_id

    def setOccupyStatusBar(self, value):
        self.occupyStatusBar = bool(value)

    def onMeasure(self, widthSpec, heightSpec):
        width = int(widthSpec) & 0x3fffffff
        height = int(heightSpec) & 0x3fffffff
        self.setMeasuredDimension(width, height)
        for view, key in zip(self._fields, ("title", "subtitle", "avatar")):
            _, _, w, h = self._native.get(key, (0, 0, width, height))
            view.setMeasuredDimension(w, h)

    def onLayout(self, changed, left, top, right, bottom):
        for view, key in zip(self._fields, ("title", "subtitle", "avatar")):
            x, y, w, h = self._native.get(key, (0, 0, view.getMeasuredWidth(), view.getMeasuredHeight()))
            view.layout(x, y, x + w, y + h)

    def nativeLayout(self, data):
        import extera_host
        width, height = int(data["width"]), int(data["height"])
        self._native = data
        self.title = data["titleText"]
        self.subtitle = data["subtitleText"]
        self.titleTextView._native_width = int(data["titleWidth"])
        self.subtitleTextView._native_width = int(data["subtitleWidth"])
        self.avatarImageView.setVisibility(0 if data["avatar"][2] else 8)
        for view, key in zip(self._fields, ("title", "subtitle", "avatar")):
            x, y, w, h = data[key]
            view._exd_bounds = (x, y, x + w, y + h)
            view.setMeasuredDimension(w, h)
        self._exd_bounds = (0, 0, width, height)
        self.setMeasuredDimension(width, height)
        def dispatch(method, args, fn):
            extera_host._run_virtual("chat_layout", self, "ChatAvatarContainer." + method,
                                     args, original=lambda p: fn(*p.args), account=self.currentAccount,
                                     exact=True, always_original=True)
        dispatch("onMeasure", [width | (1 << 30), height | (1 << 30)], self.onMeasure)
        size = (self.getMeasuredWidth(), self.getMeasuredHeight())
        self._exd_bounds = (0, 0, *size)
        dispatch("onLayout", [size != self._previous, 0, 0, *size], self.onLayout)
        self._previous = size
        result = {}
        for view, key in zip(self._fields, ("title", "subtitle", "avatar")):
            x = int(view.getLeft() + view.getTranslationX())
            y = int(view.getTop() + view.getTranslationY())
            visible = view.getVisibility() == 0
            result[key] = [x, y, view.getWidth() if visible else 0, view.getHeight() if visible else 0]
        return result


class DialogCell(android_views.View):
    _java_name = "org.telegram.ui.Cells.DialogCell"

    def __init__(self, context=None, *args):
        super().__init__(context)
        self.currentDialogId = 0
        self.currentAccount = 0
        self.user = None
        self.chat = None
        self.nameString = ""
        self.message = None

    def getDialogId(self):
        return self.currentDialogId

    def getCurrentUser(self):
        return self.user

    def getCurrentChat(self):
        return self.chat

    def getMessage(self):
        return self.message

    def setDialog(self, dialog_id, *args):
        self.currentDialogId = int(getattr(dialog_id, "id", dialog_id) or 0)

        self.user = self.chat = None
        self.nameString = ""
        self.update()

    def update(self, mask=0, *args):
        import tgnet_bridge
        if self.currentDialogId > 0:
            self.user = tgnet_bridge.get_user(self.currentDialogId)
        elif self.currentDialogId < 0:
            self.chat = tgnet_bridge.get_chat(-self.currentDialogId)
        self.buildLayout()
        self.invalidate()

    def buildLayout(self):
        from base_plugin import _partial
        from exd_java import UserObject
        method = "DialogCell.buildLayout"
        name = self.nameString
        if self.user is not None:
            name = _partial(method, "call", "UserObject.getUserName", self, None,
                            (self.user,), UserObject.getUserName)
        elif self.chat is not None:
            name = _partial(method, "read", "Chat.title", self, self.chat, (),
                            lambda: getattr(self.chat, "title", ""))
        _partial(method, "write", "DialogCell.nameString", self, self, (name or self.nameString,),
                 lambda value: setattr(self, "nameString", value))

    def isDialogCell(self):
        return True


def current():
    return _state["alert"]


def opened():
    import _compat
    import extera_host
    if current() is not None:
        closed()
    context = _compat._LaunchActivity.instance
    sheet = MusicPlayerSheet(context, None)
    _state["alert"] = sheet
    extera_host._run_virtual("player_create", sheet, "AudioPlayerAlert.<init>", [context, None])
    extera_host._run_virtual("player_show", sheet, "AudioPlayerAlert.show",
                            original=lambda param: sheet.show(), always_original=True)
    return sheet


def closed():
    alert = current()
    if alert is None:
        return
    try:
        alert.dismiss()
    finally:
        _state["alert"] = None
        owned = [alert.titleTextView, alert.authorTextView, alert.seekBar,
                 alert.optionsButton, alert.playbackSpeedButton]
        if isinstance(alert, MusicPlayerSheet):
            owned.extend((alert.playerLayout, alert.coverView, alert.lyricsButton))
        for menu in (alert.optionsButton, alert.playbackSpeedButton):
            owned.extend(menu._items)
        with android_views._lock:
            for view in owned:
                if not view._live:
                    android_views._views.pop(view._id, None)
                    android_views._owners.pop(view._id, None)


def display(data, track_changed):
    import extera_host
    from exd_android import NotificationCenter
    sheet = current()
    if not isinstance(sheet, MusicPlayerSheet) or not sheet.isShowing():
        return {}
    if track_changed:
        sheet._track = dict(data)
        player = extera_host._media_controller(sheet.currentAccount)
        sheet.bindMessage(player.getPlayingMessageObject())
        sheet.applyTransitions()
        import exd_hook_sites
        exd_hook_sites.local("player_track", account=sheet.currentAccount, sheet=sheet,
                             messages=[sheet.currentMessageObject])
    sheet.positionMs = max(0, int(data.get("position_ms") or 0))
    sheet.durationMs = max(0, int(data.get("duration_ms") or 0))
    message = sheet.currentMessageObject
    if message is not None:
        message.audioProgress = min(1.0, sheet.positionMs / max(1, sheet.durationMs))
        message.audioProgressSec = sheet.positionMs // 1000
        message.audioPlayerDuration = sheet.durationMs // 1000
        sheet.didReceivedNotification(NotificationCenter.messagePlayingProgressDidChanged,
                                      sheet.currentAccount, message.getId(), message.audioProgress)
    else:
        sheet.updateProgress()
    return sheet.presentation()


def menu_items():
    alert = current()
    if alert is None:
        return []
    menu = alert.showMenu() if isinstance(alert, MusicPlayerSheet) else alert.optionsButton
    if menu is None or menu is False:
        return []
    return [{"id": item.item_id, "text": str(item._props.get("text") or "")}
            for item in alert.optionsButton._visible()]


def menu_click(item_id):
    alert = current()
    if alert is None or not alert.optionsButton.isSubItemVisible(item_id):
        return False
    try:
        alert.onSubItemClick(int(item_id))
    finally:
        alert.optionsButton.closeSubMenu()
    return True


def install(shims):
    import tgnet_bridge

    def enter_view(self):
        view = self.__dict__.get("_exd_enter_view")
        if view is None:
            view = ChatActivityEnterView(self)
            self.__dict__["_exd_enter_view"] = view
        return view
    tgnet_bridge.ChatActivity.getChatActivityEnterView = enter_view
    tgnet_bridge.ChatActivity.chatActivityEnterView = property(enter_view)
    entries = {"com.exteragram.messenger.player": {"MusicPlayerSheet": MusicPlayerSheet,
                                                    "MusicPlayerSheet$PlayerLayout": PlayerLayout},
               "com.exteragram.messenger.player.ui": {"PlayerCoverView": PlayerCoverView,
                                                       "ExpressiveStateDrawable": ExpressiveStateDrawable},
               "org.telegram.ui.ActionBar": {"ActionBarMenuItem": ActionBarMenuItem,
                                             "ActionBarMenuSubItem": ActionBarMenuSubItem},
               "org.telegram.ui.Components": {"AudioPlayerAlert": AudioPlayerAlert,
                                              "ChatAvatarContainer": ChatAvatarContainer,
                                              "TranscribeButton": TranscribeButton,
                                              "ChatActivityEnterView": ChatActivityEnterView,
                                              "EditTextCaption": EditTextCaption},
               "org.telegram.ui.Cells": {"DialogCell": DialogCell}}
    for module, values in entries.items():
        shims.setdefault(module, {}).update(values)
        for value in values.values():
            exd_java._CLASSES[value._java_name] = value
