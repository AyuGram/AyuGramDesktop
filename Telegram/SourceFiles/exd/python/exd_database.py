import json
import os
import re
import sqlite3
import struct
import threading
import time

import exd_java
import tl_runtime
from exd_java import JavaObject

_SCHEMA = {
    "messages_v2": "mid INTEGER, uid INTEGER, read_state INTEGER, send_state INTEGER, date INTEGER, data BLOB, "
                   "out INTEGER, ttl INTEGER, media INTEGER, replydata BLOB, imp INTEGER, mention INTEGER, "
                   "forwards INTEGER, replies_data BLOB, thread_reply_id INTEGER, is_channel INTEGER, "
                   "reply_to_message_id INTEGER, custom_params BLOB, group_id INTEGER, reply_to_story_id INTEGER, "
                   "PRIMARY KEY(mid, uid)",
    "dialogs": "did INTEGER PRIMARY KEY, date INTEGER, unread_count INTEGER, last_mid INTEGER, inbox_max INTEGER, "
               "outbox_max INTEGER, last_mid_i INTEGER, unread_count_i INTEGER, pts INTEGER, date_i INTEGER, "
               "pinned INTEGER, flags INTEGER, folder_id INTEGER, data BLOB, unread_reactions INTEGER, "
               "last_mid_group INTEGER, ttl_period INTEGER, unread_poll_votes INTEGER",
    "users": "uid INTEGER PRIMARY KEY, name TEXT, status INTEGER, data BLOB",
    "chats": "uid INTEGER PRIMARY KEY, name TEXT, data BLOB",
    "contacts": "uid INTEGER PRIMARY KEY, mutual INTEGER",
}
_WRITES = {sqlite3.SQLITE_INSERT, sqlite3.SQLITE_UPDATE, sqlite3.SQLITE_DELETE, sqlite3.SQLITE_DROP_TEMP_TABLE,
           sqlite3.SQLITE_ALTER_TABLE}
_ATTACH = {sqlite3.SQLITE_ATTACH, sqlite3.SQLITE_DETACH}
_UID = re.compile(r"\buid\s*=\s*(-?\d+|\?)", re.I)
_FRESH = 0.5


class SQLiteException(Exception):
    pass


# Buffer

class NativeByteBuffer(JavaObject):
    _java_name = "org.telegram.tgnet.NativeByteBuffer"

    def __init__(self, data=0, *args):
        self._data = bytearray(data)
        self._pos = 0
        self._row = None

    def _take(self, size, exception=False):
        chunk = bytes(self._data[self._pos:self._pos + size])
        if len(chunk) != size:
            if exception:
                raise ValueError("read past the end of the buffer")
            return None
        self._pos += size
        return chunk

    def _number(self, code, size, exception):
        chunk = self._take(size, exception)
        return struct.unpack(code, chunk)[0] if chunk is not None else 0

    def readInt32(self, exception=False):
        return self._number("<i", 4, exception)

    def readInt64(self, exception=False):
        return self._number("<q", 8, exception)

    def readDouble(self, exception=False):
        return self._number("<d", 8, exception)

    def readBool(self, exception=False):
        return self.readInt32(exception) & 0xFFFFFFFF == tl_runtime.BOOL_TRUE

    def readByteArray(self, exception=False):
        reader = tl_runtime._Reader(bytes(self._data))
        reader.pos = self._pos
        try:
            value = reader.bytes()
        except (ValueError, IndexError):
            if exception:
                raise
            return b""
        self._pos = reader.pos
        return value

    def readString(self, exception=False):
        return self.readByteArray(exception).decode("utf-8", "replace")

    def _write(self, chunk):
        self._data[self._pos:self._pos + len(chunk)] = chunk
        self._pos += len(chunk)

    def writeInt32(self, value):
        self._write(struct.pack("<i", tl_runtime._to_int32(value)))

    def writeInt64(self, value):
        self._write(struct.pack("<q", tl_runtime._to_int64(value)))

    def writeBool(self, value):
        self._write(struct.pack("<I", tl_runtime.BOOL_TRUE if value else tl_runtime.BOOL_FALSE))

    def writeByteArray(self, value):
        writer = tl_runtime._Writer()
        writer.bytes(value)
        self._write(writer.data())

    writeString = writeByteArray

    def write(self, data):
        self._write(bytes(data))

    def position(self, value=None):
        if value is None:
            return self._pos
        self._pos = max(0, min(int(value), len(self._data)))
        return self

    def rewind(self):
        self._pos = 0

    def limit(self, *args):
        return len(self._data)

    length = limit
    capacity = limit

    def remaining(self):
        return len(self._data) - self._pos

    def hasRemaining(self):
        return self.remaining() > 0

    def reuse(self):
        self._pos = 0


def _deserialize(stream, constructor=0, exception=False):
    row = getattr(stream, "_row", None)
    if row is not None:
        stream._pos = len(stream._data)
        return exd_java.message_object(row, row.get("account", 0)).messageOwner
    reader = tl_runtime._Reader(bytes(stream._data))
    reader.pos = max(0, stream._pos - 4)
    try:
        tl_runtime.ensure_loaded()
        value = tl_runtime._read_object(reader)
    except (ValueError, IndexError):
        if exception:
            raise
        return None
    stream._pos = reader.pos
    return value


# Rows

def _string(value):
    writer = tl_runtime._Writer()
    writer.bytes(str(value).encode("utf-8"))
    return writer.data()


def _flag(value):
    return struct.pack("<I", tl_runtime.BOOL_TRUE if value else tl_runtime.BOOL_FALSE)


def _custom(raw):
    text = raw.get("transcription")
    if not text:
        return None
    return b"".join((struct.pack("<ii", 1, 1), _string(text), _flag(raw.get("transcription_open")), _flag(True),
                     _flag(False), struct.pack("<q", 0), _flag(False)))


def _serialized(message):
    owner = message.messageOwner
    cls = tl_runtime.lookup("TL_message")
    value = cls()
    for param in cls._tl.params:
        if param.type == "#" or param.name in ("media", "reply_markup", "reactions", "fwd_from", "reply_to"):
            continue
        found = getattr(owner, param.name, None)
        if param.flag_field is not None and not found:
            found = False if param.type == "true" else None
        if found is not None:
            setattr(value, param.name, found)
    try:
        return tl_runtime.serialize(value)
    except (ValueError, TypeError, struct.error):
        value.entities = tl_runtime.ArrayList()
        return tl_runtime.serialize(value)


def _peer_data(peer):
    for param in getattr(type(peer), "_tl").params:
        if param.type == "ChatPhoto" and param.flag_field is None and getattr(peer, param.name, None) is None:
            setattr(peer, param.name, tl_runtime.lookup("TL_chatPhotoEmpty")())
    return tl_runtime.serialize(peer)


def _media_type(raw):
    kind = str((raw.get("media") or {}).get("type") or "")
    return 0 if kind in ("photo", "video") else -1


# Statements

class SQLiteCursor(JavaObject):
    _java_name = "org.telegram.SQLite.SQLiteCursor"
    FIELD_TYPE_INT = 1
    FIELD_TYPE_FLOAT = 2
    FIELD_TYPE_STRING = 3
    FIELD_TYPE_BYTEARRAY = 4
    FIELD_TYPE_NULL = 5

    def __init__(self, statement):
        self._statement = statement
        self._current = None

    def next(self):
        cursor = self._statement._cursor
        self._current = cursor.fetchone() if cursor is not None else None
        return self._current is not None

    def _value(self, index):
        if self._current is None:
            raise SQLiteException("You must call next before")
        return self._current[int(index)]

    def isNull(self, index):
        return self._value(index) is None

    def intValue(self, index):
        return tl_runtime._to_int32(self.longValue(index))

    def longValue(self, index):
        value = self._value(index)
        try:
            return int(value or 0)
        except (TypeError, ValueError):
            return 0

    def doubleValue(self, index):
        return float(self._value(index) or 0)

    def stringValue(self, index):
        value = self._value(index)
        return value.decode("utf-8", "replace") if isinstance(value, bytes) else None if value is None else str(value)

    def byteArrayValue(self, index):
        value = self._value(index)
        return value if value is None or isinstance(value, bytes) else str(value).encode("utf-8")

    def byteBufferValue(self, index):
        value = self.byteArrayValue(index)
        if not value:
            return None
        buffer = NativeByteBuffer(value)
        buffer._row = self._statement._database._rows.get(value)
        return buffer

    def getTypeOf(self, index):
        value = self._value(index)
        return (5 if value is None else 4 if isinstance(value, bytes) else 3 if isinstance(value, str)
                else 2 if isinstance(value, float) else 1)

    def getColumnCount(self):
        cursor = self._statement._cursor
        return len(cursor.description or ()) if cursor is not None else 0

    def getPreparedStatement(self):
        return self._statement

    def dispose(self):
        self._statement.dispose()


class SQLitePreparedStatement(JavaObject):
    _java_name = "org.telegram.SQLite.SQLitePreparedStatement"

    def __init__(self, database, sql):
        self._database = database
        self._sql = str(sql)
        self._values = {}
        self._cursor = None

    def _bind(self, index, value):
        self._values[int(index)] = value

    def bindInteger(self, index, value):
        self._bind(index, int(value))

    bindLong = bindInteger

    def bindDouble(self, index, value):
        self._bind(index, float(value))

    def bindString(self, index, value):
        self._bind(index, str(value))

    def bindNull(self, index):
        self._bind(index, None)

    def bindByteBuffer(self, index, value):
        data = getattr(value, "_data", value)
        self._bind(index, bytes(data))

    def bindTlObject(self, index, value):
        self._bind(index, tl_runtime.serialize(value))

    def requery(self):
        self._values = {}

    def _run(self):
        values = [self._values.get(i + 1) for i in range(max(self._values, default=0))]
        self._cursor = self._database._execute(self._sql, values)

    def step(self):
        self._run()
        return 0 if self._cursor.fetchone() is not None else 1

    def stepThis(self):
        self.step()
        return self

    def query(self, values=()):
        for index, value in enumerate(values or ()):
            self._bind(index + 1, _plain(value))
        self._run()
        return SQLiteCursor(self)

    def finalizeQuery(self):
        cursor, self._cursor = self._cursor, None
        if cursor is not None:
            cursor.close()

    dispose = finalizeQuery


def _plain(value):
    if isinstance(value, (str, int, float, bytes)) or value is None:
        return value
    for name in ("longValue", "toString"):
        getter = getattr(value, name, None)
        if callable(getter):
            return getter()
    return str(value)


class SQLiteDatabase(JavaObject):
    _java_name = "org.telegram.SQLite.SQLiteDatabase"

    def __init__(self, path=None, account=None, *args):
        self._account = account if isinstance(account, int) and not isinstance(account, bool) else None
        self._lock = threading.RLock()
        self._rows = {}
        self._loaded = {}
        self._filling = False
        self._connection = sqlite3.connect(str(path) if path else ":memory:", check_same_thread=False,
                                           isolation_level=None)
        self._connection.execute("PRAGMA temp_store = MEMORY")
        if self._account is not None:
            for name, columns in _SCHEMA.items():
                self._connection.execute("CREATE TEMP TABLE %s(%s)" % (name, columns))
        self._connection.set_authorizer(self._allow)

    def _allow(self, action, first, second, database, trigger):
        if action in _ATTACH:
            return sqlite3.SQLITE_DENY
        if action in _WRITES and not self._filling and self._account is not None:
            if first in _SCHEMA or (action == sqlite3.SQLITE_ALTER_TABLE and second in _SCHEMA):
                return sqlite3.SQLITE_DENY
        return sqlite3.SQLITE_OK

    def _execute(self, sql, values=()):
        with self._lock:
            if self._connection is None:
                raise SQLiteException("Database closed")
            try:
                if self._account is not None:
                    self._refresh(sql, values)
                return self._connection.execute(sql, tuple(values))
            except sqlite3.Error as error:
                raise SQLiteException("%s, query: %s" % (error, sql[:200])) from None

    def _refresh(self, sql, values):
        words = set(re.findall(r"\w+", sql.lower()))
        for table in _SCHEMA:
            if table not in words:
                continue
            uid = None
            if table == "messages_v2":
                match = _UID.search(sql)
                if match is not None:
                    index = sql.count("?", 0, match.start())
                    uid = match.group(1) if match.group(1) != "?" else values[index] if index < len(values) else None
                    try:
                        uid = int(uid)
                    except (TypeError, ValueError):
                        uid = None
            key = (table, uid)
            if time.monotonic() - self._loaded.get(key, -1e9) < _FRESH:
                continue
            self._filling = True
            try:
                getattr(self, "_fill_" + table)(uid)
            finally:
                self._filling = False
            self._loaded[key] = time.monotonic()

    def _put(self, table, rows):
        rows = list(rows)
        if rows:
            names = list(rows[0])
            self._connection.executemany(
                "INSERT OR REPLACE INTO temp.%s (%s) VALUES (%s)" % (table, ",".join(names), ",".join("?" * len(names))),
                [tuple(row[name] for name in names) for row in rows])

    def _dialogs(self):
        import _extera
        return json.loads(_extera.dialogs_list() or "[]")

    def _fill_messages_v2(self, uid):
        import _extera
        targets = [uid] if uid is not None else [int(d["id"]) for d in self._dialogs()]
        for dialog in targets:
            rows = []
            for raw in json.loads(_extera.get_history(dialog, 500) or "[]"):
                raw["account"] = self._account
                message = exd_java.message_object(raw, self._account)
                data = _serialized(message)
                self._rows[data] = raw
                rows.append({
                    "mid": message.getId(), "uid": dialog, "read_state": 0 if raw.get("unread") else 3,
                    "send_state": message.messageOwner.send_state, "date": int(raw.get("date") or 0), "data": data,
                    "out": int(bool(raw.get("out"))), "ttl": message.messageOwner.ttl, "media": _media_type(raw),
                    "mention": int(bool(raw.get("mentioned"))), "forwards": int(raw.get("views") or 0),
                    "thread_reply_id": int(raw.get("topic_id") or 0),
                    "is_channel": int(raw.get("peer_type") == "channel"),
                    "reply_to_message_id": int(raw.get("reply_to") or 0), "custom_params": _custom(raw),
                    "group_id": int(raw.get("group_id") or 0)})
            self._connection.execute("DELETE FROM temp.messages_v2 WHERE uid = ?", (dialog,))
            self._put("messages_v2", rows)

    def _fill_dialogs(self, uid):
        self._connection.execute("DELETE FROM temp.dialogs")
        self._put("dialogs", ({
            "did": int(d["id"]), "date": int(d.get("date") or 0), "unread_count": int(d.get("unread") or 0),
            "last_mid": int(d.get("top_message") or 0), "pinned": int(bool(d.get("pinned"))),
            "flags": int(bool(d.get("unread_mark"))), "folder_id": int(d.get("folder_id") or 0)}
            for d in self._dialogs()))

    def _peers(self, users):
        import tgnet_bridge
        for dialog in self._dialogs():
            ident = int(dialog["id"])
            if (ident > 0) is not users:
                continue
            peer = tgnet_bridge.get_user(ident) if users else tgnet_bridge.get_chat(-ident)
            if peer is not None:
                yield abs(ident), dialog, peer

    def _fill_users(self, uid):
        self._connection.execute("DELETE FROM temp.users")
        self._put("users", ({
            "uid": ident, "name": "%s;;;%s" % (str(dialog.get("name") or "").lower(),
                                                 str(getattr(peer, "username", None) or "").lower()),
            "status": 0, "data": _peer_data(peer)} for ident, dialog, peer in self._peers(True)))

    def _fill_chats(self, uid):
        self._connection.execute("DELETE FROM temp.chats")
        self._put("chats", ({"uid": ident, "name": str(dialog.get("name") or "").lower(),
                             "data": _peer_data(peer)} for ident, dialog, peer in self._peers(False)))

    def _fill_contacts(self, uid):
        self._connection.execute("DELETE FROM temp.contacts")
        self._put("contacts", ({"uid": ident, "mutual": int(bool(getattr(peer, "mutual_contact", False)))}
                               for ident, _, peer in self._peers(True) if getattr(peer, "contact", False)))

    def executeFast(self, sql):
        return SQLitePreparedStatement(self, sql)

    def queryFinalized(self, sql, *values):
        if len(values) == 1 and isinstance(values[0], (list, tuple)):
            values = values[0]
        return SQLitePreparedStatement(self, sql).query(values)

    def executeInt(self, sql, *values):
        cursor = self.queryFinalized(sql, *values)
        try:
            return cursor.intValue(0) if cursor.next() else None
        finally:
            cursor.dispose()

    def tableExists(self, name):
        return str(name) in _SCHEMA and self._account is not None or self.executeInt(
            "SELECT rowid FROM sqlite_master WHERE type='table' AND name=?;", str(name)) is not None

    def beginTransaction(self):
        self._execute("BEGIN")

    def commitTransaction(self):
        self._execute("COMMIT")

    def close(self):
        with self._lock:
            connection, self._connection = self._connection, None
        if connection is not None:
            connection.close()


_shared = {}


def shared(account):
    import extera_host
    import file_utils
    owner = extera_host.current_plugin_id() or ""
    key = (int(account), owner)
    database = _shared.get(key)
    if database is None or database._connection is None:
        folder = file_utils.get_plugin_dir(owner) if owner else None
        path = os.path.join(folder, "tables_%d.db" % key[0]) if folder else None
        database = _shared[key] = SQLiteDatabase(path, key[0])
    return database


def forget(owner):
    for key in [key for key in _shared if key[1] == owner]:
        _shared.pop(key).close()


def install():
    for value in (SQLiteDatabase, SQLiteCursor, SQLitePreparedStatement, NativeByteBuffer):
        exd_java._CLASSES[value._java_name] = value
    import _compat
    _compat.SHIMS.setdefault("org.telegram.SQLite", {}).update(
        SQLiteDatabase=SQLiteDatabase, SQLiteCursor=SQLiteCursor, SQLitePreparedStatement=SQLitePreparedStatement,
        SQLiteException=SQLiteException)
    _compat.SHIMS.setdefault("org.telegram.tgnet", {})["NativeByteBuffer"] = NativeByteBuffer
    tl_runtime.TLObject.TLdeserialize = staticmethod(_deserialize)
