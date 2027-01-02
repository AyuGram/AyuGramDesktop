import contextlib
import importlib.abc
import importlib.machinery
import importlib.util
import json
import os
import sys
import threading
import time
import traceback
import uuid

import _extera
import _compat


# SSL
def _install_ssl_roots():
    try:
        import ssl
        import certifi
        bundle = certifi.where()
    except Exception:
        return
    if not os.path.isfile(bundle):
        return
    base = ssl.create_default_context

    def create_default_context(purpose=ssl.Purpose.SERVER_AUTH, *, cafile=None, capath=None, cadata=None):
        context = base(purpose, cafile=cafile, capath=capath, cadata=cadata)
        if cafile is None and capath is None and cadata is None and purpose == ssl.Purpose.SERVER_AUTH:
            try:
                context.load_verify_locations(cafile=bundle)
            except Exception:
                pass
        return context

    ssl.create_default_context = create_default_context
    ssl._create_default_https_context = create_default_context


_install_ssl_roots()

PLUGINS_DIR = ""
SETTINGS_DIR = ""
_lock = threading.RLock()
_records = {}
_send_hooks = {}
_request_hooks = {}
_menu_items = {}
_safe_mode = False
_unknown_allowed = False
_trusted_cache = None
_observers = {}
_plugin_local = threading.local()


# Log

def log(message):
    try:
        _extera.log(str(message))
    except Exception:
        pass


def current_plugin_id():
    return getattr(_plugin_local, "owner", None)


_sbx_push = getattr(_extera, "sbx_push", None)
_sbx_pop = getattr(_extera, "sbx_pop", None)
_sbx_owner = getattr(_extera, "sbx_owner", None)


_load = {}
_main_thread = threading.main_thread().ident


class _Usage:
    __slots__ = ("total", "calls", "worst", "window", "spent", "rate", "peak", "warned")

    def __init__(self):
        self.total = self.worst = self.window = self.spent = self.rate = self.peak = 0.0
        self.calls = 0
        self.warned = False

    def add(self, now, spent):
        self.total += spent
        self.calls += 1
        if spent > self.worst:
            self.worst = spent
        if now - self.window > 5.0:
            if self.window:
                self.rate = self.spent / (now - self.window)
                self.peak = max(self.peak, self.rate)
                if self.rate > 0.25 and not self.warned:
                    self.warned = True
                    _warn_slow(self)
            self.window, self.spent = now, 0.0
        self.spent += spent


def _warn_slow(usage):
    plugin_id = next((key for key, value in _load.items() if value is usage), "")
    record = _records.get(plugin_id)
    if record is None:
        return
    name = str(record.meta.get("name") or plugin_id)
    log("plugin %s used %d%% of the interface time" % (plugin_id, usage.rate * 100))
    try:
        _extera.toast(("Плагин «%s» замедляет интерфейс" if str(_client_lang or "").startswith("ru")
                       else "Plugin \"%s\" slows the interface down") % name)
    except Exception:
        pass


class _plugin_context:
    __slots__ = ("plugin_id", "previous", "token", "started")

    def __init__(self, plugin_id):
        self.plugin_id = plugin_id

    def __enter__(self):
        self.previous = getattr(_plugin_local, "owner", None)
        _plugin_local.owner = self.plugin_id
        self.token = _sbx_push(str(self.plugin_id)) if _sbx_push is not None and self.plugin_id else None
        self.started = None
        if self.plugin_id and self.previous != self.plugin_id and threading.get_ident() == _main_thread:
            self.started = time.perf_counter()

    def __exit__(self, *error):
        if self.token is not None and _sbx_pop is not None:
            _sbx_pop(self.token)
        _plugin_local.owner = self.previous
        if self.started is not None:
            now = time.perf_counter()
            usage = _load.get(self.plugin_id)
            if usage is None:
                usage = _load[self.plugin_id] = _Usage()
            usage.add(now, now - self.started)
        return False


def _plugin_load(args):
    now = time.perf_counter()
    result = {}
    for plugin_id, usage in list(_load.items()):
        fresh = now - usage.window <= 10.0
        rate = max(usage.rate, usage.spent / max(now - usage.window, 5.0)) if fresh else 0.0
        result[plugin_id] = {"rate": round(rate * 100, 2), "peak": round(max(usage.peak, rate) * 100, 2),
                             "worst": round(usage.worst * 1000, 1), "total": round(usage.total * 1000, 1), "calls": usage.calls}
    return result


def owner_now():
    owner = _sbx_owner
    if owner is None:
        return current_plugin_id() or ""
    try:
        return owner()
    except Exception:
        return "<unknown>"


def owner_scope(owner):
    return _plugin_context(owner if owner else "<unknown>")


# Metadata

def read_metadata(path):
    import exd_elyx
    if exd_elyx.is_elyx(path):
        return exd_elyx.read_meta(path)
    import metadata_parser
    return metadata_parser.read_metadata(path)


# Settings

def get_setting(plugin_id, key, default=None):
    import plugin_settings
    return plugin_settings.get_setting(plugin_id, key, default)


def set_setting(plugin_id, key, value, reload_settings=False):
    import plugin_settings
    plugin_settings.set_setting(plugin_id, key, value, reload_settings)


def export_settings(plugin_id):
    import plugin_settings
    return plugin_settings.get_settings(plugin_id)


def import_settings(plugin_id, data, reload_settings=True):
    base = _base()
    record = _records.get(plugin_id)
    instance = record.instance if record else None
    if instance is not None:
        try:
            with _plugin_context(plugin_id):
                instance.import_settings(data or {}, reload_settings)
        except Exception:
            log(f"[{plugin_id}] import_settings failed:\n{traceback.format_exc(limit=4)}")
    else:
        import plugin_settings
        plugin_settings.invalidate(plugin_id)
        for key, value in dict(data or {}).items():
            plugin_settings.set_setting(plugin_id, key, value)
        if reload_settings:
            _extera.settings_changed(plugin_id)


def reload_settings(plugin_id):
    _extera.settings_changed(plugin_id)


# Registrations

def _perm(plugin_id, key, prompt=False, code=None):
    check = globals().get("_exd_perm")
    if check is None:
        return True
    try:
        return bool(check(plugin_id, key, prompt, code))
    except Exception:
        return False


def consent(plugin_id, granted, shown):
    query = globals().get("_exd_query")
    if query is None:
        return False
    try:
        return query("consent", plugin_id, ",".join(granted), ",".join(shown), None) == "true"
    except Exception:
        return False


def _hook_groups(plugin_id):
    record = _records.get(plugin_id)
    if record is None:
        return {}
    used = dict(record.instance.__dict__.get("_exd_hook_groups", {})) if record.instance else {}
    try:
        import capability_scan
        for key, names in (record.capabilities or capability_scan.scan(record.path)).items():
            if str(key).startswith("hooks."):
                known = used.setdefault(key, [])
                known.extend(name for name in names if name not in known)
    except Exception:
        pass
    return used


def _hooks_granted(plugin_id):
    record = _records.get(plugin_id)
    if record is None or not record.instance or not record.instance.__dict__.get("_exd_hooks_waiting"):
        return
    import _compat
    _compat._AndroidUtilities.runOnUIThread(lambda: _reload({"id": plugin_id}), 1)


def _perm_denied(plugin_id, key):
    state = globals().get("_exd_perm_state")
    if state is None:
        return False
    try:
        return state(plugin_id, key) == "deny"
    except Exception:
        return False


def add_send_hook(plugin_id, priority=0):
    _perm(plugin_id, "messages.send", True, "add_on_send_message_hook()")
    _send_hooks[plugin_id] = priority


def remove_send_hook(plugin_id):
    _send_hooks.pop(plugin_id, None)


def add_request_hook(plugin_id, name, match_substring, priority):
    _perm(plugin_id, "messages.read", True, "add_hook(\"%s\")" % name)
    _request_hooks.setdefault(plugin_id, {})[name] = (match_substring, priority)


def remove_request_hook(plugin_id, name):
    _request_hooks.get(plugin_id, {}).pop(name, None)


def add_menu_item(plugin_id, data):
    item_id = data.item_id or (plugin_id + ":" + uuid.uuid4().hex[:8])
    _menu_items[item_id] = (plugin_id, data)
    return item_id


def remove_menu_item(plugin_id, item_id):
    entry = _menu_items.get(item_id)
    if entry and entry[0] == plugin_id:
        del _menu_items[item_id]
        return True
    return False


def add_observer(delegate, notification_id, account=0):
    import exd_android
    key = (int(account), int(notification_id))
    owner = owner_now() or _delegate_owner(delegate)
    if owner and key[1] in exd_android.MESSAGE_EVENTS:
        if not _perm(owner, "messages.read", True, "NotificationCenter.addObserver"):
            return
    with _lock:
        bucket = _observers.setdefault(key, [])
        if any(o == owner and d is delegate for o, d in bucket):
            return
        bucket.append((owner, delegate))
    if key[1] in exd_android.NATIVE_EVENTS:
        sync_ui_hooks()


def remove_observer(delegate, notification_id, account=0):
    import exd_android
    key = (int(account), int(notification_id))
    owner = owner_now() or _delegate_owner(delegate)
    with _lock:
        bucket = _observers.get(key, [])
        bucket[:] = [(o, d) for o, d in bucket if d is not delegate or o != owner]
        if not bucket:
            _observers.pop(key, None)
    if key[1] in exd_android.NATIVE_EVENTS:
        sync_ui_hooks()


def observers_for(account, notification_id):
    with _lock:
        return tuple(_observers.get((int(account), int(notification_id)), ()))


def notify_file_handler_registered(plugin_id, ext):
    pass


def _clear_plugin(plugin_id):
    _base()._forget_partial(plugin_id)
    import exd_java_more2
    viewer = exd_java_more2.PhotoViewer._instance
    if viewer is not None:
        for item in list(viewer.menuItem._items):
            if item.__dict__.get("_menu_owner") == plugin_id:
                viewer.menuItem.removeView(item)
    for player in list(vars(exd_java_more2.MediaController).get("_store", {}).values()):
        if plugin_id in player._playlist_owners:
            player._resetPlaylist()
    import exd_android
    exd_android._clear_queues(plugin_id)
    for loader in list(exd_android.FileLoader._instances.values()):
        loader._clear_owner(plugin_id)
    import exd_player
    exd_player.forget_watchers(plugin_id)
    remove_send_hook(plugin_id)
    _request_hooks.pop(plugin_id, None)
    for item_id in [k for k, v in _menu_items.items() if v[0] == plugin_id]:
        del _menu_items[item_id]
    with _lock:
        for key, bucket in list(_observers.items()):
            bucket[:] = [(o, d) for o, d in bucket if o != plugin_id]
            if not bucket:
                del _observers[key]
    for center in list(exd_android.NotificationCenter._centers.values()):
        center._clear_owner(plugin_id)
    sync_ui_hooks(exclude=plugin_id)


def _delegate_owner(delegate):
    try:
        return vars(delegate).get("_extera_plugin_id")
    except TypeError:
        return None


# Loading

class Record:
    def __init__(self, path, meta):
        self.path = path
        self.meta = meta
        self.id = meta["id"]
        self.module = None
        self.instance = None
        self.error = None
        self.capabilities = None
        self.library = False
        self.installing = False
        self.requirements_done = False
        self.elyx = meta.get("format") == "elyx"

    def info(self):
        enabled = is_enabled(self.id)
        return {
            "id": self.id,
            "name": self.meta.get("name", self.id),
            "description": self.meta.get("description", ""),
            "author": self.meta.get("author", ""),
            "version": self.meta.get("version", ""),
            "icon": self.meta.get("icon") or "",
            "enabled": enabled,
            "safe_mode": _safe_mode,
            "trusted": is_trusted_file(self.path),
            "obfuscated": bool((self.capabilities or {}).get("obfuscation")),
            "loaded": self.instance is not None or (self.library and self.module is not None),
            "library": self.library,
            "error": self.error,
            "installing": self.installing,
            "has_settings": self._has_settings(),
            "path": self.path,
            "permissions": self.meta.get("permissions") or [],
            "permissions_declared": self.meta.get("permissions_declared", False),
            "requirements": self.meta.get("requirements") or [],
            "app_version": self.meta.get("app_version"),
            "capabilities": self.capabilities or {},
            "format": "elyx" if self.elyx else "plugin",
            "has_dex": self._has_dex(),
            "desktop": bool(self.meta.get("desktop")),
            "ported_from": self.meta.get("ported_from") or "",
            "desktop_min_version": self.meta.get("desktop_min_version") or "",
            "unsupported": list(getattr(self.instance, "__dict__", {}).get("_exd_unsupported", []))
            if self.instance is not None else [],
        }

    def _has_dex(self):
        cached = self.__dict__.get("_dex_cache")
        if cached is None:
            try:
                import zipfile
                if self.path and zipfile.is_zipfile(self.path):
                    with zipfile.ZipFile(self.path) as archive:
                        cached = any(name.lower().endswith(".dex") for name in archive.namelist())
                else:
                    cached = False
            except Exception:
                cached = False
            self.__dict__["_dex_cache"] = cached
        return cached

    def _has_settings(self):
        if not self.instance:
            return False
        method = type(self.instance).create_settings
        return method is not _base().BasePlugin.create_settings


def _base():
    import base_plugin
    return base_plugin


def _state_path():
    return os.path.join(SETTINGS_DIR, "_state.json")


_state_cache = [None]
_digests = {}


def _load_state():
    if _state_cache[0] is None:
        try:
            with open(_state_path(), encoding="utf-8") as f:
                _state_cache[0] = dict(json.load(f))
        except Exception:
            return {}
    return dict(_state_cache[0])


def _save_state(state):
    _state_cache[0] = dict(state)
    try:
        os.makedirs(SETTINGS_DIR, exist_ok=True)
        with open(_state_path(), "w", encoding="utf-8") as f:
            json.dump(state, f)
    except Exception as e:
        log(f"state save failed: {e}")


def is_enabled(plugin_id):
    return bool(_load_state().get(plugin_id, True))


def _set_enabled_state(plugin_id, enabled):
    state = _load_state()
    state[plugin_id] = bool(enabled)
    _save_state(state)


class _PluginModuleFinder(importlib.abc.MetaPathFinder):
    def find_spec(self, fullname, path=None, target=None):
        if path is not None or fullname in sys.modules:
            return None
        record = _records.get(fullname)
        if record is None or getattr(record, "elyx", False):
            return None
        import exd_runtime
        loader = exd_runtime.PluginLoader(
            importlib.machinery.SourceFileLoader(fullname, record.path), record.id)
        return importlib.util.spec_from_file_location(
            fullname, record.path, loader=loader)


def _install_plugin_importer():
    if not any(isinstance(f, _PluginModuleFinder) for f in sys.meta_path):
        sys.meta_path.insert(0, _PluginModuleFinder())
    if PLUGINS_DIR and PLUGINS_DIR not in sys.path:
        sys.path.append(PLUGINS_DIR)


# Trust

def file_sha256(path):
    import hashlib
    digest = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _trusted_path():
    return os.path.join(SETTINGS_DIR, "_trusted.json")


def _trusted_hashes():
    global _trusted_cache
    if _trusted_cache is None:
        try:
            with open(_trusted_path(), encoding="utf-8") as f:
                _trusted_cache = set(json.load(f))
        except Exception:
            _trusted_cache = set()
    return _trusted_cache


def _add_trusted(digest):
    hashes = _trusted_hashes()
    if digest in hashes:
        return
    hashes.add(digest)
    try:
        os.makedirs(SETTINGS_DIR, exist_ok=True)
        with open(_trusted_path(), "w", encoding="utf-8") as f:
            json.dump(sorted(hashes), f)
    except Exception as e:
        log(f"trusted save failed: {e}")


def is_trusted_file(path):
    try:
        stat = os.stat(path)
        key = (stat.st_mtime_ns, stat.st_size)
        cached = _digests.get(path)
        if cached is None or cached[0] != key:
            cached = (key, file_sha256(path))
            _digests[path] = cached
        return cached[1] in _trusted_hashes()
    except Exception:
        return False


_SCAN_VERSION = 1


def _scan_cached(path):
    import hashlib
    import capability_scan
    with open(path, "rb") as handle:
        digest = "%d:%s" % (_SCAN_VERSION, hashlib.sha256(handle.read()).hexdigest())
    store = os.path.join(SETTINGS_DIR, "_scan.json")
    try:
        with open(store, encoding="utf-8") as handle:
            known = json.load(handle)
        if not isinstance(known, dict):
            known = {}
    except Exception:
        known = {}
    if isinstance(known.get(digest), dict):
        return known[digest]
    found = capability_scan.scan(path)
    known[digest] = found
    while len(known) > 300:
        known.pop(next(iter(known)))
    try:
        with open(store, "w", encoding="utf-8") as handle:
            json.dump(known, handle, ensure_ascii=False)
    except OSError:
        pass
    return found


def _is_obfuscated(record):
    caps = record.capabilities
    if caps is None:
        try:
            caps = record.capabilities = _scan_cached(record.path)
        except Exception:
            caps = record.capabilities = {}
    return bool(caps.get("obfuscation"))


_client_version = ""
_client_lang = ""


def _version_tuple(text):
    parts = []
    for part in str(text or "").strip().split("."):
        digits = "".join(c for c in part if c.isdigit())
        if not digits:
            break
        parts.append(int(digits))
    return tuple(parts)


def _too_old(required):
    need = _version_tuple(required)
    have = _version_tuple(_client_version)
    if not need or not have:
        return False
    width = max(len(need), len(have))
    return have + (0,) * (width - len(have)) < need + (0,) * (width - len(need))


def _blocked_reason(record):
    if record.meta.get("desktop") and not str(record.meta.get("desktop_min_version") or "").strip():
        if str(_client_lang or "").startswith("ru"):
            return "Плагин для ПК не указывает минимальную версию exDesktop. Свяжитесь с автором плагина."
        return "This desktop plugin does not declare the minimum exDesktop version. Contact the plugin author."
    ru = str(_client_lang or "").startswith("ru")
    if _is_obfuscated(record):
        if ru:
            return "Код плагина обфусцирован. Такие плагины не запускаются."
        return "The plugin code is obfuscated. Such plugins do not run."
    if not _unknown_allowed and not is_trusted_file(record.path):
        if ru:
            return ("Плагин установлен из неизвестного источника. Чтобы запустить его, включите "
                    "«Неизвестные источники» в настройках движка плагинов.")
        return ("The plugin is installed from an unknown source. To run it, turn on "
                "Unknown Sources in the plugin engine settings.")
    return None


def _instantiate(record):
    base = _base()
    if record.elyx:
        import exd_elyx
        module = exd_elyx.load(record, sys.modules[__name__])
    else:
        module = importlib.import_module(record.id)
    record.module = module
    plugin_class = None
    for value in list(module.__dict__.values()):
        if (isinstance(value, type)
                and issubclass(value, base.BasePlugin)
                and value is not base.BasePlugin
                and value.__module__ == module.__name__):
            plugin_class = value
    if plugin_class is None:
        record.library = True
        return
    instance = plugin_class()
    instance._extera_attach(record.id)
    instance.name = record.meta.get("name", record.id)
    for key in ("version", "author", "description", "icon"):
        if key not in instance.__dict__ and not hasattr(type(instance), key):
            setattr(instance, key, record.meta.get(key) or "")
    record.instance = instance


_HOST_CALL = {}


def _engine_hooked(name):
    try:
        import exd_android
        import exd_java
        return exd_java.has_shim_hooks(exd_android.PythonPluginsEngine, name)
    except Exception:
        return False


def _activate(record):
    if record.instance is None and not record.library and _engine_hooked("loadPlugin"):
        import exd_android
        exd_android.PythonPluginsEngine.loadPlugin(record.id, record.path)
        return
    _activate_core(record)


_loading_threads = set()


def _activate_core(record):
    ident = threading.get_ident()
    fresh = ident not in _loading_threads
    _loading_threads.add(ident)
    try:
        _activate_core_inner(record)
    finally:
        if fresh:
            _loading_threads.discard(ident)
            flush = globals().get("_exd_flush_hooks")
            if flush is not None:
                flush(record.id)


def _activate_core_inner(record):
    if record.instance is not None and record.instance.__dict__.get("initialized"):
        return
    record.error = None
    bind = globals().get("_exd_bind_owner")
    if bind is not None and record.path:
        bind(os.path.basename(record.path), record.id)
    blocked = _blocked_reason(record)
    if blocked:
        record.error = blocked
        log(f"plugin {record.id} blocked: {blocked}")
        return
    try:
        if record.instance is None and not record.library:
            import requirements_installer
            requirements = record.meta.get("requirements") or []
            if not record.requirements_done and requirements_installer.missing(requirements):
                _install_requirements(record, requirements)
                return
            _instantiate(record)
        if record.library:
            log(f"plugin library {record.id} loaded")
            return
        if record.instance is None:
            raise RuntimeError("No BasePlugin subclass found")
        with _plugin_context(record.id):
            record.instance.on_plugin_load()
        record.instance.__dict__["initialized"] = True
        log(f"plugin {record.id} loaded")
        if record.instance.__dict__.get("_exd_virtual_app_create"):
            _fire_app_create(record)
    except Exception as e:
        record.error = traceback.format_exc(limit=6)
        library = getattr(e, "name", None) if isinstance(e, ModuleNotFoundError) else None
        if library and library.split(".")[0] in _LIBRARIES:
            record.error += "\n" + _library_text(library.split(".")[0])
        record.instance = None
        _clear_plugin(record.id)
        log(f"plugin {record.id} failed:\n{record.error}")


_LIBRARIES = {"zwylib": "ZwyLib", "cactuslib": "CactusLib", "plugins_manager": "Plugins Manager"}


def _library_text(name):
    try:
        import exd_java
        russian = exd_java.language().startswith("ru")
    except Exception:
        russian = False
    title = _LIBRARIES.get(name, name)
    return ("Требуется плагин-библиотека %s: установите её из канала плагинов." % title) if russian \
        else ("Requires the library plugin %s: install it from the plugins channel." % title)


def _install_requirements(record, requirements):
    if record.installing:
        return
    record.installing = True
    log(f"plugin {record.id} installing requirements: {', '.join(map(str, requirements))}")

    def work():
        import requirements_installer
        try:
            problems = requirements_installer.ensure(requirements)
        except Exception as e:
            problems = [repr(e)]

        def finish():
            record.installing = False
            record.requirements_done = True
            for problem in problems:
                log(f"plugin {record.id} requirement failed: {problem}")
            if _records.get(record.id) is record and is_enabled(record.id) and not _safe_mode:
                _activate(record)
            try:
                _extera.plugins_changed()
            except Exception:
                pass

        _extera.run_on_main(finish, 0)

    threading.Thread(target=work, name="exd-requirements", daemon=True).start()


def _deactivate(record):
    if record.instance is not None and _engine_hooked("unloadPlugin"):
        import exd_android
        exd_android.PythonPluginsEngine.unloadPlugin(record.id)
        if record.instance is not None:
            return
    _deactivate_core(record)


def _deactivate_core(record):
    if record.instance is not None:
        instance = record.instance
        try:
            with _plugin_context(record.id):
                instance.on_plugin_unload()
        except Exception:
            log(f"plugin {record.id} unload failed:\n{traceback.format_exc(limit=4)}")
        try:
            with _plugin_context(record.id):
                instance._extera_cleanup_resources()
        except Exception:
            log(f"plugin {record.id} cleanup failed:\n{traceback.format_exc(limit=4)}")
        interface = sys.modules.get("exd_ui")
        if interface is not None:
            interface.forget(record.id)
        database = sys.modules.get("exd_database")
        if database is not None:
            database.forget(record.id)
        instance.__dict__["initialized"] = False
    _clear_plugin(record.id)
    record.instance = None
    record.module = None
    if record.elyx:
        import exd_elyx
        exd_elyx.unload(record.id)
    sys.modules.pop(record.id, None)
    sys.modules.pop("plugin_" + record.id, None)


def load_all():
    import exd_elyx
    for name in sorted(os.listdir(PLUGINS_DIR)) if os.path.isdir(PLUGINS_DIR) else []:
        if not name.lower().endswith(".plugin") and not exd_elyx.is_elyx(name):
            continue
        path = os.path.join(PLUGINS_DIR, name)
        try:
            meta = read_metadata(path)
        except Exception as e:
            log(f"bad plugin file {name}: {e}")
            continue
        record = Record(path, meta)
        if record.id in _records:
            log(f"plugin {record.id} is already loaded, {name} is skipped")
            continue
        _records[record.id] = record
    seed = globals().get("_exd_query")
    if seed is not None:
        try:
            seed("seed_declared", "\n".join(r.id for r in _records.values() if r.meta.get("permissions")),
                 None, None, None)
        except Exception as e:
            log(f"permission seed failed: {e}")
    _install_plugin_importer()
    for record in list(_records.values()):
        if is_enabled(record.id) and not _safe_mode:
            _activate(record)


# Dispatch

def _entity_to_wire(entity):
    if isinstance(entity, dict):
        return entity
    if isinstance(entity, (list, tuple)) and len(entity) >= 3:
        kind, offset, length = entity[0], int(entity[1]), int(entity[2])
        data = entity[3] if len(entity) > 3 else ""
        wire = {"type": kind, "offset": offset, "length": length}
        if kind in ("url", "text_link"):
            wire["url"] = data
        elif kind == "pre":
            wire["language"] = data
        elif kind in ("custom_emoji",):
            try:
                wire["document_id"] = int(data)
            except Exception:
                pass
        return wire
    to_tlrpc = getattr(entity, "to_tlrpc_object", None)
    if callable(to_tlrpc):
        try:
            return to_tlrpc()
        except Exception:
            return None
    return None


def _params_text(params):
    message = getattr(params, "message", None)
    if message is None:
        caption = getattr(params, "caption", None)
        if caption:
            return str(caption)
        return ""
    return str(message)


def _send_hook(args):
    base = _base()
    import client_utils
    params = _compat.SendMessageParams(
        args.get("peer"), args.get("text", ""), args.get("reply_to", 0))
    ordered = sorted(_send_hooks.items(), key=lambda x: -x[1])
    modified = False
    for plugin_id, _ in ordered:
        record = _records.get(plugin_id)
        if not record or not record.instance or not _perm(plugin_id, "messages.send", True,
                                                           "on_send_message_hook()"):
            continue
        result = None
        if record.instance.__dict__.get("_extera_send_message_registered"):
            try:
                with client_utils.hook_scope(args.get("account", 0)):
                    with _plugin_context(plugin_id):
                        result = record.instance.on_send_message_hook(args.get("account", 0), params)
            except Exception:
                log(f"[{plugin_id}] send hook failed:\n{traceback.format_exc(limit=4)}")
        virtual = list(record.instance.__dict__.get("_exd_virtual_send") or ())
        for handler in virtual:
            before_text = _params_text(params)
            before_entities = list(getattr(params, "entities", None) or [])
            param = base.VirtualParam([params], _controller("SendMessagesHelper", int(args.get("account", 0) or 0)),
                                      _compat.AndroidMember("org.telegram.messenger.SendMessagesHelper", "sendMessage"))
            try:
                with client_utils.hook_scope(args.get("account", 0)):
                    with _plugin_context(plugin_id):
                        replace = getattr(handler, "replace_hooked_method", None)
                        before = getattr(handler, "before_hooked_method", None)
                        if callable(replace):
                            replace(param)
                            param.returnEarly = True
                        elif callable(before):
                            before(param)
            except Exception:
                log(f"[{plugin_id}] send hook failed:\n{traceback.format_exc(limit=4)}")
                continue
            if param.returnEarly:
                return {"strategy": "cancel"}
            if param.args and param.args[0] is not params and param.args[0] is not None:
                params = param.args[0]
                modified = True
            if _params_text(params) != before_text or list(getattr(params, "entities", None) or []) != before_entities:
                modified = True
        if result is None:
            continue
        strategy = getattr(result, "strategy", base.HookStrategy.DEFAULT)
        if getattr(result, "params", None) is not None:
            params = result.params
        if strategy == base.HookStrategy.CANCEL:
            return {"strategy": "cancel"}
        if strategy in (base.HookStrategy.MODIFY, base.HookStrategy.MODIFY_FINAL):
            modified = True
            if strategy == base.HookStrategy.MODIFY_FINAL:
                break
    if not modified:
        return {"strategy": "default"}
    entities = getattr(params, "entities", None) or []
    wire = [e for e in (_entity_to_wire(entity) for entity in entities) if e]
    result = {"strategy": "modify", "text": _params_text(params), "entities": wire}
    if getattr(params, "replyQuote", None):
        result["quote"] = True
    return result


def _settings_fill_items(record):
    if not any(r.instance and r.instance.__dict__.get("_exd_virtual_settings_fill") for r in _records.values()):
        return []
    import exd_android
    import exd_java
    import exd_java_more2
    import ui.settings as settings
    values = exd_java.ArrayList()
    activity = exd_java_more2.PluginSettingsActivity(exd_android.Plugin(record))
    _run_virtual("settings_fill", activity, "PluginSettingsActivity.fillItems", [values, None])
    out = []
    for value in list(values):
        if isinstance(value, settings.Custom):
            out.append(value)
        elif hasattr(value, "viewType"):
            listener = value.__dict__.get("onClickListener") or value.__dict__.get("clickCallback")
            out.append(settings.Custom(item=value, on_click=getattr(listener, "onClick", listener)))
    return out


def _setting_view(item):
    import exd_misc
    uitem = getattr(item, "item", None)
    view = exd_misc.TextCheckCell2(None)
    if uitem is not None:
        import ui.settings as settings
        view.setText(settings.uitem_text(uitem))
        view.setChecked(bool(getattr(uitem, "checked", False)))
        if "collapsed" in uitem.__dict__:
            view.setCollapsed(uitem.__dict__["collapsed"])
    return view


def _settings_items(plugin_id):
    record = _records.get(plugin_id)
    if not record or not record.instance:
        return []
    import ui.settings as settings
    try:
        with _plugin_context(plugin_id):
            items = record.instance.create_settings() or []
    except Exception:
        log(f"[{plugin_id}] create_settings failed:\n{traceback.format_exc(limit=4)}")
        return []
    items = list(items) + _settings_fill_items(record)
    settings.register_items(plugin_id, items)
    result = []
    for index, item in enumerate(items):
        data = settings.describe(item, index)
        if data is None:
            continue
        if "key" in data and data["key"]:
            data["value"] = get_setting(plugin_id, data["key"], data.get("default"))
        result.append(data)
    return result


_MENU_TYPE_ALIASES = {
    "message_context_menu": "MESSAGE_CONTEXT_MENU",
    "drawer_menu": "DRAWER_MENU",
    "main_menu": "MAIN_MENU",
    "chat_action_menu": "CHAT_ACTION_MENU",
    "profile_action_menu": "PROFILE_ACTION_MENU",
}


_settings_uitems = {}


def _settings_activity_items(name="SettingsActivity", kind="settings_main",
                             java_name="org.telegram.ui.SettingsActivity"):
    import exd_java
    import exd_java_more2
    uitem = exd_java_more2.UItem
    seed = [uitem("button", -1, 0, "exteraGram")]
    items = exd_java.ArrayList(list(seed))
    cls = exd_java._CLASSES.get(java_name)
    activity = cls() if isinstance(cls, type) else __import__("exd_hook_sites").instance(name)
    _run_virtual(kind, activity, name + ".fillItems", [items, None])
    for key in [key for key, value in _settings_uitems.items() if value[3] == kind]:
        del _settings_uitems[key]
    result = []
    for index, item in enumerate(list(items)):
        if any(item is entry for entry in seed):
            continue
        text = getattr(item, "text", None)
        if not text:
            continue
        key = "settings_item:%s:%d:%d" % (kind, index, int(getattr(item, "id", 0) or 0))
        _settings_uitems[key] = (activity, item, index, kind)
        result.append({"id": key, "text": str(text), "subtext": "", "priority": 0})
    return result


def _settings_item_click(key):
    import android_views
    entry = _settings_uitems.get(key)
    if entry is None:
        return False
    activity, item, index, kind = entry
    _run_virtual(kind + "_click", activity,
                 ("SettingsActivity" if kind == "settings_main" else "MainPreferencesActivity") + ".onClick",
                 [item, android_views.View(None), index, 0.0, 0.0])
    return True


def _menu_list(args):
    wanted = args.get("type")
    wanted = _MENU_TYPE_ALIASES.get(str(wanted).lower(), str(wanted).upper())
    result = []
    if wanted in ("SETTINGS_MAIN", "PREFS_MAIN"):
        try:
            result.extend(_settings_activity_items() if wanted == "SETTINGS_MAIN" else _settings_activity_items(
                "MainPreferencesActivity", "prefs_main", "com.exteragram.messenger.preferences.MainPreferencesActivity"))
        except Exception:
            log(f"settings items failed:\n{traceback.format_exc(limit=4)}")
    for item_id, (plugin_id, data) in _menu_items.items():
        record = _records.get(plugin_id)
        if not record or not record.instance:
            continue
        menu_type = str(getattr(data.menu_type, "value", data.menu_type))
        if menu_type.upper() != wanted:
            continue
        if callable(data.text):
            with _plugin_context(plugin_id):
                text = data.text()
        else:
            text = data.text
        result.append({"id": item_id, "text": str(text),
                       "subtext": str(data.subtext or ""),
                       "icon": str(getattr(data, "icon", "") or ""),
                       "priority": data.priority})
    if wanted in ("CHAT_ACTION_MENU", "PROFILE_ACTION_MENU", "DRAWER_MENU"):
        import exd_fields
        try:
            result.extend(exd_fields.header_items(wanted))
        except Exception:
            log(f"chat header items failed:\n{traceback.format_exc(limit=4)}")
    if wanted == "MESSAGE_CONTEXT_MENU" and args.get("message_id"):
        try:
            result.extend(_message_options(int(args["dialog_id"]), int(args["message_id"])))
        except Exception:
            log(f"message options failed:\n{traceback.format_exc(limit=4)}")
    result.sort(key=lambda x: -x["priority"])
    return result


_options = {}


def _message_options(dialog, ident):
    import exd_java
    _options.clear()
    chat = _chat_for_event(dialog)
    raw = json.loads(_extera.message_info(dialog, ident) or "{}")
    if chat is None or not raw:
        return []
    message = exd_java.message_object(raw, 0)
    chat.selectedObject = message
    icons, labels, actions = (exd_java.ArrayList() for _ in range(3))
    _run_virtual("message_options", chat, "ChatActivity.fillMessageMenu", [message, icons, labels, actions],
                 original=lambda p: None, exact=True)
    result = []
    for label, action in zip(list(labels), list(actions)):
        key = "message_option:%d" % int(action)
        _options[key] = (chat, int(action))
        result.append({"id": key, "text": str(label), "subtext": "", "icon": "", "priority": 0})
    return result


def _option_click(key):
    entry = _options.get(key)
    if entry is None:
        return False
    chat, action = entry
    _run_virtual("message_options", chat, "ChatActivity.processSelectedOption", [action],
                 original=lambda p: None, exact=True)
    return True


def _menu_message(plugin_id, context):
    import exd_java
    data = dict(context.get("message") or {})
    account = int(context.get("account") or 0)
    dialog = int(context.get("dialog_id") or data.get("dialog_id") or 0)
    mid = int(context.get("message_id") or data.get("id") or 0)
    if not data and dialog and mid and account == 0 and _perm(plugin_id, "messages.read"):
        try:
            info = json.loads(_extera.message_info(dialog, mid) or "{}")
            if isinstance(info, dict) and info.get("id") == mid and info.get("dialog_id") == dialog:
                data = info
        except (AttributeError, ValueError, TypeError, RuntimeError, PermissionError):
            pass
    data.setdefault("id", mid)
    data.setdefault("dialog_id", dialog)
    data.setdefault("text", context.get("message_text") or "")
    return exd_java.message_object(data, account)


def _menu_click(args):
    if str(args.get("id") or "").startswith("settings_item:"):
        return _settings_item_click(str(args.get("id")))
    if str(args.get("id") or "").startswith("message_option:"):
        return _option_click(str(args.get("id")))
    if str(args.get("id") or "").startswith("header_item:"):
        import exd_fields
        return exd_fields.header_click(str(args.get("id")))
    entry = _menu_items.get(args.get("id"))
    if not entry:
        return False
    plugin_id, data = entry
    record = _records.get(plugin_id)
    if not record or not record.instance:
        return False
    context = dict(args.get("context") or {})
    context.setdefault("account", 0)
    context.setdefault("dialog_id", context.get("peer"))
    try:
        import _compat
        import exd_java
        import tgnet_bridge
        context.setdefault("context", _compat._LaunchActivity.instance)
        dialog = int(context.get("dialog_id") or 0)
        if dialog > 0:
            user = tgnet_bridge.get_user(dialog)
            if user is not None:
                context.setdefault("user", user)
                context.setdefault("userId", int(user.id))
        elif dialog < 0:
            chat = tgnet_bridge.get_chat(dialog)
            if chat is not None:
                context.setdefault("chat", chat)
                context.setdefault("chatId", int(chat.id))
    except Exception:
        log(f"menu context failed:\n{traceback.format_exc(limit=3)}")
    try:
        with _plugin_context(plugin_id):
            message = context.get("message")
            if isinstance(message, dict) or (message is None and context.get("message_id")):
                context["message"] = _menu_message(plugin_id, context)
            record.instance._extera_dispatch_menu_click(args.get("id"), context)
    except Exception:
        log(f"[{plugin_id}] menu click failed:\n{traceback.format_exc(limit=4)}")
    return True


def _matching_request_plugins(name):
    matches = []
    for plugin_id, hooks in _request_hooks.items():
        if not _perm(plugin_id, "messages.read", True, "add_hook(\"%s\")" % name):
            continue
        best = None
        for hook_name, (match_substring, priority) in hooks.items():
            if hook_name == name or (match_substring and hook_name in name):
                if best is None or priority > best[1]:
                    best = (hook_name, priority, match_substring)
        if best is not None:
            matches.append((best[1], plugin_id))
    matches.sort(key=lambda x: -x[0])
    return [plugin_id for _, plugin_id in matches]


_FRAGMENT_PHASES = frozenset((
    "onFragmentCreate", "createView", "onResume", "onPause", "onFragmentDestroy",
    "onTransitionAnimationEnd", "onBecomeFullyVisible", "onBecomeFullyHidden",
))


def _run_virtual(kind, this, name, args=(), original=None, account=0, records=None, phase=None, always_original=False, exact=False):
    import client_utils
    import exd_xposed
    import _compat
    base = _base()
    entries = []
    adapted = {}
    for record in records if records is not None else list(_records.values()):
        if not record.instance:
            continue
        handlers = list(record.instance.__dict__.get("_exd_virtual_" + kind) or ())
        if not handlers:
            continue
        if kind in ("compose_text", "reply", "compose_changed", "player_progress", "player_pause", "player_seek", "dialogs_query", "dialogs_results", "filter_tab", "message_text", "chat_layout", "chat_title", "chat_subtitle", "chat_subtitle_get", "chat_subtitle_set", "player_notification", "player_playlist", "play_message", "mention_search", "media_view_open") and not _perm(record.id, "messages.read"):
            continue
        for handler in handlers:
            entry = {"plugin": record.id, "handler": handler,
                     "priority": getattr(handler, "priority", 50) if isinstance(
                         getattr(handler, "priority", 50), int) else 50}
            key = getattr(handler, "_exd_key", None)
            if exact and key != tuple(name.rsplit(".", 1)):
                continue
            if phase is not None and kind in ("dialogs_open", "dialogs_close") and key:
                if key != (type(this).__name__, phase):
                    continue
            if phase is not None:
                method = key[1] if key and key[1] in _FRAGMENT_PHASES else (
                    "onResume" if kind.endswith("_open") else "onPause")
                if phase != method:
                    continue
            adapter = base._VIRTUAL_THIS.get(key) if key is not None and not exact else None
            if adapter is not None:
                adapted.setdefault(key, []).append(entry)
            else:
                entries.append(entry)
    import exd_java
    member = exd_java.shim_method(type(this), name.rsplit(".", 1)[-1]) if this is not None else None
    if member is None and this is not None and exact:
        member = exd_java.ShimMethod(type(this), name.rsplit(".", 1)[-1])
    if this is None and name == "ChatAvatarContainer.getChatSubtitle":
        import exd_player
        member = exd_java.ShimMethod(exd_player.ChatAvatarContainer, "getChatSubtitle")
    param = base.VirtualParam(list(args), this, member or _host_member(name))
    if not entries and not adapted and phase is None and not always_original:
        return param, False
    with client_utils.hook_scope(account):
        if entries or phase is not None or always_original:
            try:
                exd_xposed.run(entries, param, original or (lambda p: None))
            except Exception:
                log(f"{name} hook failed: {traceback.format_exc(limit=4)}")
        for key, group in adapted.items():
            try:
                adapted_value = base._VIRTUAL_THIS[key](this, list(param.args))
                target_this, target_args = adapted_value[0], adapted_value[1]
                default = adapted_value[2] if len(adapted_value) > 2 else None
                target_member = (exd_java.ShimMethod(type(target_this), key[1])
                                 if target_this is not None else _host_member(".".join(key)))
                sub = base.VirtualParam(target_args, target_this, target_member)
                exd_xposed.run(group, sub, lambda p, value=default: value)
                if key[1] == "createView" and target_this is not None:
                    target_this.fragmentView = sub.getResult()
                elif key == ("MessageObject", "selectReaction") and sub.returnEarly:
                    if not sub.getResult():
                        param.setResult(False)
                elif sub.returnEarly and default is None:
                    param.setResult(sub.getResult())
            except Exception:
                log(f"{key[0]}.{key[1]} hook failed: {traceback.format_exc(limit=4)}")
    return param, bool(param.returnEarly)


def _host_member(name):
    import _compat
    import exd_index
    owner, _, method = str(name).rpartition(".")
    full = exd_index.find(owner) or owner
    found = exd_index.methods(full, method)
    return _compat.AndroidMember(full, method, found[1][0] if found else None)


def _virtual_screen(kind, fragment, name, args=()):
    _run_virtual(kind, fragment, name, args)


def _fire_app_create(record):
    import _compat
    _run_virtual("app_create", _compat._LaunchActivity.instance, "LaunchActivity.onCreate", [None],
                 records=[record])


_message_hooks = ()


def _refresh_changed_messages(exclude):
    global _message_hooks
    current = tuple(sorted(id(handler) for record in list(_records.values())
                           if record.instance and record.id != exclude
                           for handler in record.instance.__dict__.get("_exd_virtual_message_text") or ()))
    changed = current != _message_hooks and current and _message_hooks
    _message_hooks = current
    if changed:
        try:
            _extera.refresh_messages()
        except Exception:
            pass


def sync_ui_hooks(exclude=None):
    base = _base()
    import exd_android
    with _lock:
        kinds = {exd_android.NATIVE_EVENTS[event] for _, event in _observers
                 if event in exd_android.NATIVE_EVENTS}
    import exd_player
    for site, hooks in list(base._partial_hooks.items()):
        event = base._partial_sites[site][1]
        if event and any(h[1] != exclude for h in hooks):
            kinds.add(event)
    if exd_player._active_edits:
        kinds.add("compose_changed")
    more = sys.modules.get("exd_java_more5")
    if more is not None and more.PillRegistry._pills:
        kinds.add("home_pills")
    for record in list(_records.values()):
        if not record.instance or record.id == exclude:
            continue
        for kind, target in base._HOST_KINDS.items():
            if record.instance.__dict__.get("_exd_virtual_" + kind):
                kinds.update((target,) if isinstance(target, str) else target)
                if kind in ("player_playlist", "player_notification"):
                    kinds.update(("play_message", "player_next", "player_prev", "player_progress", "player_order"))
    if "message_text" in kinds:
        kinds.add("message_layout")
    try:
        _extera.set_ui_hooks(json.dumps(sorted(kinds)))
    except Exception:
        pass
    _refresh_changed_messages(exclude)
    leaving = _records.get(exclude) if exclude else None
    if leaving is not None and leaving.instance and leaving.instance.__dict__.get("_exd_virtual_message_text"):
        base._refresh_messages()


class _CellDelegate:
    _java_name = "org.telegram.ui.ChatActivity$ChatMessageCellDelegate"


class _ChatMessageCell:
    _java_name = "org.telegram.ui.Cells.ChatMessageCell"

    def __init__(self, message):
        self.message = message

        self.currentMessageObject = message
        self.messageObject = message
        self.waveform = None

    def requestLayout(self):
        import exd_ui
        exd_ui._command("update")

    def getCurrentMessagesGroup(self):
        return None

    def updateWaveform(self):
        self.waveform = self.message._media_data.get("waveform") if self.message else None

    def getMessageObject(self):
        return self.message

    def getPrimaryMessageObject(self):
        return self.message

    def setMessageObject(self, message, *args):
        self.message = self.messageObject = self.currentMessageObject = message

    def onMeasure(self, width_spec, height_spec):
        self.setMeasuredDimension(int(width_spec) & 0x3FFFFFFF, 1)

    def setMeasuredDimension(self, width, height):
        self._measured = (int(width), int(height))

    def setVisibility(self, visibility):
        self._visibility = int(visibility)

    def getVisibility(self):
        return self.__dict__.get("_visibility", 0)

    def getMeasuredWidth(self):
        return max(0, self.__dict__.get("_measured", (0, -1))[0])

    def getMeasuredHeight(self):
        return self.__dict__.get("_measured", (0, -1))[1]


def _badge_hook(dialog_id):
    import exd_java_more2
    import tgnet_bridge
    controller = exd_java_more2.BadgesController.INSTANCE
    peer = None
    try:
        messages = tgnet_bridge.MessagesController.getInstance(0)
        peer = messages.getUser(dialog_id) if dialog_id > 0 else messages.getChat(-dialog_id)
    except Exception:
        peer = None
    if peer is None:
        return None
    current = controller.getBadge(peer)
    param, _ = _run_virtual("badge", controller, "BadgesController.getBadge", [peer],
                            original=lambda p, value=current: value, exact=True)
    result = param.getResult() if hasattr(param, "getResult") else None
    if result is None or result is current:
        source = exd_java_more2.ApiBadgeSource.INSTANCE
        param, _ = _run_virtual("badge", source, "ApiBadgeSource.getBadge", [int(dialog_id)],
                                original=lambda p, value=current: value, exact=True)
        result = param.getResult() if hasattr(param, "getResult") else None
    if result is None or result is current:
        return None
    document = getattr(result, "documentId", None)
    if document is None and callable(getattr(result, "getDocumentId", None)):
        document = result.getDocumentId()
    text = getattr(result, "text", None)
    if text is None and callable(getattr(result, "getText", None)):
        text = result.getText()
    try:
        document = int(document or 0)
    except (TypeError, ValueError):
        document = 0
    return "%d|%s" % (document, "" if text is None else str(text))


def _chat_for_event(dialog_id):
    import tgnet_bridge
    active = tgnet_bridge.navigation.chat
    if active is not None and active.getDialogId() == dialog_id and not active.isFinished():
        return active
    return tgnet_bridge.ChatActivity(dialog_id)


def _bind_message_cell(cell, message, account):
    import exd_java
    import tgnet_bridge

    watched = {getattr(handler, "_exd_key", None)
               for record in list(_records.values()) if record.instance
               for handler in record.instance.__dict__.get("_exd_virtual_message_text", ())}

    def invoke(name, receiver, values, original=None):
        return _run_virtual("message_text", receiver, name, values, original=original,
                            always_original=True, account=account, exact=True)[0]

    def content(param):
        current = param.args[0]
        if not isinstance(current, exd_java.MessageObject):
            return
        cell.setMessageObject(current)
        if current.isVoice():
            invoke("ChatMessageCell.updateWaveform", cell, [], lambda p: cell.updateWaveform())
        if not current.isMediaEmpty():
            invoke("MessageObject.generateCaption", current, [], lambda p: current.generateCaption())
        elif ("MessageObject", "generateLayout") in watched:
            sender = current.getSenderId()
            user = tgnet_bridge.get_user(sender) if sender > 0 else None
            invoke("MessageObject.generateLayout", current, [user],
                   lambda p: current.generateLayout(*p.args))
        if ("MessageObject", "addEntitiesToText") in watched:
            invoke("MessageObject.addEntitiesToText", current, [current.messageText, False], lambda p: True)
        if ("MessageObject", "applyEntities") in watched:
            invoke("MessageObject.applyEntities", current, [], lambda p: current.applyEntities())

    if ("ChatMessageCell", "bind") in watched:
        invoke("ChatMessageCell.bind", cell, [message, None, False, False, False])
    if ("ChatMessageCell", "setAvatar") in watched:
        invoke("ChatMessageCell.setAvatar", cell, [message])
    if ("ChatMessageCell", "setMessage") in watched:
        invoke("ChatMessageCell.setMessage", cell, [message])
    if ("MessageObject", "measureInlineBotButtons") in watched:
        invoke("MessageObject.measureInlineBotButtons", message, [])

    def bind(param):
        def internal(inner):
            invoke("ChatMessageCell.setMessageContent", cell,
                   [inner.args[0], *param.args[1:4], False, False], content)
        invoke("ChatMessageCell.setMessageObjectInternal", cell, [param.args[0]], internal)

    invoke("ChatMessageCell.setMessageObject", cell, [message, None, False, False], bind)
    return cell.message if isinstance(cell.message, exd_java.MessageObject) else message


def _search_event(args):
    import tgnet_bridge
    root = tgnet_bridge.navigation.root()
    show = bool(args.get("show"))
    def apply(param):
        if param.args[0]:
            _run_virtual("dialogs_search", root, "DialogsActivity.onSearchExpand", [],
                         original=lambda p: root.onSearchExpand(), exact=True, always_original=True)
        else:
            def close(p):
                _run_virtual("dialogs_search", root, "DialogsActivity.closeSearching", [],
                             original=lambda q: root.closeSearch(), exact=True, always_original=True)
            _run_virtual("dialogs_search", root, "DialogsActivity.closeSearch", [],
                         original=close, exact=True, always_original=True)
    _run_virtual("dialogs_search", root, "DialogsActivity.showSearch", [show, True, True],
                 original=apply, exact=True, always_original=True)
    import exd_hook_sites
    for name, values in (("ActionBarMenuItem.openSearch", [True]), ("ActionBarMenuItem.showSearchField", [show]),
                         ("ActionBarMenuItem.setSearchFieldVisible", [show]),
                         ("SearchTextWatcher.toggleSearch", [show]),
                         ("FragmentSearchField.checkCloseButtonVisible", [])):
        if name == "ActionBarMenuItem.openSearch" and not show:
            continue
        _run_virtual("dialogs_search", exd_hook_sites.instance(name.partition(".")[0]), name, values,
                     original=lambda p: None, exact=True)


def _search_query(text):
    import tgnet_bridge
    root = tgnet_bridge.navigation.root()
    adapter = root.getSearchAdapter()
    applied = []
    def search(param):
        adapter.searchDialogs(*param.args)
        applied.append(adapter.lastSearchText)
    _run_virtual("dialogs_query", adapter, "DialogsSearchAdapter.searchDialogs",
                 [text, root.getFolderId(), False], original=search,
                 exact=True, always_original=True)
    if not applied:
        return ""
    return applied[0] if applied[0] != text else None


_mention_adapters = {}


def _mention_event(data):
    from exd_java_more4 import AndroidLongSparseArray
    from exd_java_more5 import _MentionsAdapter
    from exd_java import ArrayList
    import tgnet_bridge
    field = str(data["field"])
    token = str(data["token"])
    dialog = int(data["dialog_id"])
    action = data["action"]
    adapter = _mention_adapters.get(field)

    def invoke(name, values, fn):
        return _run_virtual("mention_search", adapter, "MentionsAdapter." + name, values,
                            original=lambda p: fn(*p.args), always_original=True,
                            account=adapter.currentAccount, exact=True)[0]

    if adapter is not None and (action == "clear" or adapter.dialog_id != dialog):
        adapter._token = ""
        _mention_adapters.pop(field, None)
        if adapter.searchingMentions:
            invoke("setSearchingMentions", [False], adapter.setSearchingMentions)
        adapter = None
    if action == "clear":
        return {}
    if action == "query":
        if adapter is None:
            adapter = _MentionsAdapter(dialog)
            _mention_adapters[field] = adapter
        adapter._token = token
        adapter._sent = None
        adapter._visible = True
        adapter._building = True
        try:
            text = str(data.get("query") or "")
            enabled = text.startswith("@")
            if adapter.searchingMentions != enabled:
                invoke("setSearchingMentions", [enabled], adapter.setSearchingMentions)
            adapter._clearResults()
            adapter._query = text
            from exd_view_ext import JText
            length = len(text.encode("utf-16-le")) // 2
            param = invoke("searchUsernameOrHashtag", [JText(text), length, ArrayList(), enabled, enabled],
                           adapter.searchUsernameOrHashtag)
            if text.startswith("."):
                adapter._sent = adapter._commands()
                return {"query": text, "commands": adapter._sent}
            if param.returnEarly:
                return {"cancelled": True}
            return {"query": str(param.args[0] or "")}
        finally:
            adapter._building = False
    if adapter is None or adapter._token != token:
        return {}
    values = ArrayList()
    mapping = AndroidLongSparseArray()
    from org.telegram.tgnet import TLRPC
    for row in data.get("users", ()):
        ident = int(row["id"])
        first, _, last = str(row["name"]).partition(" ")
        user = TLRPC.TL_user(id=ident, first_name=first, last_name=last,
                             username=row["username"], bot=bool(row["bot"]))
        values.add(user)
        mapping.put(ident, user)
    adapter._building = True
    try:
        invoke("showUsersResult", [values, mapping, True], adapter.showUsersResult)
        adapter._sent = adapter._ids()
        return {"ids": adapter._sent}
    finally:
        adapter._building = False


def _topic(topic_id):
    import exd_java
    return exd_java._tl("TL_forumTopic", id=topic_id)


def _header_text(kind, dialog_id, text):
    import tgnet_bridge
    chat = _chat_for_event(dialog_id)
    header = chat.avatarContainer
    bar = chat.getActionBar()
    def call(event, receiver, name, args, original):
        return _run_virtual(event, receiver, name, args, original=original,
                            account=chat.currentAccount, exact=True, always_original=True)[0]

    if kind == "chat_title":
        def avatar(param):
            topic = int(_extera.current_topic() or 0) if hasattr(_extera, "current_topic") else 0
            if topic:
                call(kind, header, "ChatAvatarContainer.setTopic", [_topic(topic)], None)
            if dialog_id < 0:
                call(kind, header, "ChatAvatarContainer.setChatAvatar", [chat.getCurrentChat()],
                     lambda p: header.setChatAvatar(*p.args))
            elif dialog_id > 0:
                call(kind, header, "ChatAvatarContainer.setUserAvatar", [chat.getCurrentUser()],
                     lambda p: header.setUserAvatar(*p.args))

        def title(param):
            call(kind, header, "ChatAvatarContainer.checkAndUpdateAvatar", [], avatar)
            bar.title = text
            call(kind, bar, "ActionBar.setTitleAnimated", [text, bool(param.args[0]), 0],
                 lambda p: bar.setTitleAnimated(*p.args))
            call(kind, header, "ChatAvatarContainer.setTitle", [bar.title],
                 lambda p: header.setTitle(*p.args))
        call(kind, chat, "ChatActivity.updateTitle", [False], title)
        value = str(header.title or "")
    else:
        def subtitle(param):
            value = text
            if dialog_id < 0:
                full = tgnet_bridge.get_chat_full(-dialog_id)
                header.onlineCount = int(getattr(full, "online_count", 0) or 0) if full else 0
                call(kind, header, "ChatAvatarContainer.updateOnlineCount", [],
                     lambda p: header.updateOnlineCount())
                built = call("chat_subtitle_get", None, "ChatAvatarContainer.getChatSubtitle",
                             [chat.getCurrentChat(), full, header.onlineCount], lambda p: text)
                if built.getResult() is not None:
                    value = str(built.getResult())
            call("chat_subtitle_set", header, "ChatAvatarContainer.setSubtitle", [value],
                 lambda p: header.setSubtitle(*p.args))
        if getattr(chat.getCurrentChat(), "forum", False):
            call(kind, chat, "TopicsFragment.updateSubtitle", [], None)
        call(kind, chat, "ChatActivity.updateSubtitle", [],
             lambda p: call(kind, header, "ChatAvatarContainer.updateSubtitle", [False], subtitle))
        value = str(header.subtitle or "")
        bar.setSubtitle(value)
    return value if value != text else None


def _ui_hook(args):
    import exd_java
    kind = str(args.get("kind") or "")
    text = str(args.get("text") or "")
    if kind == "chat_layout":
        chat = _chat_for_event(int(args.get("dialog_id") or 0))
        return chat.avatarContainer.nativeLayout(args)
    if kind == "dialogs_query":
        return _search_query(text)
    if kind == "voice_text":
        message = exd_java.message_object(args.get("message") or {}, int(args.get("account") or 0))
        message.messageOwner.voiceTranscription = text
        message.messageOwner.voiceTranscriptionOpen = True
        param, _ = _run_virtual("voice_text", message, "MessageObject.getVoiceTranscription",
                                original=lambda p: message.getVoiceTranscription())
        result = param.getResult()
        if result is None:
            return None
        import exd_java_more
        entities = exd_java_more.text_entities(result)
        if not entities and str(result) == text:
            return None
        return {"text": str(result), "entities": entities}
    if kind == "message_text":
        data = dict(args.get("message") or {})
        data.setdefault("text", text)
        account = int(args.get("account") or 0)
        message = exd_java.message_object(data, account)
        cell = _ChatMessageCell(message)
        original_caption = message.caption
        message = _bind_message_cell(cell, message, account)
        if message.caption is not None and message.caption != original_caption:
            return str(message.caption)
        shown = str(message.messageText) if message.messageText is not None else text
        if shown == text:
            shown = str(getattr(message.messageOwner, "message", text) or "")
        return shown if shown != text else None
    if kind == "message_layout":
        data = dict(args.get("message") or {})
        data.setdefault("text", text)
        account = int(args.get("account") or 0)
        message = exd_java.message_object(data, account)
        had_media = bool(message._media_data)
        had_type = message.type
        had_page = getattr(message.messageOwner.media, "webpage", None) is not None
        cell = _ChatMessageCell(message)
        message = _bind_message_cell(cell, message, account)
        width = 480
        _run_virtual("message_text", cell, "ChatMessageCell.onMeasure", [width | (1 << 30), 0],
                     original=lambda p: cell.onMeasure(*p.args), always_original=True,
                     account=account, exact=True)
        owner = message.messageOwner
        result = {}
        if cell.getMeasuredHeight() == 0 or cell.__dict__.get("_visibility", 0) == 8:
            result["hidden"] = True
        if had_media and (getattr(owner, "media", None) is None
                          or (had_page and getattr(owner.media, "webpage", None) is None)
                          or (had_type != message.TYPE_TEXT and message.type == message.TYPE_TEXT)):
            result["strip_media"] = True
        if data.get("has_markup") and (getattr(owner, "reply_markup", None) is None
                                       or getattr(message, "replyMarkup", None) is None):
            result["strip_reply_markup"] = True
        if data.get("has_reactions") and getattr(owner, "reactions", None) is None:
            result["strip_reactions"] = True
        return result or None
    if kind in ("chat_title", "chat_subtitle"):
        return _header_text(kind, int(args.get("dialog_id") or 0), text)
    if kind == "dialog_name":
        return _dialog_name(int(args.get("dialog_id") or 0), text)
    if kind == "badge":
        return _badge_hook(int(args.get("dialog_id") or 0))
    if kind == "copy_text":
        import tgnet_bridge
        data = dict(args.get("message") or {})
        message = exd_java.message_object(data, 0)
        chat = _chat_for_event(int(data.get("dialog_id") or 0))
        param, _ = _run_virtual("copy_text", chat, "ChatActivity.getMessageContent", [message, 0, True],
                                original=lambda p: text)
        result = text if param.getResult() is None else str(param.getResult())
        clipboard, _ = _run_virtual("clipboard_write", None, "AndroidUtilities.addToClipboard", [result])
        if clipboard.args and clipboard.args[0] is not None:
            result = str(clipboard.args[0])
        return result if result != text else None
    return None


def _dialog_name(dialog_id, text):
    import exd_player
    import tgnet_bridge
    import android_views
    cell = exd_player.DialogCell(None)
    try:
        return _render_dialog_name(cell, dialog_id, text)
    finally:
        with android_views._lock:
            android_views._views.pop(cell._id, None)
            android_views._owners.pop(cell._id, None)


def _render_dialog_name(cell, dialog_id, text):
    import tgnet_bridge
    cell.currentDialogId = dialog_id
    cell.nameString = text
    pinned = {}
    if dialog_id > 0:
        user = tgnet_bridge.get_user(dialog_id)
        if user is None:
            return None
        cell.user = user
        pinned[("user", dialog_id)] = user
    elif dialog_id < 0:
        chat = tgnet_bridge.get_chat(-dialog_id)
        if chat is None:
            return None
        cell.chat = chat
        pinned[("chat", -dialog_id)] = chat

    with tgnet_bridge.pin_peers(pinned):
        _run_virtual("dialog_update", cell, "DialogCell.update", [0])
        def build(param):
            if cell.nameString == text:
                cell.buildLayout()
        _run_virtual("dialog_name", cell, "DialogCell.buildLayout", [], original=build,
                     always_original=True)
    value = str(cell.nameString or "")
    return value if value and value != text else None


def _client_event(args):
    import exd_java
    import tgnet_bridge
    import _compat
    kind = str(args.get("kind") or "")
    data = args.get("message") or None
    message = exd_java.message_object(data, int(args.get("account") or 0)) if data else None
    dialog_id = int(args.get("dialog_id") or (data or {}).get("dialog_id") or 0)
    player = _media_controller(int(args.get("account") or 0))
    if kind == "play_message":
        if message is not None and message.isMusic() and any(
                r.instance and (r.instance.__dict__.get("_exd_virtual_player_playlist")
                                or r.instance.__dict__.get("_exd_virtual_player_notification"))
                for r in _records.values()):
            tracks = exd_java.ArrayList(reversed([
                m for m in player.getMessagesStorage().getMessages(dialog_id, 500) if m.isMusic()]))
            if not any(m.getId() == message.getId() for m in tracks):
                tracks.add(message)
            initial = [player._trackKey(m) for m in tracks]
            def prepare(param):
                items, selected = param.args[:2]
                if not isinstance(selected, exd_java.MessageObject):
                    return False
                return player._preparePlaylist(items, selected,
                                               [player._trackKey(m) for m in items] != initial)
            param, cancelled = _run_virtual("player_playlist", player, "MediaController.setPlaylist",
                                            [tracks, message, 0, True], original=prepare,
                                            account=message.currentAccount, always_original=True)
            if cancelled or param.getResult() is False:
                return True
            player._custom_order = player._custom_order or initial != [player._trackKey(m) for m in player.playlist]
            player._playlist_owners = {r.id for r in _records.values() if r.instance and (
                r.instance.__dict__.get("_exd_virtual_player_playlist")
                or r.instance.__dict__.get("_exd_virtual_player_notification"))}
            if player._trackKey(param.args[1]) != player._trackKey(message):
                return player.playMessage(param.args[1])
        param, cancelled = _run_virtual("play_message", player, "MediaController.playMessage", [message])
        if not cancelled and param.args and isinstance(param.args[0], exd_java.MessageObject):
            if player._trackKey(param.args[0]) != player._trackKey(message):
                return player.playMessage(param.args[0])
        return cancelled
    if kind == "reply":
        chat = _chat_for_event(dialog_id) if dialog_id else None
        enter = chat.getChatActivityEnterView() if chat is not None else None
        for name, values in (("ChatActivity.showFieldPanelForReply", [message]),
                             ("ChatActivity.showFieldPanel", [True, message, None, None, None])):
            if _run_virtual("reply", chat, name, values, exact=True)[1]:
                return True
        _, cancelled = _run_virtual("reply", enter, "ChatActivityEnterView.setReplyingMessageObject",
                                    [message, None, None], exact=True)
        return cancelled
    if kind == "start_call":
        user = int(args.get("user_id") or dialog_id or 0)
        _, cancelled = _run_virtual("start_call", None, "VoIPHelper.startCall",
                                    [tgnet_bridge.get_user(user) if hasattr(tgnet_bridge, "get_user") else user,
                                     bool(args.get("video")), True, _compat._LaunchActivity.instance, None,
                                     _controller("AccountInstance", int(args.get("account") or 0)), False])
        return cancelled
    if kind == "player_next":
        return _run_virtual("player_next", player, "MediaController.playNextMessage", [])[1]
    if kind == "player_prev":
        return _run_virtual("player_prev", player, "MediaController.playPreviousMessage", [])[1]
    if kind == "player_pause":
        return _run_virtual("player_pause", player, "MediaController.pauseMessage", [message])[1]
    if kind == "share_plugin":
        import exd_android
        return _run_virtual("share_plugin", exd_android.PythonPluginsEngine, "PythonPluginsEngine.sharePlugin",
                            [str(args.get("plugin") or "")])[1]
    if kind == "player_stop":
        return _run_virtual("player_stop", player, "MediaController.cleanupPlayer", [True, True])[1]
    if kind == "transcribe":
        return _run_virtual("transcribe", __import__("exd_player").TranscribeButton(None, message), "TranscribeButton.onTap", [])[1]
    if kind == "message_menu":
        chat = _chat_for_event(dialog_id) if dialog_id else None
        return _run_virtual("message_menu", chat, "ChatActivity.createMenu",
                            [_ChatMessageCell(message), True, False, 0.0, 0.0, False, False])[1]
    if kind == "send_reaction":
        reaction = _VisibleReaction(str(args.get("emoji") or ""), int(args.get("document_id") or 0))
        helper = _controller("SendMessagesHelper", int(args.get("account") or 0))
        return _run_virtual("send_reaction", helper, "SendMessagesHelper.sendReaction",
                            [message, exd_java.ArrayList([] if args.get("remove") else [reaction]), reaction,
                             False, True, tgnet_bridge.ChatActivity(dialog_id) if dialog_id else None, None])[1]
    if kind == "notification":
        controller = _controller("NotificationsController", int(args.get("account") or 0))
        try:
            controller.pushMessages = exd_java.ArrayList([message] if message is not None else [])
        except Exception:
            pass
        return _run_virtual("notification", controller, "NotificationsController.showOrUpdateNotification",
                            [False])[1]
    if kind == "send_media":
        import exd_java_more2
        entries = []
        for index, path in enumerate(args.get("paths") or ()):
            entry = exd_java_more2.MediaController.PhotoEntry(0, index, 0, str(path), 0, False)
            entry.caption = str(args.get("caption") or "") or None
            entries.append(entry)
        chat = _chat_for_event(dialog_id) if dialog_id else None
        return _run_virtual("send_media", chat, "ChatActivity.sendMedia",
                            [entries[0] if entries else None, None, True, 0, False, exd_java.ArrayList(entries)])[1]
    if kind == "select_message":
        chat = _chat_for_event(dialog_id) if dialog_id else None
        return _run_virtual("select_message", chat, "ChatActivity.addToSelectedMessages",
                            [message, False, True])[1]
    if kind == "avatar_click":
        if _run_virtual("avatar_click", _chat_for_event(dialog_id), "ChatActivity.openProfile", [True], exact=True)[1]:
            return True
        param, cancelled = _run_virtual("avatar_click", _chat_for_event(dialog_id).avatarContainer,
                                        "ChatAvatarContainer.onAvatarClick", [], exact=True)
        return bool(cancelled and param.getResult() is not False)
    if kind == "selection_start":
        chat = _chat_for_event(dialog_id) if dialog_id else None
        _run_virtual("selection_start", chat, "ChatActivity.startMultiselect", [0])
        return False
    if kind == "selection_end":
        chat = _chat_for_event(dialog_id) if dialog_id else None
        _run_virtual("selection_end", chat, "ChatActivity.hideActionMode", [])
        return False
    if kind == "compose_changed":
        chat = _chat_for_event(dialog_id) if dialog_id else None
        if chat is not None:
            import exd_player
            exd_player.compose_changed(chat)
        return False
    if kind == "screen_open":
        import exd_java
        screen = str(args.get("screen") or "")
        target = {"plugins": ("screen_plugins", "com.exteragram.messenger.plugins.ui.PluginsActivity",
                              "PluginsActivity.createView"),
                  "settings": ("screen_settings", "org.telegram.ui.SettingsActivity", "SettingsActivity.onResume"),
                  "sessions": ("screen_sessions", "org.telegram.ui.SessionsActivity", "SessionsActivity.createView"),
                  "proxies": ("screen_proxies", "org.telegram.ui.ProxyListActivity",
                              "ProxyListActivity.createView")}.get(screen)
        if target is not None:
            cls = exd_java.lookup(target[1])
            inner = cls._class if isinstance(cls, exd_java.JavaClassInfo) else cls
            try:
                this = inner() if isinstance(inner, type) else inner
            except Exception:
                this = inner
            _run_virtual(target[0], this, target[2], [])
        return False
    if kind == "forward":
        chat = _chat_for_event(dialog_id) if dialog_id else None
        return _run_virtual("forward", chat, "ChatActivity.openForward",
                            [exd_java.ArrayList([message] if message is not None else [])])[1]
    if kind == "pinned_update":
        chat = _chat_for_event(dialog_id) if dialog_id else None
        _run_virtual("pinned_update", chat, "ChatActivity.updatePinnedMessageView", [True])
        return False
    if kind == "theme_changed":
        theme = exd_java.lookup("org.telegram.ui.ActionBar.Theme")
        _run_virtual("theme_changed", theme, "Theme.applyTheme", [None])
        from exd_android import NotificationCenter
        NotificationCenter.getGlobalInstance().postNotificationName(NotificationCenter.didSetNewTheme)
        return False
    if kind == "attach_menu":
        chat = _chat_for_event(dialog_id) if dialog_id else None
        return _run_virtual("attach_menu", chat, "ChatActivity.openAttachMenu", [])[1]
    if kind == "media_view_open":
        import exd_java_more2
        viewer = exd_java_more2.PhotoViewer.getInstance()
        fragment = _chat_for_event(dialog_id) if dialog_id else None
        activity = _compat._LaunchActivity.instance
        _run_virtual(kind, viewer, "PhotoViewer.setParentActivity", [activity, fragment, None],
                     exact=True, always_original=True, original=lambda p: viewer.setParentActivity(*p.args))
        if message is not None:
            _, pressed = _run_virtual(kind, _CellDelegate(),
                                      "ChatMessageCellDelegate.didPressImage",
                                      [_ChatMessageCell(message), 0.0, 0.0, False], exact=True)
            if pressed:
                return True
        param, cancelled = _run_virtual(kind, viewer, "PhotoViewer.openPhoto",
                                       [message, fragment, dialog_id, 0, 0, None], exact=True)
        return cancelled
    if kind == "dialogs_search":
        _search_event(args)
        return False
    if kind == "filter_tab":
        fragment = tgnet_bridge.navigation.root()
        tabs = fragment.getFilterTabsView()
        stable = int(args["id"])
        if tabs.positionForStableId(stable) < 0:
            fragment.updateFilterTabs(False, True)
        tabs.nativeSelection(stable)
        fragment.updateRows()
        fragment.updateCounters()
        fragment.updateDialogsHint()
        return False
    if kind == "dialogs_results":
        adapter = tgnet_bridge.navigation.root().getSearchAdapter()
        if adapter.lastSearchText.strip() == str(args.get("query") or "").strip():
            adapter.totalCount = max(0, int(args.get("count") or 0))
            adapter.searching = False
            _run_virtual("dialogs_results", adapter, "DialogsSearchAdapter.updateSearchCountText", [],
                         exact=True, always_original=True, original=lambda p: adapter.updateSearchCountText())
        return False
    return False


_send_menu_actions = {}


def _send_menu(args):
    import exd_java_more2
    import tgnet_bridge
    options = exd_java_more2.ItemOptions()
    try:
        dialog_id = int(_extera.current_peer() or 0)
    except Exception:
        dialog_id = 0
    preview = tgnet_bridge.ChatActivity(dialog_id) if dialog_id else None
    _run_virtual("send_menu", preview, "MessageSendPreview.setItemOptions", [options])
    _send_menu_actions.clear()
    result = []
    for index, (text, action) in enumerate(options._items):
        if not text:
            continue
        _send_menu_actions[index + 1] = action
        result.append({"id": index + 1, "text": str(text)})
    return result


def _send_menu_click(args):
    import exd_java_more2
    action = _send_menu_actions.get(int(args.get("id") or 0))
    if action is None:
        return False
    try:
        exd_java_more2._run_action(action)
    except Exception:
        log(f"send menu action failed:\n{traceback.format_exc(limit=4)}")
    return True


def _profile_rows(args):
    import exd_profile
    try:
        return exd_profile.rows(int(args.get("dialog_id") or 0), args)
    except Exception:
        log(f"profile rows failed:\n{traceback.format_exc(limit=4)}")
    return []


def _playlist_neighbor(args):
    import tgnet_bridge
    player = _media_controller(tgnet_bridge.current_account())
    if not player._custom_order:
        return None
    dialog = int(args["dialog"])
    key = (dialog, int(args["id"]))
    items = player.shuffledPlaylist if args.get("shuffle") else player.playlist
    ids = [m.getId() for m in items if m.currentAccount == player.currentAccount
           and m.getDialogId() == dialog and m.isMusic() and m.getId() > 0]
    if key[1] not in ids:
        return None
    index = ids.index(key[1]) + int(args["delta"])
    if 0 <= index < len(ids) or args.get("repeat"):
        return int(ids[index % len(ids)])
    return 0


def _player_seek(args):
    import math
    import exd_java
    account = int(args.get("account") or 0)
    data = args.get("message")
    message = exd_java.message_object(data, account) if data else None
    position = float(args.get("progress") or 0)
    param, cancelled = _run_virtual("player_seek", _media_controller(account),
                                    "MediaController.seekToProgress", [message, position], account=account)
    if cancelled:
        return {"cancel": True}
    try:
        adjusted = float(param.args[1])
        if not math.isfinite(adjusted):
            return {}
        return {"progress": max(0.0, min(1.0, adjusted))}
    except (TypeError, IndexError, ValueError):
        return {}


def _playback(args, account):
    from exd_android import NotificationCenter as Center
    import exd_java
    notify = Center.getInstance(account).postNotificationName
    data = args.get("message")
    mid = int((data or {}).get("id") or 0)
    if args.get("stopped"):
        notify(Center.messagePlayingDidReset, mid, True)
        return True
    if args.get("changed"):
        notify(Center.messagePlayingPlayStateChanged, mid)
    if not data:
        return True
    message = exd_java.message_object(data, account)
    position = max(0, int(args.get("position_ms") or 0))
    duration = max(0, int(args.get("duration_ms") or 0))
    message.audioProgress = min(1.0, position / max(1, duration))
    message.audioProgressSec = position // 1000
    message.audioPlayerDuration = duration // 1000
    if args.get("started"):
        notify(Center.messagePlayingDidStart, message)
    _run_virtual("player_progress", _media_controller(account), "MediaController.updatePlayingMessageProgress",
                 [message], account=account)
    notify(Center.messagePlayingProgressDidChanged, mid, message.audioProgress)
    return True


def _filter_tabs_event(data):
    import tgnet_bridge
    fragment = tgnet_bridge.navigation.root()
    if data.get("rebuild"):
        fragment.updateFilterTabs(False, True)
        tabs = fragment.getFilterTabsView()
        result = {}
        for f in fragment.dialogFilters:
            pos = tabs.positionForStableId(f.id)
            if pos >= 0 and str(tabs.tabs[pos].title) != f.name:
                result[str(f.id)] = str(tabs.tabs[pos].title)
        return result
    tabs = fragment.getFilterTabsView()
    return {"count": tabs.nativeCounter(int(data["id"]), int(data["count"]))}


def _viewer_event(data):
    import exd_java_more2
    import exd_java
    import tgnet_bridge
    viewer = exd_java_more2.PhotoViewer.getInstance()
    action = data["action"]
    if action == "index":
        message = data.get("message")
        current = exd_java.message_object(message, tgnet_bridge.current_account()) if message else None
        if viewer._token != data["token"]:
            viewer._clearMedia()
        def switch(param):
            viewer._nativeIndex(data["index"], current, data)
            if int(param.args[0]) != viewer.currentIndex:
                viewer.setImageIndex(param.args[0])
        _run_virtual("media_view_open", viewer, "PhotoViewer.setImageIndex",
                     [int(data["index"]), not viewer._visible, False], exact=True,
                     always_original=True, original=switch)
    elif action == "playback" and viewer._token == data["token"]:
        viewer._playing = bool(data.get("playing"))
        viewer._fullscreen = bool(data.get("fullscreen"))
    elif action == "close":
        if viewer._token == data["token"]:
            try:
                _run_virtual("media_view_open", viewer, "PhotoViewer.closePhoto", [True, False],
                             exact=True, always_original=True, original=lambda p: viewer._clearMedia())
            finally:
                viewer._clearMedia()
    elif action == "menu" and viewer._token == data["token"]:
        return [{"id": item.item_id, "text": str(item.getText())}
                for item in viewer.menuItem._visible() if item.getText()]
    elif action == "click" and data.get("token") == viewer._token:
        item = viewer.menuItem._find(int(data["id"]))
        if item is not None and item.shown:
            owner = item.__dict__.get("_menu_owner")
            if owner in _records and _records[owner].instance and _perm(owner, "hooks.menu"):
                with _plugin_context(owner):
                    viewer.menuItem._clicked(item.item_id)
    return None


def _player_menu(args):
    import exd_player
    action = str(args.get("action") or "")
    try:
        if action == "open":
            exd_player.opened()
            return True
        if action in ("layout", "touch"):
            sheet = exd_player.current()
            if not isinstance(sheet, exd_player.MusicPlayerSheet) or not sheet.isShowing():
                return False
            if action == "touch":
                return sheet.nativeTouch(args)
            sheet.nativeLayout(args)
            return sheet.presentation()
        if action in ("track", "progress"):
            return exd_player.display(args, action == "track")
        if action == "close":
            exd_player.closed()
            return True
        if action == "items":
            return exd_player.menu_items()
        if action == "click":
            return exd_player.menu_click(int(args.get("id") or 0))
    except Exception:
        log(f"player menu failed:\n{traceback.format_exc(limit=4)}")
    return [] if action == "items" else False


_CONTROLLER_GETTERS = {
    "AccountInstance": "get_account_instance",
    "MediaController": "get_media_controller",
    "SendMessagesHelper": "get_send_messages_helper",
    "NotificationsController": "get_notifications_controller",
}


def _controller(name, account=0):
    import client_utils
    import _compat
    getter = getattr(client_utils, _CONTROLLER_GETTERS.get(name, ""), None)
    return getter(account) if callable(getter) else __import__("exd_hook_sites").instance(name)


def _media_controller(account=0):
    return _controller("MediaController", account)


class _VisibleReaction:
    _java_name = "org.telegram.ui.Components.Reactions.ReactionsLayoutInBubble$VisibleReaction"

    def __init__(self, emoji, document_id):
        self.emojicon = emoji or None
        self.documentId = int(document_id or 0)
        self.isStar = False
        self.isEffect = False

    def toTLReaction(self):
        import exd_java
        if self.documentId:
            return exd_java._tl("TL_reactionCustomEmoji", document_id=self.documentId)
        return exd_java._tl("TL_reactionEmoji", emoticon=self.emojicon or "")

    def equals(self, other):
        return isinstance(other, _VisibleReaction) and other.emojicon == self.emojicon             and other.documentId == self.documentId

    def __eq__(self, other):
        return self.equals(other)

    def __hash__(self):
        return hash((self.emojicon, self.documentId))

    def __repr__(self):
        return "VisibleReaction(%s)" % (self.emojicon or self.documentId)


def _file_open_hook(args):
    import file_utils
    import tgnet_bridge
    import _compat
    import exd_java
    data = args.get("message") or None
    message = exd_java.message_object(data, 0) if data else None
    dialog_id = int((data or {}).get("dialog_id") or 0)
    fragment = tgnet_bridge.ChatActivity(dialog_id) if dialog_id else None
    _, cancelled = _run_virtual("file_open", __import__("exd_java").lookup("org.telegram.messenger.AndroidUtilities"),
                                "AndroidUtilities.openForView",
                                [message, _compat._LaunchActivity.instance, None, False])
    if cancelled:
        return True
    try:
        return bool(file_utils.FilesController.dispatch(
            str(args.get("path") or ""), str(args.get("place") or "ChatActivity"),
            message, fragment, _compat._LaunchActivity.instance))
    except Exception:
        log(f"file handler failed:\n{traceback.format_exc(limit=4)}")
        return False


def _open_url_hook(args):
    import _compat
    import exd_java
    url = str(args.get("url") or "")
    if any(r.instance and r.instance.__dict__.get("_exd_virtual_link_click") for r in _records.values()):
        import exd_java_more
        import tgnet_bridge
        try:
            dialog_id = int(_extera.current_peer() or 0)
        except Exception:
            dialog_id = 0
        span = exd_java_more.URLSpan(url)
        chat = _chat_for_event(dialog_id) if dialog_id else None
        _, cancelled = _run_virtual("link_click", chat, "ChatActivity.didPressMessageUrl", [span, False, None, None])
        if cancelled:
            return True
    cls = _compat._Browser
    if not exd_java.has_shim_hooks(cls, "openUrl"):
        return False
    _compat._BROWSER_EXTERNAL[0] = False
    try:
        cls.openUrl(_compat._LaunchActivity.instance, _compat._UrlText(url))
    finally:
        handled = not _compat._BROWSER_EXTERNAL[0]
        _compat._BROWSER_EXTERNAL[0] = True
    return handled


def _dialogs_visible(fragment, created, returning):
    import exd_java
    import exd_java_more2
    import tgnet_bridge
    account = fragment.currentAccount
    def emit(receiver, method, values=(), original=None):
        return _run_virtual("dialogs_open", receiver, method, values, original=original,
                            exact=True, account=account, always_original=True)[0].getResult()

    tabs = fragment.__dict__.get("_main_tabs")
    if tabs is None:
        tabs = exd_java_more2.MainTabsActivity()
        tabs.currentAccount = account
        tabs.dialogsActivity = fragment
        fragment._main_tabs = tabs
        emit(tabs, "MainTabsActivity.onFragmentCreate", original=lambda p: tabs.onFragmentCreate())
        tabs.fragmentView = emit(tabs, "MainTabsActivity.createView", [fragment.getContext()],
                                 lambda p: tabs.createView(*p.args))
        emit(tabs, "MainTabsActivity.prepareDialogsActivity", original=lambda p: tabs.getDialogsActivity())
    emit(tabs, "MainTabsActivity.onResume", original=lambda p: tabs.onResume())
    if created:
        emit(fragment, "DialogsActivity.onAttachedToWindow")
    if created or returning:
        emit(tabs, "MainTabsActivity.selectTab", [0])
    controller = tgnet_bridge.MessagesController.getInstance(account)
    with tgnet_bridge.dialog_scope(controller):
        if exd_java.has_shim_hooks(type(controller), "sortDialogs"):
            from exd_java_more4 import AndroidLongSparseArray
            controller.sortDialogs(AndroidLongSparseArray())
        for method, args in (("updateFilterTabs", [False, created]), ("updateRows", []),
                             ("updateCounters", [False]), ("updateDialogsHint", [])):
            emit(fragment, "DialogsActivity." + method, args,
                 lambda p, fn=getattr(fragment, method): fn(*p.args))
        import exd_hook_sites
        exd_hook_sites.local("dialogs_items", account=account)
    emit(fragment, "DialogsActivity.updateProxyButton", [False, created])
    emit(fragment, "DialogsActivity.updateFloatingButtonOffset")
    emit(fragment, "DialogsActivity.onTransitionAnimationEnd", [True, returning],
         lambda p: fragment.onTransitionAnimationEnd(*p.args))
    emit(fragment, "DialogsActivity.onBecomeFullyVisible",
         original=lambda p: fragment.onBecomeFullyVisible())
    emit(tabs, "MainTabsActivity.onTransitionAnimationEnd", [True, returning])
    emit(tabs, "MainTabsActivity.onBecomeFullyVisible",
         original=lambda p: tabs.onBecomeFullyVisible())


def _fragment_event(kind, fragment, phase, *args):
    if phase == "onPause":
        if fragment.isPaused():
            return
        if fragment.fullyVisible:
            _fragment_event(kind, fragment, "onBecomeFullyHidden")
    if kind == "dialogs_close":
        tabs = fragment.__dict__.get("_main_tabs")
        if tabs is not None:
            _fragment_event(kind, tabs, phase)
            if phase == "onFragmentDestroy":
                fragment.__dict__.pop("_main_tabs", None)
    name = type(fragment).__name__ + "." + phase
    original = getattr(fragment, phase)
    param, _ = _run_virtual(kind, fragment, name, args,
                            original=lambda p: original(*p.args), phase=phase)
    if phase in ("onFragmentDestroy", "onFragmentCreate"):
        import exd_hook_sites
        exd_hook_sites.local("base_" + phase, fragment=fragment, account=getattr(fragment, "currentAccount", 0) or 0)
    return param.getResult()


def _fragment_visible(kind, fragment, backward):
    if fragment.isPaused() or fragment.fullyVisible:
        return
    _fragment_event(kind, fragment, "onTransitionAnimationEnd", True, backward)
    _fragment_event(kind, fragment, "onBecomeFullyVisible")


def _screen_event(args):
    import tgnet_bridge
    import exd_profile
    screen = str(args.get("screen") or "")
    dialog_id = int(args.get("dialog_id") or 0)
    nav = tgnet_bridge.navigation
    view_id = int(args.get("view_id") or 0)
    if screen in ("chat_visible", "chat_visible_back"):
        if nav.profile is None and nav.chat is not None and nav.chat.getDialogId() == dialog_id:
            _fragment_visible("chat_open", nav.chat, screen == "chat_visible_back")
        return True
    if screen == "profile_closed":
        if (nav.profile is None or nav.profile.getDialogId() != dialog_id
                or nav.profile.__dict__.get("_exd_view_id", 0) != view_id):
            return True
        screen = "chat"
        dialog_id = nav.chat.getDialogId() if nav.chat else 0
    if screen not in ("chat", "profile") or (screen == "profile" and not dialog_id):
        return False
    if screen == "profile" and nav.profile is not None and nav.profile.getDialogId() == dialog_id:
        nav.profile._exd_view_id = view_id
        return True
    returning = nav.profile is not None
    if returning:
        _fragment_event("profile_close", nav.profile, "onPause")
        _fragment_event("profile_close", nav.profile, "onFragmentDestroy")
        nav.profile = None
    if screen == "profile":
        if not returning:
            _fragment_event("chat_close" if nav.chat else "dialogs_close", nav.getLastFragment(), "onPause")
        nav.profile = exd_profile.activity(dialog_id)
        nav.profile._exd_view_id = view_id
        current, kind = nav.profile, "profile_open"
    else:
        previous = nav.chat.getDialogId() if nav.chat else 0
        if not returning and previous == dialog_id and not nav.getLastFragment().isPaused():
            return True
        if previous != dialog_id:
            if not returning:
                _fragment_event("chat_close" if nav.chat else "dialogs_close", nav.getLastFragment(), "onPause")
            if nav.chat is not None:
                _fragment_event("chat_close", nav.chat, "onFragmentDestroy")
            nav.chat = tgnet_bridge.ChatActivity(dialog_id) if dialog_id else None
        current = nav.getLastFragment()
        kind = "chat_open" if nav.chat else "dialogs_open"
    created = current.getFragmentView() is None
    if created:
        if _fragment_event(kind, current, "onFragmentCreate") is False:
            return False
        current.fragmentView = _fragment_event(kind, current, "createView", current.getContext())
    _fragment_event(kind, current, "onResume")
    if kind == "dialogs_open":
        _dialogs_visible(current, created, returning or not created)
    elif kind == "profile_open" or (returning and not created):
        _fragment_visible(kind, current, returning and not created)
    return True


def _virtual_incoming(account, update):
    import exd_java
    import _compat
    import exd_hook_sites
    exd_hook_sites.local("messages_stored", account=account, messages=exd_java.ArrayList(
        [exd_java.message_object(update, account).messageOwner]))
    if not any(r.instance and r.instance.__dict__.get("_exd_virtual_incoming") for r in _records.values()):
        return
    message = exd_java.message_object(update, account)
    values = exd_java.ArrayList([message])
    import tgnet_bridge
    _run_virtual("incoming", tgnet_bridge.MessagesController.getInstance(account),
                 "MessagesController.processNewMessages",
                 [values, int(update.get("dialog_id") or 0), False, False], account=account)


def _language_event(code):
    import exd_java
    if not code:
        return False
    exd_java.set_language(code)
    cls = exd_java.LocaleController
    controller = cls.getInstance()
    for method, values in (("applyLanguage", (exd_java._LocaleInfo(exd_java.language()), True, False, 0)),
                           ("recreateFormatters", ())):
        if not exd_java.has_shim_hooks(cls, method):
            continue
        try:
            getattr(controller, method)(*values)
        except Exception:
            log(f"LocaleController.{method} hook failed: {traceback.format_exc(limit=4)}")
    return True


def _event(args):
    import client_utils
    kind = args.get("type")
    account = args.get("account", 0)
    base = _base()
    if kind == "playback":
        return _playback(args, account)
    if kind == "update":
        name = args.get("name", "")
        update = args.get("update") or {}
        if name == "updateDeleteMessages" and isinstance(update, dict):
            import tgnet_bridge
            import exd_java
            from exd_android import NotificationCenter
            deleted = exd_java.ArrayList([int(update.get("id") or 0)])
            dialog = int(update.get("dialog_id") or 0)
            NotificationCenter.getInstance(account).postNotificationName(
                NotificationCenter.messagesDeleted, deleted, max(0, -dialog), False)
            _run_virtual("messages_deleted", tgnet_bridge.MessagesController.getInstance(account),
                         "MessagesController.deleteMessages",
                         [exd_java.ArrayList([int(update.get("id") or 0)]), int(update.get("dialog_id") or 0)],
                         account=account)
            return True
        if name == "updateNewMessage" and isinstance(update, dict):
            _virtual_incoming(account, update)
            try:
                import exd_android
                import exd_java
                exd_android.post_new_message(account, update, exd_java.message_object(update, account))
            except Exception:
                log(f"didReceiveNewMessages failed: {traceback.format_exc(limit=3)}")
        for record in _records.values():
            if not record.instance:
                continue
            method = type(record.instance).on_update_hook
            if method is base.BasePlugin.on_update_hook:
                continue
            try:
                with client_utils.hook_scope(account):
                    with _plugin_context(record.id):
                        record.instance.on_update_hook(name, account, update)
            except Exception:
                log(f"[{record.id}] update hook failed:\n{traceback.format_exc(limit=4)}")
        return True
    if kind == "updates":
        name = args.get("name", "")
        updates = args.get("updates") or {}
        for record in _records.values():
            if not record.instance:
                continue
            method = type(record.instance).on_updates_hook
            if method is base.BasePlugin.on_updates_hook:
                continue
            try:
                with client_utils.hook_scope(account):
                    with _plugin_context(record.id):
                        record.instance.on_updates_hook(name, account, updates)
            except Exception:
                log(f"[{record.id}] updates hook failed:\n{traceback.format_exc(limit=4)}")
        return True
    if kind == "screen":
        return _screen_event(args)
    if kind == "language":
        return _language_event(str(args.get("lang") or ""))
    if kind == "app":
        name = str(args.get("name", ""))
        if name in ("app_resume", "app_pause"):
            import _compat
            _compat._ApplicationLoader.mainInterfacePaused = name == "app_pause"
            import exd_more6
            exd_more6.lifecycle(name == "app_resume")
            import _compat
            _virtual_screen(name, _compat._LaunchActivity.instance,
                            "LaunchActivity.onResume" if name == "app_resume" else "LaunchActivity.onPause")
        event = base.AppEvent.from_java(name)
        if event is None:
            return False
        for record in _records.values():
            if not record.instance:
                continue
            try:
                with _plugin_context(record.id):
                    record.instance.on_app_event(event)
            except Exception:
                log(f"[{record.id}] app event failed:\n{traceback.format_exc(limit=4)}")
        return True
    if kind == "notification":
        notification_id = int(args.get("id", 0))
        payload = args.get("args") or {}
        from exd_android import NotificationCenter
        values = payload if isinstance(payload, (list, tuple)) else [payload]
        NotificationCenter.getInstance(account).postNotificationName(notification_id, *values)
        return True
    if kind == "intent":
        from intents import IntentsManager
        context = dict(args.get("context") or {})
        import _compat
        previous = getattr(_plugin_local, "intent", None)
        intent = _compat._Intent(_compat._Intent.ACTION_VIEW, _compat._Uri.parse(context.get("url") or ""))
        _plugin_local.intent = intent
        try:
            if args.get("before"):
                _, cancelled = _run_virtual("intent", _compat._LaunchActivity.instance, "LaunchActivity.handleIntent",
                                            [intent, False, False, False])
                if cancelled:
                    return True
            return IntentsManager.dispatch(bool(args.get("before")), context)
        finally:
            _plugin_local.intent = previous
    if kind == "webview":
        import exd_webview
        return exd_webview.dispatch(args)
    if kind == "peers_picked":
        import exd_pickers
        return exd_pickers.dispatch(args)
    if kind == "webview_nav":
        import exd_webview
        return exd_webview.navigate(args)
    if kind == "function_event":
        import exd_ui
        return exd_ui.dispatch_function(args)
    if kind in ("widget_event", "widget_paint", "widget_part"):
        import exd_ui
        return exd_ui.dispatch(args)
    if kind == "sheet_closed":
        import android_views
        return android_views.handle_sheet_closed(args.get("id"))
    return False


def _request_hook_dispatch(args):
    import client_utils
    base = _base()
    stage = args.get("stage")
    name = args.get("name", "")
    account = args.get("account", 0)
    payload = args.get("payload") or {}
    ordered = _matching_request_plugins(name)
    if stage == "pre":
        for plugin_id in ordered:
            record = _records.get(plugin_id)
            if not record or not record.instance:
                continue
            method = type(record.instance).pre_request_hook
            if method is base.BasePlugin.pre_request_hook:
                continue
            try:
                with client_utils.hook_scope(account):
                    with _plugin_context(plugin_id):
                        result = record.instance.pre_request_hook(name, account, payload)
            except Exception:
                log(f"[{plugin_id}] pre_request_hook failed:\n{traceback.format_exc(limit=4)}")
                continue
            if result is None:
                continue
            strategy = getattr(result, "strategy", base.HookStrategy.DEFAULT)
            if strategy == base.HookStrategy.CANCEL:
                return {"strategy": "cancel"}
            if strategy in (base.HookStrategy.MODIFY, base.HookStrategy.MODIFY_FINAL) \
                    and getattr(result, "request", None) is not None:
                return {"strategy": "modify", "request": result.request}
        return {"strategy": "continue"}
    if stage == "post":
        for plugin_id in ordered:
            record = _records.get(plugin_id)
            if not record or not record.instance:
                continue
            method = type(record.instance).post_request_hook
            if method is base.BasePlugin.post_request_hook:
                continue
            try:
                with client_utils.hook_scope(account):
                    with _plugin_context(plugin_id):
                        record.instance.post_request_hook(
                            name, account, args.get("response"), args.get("error"))
            except Exception:
                log(f"[{plugin_id}] post_request_hook failed:\n{traceback.format_exc(limit=4)}")
        return {"strategy": "continue"}
    return {"strategy": "continue"}


def _request_callback(args):
    import client_utils
    return client_utils.extera_host_dispatch_callback(
        args.get("id"), args.get("response"), args.get("error"),
        raw=args.get("raw"), code=args.get("code", 0))


def _view_click(args):
    import android_views
    return android_views.dispatch_click(args.get("id"))


def _view_event(args):
    import android_views
    return android_views.dispatch_event(args)


def _text_changed(args):
    import android_views
    return android_views.dispatch_text_changed(args.get("id"), args.get("text"))


def _view_checked(args):
    import android_views
    return android_views.dispatch_checked(args.get("id"), bool(args.get("checked")))


def _view_progress(args):
    import android_views
    return android_views.dispatch_progress(args.get("id"), int(args.get("progress") or 0),
                                           str(args.get("phase") or "change"))


def _install(args):
    import shutil
    import capability_scan
    path = args["path"]
    meta = read_metadata(path)
    os.makedirs(PLUGINS_DIR, exist_ok=True)
    import exd_elyx
    extension = exd_elyx.canonical_extension(path) if exd_elyx.is_elyx(path) else ".plugin"
    target = os.path.join(PLUGINS_DIR, meta["id"] + extension)
    for other in (".plugin", ".elyx", ".eaf"):
        stale = os.path.join(PLUGINS_DIR, meta["id"] + other)
        if other != extension and os.path.exists(stale):
            try:
                os.remove(stale)
            except OSError:
                pass
    old = _records.get(meta["id"])
    if old:
        _deactivate(old)
    if os.path.abspath(path) != os.path.abspath(target):
        shutil.copyfile(path, target)
    record = Record(target, meta)
    try:
        record.capabilities = capability_scan.scan(target)
    except Exception:
        record.capabilities = {}
    _records[record.id] = record
    if isinstance(args.get("shown"), list):
        consent(record.id, [str(k) for k in args.get("granted") or []], [str(k) for k in args["shown"]])
    _set_enabled_state(record.id, True)
    if not _safe_mode:
        _activate(record)
    return record.info()


def _delete(args):
    if args["id"] in _records:
        __import__("exd_hook_sites").local("plugin_delete", plugin=args["id"])
    record = _records.pop(args["id"], None)
    if not record:
        return False
    _deactivate(record)
    query = globals().get("_exd_query")
    if query is not None:
        try:
            query("forget", record.id, None, None, None)
        except Exception:
            pass
    try:
        os.remove(record.path)
    except Exception:
        pass
    return True


def _set_enabled(args):
    record = _records.get(args["id"])
    if record is not None:
        try:
            import exd_android
            import exd_java
            controller = exd_android.PluginsController
            if exd_java.has_shim_hooks(controller, "setPluginEnabled"):
                _HOST_CALL["setPluginEnabled"] = True
                try:
                    controller.getInstance().setPluginEnabled(record.id, bool(args["enabled"]))
                finally:
                    _HOST_CALL.pop("setPluginEnabled", None)
                return record.info()
        except Exception:
            log(f"setPluginEnabled hook failed:\n{traceback.format_exc(limit=4)}")
    return _set_enabled_core(args)


def _set_enabled_core(args):
    record = _records.get(args["id"])
    if not record:
        return None
    if _safe_mode and args["enabled"]:
        info = record.info()
        info["blocked"] = True
        return info
    _set_enabled_state(record.id, args["enabled"])
    if args["enabled"] and not _safe_mode:
        _activate(record)
    else:
        _deactivate(record)
    return record.info()


def _setting_changed(args):
    import ui.settings as settings
    plugin_id = args["id"]
    item = settings.find_item(plugin_id, args["index"])
    if item is None:
        return False
    key = getattr(item, "key", None)
    value = args.get("value")
    if key:
        set_setting(plugin_id, key, value)
        __import__("exd_hook_sites").local("plugin_setting", plugin=plugin_id, key=key, value=value)
    if type(item).__name__ == "Custom":
        uitem = getattr(item, "item", None)
        if uitem is not None:
            uitem.checked = bool(value)
        return _setting_click({"id": plugin_id, "index": args["index"]})
    callback = getattr(item, "on_change", None)
    if callback:
        try:
            with _plugin_context(plugin_id):
                callback(value)
        except Exception:
            log(f"[{plugin_id}] on_change failed:\n{traceback.format_exc(limit=4)}")
    return True


def _setting_click(args):
    import ui.settings as settings
    plugin_id = args["id"]
    item = settings.find_item(plugin_id, args["index"])
    if item is None:
        return False
    if args.get("long"):
        callback = getattr(item, "on_long_click", None)
    else:
        callback = getattr(item, "on_click", None) or getattr(item, "on_long_click", None)
    if not callback:
        return False
    try:
        with _plugin_context(plugin_id):
            try:
                callback(_setting_view(item))
            except TypeError:
                callback()
    except Exception:
        log(f"[{plugin_id}] on_click failed:\n{traceback.format_exc(limit=4)}")
    return True


def _alert_click(args):
    import ui.alert as alert
    alert.dispatch(args["id"], args["which"])
    return True


def _trust(args):
    path = args.get("path")
    digest = args.get("hash") or (file_sha256(path) if path else None)
    if digest:
        _add_trusted(digest)
    return True


def _untrust(args):
    path = args.get("path")
    digest = args.get("hash") or (file_sha256(path) if path else None)
    hashes = _trusted_hashes()
    if not digest or digest not in hashes:
        return False
    hashes.discard(digest)
    try:
        with open(_trusted_path(), "w", encoding="utf-8") as f:
            json.dump(sorted(hashes), f)
    except Exception as e:
        log(f"trusted save failed: {e}")
    return True


def _is_trusted(args):
    return is_trusted_file(args["path"])


def _set_unknown_sources(args):
    global _unknown_allowed
    _unknown_allowed = bool(args.get("enabled"))
    for record in list(_records.values()):
        if not is_enabled(record.id) or _safe_mode:
            continue
        if record.instance is None and not record.library:
            _activate(record)
        elif _blocked_reason(record):
            _deactivate(record)
            record.error = _blocked_reason(record)
    return [r.info() for r in _records.values()]


def _capability_lines(args):
    import capability_scan
    return capability_scan.locations(args["path"])


def _source(args):
    path = args.get("path")
    if not path and args.get("id") in _records:
        path = _records[args["id"]].path
    try:
        import exd_dex
        return exd_dex.code_text(path)
    except Exception:
        with open(path, "rb") as f:
            data = f.read(4 * 1024 * 1024)
        return data.decode("utf-8", "replace")


def _guard_preview(args):
    import plugin_guard
    path = args.get("path")
    if not path and args.get("id") in _records:
        path = _records[args["id"]].path
    try:
        return plugin_guard.preview(path)
    except Exception:
        return _source({"path": path})


_metadata_ready = {}


def _guard_scan(args):
    import plugin_guard
    path = args.get("path")
    if not path and args.get("id") in _records:
        path = _records[args["id"]].path
    result = plugin_guard.scan(path)
    _metadata({"path": path})
    return result


_JAVA_ROOTS = ("java", "javax", "android", "androidx", "org", "com", "kotlin", "dalvik", "de", "me")


def api_gaps(path):
    import ast
    import exd_java
    import metadata_parser
    try:
        tree = ast.parse(metadata_parser.read_source(path))
    except Exception:
        return []
    names = set()
    for node in ast.walk(tree):
        if isinstance(node, ast.ImportFrom) and node.module and node.module.split(".")[0] in _JAVA_ROOTS:
            for alias in node.names:
                names.add(node.module + "." + alias.name)
        elif isinstance(node, ast.Call) and getattr(node.func, "id", getattr(node.func, "attr", "")) in (
                "find_class", "jclass", "autoclass"):
            if node.args and isinstance(node.args[0], ast.Constant) and isinstance(node.args[0].value, str):
                names.add(node.args[0].value)
    gaps = []
    for name in sorted(names):
        try:
            found = exd_java.lookup(name)
        except Exception:
            found = None
        cls = found._class if isinstance(found, exd_java.JavaClassInfo) else found
        if found is None or (isinstance(cls, type) and cls.__dict__.get("_exd_stub") is True):
            gaps.append(name.rsplit(".", 1)[-1].replace("$", "."))
    return gaps


def _metadata(args):
    import copy
    import metadata_parser
    path = args["path"]
    key = metadata_parser._file_key(path)
    ready = _metadata_ready.get(path)
    if key is not None and ready is not None and ready[0] == key:
        return copy.deepcopy(ready[1])
    result = _metadata_full(args)
    if key is not None:
        if len(_metadata_ready) >= 32:
            _metadata_ready.clear()
        _metadata_ready[path] = (key, copy.deepcopy(result))
    return result


def _metadata_full(args):
    meta = read_metadata(args["path"])
    result = dict(meta)
    try:
        import capability_scan
        result["capabilities"] = capability_scan.scan(args["path"])
    except Exception:
        result["capabilities"] = {}
    try:
        gaps = api_gaps(args["path"])
        if gaps:
            result["capabilities"]["unsupported"] = gaps
    except Exception:
        pass
    try:
        import compat_scan
        compat = compat_scan.scan(args["path"])
        result["compat"] = compat
        if compat.get("missing"):
            result["capabilities"]["unsupported"] = compat["missing"]
    except Exception as e:
        log("compat scan failed: %r" % (e,))
    return result


def _init(args):
    global PLUGINS_DIR, SETTINGS_DIR, _safe_mode
    PLUGINS_DIR = args["plugins"]
    SETTINGS_DIR = args["settings"]
    _safe_mode = bool(args.get("safe_mode"))
    global _unknown_allowed
    _unknown_allowed = bool(args.get("unknown_sources"))
    global _client_version, _client_lang
    _client_version = str(args.get("client_version") or "")
    _client_lang = str(args.get("lang") or "")
    _compat.install()
    import plugin_settings
    plugin_settings.configure(SETTINGS_DIR)
    plugin_settings.set_notifier(lambda plugin_id: _extera.settings_changed(plugin_id))
    os.makedirs(PLUGINS_DIR, exist_ok=True)
    os.makedirs(SETTINGS_DIR, exist_ok=True)
    import requirements_installer
    requirements_installer.configure(
        os.path.join(os.path.dirname(PLUGINS_DIR), "plugin_deps"))
    import exd_java
    exd_java.set_language(args.get("lang"))
    import exd_runtime
    exd_runtime.install_os_mapping()
    import exd_elyx
    exd_elyx.install_api(sys.modules[__name__])
    if not args.get("sandbox_off"):
        import exd_sandbox
        exd_sandbox.install(
            sys.modules[__name__],
            PLUGINS_DIR,
            SETTINGS_DIR,
            os.path.dirname(PLUGINS_DIR),
            os.path.join(os.path.dirname(PLUGINS_DIR), "plugin_deps"),
            interactive=bool(args.get("sandbox_prompts", True)),
            level=int(args.get("sandbox_level", 0) or 0))
        sys.modules.pop("exd_sandbox", None)
    load_all()
    return [r.info() for r in _records.values()]


def _set_safe_mode(args):
    global _safe_mode
    enabled = bool(args.get("enabled"))
    if enabled == _safe_mode:
        return [r.info() for r in _records.values()]
    _safe_mode = enabled
    for record in list(_records.values()):
        if enabled:
            _deactivate(record)
        elif is_enabled(record.id):
            _activate(record)
    return [r.info() for r in _records.values()]


def _reload(args):
    record = _records.get(args["id"])
    if not record:
        return False
    _deactivate(record)
    if is_enabled(record.id) and not _safe_mode:
        _activate(record)
    return record.info()


def _shutdown(args):
    # Finish existing views while their hook owners are still active.
    bridge = sys.modules.get("tgnet_bridge")
    nav = getattr(bridge, "navigation", None)
    if nav is not None:
        for slot, kind in (("profile", "profile_close"), ("chat", "chat_close"),
                           ("dialogs", "dialogs_close")):
            fragment = getattr(nav, slot, None)
            if fragment is None:
                continue
            try:
                if not fragment.isPaused():
                    _fragment_event(kind, fragment, "onPause")
                if fragment.getFragmentView() is not None:
                    _fragment_event(kind, fragment, "onFragmentDestroy")
            except Exception:
                log(f"Closing {slot} failed:\n{traceback.format_exc(limit=4)}")
            finally:
                setattr(nav, slot, None)
    for record in list(_records.values()):
        _deactivate(record)
    return True


_METHODS = {
    "init": _init,
    "shutdown": _shutdown,
    "reload": _reload,
    "safe_mode": _set_safe_mode,
    "trust": _trust,
    "is_trusted": _is_trusted,
    "untrust": _untrust,
    "unknown_sources": _set_unknown_sources,
    "source": _source,
    "guard_preview": _guard_preview,
    "capability_lines": _capability_lines,
    "list": lambda args: [r.info() for r in _records.values()],
    "send_hook": _send_hook,
    "settings": lambda args: _settings_items(args["id"]),
    "setting_changed": _setting_changed,
    "setting_click": _setting_click,
    "alert_click": _alert_click,
    "open_url_hook": _open_url_hook,
    "send_menu": _send_menu,
    "send_menu_click": _send_menu_click,
    "file_open_hook": _file_open_hook,
    "client_event": _client_event,
    "pill_click": lambda args: __import__("exd_hook_sites").pill_click(args),
    "field_menu_click": lambda args: __import__("exd_hook_sites").field_click(args),
    "hook_site": lambda args: __import__("exd_hook_sites").run(args),
    "player_menu": _player_menu,
    "filter_tabs_event": _filter_tabs_event,
    "viewer_event": _viewer_event,
    "player_seek": _player_seek,
    "playlist_neighbor": _playlist_neighbor,
    "profile_rows": _profile_rows,
    "ui_hook": _ui_hook,
    "mention_event": _mention_event,
    "menu_list": _menu_list,
    "menu_click": _menu_click,
    "plugin_load": _plugin_load,
    "install": _install,
    "delete": _delete,
    "set_enabled": _set_enabled,
    "metadata": _metadata,
    "guard_scan": _guard_scan,
    "event": _event,
    "request_hook": _request_hook_dispatch,
    "request_callback": _request_callback,
    "view_click": _view_click,
    "view_event": _view_event,
    "toast": lambda args: __import__("exd_more7").toast_event(args),
    "peer_photo": lambda args: __import__("exd_more7").photo_ready(args),
    "text_changed": _text_changed,
    "view_checked": _view_checked,
    "view_progress": _view_progress,
}


def _file_picked(args):
    import exd_picker
    return exd_picker.picked(args.get("token"), args.get("paths") or [])


def _port_folder():
    return os.path.join(os.path.dirname(PLUGINS_DIR), "ai_ports")


def _port_prepare(args):
    import exd_porter
    path = str(args.get("path") or "")
    if not path and args.get("id") in _records:
        path = _records[args["id"]].path
    meta = read_metadata(path)
    try:
        import capability_scan
        capabilities = capability_scan.scan(path)
    except Exception:
        capabilities = {}
    result = exd_porter.prepare(path, meta, capabilities, _port_folder(), str(args.get("language") or ""), bool(args.get("again")))
    result["name"] = str(meta.get("name") or meta.get("id") or "")
    return result


def _port_check(args):
    import exd_porter
    return exd_porter.handle(args.get("answer"), args.get("prepared") or {}, bool(args.get("free")))


def _port_stage(args):
    import android_views
    import exd_port_run
    import exd_porter
    colors = {name: android_views.theme_color(name) for name in (
        "windowBg", "windowFg", "windowSubTextFg", "windowActiveTextFg", "windowBgActive", "windowBgOver")}
    return exd_porter.stage(args.get("prepared") or {}, _port_folder(), {
        "runtime": [os.path.dirname(os.path.abspath(exd_port_run.__file__))] + [p for p in sys.path if p],
        "metrics": json.loads(_extera.ui_metrics() or "{}"), "colors": colors, "timeout": 40,
        "lang": _client_lang, "version": _client_version})


def _port_collect(args):
    import exd_porter
    first = bool(args.get("first"))
    result = exd_porter.collect(str(args.get("folder") or ""), first)
    result["prompt"] = exd_porter.next_prompt(result["message"], result["errors"], first)
    return result


def _port_save(args):
    import exd_porter
    return exd_porter.save(args.get("prepared") or {}, _port_folder())


_METHODS.update({
    "file_picked": _file_picked,
    "port_prepare": _port_prepare,
    "port_check": _port_check,
    "port_stage": _port_stage,
    "port_collect": _port_collect,
    "port_save": _port_save,
})


_SCANS = ("metadata", "guard_scan")
_scan_lock = threading.RLock()


def _run_scan(method, args):
    with _scan_lock:
        interval = sys.getswitchinterval()
        sys.setswitchinterval(0.0005)
        try:
            return _METHODS[method](args)
        finally:
            sys.setswitchinterval(interval)


def dispatch(method, payload):
    try:
        args = json.loads(payload) if payload else {}
        if method in _SCANS:
            result = _run_scan(method, args)
        else:
            with _lock:
                result = _METHODS[method](args)
        return json.dumps({"ok": True, "result": result}, ensure_ascii=False)
    except Exception:
        error = traceback.format_exc(limit=6)
        log(f"dispatch {method} failed:\n{error}")
        return json.dumps({"ok": False, "error": error}, ensure_ascii=False)
