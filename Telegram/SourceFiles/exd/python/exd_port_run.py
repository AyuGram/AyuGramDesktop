import heapq
import json
import os
import re
import sys
import threading
import time
import traceback
import types

OFFLINE = "network is off in the check"
_SENDS = ("send_message", "send_media", "edit_message", "send_request", "send_raw_request")
_BLOCKED = ("subprocess.", "os.system", "os.startfile", "os.exec", "os.spawn", "os.posix_spawn", "os.fork",
            "winreg.", "webbrowser.open", "ctypes.dlopen", "ctypes.dlsym", "_winapi.CreateProcess", "os.kill",
            "socket.bind")
_WRITES = ("os.remove", "os.rename", "os.rmdir", "os.mkdir", "shutil.rmtree", "shutil.move", "os.link", "os.symlink",
           "os.truncate", "os.chmod")
_FRAME = re.compile(r'File "([^"]+)", line (\d+), in (\S+)')

USER = {"id": 501, "type": "user", "bare_id": 501, "name": "Ann Lee", "first_name": "Ann", "last_name": "Lee",
        "username": "ann_lee"}
GROUP = {"id": -731, "type": "channel", "bare_id": 731, "name": "Test group", "title": "Test group",
         "username": "test_group", "megagroup": True, "forum": True}
MESSAGE = {"id": 7, "dialog_id": 501, "text": "Hello, this is a test message", "from_id": 501, "sender_id": 501,
           "date": 1766000000}
MUSIC = dict(MESSAGE, id=8, text="", media={
    "type": "audio", "document_id": 11, "mime": "audio/mpeg", "title": "Track", "performer": "Artist",
    "duration": 100, "kind": "audio"})
VOICE = dict(MESSAGE, id=9, text="", media={
    "type": "voice", "kind": "voice", "document_id": 12, "mime": "audio/ogg", "duration": 5})


# State

class Check:
    def __init__(self, folder, job):
        self.folder = folder
        self.job = job
        self.stage = "load"
        self.lines = []
        self.toasts = []
        self.sent = {}
        self.scenes = []
        self.queue = []
        self.order = 0
        self.lock = threading.RLock()
        self.main = threading.get_ident()
        self.now = 0
        self.steps = []

    def log(self, message):
        self.lines.append((self.stage, str(message)))

    def later(self, call, delay=0):
        with self.lock:
            self.order += 1
            heapq.heappush(self.queue, (self.now + max(int(delay or 0), 0), self.order, call))

    def pump(self, limit=4000, calls=300):
        end = self.now + limit
        idle = 0
        while calls > 0:
            with self.lock:
                item = heapq.heappop(self.queue) if self.queue and self.queue[0][0] <= end else None
            if item is None:
                busy = [t for t in threading.enumerate() if t.daemon and t.ident != self.main
                        and not t.name.startswith("exd-watch")]
                if idle >= (8 if busy else 1):
                    break
                idle += 1
                time.sleep(0.02)
                continue
            self.now = max(self.now, item[0])
            calls -= 1
            try:
                item[2]()
            except Exception:
                self.log("callback failed:\n" + traceback.format_exc())
        self.now = end


# Client

def client(check):
    native = types.ModuleType("_extera")

    def info(ident=0, *args):
        ident = int(ident or 0)
        return json.dumps(dict(GROUP if ident < 0 else USER, id=ident or USER["id"], bare_id=abs(ident) or 501))

    def message(*args):
        wanted = args[1] if len(args) > 1 else 7
        return json.dumps(next((m for m in (MUSIC, VOICE) if m["id"] == wanted), MESSAGE))

    def sent(name):
        def call(*args, **kwargs):
            check.sent[name] = check.sent.get(name, 0) + 1
            return 0
        return call

    def toast(*args):
        text = next((str(a) for a in args if isinstance(a, str)), "")
        if text.startswith("{"):
            try:
                text = str(json.loads(text).get("text") or "")
            except ValueError:
                pass
        if text:
            check.toasts.append(text[:200])

    values = {
        "log": check.log,
        "run_on_main": check.later,
        "toast": toast,
        "toast_show": lambda *a: toast(*a) or 1,
        "peer_info": info,
        "message_info": message,
        "current_peer": lambda *a: 501,
        "current_topic": lambda *a: 0,
        "get_selected_account": lambda *a: 0,
        "self_id": lambda *a: 1,
        "get_history": lambda *a, **k: json.dumps([MESSAGE, MUSIC]),
        "dialog_filters": lambda *a: json.dumps([{"id": 0, "title": "All"}, {"id": 3, "title": "Work", "flags": 0}]),
        "dialogs_list": lambda *a, **k: json.dumps([]),
        "player_state": lambda *a: json.dumps({}),
        "player_playlist": lambda *a: json.dumps([]),
        "compose_info": lambda *a: json.dumps({"start": 0, "end": 0, "dialog_id": 501}),
        "compose_get": lambda *a: "draft",
        "connection_state": lambda *a: 3,
        "server_time_ms": lambda *a: int(time.time() * 1000),
        "theme_color": lambda name="", *a: int((check.job.get("colors") or {}).get(str(name), -14671840)),
        "ui_metrics": lambda *a: json.dumps(check.job.get("metrics") or {"dp": 1.0, "width": 1000, "height": 800}),
        "measure_text": lambda text="", size=14, *a: float(len(str(text)) * int(size or 14) * 0.55),
        "views_show_sheet": lambda payload, *a: None,
        "views_show_overlay": lambda payload, *a: None,
        "show_alert": lambda payload, *a: alert(check, json.loads(payload)),
        "webview_open": lambda *a: scene(check, "WebView", node("textview", text="WebView")),
        "ui_command": lambda payload, *a: json.dumps({"items": [], "windows": [], "found": []}),
    }
    for name in _SENDS:
        values[name] = sent(name)
    for name, value in values.items():
        setattr(native, name, value)
    native.__getattr__ = lambda name: (lambda *a, **k: None)
    return native


# Scenes

_node_id = [900000]


def node(kind, children=None, **props):
    _node_id[0] += 1
    return dict(props, type=kind, id=_node_id[0], visibility=0, children=[
        {"params": {"w": -1, "h": -2, "margins": [0, 0, 0, 0], "weight": 0}, "view": child} for child in children or []])


def column(*children):
    return node("linearlayout", [child for child in children if child], orientation=1)


def scene(check, title, tree, root=None):
    if len(check.scenes) < 12:
        check.scenes.append({"stage": check.stage, "title": str(title or ""), "tree": tree, "root": root})


def alert(check, data):
    rows = [node("md3_header", text=data.get("title") or "")] if data.get("title") else []
    if data.get("message"):
        rows.append(node("textview", text=str(data["message"]), padding=[24, 6, 24, 6]))
    for item in data.get("items") or []:
        text = item.get("text") if isinstance(item, dict) else item
        rows.append(node("md3_row", title=str(text), link=True))
    view = data.get("view")
    if isinstance(view, dict):
        rows.append(view)
    for button in data.get("buttons") or []:
        rows.append(node("button", text=str(button.get("text") or ""), look="tonal"))
    scene(check, data.get("title") or "Alert", column(*rows))


def settings_tree(items):
    rows = []
    for item in items:
        kind = item.get("kind")
        text, about = str(item.get("text") or ""), str(item.get("subtext") or "")
        if kind == "header":
            rows.append(node("md3_header", text=text))
        elif kind == "divider":
            if text:
                rows.append(node("textview", text=text, padding=[24, 6, 24, 10]))
        elif kind == "switch":
            rows.append(node("md3_row", title=text, subtitle=about, icon=item.get("icon") or "",
                             checked=bool(item.get("value"))))
        elif kind == "selector":
            names, value = item.get("items") or [], item.get("value")
            shown = str(names[value]) if isinstance(value, int) and 0 <= value < len(names) else str(value or "")
            rows.append(node("md3_row", title=text, subtitle=about, icon=item.get("icon") or "", value=shown, link=True))
        elif kind in ("input", "edittext", "edit_text"):
            value = str(item.get("value") or "")
            if value and "key" in str(item.get("key") or "").lower():
                value = "\u2022" * min(len(value), 12)
            rows.append(node("md3_row", title=text or str(item.get("hint") or ""), subtitle=about,
                             icon=item.get("icon") or "", value=" ".join(value.split())[:40], link=True))
        else:
            rows.append(node("md3_row", title=text or str(kind), subtitle=about, icon=item.get("icon") or "",
                             value=str(item.get("value") or "")[:40], danger=bool(item.get("red")), link=True))
    return column(*rows)


def outline(tree, depth=0, limit=60):
    lines = []

    def walk(view, level):
        if len(lines) >= limit:
            return
        text = view.get("text") or view.get("title") or ""
        extra = " ".join("%s=%s" % (key, view[key]) for key in ("subtitle", "value", "hint", "checked", "progress")
                         if view.get(key) not in (None, ""))
        lines.append("  " * level + str(view.get("type")) + (" %r" % str(text)[:60] if text else "")
                     + (" " + extra[:80] if extra else "") + (" hidden" if view.get("visibility") else ""))
        for child in view.get("children") or []:
            walk(child.get("view") or {}, level + 1)
    walk(tree, depth)
    return "\n".join(lines)


# Isolation

def isolate(check, runtime):
    allowed = [os.path.normcase(os.path.realpath(p)) for p in [check.folder] + list(runtime)]
    home = allowed[0]
    armed = check.armed = [False]

    def inside(raw, roots):
        try:
            path = os.path.normcase(os.path.realpath(os.fsdecode(raw)))
        except (TypeError, ValueError):
            return True
        return any(path == root or path.startswith(root + os.sep) for root in roots)

    def hook(event, args):
        if not armed[0]:
            return
        if event.startswith("socket.") and event not in ("socket.__new__", "socket.gethostname"):
            raise ConnectionError(OFFLINE)
        if event.startswith(_BLOCKED):
            raise PermissionError("%s is not available in the check" % event)
        if event == "open" and args and not isinstance(args[0], int):
            mode, flags = args[1] or "r", args[2] or 0
            write = any(c in str(mode) for c in "wax+") or bool(flags & (os.O_WRONLY | os.O_RDWR))
            if not inside(args[0], allowed[:1] if write else allowed):
                raise PermissionError("the check has no access to this file")
        elif event in _WRITES and args and not inside(args[0], [home]):
            raise PermissionError("the check has no access to this file")
        elif event in ("os.listdir", "os.scandir") and args and args[0] is not None and not inside(args[0], allowed):
            raise PermissionError("the check has no access to this folder")

    sys.addaudithook(hook)


# Report

_PATH = re.compile(r"""(?:[A-Za-z]:[\\/]+|/)(?:[^\\/:*?"'<>|\r\n]+[\\/]+)+""")


def private(value):
    if isinstance(value, str):
        return _PATH.sub("", value) if re.search(r"[A-Za-z]:[\\/]|/(?:home|Users|tmp|var|private)/", value) else value
    if isinstance(value, dict):
        return {key: private(item) for key, item in value.items()}
    if isinstance(value, list):
        return [private(item) for item in value]
    return value


def problems(check, stage, path):
    result = []
    seen = set()
    name = os.path.basename(path)
    for where, text in check.lines:
        if where != stage or OFFLINE in text:
            continue
        if "Traceback (most recent call last)" not in text:
            continue
        lines = [line for line in text.strip().split("\n") if line.strip()]
        frames = [(int(n), fn) for file, n, fn in _FRAME.findall(text) if os.path.basename(file) == name]
        last = next((line.strip() for line in reversed(lines) if not line.startswith(" ")), lines[-1].strip())
        key = (last, frames[-1:] and frames[-1])
        if key in seen:
            continue
        seen.add(key)
        result.append({"text": last[:300], "line": frames[-1][0] if frames else 0,
                       "function": frames[-1][1] if frames else "", "trace": "\n".join(lines[-9:])[:900]})
    return result[:12]


def warnings(check):
    found = []
    for stage, text in check.lines:
        if "Traceback" in text or OFFLINE in text:
            continue
        if re.search(r"error|exception|not found|has no attribute|ошибк|не удалось", text, re.I):
            line = text.strip().split("\n")[0][:220]
            if line not in found:
                found.append(line)
    return found[:12]


# Steps

def _watch(instance):
    fired = set()
    index = instance.__dict__.get("_exd_hook_index") or {}
    names = {}

    def wrap(handler, name, title):
        call = getattr(handler, name, None)
        if not callable(call):
            return

        def run_hook(*args, **kwargs):
            fired.add(title)
            return call(*args, **kwargs)
        try:
            setattr(handler, name, run_hook)
        except Exception:
            pass
    for member, handler in index.values():
        title = ".".join(str(part) for part in instance._exd_target(member) if part)
        names[title] = True
        for name in ("before_hooked_method", "after_hooked_method", "replace_hooked_method"):
            wrap(handler, name, title)
    return names, fired


def _hooks(check, host, plugin):
    import exd_hook_sites as sites
    import exd_port_samples as samples
    instance = host._records[plugin].instance
    names, fired = _watch(instance)
    event, action, interface = host._event, host._client_event, host._ui_hook

    def go(call, *args):
        try:
            call(*args)
        except Exception:
            check.log("client event failed:\n" + traceback.format_exc())

    for name in ("app_resume", "app_pause", "app_resume"):
        go(event, {"type": "app", "name": name})
    for screen, dialog, view in (("dialogs_visible", 0, 0), ("chat", 501, 0), ("chat_visible", 501, 0),
                                 ("profile", 501, 1), ("profile_visible", 501, 1), ("profile_closed", 501, 1),
                                 ("chat", -731, 0), ("chat_visible", -731, 0), ("chat", 501, 0)):
        go(event, {"type": "screen", "screen": screen, "dialog_id": dialog, "view_id": view})
    go(event, {"type": "update", "name": "updateNewMessage", "update": dict(MESSAGE)})
    go(event, {"type": "update", "name": "updateDeleteMessages", "update": {"id": 7, "dialog_id": 501}})
    go(event, {"type": "intent", "before": True, "context": {"url": "tg://resolve?domain=ann_lee"}})
    go(event, {"type": "playback", "message": MUSIC, "started": True, "changed": True, "position_ms": 5,
               "duration_ms": 100})
    for message in (MESSAGE, MUSIC):
        for kind in ("message_menu", "play_message", "reply", "player_pause", "player_next", "notification",
                     "select_message", "avatar_click", "compose_changed", "theme_changed", "attach_menu",
                     "media_view_open", "send_reaction"):
            go(action, {"kind": kind, "message": message, "dialog_id": 501, "user_id": 501, "paths": [], "emoji": "x"})
    for kind in ("message_text", "message_layout", "dialog_name", "badge", "copy_text", "chat_title", "chat_subtitle"):
        for dialog in (501, -731):
            go(interface, {"kind": kind, "text": "Hello", "message": dict(MESSAGE, dialog_id=dialog),
                           "dialog_id": dialog})
    go(host._profile_rows, {"dialog_id": 501, "phone": "10000000000", "username": "ann_lee", "bio": "Test"})
    go(host._send_hook, {"text": "Hello", "dialog_id": 501, "peer": 501, "account": 0})
    go(host._open_url_hook, {"url": "https://example.com"})
    for site, hook, data in samples.samples():
        go(sites.run, dict(data, plugin=plugin) if "plugin" in data else data)
    check.pump()
    return {"count": len(names), "called": len(fired), "silent": sorted(set(names) - fired)[:20],
            "missing": list(instance.__dict__.get("_exd_unsupported") or [])[:32]}


def _menus(check, host):
    clicked = 0
    for kind in ("message_context_menu", "chat_action_menu", "profile_action_menu", "drawer_menu"):
        for item in host._menu_list({"type": kind, "dialog_id": 501, "message_id": 7}):
            clicked += 1
            check.current = "menu item %r" % item.get("text")
            context = {"dialog_id": 501, "peer": 501, "user_id": 501, "message_id": 7, "message": dict(MESSAGE)}
            host._menu_click({"id": item["id"], "context": context})
            check.pump()
    return clicked


def _settings(check, host, plugin):
    items = host._settings_items(plugin)
    if items:
        scene(check, "Settings", settings_tree(items))
    used = 0
    for item in items:
        kind, index = item.get("kind"), item.get("index")
        if kind == "switch":
            for value in (not item.get("value"), bool(item.get("value"))):
                host._setting_changed({"id": plugin, "index": index, "value": value})
            used += 1
        elif kind in ("selector", "input", "edittext") and item.get("key"):
            host._setting_changed({"id": plugin, "index": index, "value": item.get("value")})
            used += 1
        if item.get("clickable"):
            host._setting_click({"id": plugin, "index": index})
            used += 1
        check.pump()
    return len(items), used


def run(folder):
    with open(os.path.join(folder, "job.json"), encoding="utf-8") as f:
        job = json.load(f)
    check = Check(folder, job)
    sys.modules["_extera"] = client(check)
    isolate(check, job.get("runtime") or [])
    import faulthandler
    trace = open(os.path.join(folder, "hang.txt"), "w", encoding="utf-8")
    faulthandler.dump_traceback_later(int(job.get("timeout") or 40), exit=True, file=trace)
    import android_views
    import extera_host as host
    import exd_port_samples  # noqa
    host._install_requirements = lambda record, names: check.log("requirements: %s" % ", ".join(map(str, names)))
    host._unknown_allowed = True
    host.owner_now = lambda: host.current_plugin_id() or next(iter(host._records), None)
    plugins, settings = os.path.join(folder, "plugins"), os.path.join(folder, "settings")
    show = android_views._show_sheet

    def shown(root, style, title=""):
        check.pending.append((check.stage, str(title or ""), root))
        return show(root, style, title)

    check.pending = []
    android_views._show_sheet = shown
    for name, module in list(sys.modules.items()):
        if getattr(module, "_show_sheet", None) is show:
            module._show_sheet = shown

    def finish(key, **data):
        for stage, title, root in check.pending:
            try:
                check.stage = stage
                scene(check, title, android_views._node(root))
            except Exception:
                check.log("window failed:\n" + traceback.format_exc())
        check.pending.clear()
        check.steps.append(dict(data, key=key, errors=problems(check, key, path)))

    name = next(n for n in sorted(os.listdir(plugins)) if not n.startswith("."))
    path = os.path.join(plugins, name)
    started = time.perf_counter()
    load = host.load_all

    def load_checked():
        import exd_hook_sites  # noqa
        check.armed[0] = True
        load()
    host.load_all = load_checked
    host._init({"plugins": plugins, "settings": settings, "lang": job.get("lang") or "en", "sandbox_off": True,
                "unknown_sources": True, "client_version": job.get("version") or ""})
    check.pump()
    record = next(iter(host._records.values()), None)
    loaded = bool(record and (record.instance or record.library) and not record.error)
    finish("load", done=loaded, ms=int((time.perf_counter() - started) * 1000))
    if not loaded and not check.steps[0]["errors"]:
        check.steps[0]["errors"].append({"text": str(getattr(record, "error", "") or "the plugin did not start")
                                         .strip().split("\n")[-1][:300], "line": 0, "function": "", "trace": ""})
    if loaded and record.instance is not None:
        for key, action in (("hooks", lambda: _hooks(check, host, record.id)),
                            ("menu", lambda: {"count": _menus(check, host)}),
                            ("settings", lambda: dict(zip(("count", "used"), _settings(check, host, record.id))))):
            check.stage = key
            data = {}
            try:
                data = action() or {}
                check.pump()
            except Exception:
                check.log("step failed:\n" + traceback.format_exc())
            finish(key, **data)
        check.stage = "windows"
        finish("windows", count=sum(s["title"] != "Settings" for s in check.scenes))
        check.stage = "unload"
        host._shutdown({})
        check.pump(500)
        finish("unload")
    load = {}
    try:
        load = host._plugin_load({}).get(record.id) or {}
    except Exception:
        pass
    check.armed[0] = False
    faulthandler.cancel_dump_traceback_later()
    result = {
        "steps": private(check.steps),
        "scenes": [{"title": s["title"], "stage": s["stage"], "tree": s["tree"], "outline": private(outline(s["tree"]))}
                   for s in check.scenes],
        "warnings": private(warnings(check)),
        "toasts": private(check.toasts[:20]),
        "sent": check.sent,
        "speed": load,
        "ms": int((time.perf_counter() - started) * 1000),
    }
    target = os.path.join(folder, "result.json")
    with open(target + ".tmp", "w", encoding="utf-8") as f:
        json.dump(result, f, ensure_ascii=False, default=str)
    os.replace(target + ".tmp", target)


def main(folder):
    try:
        run(folder)
    except BaseException:
        with open(os.path.join(folder, "crash.txt"), "w", encoding="utf-8") as f:
            f.write(traceback.format_exc())
    os._exit(0)


if __name__ == "__main__":
    main(sys.argv[1])
