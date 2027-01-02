import android_views as av
import exd_java
import exd_java_more2 as m2
from exd_java import JavaObject


# Table

class TableView(av.LinearLayout):
    _java_name = "org.telegram.ui.Components.TableView"

    def __init__(self, context=None, provider=None, *args):
        av.LinearLayout.__init__(self, context)
        self.setOrientation(av.LinearLayout.VERTICAL)
        self.setPadding(av.dp(20), av.dp(4), av.dp(20), av.dp(4))
        self._exd_rows = []

    def _row(self, *views):
        row = av.LinearLayout(None)
        row.setOrientation(av.LinearLayout.HORIZONTAL)
        row.setPadding(av.dp(12), av.dp(8), av.dp(12), av.dp(8))
        for view, weight in views:
            params = av.LinearLayout.LayoutParams(0 if weight else -2, -2, weight)
            row.addView(view, params)
        self.addView(row, av.LinearLayout.LayoutParams(-1, -2))
        return row

    @staticmethod
    def _text(value, color="windowFg", action=None):
        view = av.TextView(None)
        view.setText("" if value is None else str(value))
        view.setTextSize(14)
        view.setTextColor(av.theme_color("windowActiveTextFg" if action else color))
        if action is not None:
            view.setOnClickListener(lambda *a: av.call_listener(action, "run"))
        return view

    def addRow(self, title, value=None, button=None, action=None, *args):
        key = (str(title), str(value))
        if key in self._exd_rows:
            return None
        self._exd_rows.append(key)
        content = value if isinstance(value, av.View) else self._text(value, action=action if button is None else None)
        cells = [(self._text(title, "windowSubTextFg"), 1.0), (content, 2.0)]
        if button is not None:
            label = self._text(button, action=action)
            label.setPadding(av.dp(10), 0, 0, 0)
            cells.append((label, 0.0))
        return self._row(*cells)

    def addRowUnpadded(self, title, value, *args):
        return self.addRow(title, value)

    def addFullRow(self, value, *args):
        return self._row((value if isinstance(value, av.View) else self._text(value), 1.0))

    def addRowLink(self, title, value, action=None, *args):
        return self.addRow(title, value, None, action)


# Sheets

class _GiftSheet(av.BottomSheet):
    _exd_hidden = False

    def __init__(self, *args):
        av.BottomSheet.__init__(self)
        self.dialogId = 0

    @property
    def element(self):
        import exd_ui
        ident = self.__dict__.get("_exd_element")
        return exd_ui.Element({"id": ident}).refresh() if ident else None

    def _client(self):
        import exd_more8
        element = self.element
        return exd_more8.client_view(element) if element is not None else None

    containerView = property(lambda self: self._client() or self.__dict__.get("_exd_container"),
                             lambda self, value: self.__dict__.__setitem__("_exd_container", value))
    container = containerView

    def show(self):
        import _extera
        if self.dialogId:
            _extera.open_url("tg://user?id=%d" % abs(int(self.dialogId)))

    def dismiss(self, *args):
        import exd_ui
        self._exd_hidden = True
        box = exd_ui.find("Ui::GenericBox")
        close = box.parent().find("RoundButton") if box is not None else None
        if close is not None:
            close.click()


class StarGiftSheet(_GiftSheet):
    _java_name = "org.telegram.ui.Stars.StarGiftSheet"

    def __init__(self, *args):
        _GiftSheet.__init__(self)
        self.savedStarGift = self.starGift = self.messageObject = self.onGiftUpdatedListener = None
        self.tableView = TableView()

    def set(self, gift=None, *args):
        if gift is not None:
            self.starGift = getattr(gift, "gift", None) or gift
            self.savedStarGift = gift if hasattr(gift, "gift") else None
        return self

    def show(self):
        slug = getattr(self.starGift, "slug", None)
        if not slug:
            import exd_absent
            return exd_absent.note("StarGiftSheet.show without a collectible gift")
        import _extera
        _extera.open_url("tg://nft?slug=" + str(slug))

    def getGift(self):
        return self.starGift


class SendGiftSheet(_GiftSheet):
    _java_name = "org.telegram.ui.Gifts.SendGiftSheet"

    def __init__(self, *args):
        _GiftSheet.__init__(self)
        self.starGift = None
        self.adapter = m2.UniversalAdapter() if hasattr(m2, "UniversalAdapter") else None

    def fillItems(self, items, adapter=None):
        return None


def _gift(c):
    from org.telegram.tgnet.tl import TL_stars
    unique = c.data.get("num") is not None
    gift = (TL_stars.TL_starGiftUnique if unique else TL_stars.TL_starGift)()
    gift.id = int(c.data.get("gift_id") or 0)
    gift.title = c.data.get("title") or None
    if unique:
        gift.num, gift.slug = int(c.data.get("num")), c.data.get("slug") or ""
        gift.gift_id = int(c.data.get("base_id") or gift.id)
        gift.attributes = exd_java.ArrayList()
    else:
        gift.stars, gift.convert_stars = int(c.data.get("stars") or 0), int(c.data.get("convert_stars") or 0)
        gift.limited = bool(c.data.get("total"))
        gift.availability_total, gift.availability_remains = int(c.data.get("total") or 0), int(c.data.get("left") or 0)
        gift.sold_out = bool(c.data.get("sold_out"))
    return gift


def _node(view):
    av._mark_live(view, -1)
    return av._node(view)


def saved_gift(c, gift=None):
    from org.telegram.tgnet.tl import TL_stars
    saved = TL_stars.SavedStarGift()
    saved.gift, saved.date = gift or _gift(c), int(c.data.get("date") or 0)
    saved.msg_id, saved.saved_id = int(c.data.get("msg_id") or 0), int(c.data.get("saved_id") or 0)
    saved.unsaved = bool(c.data.get("hidden"))
    return saved


def _attach(sheet, c):
    sheet.__dict__["_exd_element"] = c.int("element")


def _info(c, call):
    from org.telegram.tgnet.tl import TL_stars
    sheet, gift = StarGiftSheet(), _gift(c)
    sheet.dialogId, sheet.starGift = c.dialog, gift
    _attach(sheet, c)
    saved = sheet.savedStarGift = saved_gift(c, gift)
    first = gift if isinstance(gift, TL_stars.TL_starGiftUnique) else saved
    call("StarGiftSheet", "set", sheet, [first, False] if first is gift else [first, None], sheet)
    call("StarGiftSheet", "show", sheet, [])
    return {"views": [_node(sheet.tableView)]} if sheet.tableView._children else {}


def _send(c, call):
    sheet = SendGiftSheet()
    sheet.dialogId, sheet.starGift = c.dialog, _gift(c)
    _attach(sheet, c)
    items = exd_java.ArrayList()
    call("SendGiftSheet", "fillItems", sheet, [items, sheet.adapter])
    views = []
    for item in items:
        view = getattr(item, "view", None)
        if view is not None:
            views.append(view)
        elif getattr(item, "text", None):
            views.append(TableView._text(item.text))
    return {"views": [_node(view) for view in views]} if views else {}


def _open(c):
    sheet = SendGiftSheet()
    sheet.dialogId, sheet.starGift = c.dialog, _gift(c)
    return sheet, []


def install():
    import _compat
    for cls in (TableView, StarGiftSheet, SendGiftSheet):
        exd_java._CLASSES[cls._java_name] = cls
        package, _, short = cls._java_name.rpartition(".")
        _compat.SHIMS.setdefault(package, {})[short] = cls
