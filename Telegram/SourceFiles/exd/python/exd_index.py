import json
import os
import threading
import zlib

_lock = threading.Lock()
_rows = None
_simple = {}
_parsed = {}
PACKAGES = ("org.telegram.", "com.exteragram.", "androidx.", "java.", "javax.", "org.json.")


def _load():
    global _rows
    with _lock:
        if _rows is not None:
            return _rows
        rows = {}
        try:
            with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "java_index.bin"), "rb") as f:
                data = zlib.decompress(f.read())
        except OSError:
            data = b""
        for line in data.split(b"\n"):
            name, _, body = line.partition(b"\t")
            if body:
                name = name.decode()
                rows[name] = body
                _simple.setdefault(name.replace("$", ".").rpartition(".")[2], []).append(name)
        _rows = rows
        return rows


def covers(name):
    return str(name).startswith(PACKAGES)


def get(name):
    name = str(name)
    rows = _load()
    if name not in _parsed:
        body = rows.get(name)
        _parsed[name] = json.loads(body) if body is not None else None
    return _parsed[name]


def exists(name):
    return str(name) in _load()


def find(simple, near=""):
    names = _load() and _simple.get(simple.replace("$", ".").rpartition(".")[2]) or ()
    package = str(near).rpartition(".")[0]
    return next((n for n in names if n.startswith(package)), names[0] if names else None)


def parent(name):
    entry = get(name)
    if not entry or not entry["s"]:
        return None
    simple = entry["s"]
    known = find(simple, name)
    if known is not None or "." in simple:
        return known or simple
    import exd_java
    for package in ("android.widget.", "android.view.", "android.app.", "android.graphics.drawable.", "java.lang."):
        if exd_java.lookup(package + simple) is not None:
            return package + simple
    return None


def _walk(name):
    seen = set()
    while name and name not in seen:
        seen.add(name)
        entry = get(name)
        if entry is None:
            yield name, None
            return
        yield name, entry
        name = parent(name)


def methods(name, method):
    for owner, entry in _walk(name):
        if entry and method in entry["m"]:
            return owner, entry["m"][method]
    return None


def field(name, item):
    for owner, entry in _walk(name):
        if entry and item in entry["f"]:
            return owner, entry["f"][item]
    return None


def constant(name, item):
    found = field(name, item)
    if found is not None and len(found[1]) > 2:
        return True, found[1][2]
    return False, None


def complete(name):
    return all(entry is not None for _, entry in _walk(name))
