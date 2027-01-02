import _extera
import android_views
import exd_java
import exd_java_more2 as m2
import exd_more8
import exd_ui


# Message cell

def _list(self):
    return exd_more8._CHAT_LIST.find() or exd_more8.ClientField("HistoryInner").find()


def _repaint(self, *args):
    exd_ui._command("update")


def _cell_fields(cls):
    cls.getParent = _list
    for name in ("invalidate", "postInvalidate", "postInvalidateOnAnimation"):
        if name not in vars(cls):
            setattr(cls, name, _repaint)


# Lists

def _load_recents(self, kind=0, gif=False, cache=True, force=False):
    center = exd_java.lookup("org.telegram.messenger.NotificationCenter")
    center.getInstance(0).postNotificationName(center.recentDocumentsDidLoad, bool(gif), int(kind))


def _muted(self):
    import tgnet_bridge
    return bool(tgnet_bridge.MessagesController.getInstance(0).isDialogMuted(self.currentDialogId, 0))


def _seconds_format(self):
    formatter = exd_java.lookup("java.text.SimpleDateFormat")
    return formatter("HH:mm:ss")


# Open button

_buttons = {}


class _OpenButton:
    def __get__(self, cell, owner=None):
        if cell is None:
            return self
        return exd_ui._owner() not in _buttons

    def __set__(self, cell, value):
        owner = exd_ui._owner()
        handle = _buttons.get(owner)
        if value and handle is not None:
            _buttons.pop(owner).cancel()
        elif not value and (handle is None or handle.token not in exd_ui._handlers):
            def hide(call):
                call.result = None
            _buttons[owner] = exd_ui.functions._attach(
                "Dialogs::InnerWidget::maybeCacheRightButton", {"before": hide}, -1)
        else:
            return
        exd_ui._command("update")


# Install

def install():
    import exd_player
    import extera_host
    _cell_fields(extera_host._ChatMessageCell)
    exd_more8._FIELDS["org.telegram.ui.Components.FragmentContextView"] = {
        "titleTextView": exd_more8.ClientField({"cls": "Ui::FlatLabel", "inside": "Media::Player::Widget"}),
        "songNameTextView": exd_more8.ClientField({"cls": "Ui::FlatLabel", "inside": "Media::Player::Widget"}),
        "playButton": exd_more8.ClientField({"cls": "Media::Player::PlayButton", "inside": "Media::Player::Widget"}),
        "closeButton": exd_more8.ClientField({"cls": "IconButton", "inside": "Media::Player::Widget"})}
    base = exd_java.lookup("org.telegram.ui.ActionBar.BaseFragment")
    for name, parent in (("org.telegram.ui.Components.FragmentContextView", android_views.FrameLayout),
                         ("org.telegram.ui.ContactsActivity", base)):
        if not isinstance(exd_java.lookup(name), type):
            exd_java._CLASSES[name] = type(name.rpartition(".")[2], (parent,), {"_java_name": name})
    exd_more8._fields()
    context = exd_java.lookup("org.telegram.ui.Components.FragmentContextView")
    if isinstance(context, type):
        context.currentStyle = property(lambda self: 0 if exd_player_playing() else -1)
    contacts = exd_java.lookup("org.telegram.ui.ContactsActivity")
    if isinstance(contacts, type):
        contacts.getFragmentView = lambda self: exd_more8.ClientField("PeerListContent").find()
    enter = exd_java.lookup("org.telegram.ui.Components.ChatActivityEnterView")
    enter.getMessageEditText = lambda self: self.getEditField()
    m2.MediaDataController.loadRecents = _load_recents
    exd_player.DialogCell.dialogMuted = property(_muted)
    for cell in (exd_player.DialogCell, exd_java.lookup("org.telegram.ui.Cells.ProfileSearchCell")):
        if isinstance(cell, type):
            cell.allowBotOpenButton = cell.openBot = _OpenButton()
    search = exd_java.lookup("org.telegram.ui.Adapters.DialogsSearchAdapter")
    if isinstance(search, type):
        search.dialogsType = 0
    media = exd_java.lookup("org.telegram.messenger.MediaController")
    if isinstance(media, type):
        media.selectedPhotos = exd_java.ArrayList()
    entry = exd_java.lookup("org.telegram.messenger.MediaController$PhotoEntry")
    if isinstance(entry, type):
        for name, value in (("imagePath", None), ("isFiltered", False), ("isCropped", False), ("isPainted", False)):
            if name not in vars(entry):
                setattr(entry, name, value)
    locale = exd_java.lookup("org.telegram.messenger.LocaleController")
    if isinstance(locale, type):
        locale.getFormatterDayWithSeconds = _seconds_format
        locale.formatterDayWithSeconds = property(_seconds_format)


def exd_player_playing():
    import json
    state = json.loads(_extera.player_state() or "{}")
    return bool(state.get("message"))
