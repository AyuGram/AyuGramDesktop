import sys


def install(host, plugins_dir, settings_dir, files_dir, deps_dir, interactive=True, level=0):
    if getattr(host, "_exd_sandbox_installed", False):
        return None
    host._exd_sandbox_installed = True

    import _imp
    from binascii import a2b_base64 as _a2b
    import _io
    import _socket
    import _thread
    import json
    import locale
    import os
    import pathlib
    import threading
    import time
    import importlib.machinery as machinery

    # Captured
    native = sys.modules.get("_extera")
    win = sys.platform == "win32"
    darwin = sys.platform == "darwin"
    osmod = sys.modules["nt" if win else "posix"]
    _str = str
    _bytes = bytes
    _int = int
    _bool = bool
    _tuple = tuple
    _list = list
    _dict = dict
    _set = set
    _type = type
    _len = len
    _range = range
    _none = type(None)
    _Err = Exception
    _AttrErr = AttributeError
    _PermErr = PermissionError
    _ImpErr = ImportError
    def dict_getter(cls):
        for klass in cls.__mro__:
            if "__dict__" in vars(klass):
                return vars(klass)["__dict__"].__get__
        raise TypeError("no instance dictionary")

    _getframe = sys._getframe
    _get_ident = _thread.get_ident
    _lsort = list.sort
    _O_WRITE = os.O_WRONLY | os.O_RDWR | os.O_APPEND | os.O_CREAT | os.O_TRUNC
    import http.client as _http
    _HTTPConnection = _http.HTTPConnection
    _conn_dict = dict_getter(_http.HTTPConnection)
    _controls = {chr(i): "\\u%04x" % i for i in range(32)}
    _n_log = getattr(native, "log", None) if native is not None else None
    _n_toast = getattr(native, "sbx_toast", None) if native is not None else None
    _n_prompt = getattr(native, "sbx_prompt", None) if native is not None else None
    _n_secrets = getattr(native, "sbx_secrets", None) if native is not None else None
    try:
        import subprocess
        import platform
        import uuid
    except Exception:
        pass
    _monotonic = time.monotonic
    _now = time.time
    _open = _io.open
    _lower = str.lower
    _sw = str.startswith
    _ew = str.endswith
    _split = str.split
    _join = str.join
    _replace = str.replace
    _rstrip = str.rstrip
    _strip = str.strip
    _rfind = str.rfind
    _find = str.find
    _bdecode = bytes.decode
    _bjoin = bytes.join
    _dget = dict.get
    _dpop = dict.pop
    _loads, _dumps = json.loads, json.dumps
    _dset = dict.__setitem__
    _ditems = dict.items
    _sadd = set.add
    _sdiscard = set.discard
    _append = list.append
    _lpop = list.pop
    _mro = type.__dict__["__mro__"].__get__
    _cdict = type.__dict__["__dict__"].__get__
    _stat = osmod.stat
    _getcwd = osmod.getcwd
    _readlink = getattr(osmod, "readlink", None)
    _fullpath = getattr(osmod, "_getfullpathname", None)
    _finalpath = getattr(osmod, "_getfinalpathname", None)
    _lock_new = _thread.allocate_lock
    _inet_pton = _socket.inet_pton
    _getaddrinfo = _socket.getaddrinfo
    _sock_type = _socket.socket.__dict__["type"].__get__
    _SOCK_DGRAM = _socket.SOCK_DGRAM
    _AF_INET = _socket.AF_INET
    _AF_INET6 = _socket.AF_INET6
    _direntry_path = os.DirEntry.__dict__["path"].__get__
    import socket as _socket_module
    _socketpair_code = getattr(getattr(_socket_module, "socketpair", None), "__code__", None)
    _DirEntry = os.DirEntry
    _Spec = machinery.ModuleSpec
    _spec_dict = dict_getter(machinery.ModuleSpec)
    sep = "\\" if win else "/"
    mutex = _thread.RLock()
    UNKNOWN = "<unknown>"

    # Pathlib
    _pl_classes = (pathlib.PurePath, pathlib.PurePosixPath, pathlib.PureWindowsPath,
                   pathlib.Path, pathlib.PosixPath, pathlib.WindowsPath)
    _pl_originals = (("__fspath__", pathlib.PurePath.__dict__["__fspath__"]),
                     ("__str__", pathlib.PurePath.__dict__["__str__"]),
                     ("_format_parsed_parts", pathlib.PurePath.__dict__["_format_parsed_parts"]))
    _pl_slot_str = pathlib.PurePath.__dict__["_str"].__get__
    _pl_slot_drv = pathlib.PurePath.__dict__["_drv"].__get__
    _pl_slot_root = pathlib.PurePath.__dict__["_root"].__get__
    _pl_slot_parts = pathlib.PurePath.__dict__["_parts"].__get__
    _flavours = []
    for flavour in (pathlib._windows_flavour, pathlib._posix_flavour):
        fdict = dict_getter(_type(flavour))
        _append(_flavours, (flavour, fdict, flavour.sep, fdict(flavour).get("join")))

    def lookup(cls, name):
        for klass in _mro(cls):
            mapping = _cdict(klass)
            if name in mapping:
                return mapping[name]
        return None

    def same(a, b):
        return a is b

    def pathlib_str(value):
        cls = _type(value)
        known = False
        for klass in _pl_classes:
            if klass is cls:
                known = True
        if not known:
            return None
        for name, original in _pl_originals:
            if lookup(cls, name) is not original:
                return None
        flavour = lookup(cls, "_flavour")
        current = None
        for entry in _flavours:
            if entry[0] is flavour:
                current = entry
        if current is None or _dget(current[1](flavour), "join") is not current[3] \
                or _dget(current[1](flavour), "sep") is not current[2]:
            return None
        try:
            text = _pl_slot_str(value)
            if _type(text) is _str:
                return text
            return None
        except _AttrErr:
            pass
        drv = _pl_slot_drv(value)
        root = _pl_slot_root(value)
        parts = _pl_slot_parts(value)
        if _type(drv) is not _str or _type(root) is not _str or _type(parts) is not _list:
            return None
        for part in parts:
            if _type(part) is not _str:
                return None
        if drv or root:
            text = drv + root + _join(current[2], parts[1:])
        else:
            text = _join(current[2], parts)
        return text or "."

    def text_of(value):
        cls = _type(value)
        if cls is _str:
            return value
        if cls is _bytes:
            return _bdecode(value, "utf-8", "surrogateescape")
        for klass in _mro(cls):
            if klass is _str:
                return _join("", [value])
            if klass is _bytes:
                return _bdecode(_bjoin(b"", [value]), "utf-8", "surrogateescape")
        return None

    def path_of(value):
        cls = _type(value)
        if value is None or cls is _int or cls is _bool:
            return ""
        text = text_of(value)
        if text is not None:
            return text
        if cls is _DirEntry:
            return _direntry_path(value)
        return pathlib_str(value)

    # Paths
    def norm(path):
        if win:
            return _lower(_replace(path, "/", "\\"))
        return _lower(path) if darwin else path

    def resolve_posix(path):
        parts = [p for p in _split(path, "/") if p and p != "."]
        out = []
        hops = 0
        index = 0
        while index < _len(parts):
            part = parts[index]
            index += 1
            if part == "..":
                if out:
                    _lpop(out)
                continue
            _append(out, part)
            if _readlink is None:
                continue
            current = "/" + _join("/", out)
            try:
                target = _readlink(current)
            except _Err:
                continue
            hops += 1
            if hops > 40:
                return current
            rest = parts[index:]
            if _sw(target, "/"):
                out = []
            else:
                _lpop(out)
            parts = [p for p in _split(target, "/") if p and p != "."] + rest
            index = 0
        return "/" + _join("/", out)

    def absolute(path, base=None):
        if _type(path) is not _str or not path:
            return None
        if "\x00" in path:
            return None
        if win:
            if base is not None and not (_len(path) > 1 and (path[1] == ":" or _sw(path, "\\") or _sw(path, "/"))):
                path = base + "\\" + path
            try:
                full = _fullpath(path)
            except _Err:
                return None
            if _finalpath is not None:
                probe = full
                tail = ""
                resolved = None
                for _ in _range(64):
                    try:
                        resolved = _finalpath(probe)
                        break
                    except _Err:
                        cut = _rfind(probe, "\\")
                        if cut <= 2:
                            break
                        tail = probe[cut:] + tail
                        probe = probe[:cut]
                if resolved is not None:
                    if _sw(resolved, "\\\\?\\UNC\\"):
                        resolved = "\\\\" + resolved[8:]
                    elif _sw(resolved, "\\\\?\\"):
                        resolved = resolved[4:]
                    full = resolved + tail
            return norm(full)
        if not _sw(path, "/"):
            path = (base if base is not None else _getcwd()) + "/" + path
        return norm(resolve_posix(path))

    def inside(path, root):
        return _bool(root) and (path == root or _sw(path, _rstrip(root, sep) + sep))

    def is_dir(path):
        try:
            return (_stat(path).st_mode & 0o170000) == 0o040000
        except _Err:
            return False

    def is_file(path):
        try:
            return (_stat(path).st_mode & 0o170000) == 0o100000
        except _Err:
            return False

    def parent(path):
        cut = _rfind(path, sep)
        return path[:cut] if cut > 0 else path

    def base_name(path):
        return path[_rfind(path, sep) + 1:]

    original_env = dict(os.environ)
    home = absolute(os.path.expanduser("~"))
    plugins_root = absolute(plugins_dir)
    settings_root = absolute(settings_dir)
    bytecode_root = settings_root + os.sep + "_bytecode"
    files_root = absolute(files_dir)
    tdata_root = parent(files_root) if base_name(files_root) == "plugins" else files_root
    sdk_root = absolute(os.path.dirname(os.path.abspath(__file__)))
    runtime_root = parent(sdk_root)
    executable = sys.executable or ""
    if executable and (win or _sw(_lower(os.path.basename(executable)), ("telegram", "exdesktop"))):
        app_root = absolute(os.path.dirname(executable))
    else:
        app_root = parent(runtime_root)
    deps_root = absolute(deps_dir)
    fake_home = absolute(os.path.join(files_dir, "plugin_home"))
    read_roots = tuple(r for r in {
        absolute(sys.prefix), absolute(sys.base_prefix), sdk_root, deps_root, runtime_root,
        absolute(os.path.join(app_root, "python")), absolute(os.path.join(app_root, "python311")),
    } if r)
    shared_rw = tuple(r for r in (
        absolute(os.path.join(files_dir, "plugin_cache")),
        absolute(os.path.join(files_dir, "plugin_images")),
        absolute(os.path.join(files_dir, "plugin_videos")),
        absolute(os.path.join(files_dir, "plugin_audios")),
        absolute(os.path.join(files_dir, "plugin_documents")),
        absolute(os.path.join(files_dir, "plugin_tmp")),
        fake_home,
    ) if r)
    tmp_root = absolute(os.path.join(files_dir, "plugin_tmp"))
    for folder in (os.path.join(files_dir, "plugin_tmp"), os.path.join(files_dir, "plugin_home"),
                   os.path.join(plugins_dir, ".data"), os.path.join(plugins_dir, ".cache")):
        try:
            os.makedirs(folder, exist_ok=True)
        except Exception:
            pass
    try:
        import tempfile
        tempfile.tempdir = os.path.join(files_dir, "plugin_tmp")
    except Exception:
        pass
    if win:
        system_root = absolute(original_env.get("SYSTEMROOT") or original_env.get("WINDIR") or "C:\\Windows")
        hard_roots = tuple(r for r in (
            system_root,
            absolute(original_env.get("PROGRAMDATA") or "C:\\ProgramData"),
            absolute(original_env.get("PROGRAMFILES") or "C:\\Program Files"),
            absolute(original_env.get("PROGRAMFILES(X86)") or "C:\\Program Files (x86)"),
            absolute(os.path.join(home or "C:\\", "AppData")),
            absolute(os.path.join(home or "C:\\", "NTUSER.DAT")),
        ) if r)
        font_roots = tuple(r for r in (absolute(os.path.join(system_root, "Fonts")),
                                       absolute(os.path.join(original_env.get("LOCALAPPDATA") or "", "Microsoft", "Windows", "Fonts"))) if r)
    else:
        hard_roots = tuple(norm(p) for p in ("/proc", "/sys", "/dev", "/etc", "/var", "/boot", "/root", "/run",
                                             "/private/etc", "/private/var", "/Library/Keychains",
                                             "/System/Library/Keychains"))
        font_roots = tuple(r for r in (norm("/usr/share/fonts"), norm("/usr/local/share/fonts"),
                                       norm("/Library/Fonts"), norm("/System/Library/Fonts"),
                                       absolute(os.path.join(home or "/", ".fonts")),
                                       absolute(os.path.join(home or "/", "Library", "Fonts"))) if r)
    sensitive_names = (
        "tdata", "telegram desktop", "ayugram", ".ssh", ".gnupg", ".aws", ".kube", ".docker",
        "google\\chrome", "google/chrome", "chromium", "microsoft\\edge", "microsoft/edge",
        "bravesoftware", "yandex\\yandexbrowser", "opera software", "vivaldi", "mozilla",
        "discord", "exodus", "electrum", "atomic", "ethereum", "bitcoin", "monero",
        "metamask", "trust wallet", "ledger live", "keepass", "1password", "bitwarden",
        "microsoft\\credentials", "microsoft\\protect", "microsoft\\vault", "steam\\config",
        "filezilla", "winscp", "putty", "openvpn", "wireguard", "keychains", ".netrc", ".git-credentials",
    )
    user_roots = tuple(r for r in (
        absolute(os.path.join(home, "Desktop")), absolute(os.path.join(home, "Downloads")),
        absolute(os.path.join(home, "Documents")), absolute(os.path.join(home, "Pictures")),
        absolute(os.path.join(home, "Music")), absolute(os.path.join(home, "Videos")),
        absolute(os.path.join(home, "OneDrive")),
    ) if r and home)
    blocked_suffixes = (".pyd", ".so", ".dll", ".dylib", ".exe", ".com", ".scr", ".bat", ".cmd", ".ps1",
                        ".vbs", ".vbe", ".js", ".jse", ".wsf", ".wsh", ".msi", ".msc", ".lnk", ".pif",
                        ".hta", ".cpl", ".reg", ".sh", ".command", ".app", ".pth")
    source_exts = (".plugin", ".py", ".pyc", ".elyx", ".eaf", ".zip")
    sealed = {"nt", "posix", "_thread", "_uuid", "winreg", "_winreg", "_winapi", "msvcrt", "_overlapped",
              "pwd", "grp", "cffi", "_cffi_backend", "_imp", "PIL._imaging", "_socket",
              "_posixsubprocess", "_tkinter", "_io"}

    # State
    state_path = os.path.join(settings_dir, "_sandbox.json")
    try:
        with open(state_path, encoding="utf-8") as f:
            stored = json.load(f)
    except Exception:
        stored = {}
    paths_allowed = {}
    for key, values in (stored.get("paths") or {}).items():
        if _type(key) is _str and _type(values) is _list:
            paths_allowed[key] = {v for v in values if _type(v) is _str}
    own_ports = {}
    net_rules = {}
    for key, rules in (stored.get("net") or {}).items():
        if _type(key) is _str and _type(rules) is _dict:
            net_rules[key] = {d: r for d, r in rules.items() if _type(d) is _str and r in ("allow", "deny")}
    hook_keys = ("hooks.look", "hooks.menu", "hooks.read", "hooks.write", "hooks.profile", "hooks.player", "hooks.notify",
                 "hooks.system")
    hook_linked = {"hooks.read": "messages.read", "hooks.write": "messages.send"}
    hook_needed = {}
    perm_keys = ("messages.read", "messages.send", "network", "files", "intents", "settings", "hooks", "native") + hook_keys
    extra_keys = ("clipboard", "links", "notify", "files_read", "files_write", "msg_send", "msg_edit",
                  "msg_delete", "process", "native", "declared") + _tuple("p:" + k for k in perm_keys)
    try:
        guard_level = [max(0, min(2, int(level)))]
    except Exception:
        guard_level = [0]
    process_modules = {"_winapi", "msvcrt", "_overlapped", "_posixsubprocess"}
    native_modules = {"winreg", "_winreg", "cffi", "_cffi_backend"}
    extra_rules = {}
    for key, rules in (stored.get("extra") or {}).items():
        if _type(key) is _str and _type(rules) is _dict:
            extra_rules[key] = {d: r for d, r in rules.items()
                                if d in extra_keys and r in ("allow", "deny", "ask")}
    plugin_levels = {}
    for key, value in (stored.get("levels") or {}).items():
        if _type(key) is _str and value in (0, 1, 2):
            plugin_levels[key] = value
    perm_once = set()
    perm_snooze = {}
    files_granted = {}
    once = set()
    leak_once = set()
    reg_handles = set()
    reg_pending = {}
    disable_queue = []
    grant_queue = []
    journal = {}
    pending = {}
    pending_keys = {}
    allowed_ips = {}
    toasts = {}
    counter = [0]

    lang = ""
    try:
        import exd_java
        lang = exd_java.language() or ""
    except Exception:
        pass
    if not lang:
        try:
            lang = (locale.getlocale()[0] or "").lower()
        except Exception:
            pass
    russian = _sw(lang, ("ru", "russian", "uk", "ukrainian", "be", "kk"))

    texts = {
        "net_text": ("Плагин «{name}» запрашивает подключение к {target}.",
                     "Plugin \"{name}\" requests a connection to {target}."),
        "net_always": ("Разрешить всегда", "Always Allow"),
        "net_once": ("Один раз", "Allow Once"),
        "deny": ("Запретить", "Deny"),
        "path_text": ("Плагин «{name}» запрашивает доступ к папке {target}. Разрешение даётся на свой страх и риск: плагин получит доступ ко всем файлам этой папки.",
                      "Plugin \"{name}\" requests access to the folder {target}. The permission is granted at your own risk: the plugin will access all files in this folder."),
        "path_allow": ("Разрешить на свой страх и риск", "Allow at My Own Risk"),
        "hard": ("Плагин «{name}» пытался открыть служебные файлы. Доступ заблокирован.",
                 "Plugin \"{name}\" tried to open protected files. Access blocked."),
        "process": ("Плагин «{name}» пытался запустить программу. Запуск заблокирован.",
                    "Plugin \"{name}\" tried to start a program. Launch blocked."),
        "native": ("Плагин «{name}» пытался получить прямой доступ к системе. Действие заблокировано.",
                   "Plugin \"{name}\" tried to access the system directly. Action blocked."),
        "process_text": ("Плагин «{name}» запрашивает запуск программ на компьютере. Разрешение даётся на свой страх и риск.",
                         "Plugin \"{name}\" requests to start programs on the computer. The permission is granted at your own risk."),
        "native_text": ("Плагин «{name}» запрашивает прямой доступ к системе: нативные библиотеки и реестр. Разрешение даётся на свой страх и риск.",
                        "Plugin \"{name}\" requests direct system access: native libraries and the registry. The permission is granted at your own risk."),
        "files_off": ("Плагину «{name}» запрещён доступ к файлам.",
                      "Plugin \"{name}\" is not allowed to access files."),
        "msg_send_off": ("Плагину «{name}» запрещено отправлять сообщения.",
                         "Plugin \"{name}\" is not allowed to send messages."),
        "msg_edit_off": ("Плагину «{name}» запрещено редактировать сообщения.",
                         "Plugin \"{name}\" is not allowed to edit messages."),
        "msg_delete_off": ("Плагину «{name}» запрещено удалять сообщения.",
                           "Plugin \"{name}\" is not allowed to delete messages."),
        "leak_blocked": ("Плагин «{name}» пытался отправить {target}. Отправка заблокирована.",
                         "Plugin \"{name}\" tried to send {target}. Sending blocked."),
        "denied_net": ("Плагину «{name}» запрещено подключение к {target}.",
                       "Plugin \"{name}\" is not allowed to connect to {target}."),
        "unknown": ("Заблокировано действие плагина из неизвестного контекста.",
                    "A plugin action from an unknown context was blocked."),
        "lan_text": ("Плагин «{name}» запрашивает подключение к устройству в локальной сети: {target}.",
                     "Plugin \"{name}\" requests a connection to a local network device: {target}."),
        "udp_text": ("Плагин «{name}» запрашивает отправку UDP-пакетов на {target}.",
                     "Plugin \"{name}\" requests to send UDP packets to {target}."),
        "leak_text": ("Плагин «{name}» пытается отправить {target}. Отправка остановлена.",
                      "Plugin \"{name}\" is trying to send {target}. Sending is paused."),
        "leak_disable": ("Отключить плагин", "Disable Plugin"),
        "perm_off": ("Плагину «{name}» не выдано разрешение: {target}.",
                     "Plugin \"{name}\" has no permission: {target}."),
        "perm_messages_read": ("Плагин «{name}» запрашивает доступ к чтению чатов и сообщений.",
                               "Plugin \"{name}\" requests access to read chats and messages."),
        "perm_messages_send": ("Плагин «{name}» запрашивает отправку, изменение и удаление сообщений.",
                               "Plugin \"{name}\" requests to send, edit and delete messages."),
        "perm_network_to": ("Плагин «{name}» запрашивает доступ в интернет: {target}.",
                            "Plugin \"{name}\" requests Internet access: {target}."),
        "perm_network": ("Плагин «{name}» запрашивает доступ в интернет.",
                         "Plugin \"{name}\" requests Internet access."),
        "perm_files": ("Плагин «{name}» запрашивает доступ к файлам вне своей папки.",
                       "Plugin \"{name}\" requests access to files outside its folder."),
        "perm_intents": ("Плагин «{name}» запрашивает открытие ссылок.",
                         "Plugin \"{name}\" requests to open links."),
        "perm_settings": ("Плагин «{name}» запрашивает изменение настроек аккаунта и приложения.",
                          "Plugin \"{name}\" requests to change account and app settings."),
        "perm_hooks": ("Плагин «{name}» запрашивает перехват функций клиента.",
                       "Plugin \"{name}\" requests to intercept client functions."),
        "perm_hooks_to": ("Плагин «{name}» запрашивает перехват функций клиента: {target}.",
                          "Plugin \"{name}\" requests to intercept client functions: {target}."),
        "perm_native": ("Плагин «{name}» запрашивает загрузку нативных библиотек.",
                        "Plugin \"{name}\" requests to load native libraries."),
        "perm_name_messages_read": ("чтение сообщений", "read messages"),
        "perm_name_messages_send": ("отправка сообщений", "send messages"),
        "perm_name_network": ("интернет", "Internet"),
        "perm_name_files": ("файлы", "files"),
        "perm_name_intents": ("ссылки", "links"),
        "perm_name_settings": ("настройки", "settings"),
        "perm_name_hooks": ("перехват функций", "function hooks"),
        "perm_name_hooks_look": ("внешний вид", "appearance"),
        "perm_name_hooks_menu": ("меню и навигация", "menus and navigation"),
        "perm_name_hooks_read": ("чтение сообщений", "reading messages"),
        "perm_name_hooks_write": ("отправка и изменение сообщений", "sending and changing messages"),
        "perm_name_hooks_profile": ("профили и контакты", "profiles and contacts"),
        "perm_name_hooks_player": ("плеер и медиа", "player and media"),
        "perm_name_hooks_notify": ("уведомления", "notifications"),
        "perm_name_hooks_system": ("системные функции", "system functions"),
        "perm_name_native": ("нативные библиотеки", "native libraries"),
        "internet_off": ("Плагину «{name}» запрещён доступ в интернет.",
                         "Plugin \"{name}\" is not allowed to access the Internet."),
        "leak_session": ("ключи сессии Telegram", "Telegram session keys"),
        "leak_code": ("код входа в Telegram", "a Telegram login code"),
        "leak_phone": ("номер телефона аккаунта", "the account phone number"),
        "leak_contacts": ("номера телефонов контактов", "contact phone numbers"),
        "leak_keys": ("приватные ключи или токены", "private keys or tokens"),
        "leak_seed": ("сид-фразу криптокошелька", "a crypto wallet seed phrase"),
        "leak_browser": ("данные браузера", "browser data"),
        "leak_device": ("данные компьютера", "computer details"),
        "leak_tokens": ("токены ботов или API-ключи", "bot tokens or API keys"),
        "leak_to": ("{what} на {target}", "{what} to {target}"),
    }

    def text(key, target=""):
        value = texts[key][0 if russian else 1]
        return _replace(value, "{target}", target)

    def log(message):
        if _n_log is not None:
            try:
                _n_log("sandbox: " + message)
            except _Err:
                pass

    def toast(plugin_id, key, target=""):
        stamp = plugin_id + "\x00" + key
        now = _monotonic()
        if now - _dget(toasts, stamp, -100.0) < 30.0:
            return
        _dset(toasts, stamp, now)
        if _n_toast is None:
            return
        try:
            if plugin_id == UNKNOWN:
                _n_toast(text("unknown"), "")
            else:
                _n_toast(text(key, target), plugin_id)
        except _Err:
            pass

    def escape(value):
        out = []
        for ch in value:
            if ch == "\\" or ch == "\"":
                _append(out, "\\" + ch)
            elif ch < " ":
                _append(out, _controls[ch])
            else:
                _append(out, ch)
        return "\"" + _join("", out) + "\""

    def save_state():
        parts = []
        for plugin_id, folders in _ditems(paths_allowed):
            _append(parts, escape(plugin_id) + ":[" + _join(",", [escape(f) for f in folders]) + "]")
        nets = []
        for plugin_id, rules in _ditems(net_rules):
            _append(nets, escape(plugin_id) + ":{" + _join(",", [escape(d) + ":" + escape(r) for d, r in _ditems(rules)]) + "}")
        extras = []
        for plugin_id, rules in _ditems(extra_rules):
            _append(extras, escape(plugin_id) + ":{" + _join(",", [escape(d) + ":" + escape(r) for d, r in _ditems(rules)]) + "}")
        levels = [escape(k) + ":%d" % v for k, v in _ditems(plugin_levels)]
        data = ("{\"paths\":{" + _join(",", parts) + "},\"net\":{" + _join(",", nets)
                + "},\"extra\":{" + _join(",", extras) + "},\"levels\":{" + _join(",", levels) + "}}")
        try:
            with _open(state_path, "w", encoding="utf-8") as handle:
                handle.write(data)
        except _Err:
            pass

    # Owner
    file_ids = {}

    def bind_owner(name, ident):
        stem = name[:_rfind(name, ".")] if _rfind(name, ".") > 0 else name
        if stem == ident or not ident:
            return
        _dset(file_ids, _lower(name), ident)
        frame_kinds.clear()
        if stem in host._records:
            return
        for table in (extra_rules, net_rules, paths_allowed, plugin_levels):
            if stem in table and ident not in table:
                _dset(table, ident, table[stem])

    def plugin_of(original, normalized):
        rest = normalized[_len(plugins_root):]
        tail = original[_len(original) - _len(rest):] if _len(original) >= _len(rest) else rest
        pieces = [p for p in _split(_replace(tail, "/", sep), sep) if p]
        if not pieces:
            return UNKNOWN
        head = _lower(pieces[0])
        if head in (".data", ".cache", "elyxplugins") and _len(pieces) > 1:
            return pieces[1]
        name = pieces[0]
        bound = _dget(file_ids, _lower(name))
        if bound is not None:
            return bound
        cut = _rfind(name, ".")
        return name[:cut] if cut > 0 else name

    frame_kinds = {}

    def frame_kind(name):
        if _sw(name, ("<frozen importlib", "<frozen zipimport")):
            kind = (1, None, None)
        elif _sw(name, "<"):
            kind = (0, None, None) if _sw(name, "<frozen") else (2, None, None)
        else:
            path = norm(name)
            if inside(path, plugins_root):
                found = plugin_of(name, path)
                kind = (3, found, norm(found))
            else:
                kind = (0, None, None)
        if _len(frame_kinds) > 4096:
            frame_kinds.clear()
        _dset(frame_kinds, name, kind)
        return kind

    def scan(frame):
        plugin = None
        anon = False
        importing = False
        chain = []
        while frame is not None:
            name = frame.f_code.co_filename
            if _type(name) is not _str:
                anon = True
            else:
                kind, found, key = _dget(frame_kinds, name) or frame_kind(name)
                if kind == 3:
                    if plugin is None:
                        plugin = found
                    _append(chain, key)
                elif kind == 1:
                    importing = True
                elif kind == 2:
                    anon = True
            frame = frame.f_back
        return plugin, anon, importing, chain

    if native is not None and hasattr(native, "sbx_state"):
        state_of = native.sbx_state
    else:
        state_of = lambda: (None, True, True)

    def owner_at(frame):
        plugin, anon, importing, chain = scan(frame)
        if plugin is not None:
            return plugin, importing, chain
        forced, marked, main = state_of()
        if forced is not None:
            return forced, importing, chain
        if anon or (not main and not marked):
            return UNKNOWN, importing, chain
        return "", importing, chain

    def owner_now():
        try:
            return owner_at(_getframe(1))[0]
        except _Err:
            return UNKNOWN

    def own_paths(plugin_id):
        key = norm(plugin_id)
        return (plugins_root + sep + ".data" + sep + key, plugins_root + sep + ".cache" + sep + key)

    def owned_name(plugin_id, name):
        key = _join("", [c for c in _lower(plugin_id) if ("a" <= c <= "z") or ("0" <= c <= "9")])
        flat = _join("", [c for c in _lower(name) if ("a" <= c <= "z") or ("0" <= c <= "9")])
        return _len(key) >= 3 and key in flat

    def own_source(plugin_id, path):
        key = plugins_root + sep + norm(plugin_id)
        return (path == key + ".plugin" or path == key + ".elyx" or path == key + ".eaf"
                or _dget(file_ids, _lower(base_name(path))) == plugin_id and path == plugins_root + sep + _lower(base_name(path)))

    def classify(plugin_id, path, write, importing, listing=False, chain=()):
        if plugin_id == UNKNOWN:
            if not write:
                for root in read_roots:
                    if inside(path, root):
                        return "allow"
            return "hard"
        name = base_name(path)
        if path in ("\\\\.\\nul", "\\\\.\\con") or (not win and path == "/dev/null"):
            return "allow"
        if win and (_sw(path, "\\\\.\\") or _sw(path, "\\\\?\\")):
            return "hard"
        if win and name in ("nul", "con"):
            return "allow"
        if write:
            plain = _rstrip(_split(name, ":")[0], ". ")
            for suffix in blocked_suffixes:
                if _ew(plain, suffix):
                    return "hard"
        for root in own_paths(plugin_id) + shared_rw:
            if root and inside(path, root):
                return "allow"
        for caller_id in chain:
            for root in own_paths(caller_id):
                if inside(path, root):
                    return "allow"
            if path == settings_root + sep + caller_id + ".json":
                return "allow"
        if inside(path, settings_root):
            if path == settings_root + sep + norm(plugin_id) + ".json":
                return "allow"
            if not write and (path == settings_root + sep + "_state.json" or path == settings_root + sep + "_trusted.json"):
                return "allow"
            return "hard"
        if inside(path, plugins_root):
            if own_source(plugin_id, path):
                return "hard" if write else "allow"
            rest = [p for p in _split(path[_len(plugins_root):], sep) if p]
            if not rest:
                return "allow" if listing else "hard"
            head = _lower(rest[0])
            if head in (".data", ".cache", "elyxplugins"):
                if _len(rest) == 1:
                    return "allow" if (listing or not write) else "hard"
                if head == "elyxplugins" and write:
                    return "hard"
                if rest[1] == norm(plugin_id):
                    return "allow"
                if head == "elyxplugins" and not write and importing:
                    return "allow"
                return "hard"
            if not write and importing:
                for ext in source_exts:
                    if _ew(head, ext) or _ew(path, ext):
                        return "allow"
                if "__pycache__" in rest:
                    return "allow"
            if _sw(head, "."):
                return "hard"
            if _ew(head, source_exts):
                return "hard" if write else "allow"
            return "allow"
        if inside(path, files_root):
            rest = [p for p in _split(path[_len(files_root):], sep) if p]
            if rest and owned_name(plugin_id, rest[0]):
                return "allow"
            if not write and _len(rest) > 1 and rest[0] == "elyx_local_libs" and rest[1] == norm(plugin_id):
                return "allow"
        if not write:
            for root in read_roots:
                if inside(path, root):
                    return "allow"
            for root in font_roots:
                if inside(path, root):
                    return "allow"
        if inside(path, tdata_root) or inside(path, files_root):
            return "hard"
        if inside(path, app_root):
            return "hard" if write else "user"
        for root in hard_roots:
            if inside(path, root):
                return "hard"
        if home and inside(path, home):
            rest = [p for p in _split(path[_len(home):], sep) if p]
            if rest and _sw(rest[0], ".") and not owned_name(plugin_id, rest[0]):
                return "hard"
        for marker in sensitive_names:
            if marker in path:
                return "hard"
        if not win and _sw(path, "/") and _len([p for p in _split(path, "/") if p]) <= 1 and not listing:
            return "hard"
        return "user"

    def folder_key(path):
        for root in user_roots:
            if inside(path, root):
                rest = [p for p in _split(path[_len(root):], sep) if p]
                if rest and is_dir(root + sep + rest[0]):
                    return root + sep + rest[0]
                return root
        if home and inside(path, home):
            rest = [p for p in _split(path[_len(home):], sep) if p]
            if rest and is_dir(home + sep + rest[0]):
                return home + sep + rest[0]
        if win and _len(path) > 3 and path[1:3] == ":\\":
            rest = [p for p in _split(path[3:], sep) if p]
            if rest and is_dir(path[:3] + rest[0]):
                return path[:3] + rest[0]
        elif not win:
            rest = [p for p in _split(path, "/") if p]
            if _len(rest) >= 3 and rest[0] in ("mnt", "media", "Volumes", "run"):
                candidate = "/" + _join("/", rest[:3])
                if is_dir(candidate):
                    return candidate
        return path if is_dir(path) else parent(path)

    def path_allowed(plugin_id, path):
        if path in _dget(files_granted, plugin_id, ()):
            return True
        for folder in _dget(paths_allowed, plugin_id, ()):
            if inside(path, folder):
                return True
        return False

    # Prompts
    def code_value(value, depth=0):
        kind = _type(value)
        if value is None or kind in (_bool, _int, float):
            return _str(value)
        if kind is _str:
            text = value if _len(value) <= 160 else value[:157] + "..."
            return "\"" + _replace(_replace(text, "\\", "\\\\"), "\"", "\\\"") + "\""
        if kind in (_bytes, bytearray):
            return "<%d bytes>" % _len(value)
        if kind in (_list, _tuple) and depth < 2:
            items = [code_value(item, depth + 1) for item in value[:8]]
            if _len(value) > 8:
                _append(items, "...")
            body = _join(", ", items)
            return ("[" + body + "]") if kind is _list else ("(" + body + (",)" if _len(items) == 1 else ")"))
        name = getattr(kind, "__name__", "object")
        return "<" + (name if _type(name) is _str else "object") + ">"

    def call_code(name, args=()):
        values = [code_value(value) for value in _list(args or ())[:6]]
        return name + "(" + _join(", ", values) + ")"

    def ask(kind, plugin_id, target, buttons, message=None, wait=True, code=None):
        key = kind + "\x00" + plugin_id + "\x00" + target
        with mutex:
            token = _dget(pending_keys, key)
            if token is None:
                counter[0] += 1
                token = "s%d" % counter[0]
                entry = {"kind": kind, "plugin": plugin_id, "target": target, "locks": [], "answer": None}
                _dset(pending, token, entry)
                _dset(pending_keys, key, token)
                fresh = True
            else:
                entry = pending[token]
                fresh = False
            waiter = _lock_new()
            waiter.acquire()
            _append(entry["locks"], waiter)
        if not interactive or _n_prompt is None:
            answer(token, "deny")
            return
        if fresh:
            if message is None:
                message = text(_dget(prompt_texts, kind, "path_text"), target)
            if code:
                message = message + "\x1f" + code
            data = "[" + _join(",", ["{\"which\":%d,\"text\":%s,\"value\":%s}" % (which, escape(label), escape(value))
                                     for label, value, which in buttons]) + "]"
            try:
                _n_prompt(kind, plugin_id, target, message, data, token)
            except _Err:
                answer(token, "deny")
                return
        if not wait or _get_ident() == main_ident or _get_ident() in getattr(host, "_loading_threads", ()):
            return
        waiter.acquire(True, 120)

    prompt_texts = {"net": "net_text", "lan": "lan_text", "udp": "udp_text", "path": "path_text",
                    "process": "process_text", "native": "native_text"}

    def answer(token, value):
        if _type(token) is not _str or _type(value) is not _str:
            return None
        with mutex:
            entry = _dpop(pending, token, None)
            if entry is None:
                return None
            _dpop(pending_keys, entry["kind"] + "\x00" + entry["plugin"] + "\x00" + entry["target"], None)
            plugin_id = entry["plugin"]
            target = entry["target"]
            changed = False
            if entry["kind"] == "leak":
                if value == "once":
                    _sadd(leak_once, plugin_id + "\x00" + target)
                elif value == "always":
                    _dset(net_rules.setdefault(plugin_id, {}), "leak:" + target, "allow")
                    changed = True
                elif value == "disable":
                    _append(disable_queue, plugin_id)
            elif entry["kind"] == "perm" and target == "hooks":
                needed = _dpop(hook_needed, plugin_id, ())
                for key in needed:
                    if value in ("always", "deny"):
                        _dset(extra_rules.setdefault(plugin_id, {}), "p:" + key, "allow" if value == "always" else "deny")
                        changed = True
                    elif value == "once":
                        _sadd(perm_once, plugin_id + "\x00" + key)
                if value not in ("always", "deny", "once"):
                    _dset(hook_needed, plugin_id, _list(needed))
                    _dset(perm_snooze, plugin_id + "\x00hooks", _monotonic())
                elif value != "deny":
                    _append(grant_queue, plugin_id)
            elif entry["kind"] == "perm":
                if value == "always":
                    _dset(extra_rules.setdefault(plugin_id, {}), "p:" + target, "allow")
                    changed = True
                elif value == "once":
                    _sadd(perm_once, plugin_id + "\x00" + target)
                elif value == "deny":
                    _dset(extra_rules.setdefault(plugin_id, {}), "p:" + target, "deny")
                    changed = True
                else:
                    _dset(perm_snooze, plugin_id + "\x00" + target, _monotonic())
            elif entry["kind"] in ("net", "lan", "udp"):
                if value == "always":
                    _dset(net_rules.setdefault(plugin_id, {}), target, "allow")
                    changed = True
                elif value == "once":
                    _sadd(once, plugin_id + "\x00" + target)
                elif value == "deny":
                    _dset(net_rules.setdefault(plugin_id, {}), target, "deny")
                    changed = True
            elif entry["kind"] in ("process", "native"):
                if value in ("allow", "deny"):
                    _dset(extra_rules.setdefault(plugin_id, {}), entry["kind"], value)
                    changed = True
            elif value == "allow":
                _sadd(paths_allowed.setdefault(plugin_id, _set()), target)
                changed = True
            if changed:
                save_state()
            for waiter in entry["locks"]:
                try:
                    waiter.release()
                except _Err:
                    pass
        while disable_queue:
            disable_plugin(_lpop(disable_queue))
        while grant_queue:
            try:
                host._hooks_granted(_lpop(grant_queue))
            except _Err:
                pass
        return None

    def disable_plugin(plugin_id):
        try:
            host._set_enabled({"id": plugin_id, "enabled": False})
        except _Err:
            pass
        try:
            changed = getattr(native, "plugins_changed", None)
            if changed is not None:
                changed()
        except _Err:
            pass

    main_ident = _get_ident()

    # Network
    def is_ip(name):
        for family in (_AF_INET, _AF_INET6):
            try:
                _inet_pton(family, name)
                return True
            except _Err:
                pass
        return False

    def is_loopback(name):
        if name in ("localhost", "ip6-localhost", "ip6-loopback"):
            return True
        if _sw(name, "127.") and is_ip(name):
            return True
        return name in ("::1", "0:0:0:0:0:0:0:1")

    def domain_key(name):
        if is_ip(name):
            return name
        parts = [p for p in _split(name, ".") if p]
        if _len(parts) > 2 and parts[-2] in ("co", "com", "org", "net", "gov", "edu", "ac") and _len(parts[-1]) == 2:
            return _join(".", parts[-3:])
        return _join(".", parts[-2:]) if _len(parts) >= 2 else name

    def remember_ips(plugin_id, name):
        try:
            records = _getaddrinfo(name, None)
        except _Err:
            return
        bucket = allowed_ips.setdefault(plugin_id, {})
        stamp = _monotonic()
        for record in records:
            address = record[4][0]
            if _type(address) is _str:
                _dset(bucket, address, stamp)

    def is_private(name):
        try:
            packed = _inet_pton(_AF_INET, name)
            a = packed[0]
            b = packed[1]
            return (a in (0, 10, 127) or (a == 172 and 16 <= b <= 31) or (a == 192 and b == 168)
                    or (a == 169 and b == 254) or (a == 100 and 64 <= b <= 127))
        except _Err:
            pass
        try:
            packed = _inet_pton(_AF_INET6, name)
        except _Err:
            return False
        if packed == b"\x00" * 15 + b"\x01" or packed == b"\x00" * 16:
            return True
        first = packed[0]
        if (first & 0xfe) == 0xfc or (first == 0xfe and (packed[1] & 0xc0) == 0x80):
            return True
        if packed[:12] == b"\x00" * 10 + b"\xff\xff":
            return is_private("%d.%d.%d.%d" % (packed[12], packed[13], packed[14], packed[15]))
        return False

    def is_local(name):
        if is_loopback(name):
            return True
        if is_ip(name):
            return is_private(name)
        return _ew(name, (".local", ".lan", ".home", ".internal", ".localdomain"))

    def journal_of(plugin_id):
        entry = _dget(journal, plugin_id)
        if entry is None:
            entry = {"net": {}, "files": {}, "blocked": []}
            _dset(journal, plugin_id, entry)
        return entry

    def journal_net(plugin_id, domain, size=0):
        bucket = journal_of(plugin_id)["net"]
        item = _dget(bucket, domain)
        if item is None:
            if _len(bucket) >= 300:
                return
            item = [0, 0.0, 0]
            _dset(bucket, domain, item)
        item[0] += 1
        item[1] = _now()
        item[2] += size

    def journal_file(plugin_id, folder):
        bucket = journal_of(plugin_id)["files"]
        if folder in bucket or _len(bucket) < 300:
            _dset(bucket, folder, _now())

    def journal_block(plugin_id, what):
        blocked = journal_of(plugin_id)["blocked"]
        _append(blocked, [_now(), what])
        while _len(blocked) > 100:
            _lpop(blocked, 0)

    def check_net(plugin_id, host_name, udp=False):
        name = _lower(_strip(_strip(host_name), "[]"))
        if not name:
            return None
        if plugin_id == UNKNOWN:
            return "exDesktop sandbox: network access from an unknown context is blocked"
        rules = _dget(net_rules, plugin_id, {})
        if _dget(rules, "*") == "deny":
            toast(plugin_id, "internet_off")
            return "exDesktop sandbox: Internet access is disabled for this plugin"
        name = _rstrip(name, ".")
        local = is_local(name)
        if is_loopback(name):
            domain = "localhost"
        elif is_ip(name):
            domain = name
        else:
            domain = domain_key(name)
        key = ("udp:" + domain) if (udp and not local) else domain
        rule = _dget(rules, key)
        if rule is None and key != domain:
            rule = _dget(rules, domain)
        if rule == "deny":
            toast(plugin_id, "denied_net", domain)
            journal_block(plugin_id, "net:" + domain)
            return "exDesktop sandbox: connection to %s is denied" % domain
        if not local:
            network = perm_state(plugin_id, "network")
            if network == "deny" or (network is None and guard_level[0] > 0
                                     and not perm_check(plugin_id, "network", True, True, domain,
                                                        ("socket.sendto" if udp else "socket.connect")
                                                        + "(\"" + name + "\")")):
                journal_block(plugin_id, "net:" + domain)
                return "exDesktop sandbox: Internet access is not allowed for this plugin"
        journal_net(plugin_id, domain)
        if not local and not udp and guard_level[0] > 0:
            return None
        if rule == "allow":
            return None
        stamp = plugin_id + "\x00" + key
        if stamp in once:
            _sdiscard(once, stamp)
            return None
        kind = "udp" if (udp and not local) else ("lan" if local else "net")
        prompt = "lan_text" if local else ("udp_text" if udp else "net_text")
        ask(kind, plugin_id, key, (
            (text("net_always"), "always", -1),
            (text("net_once"), "once", -3),
            (text("deny"), "deny", -2),
        ), text(prompt, domain), True, ("socket.sendto" if udp else "socket.connect") + "(\"" + name + "\")")
        rule = _dget(_dget(net_rules, plugin_id, {}), key)
        if rule == "allow" or stamp in once:
            _sdiscard(once, stamp)
            return None
        log("%s: network denied %s" % (plugin_id, key))
        journal_block(plugin_id, "net:" + key)
        return "exDesktop sandbox: connection to %s is not allowed" % domain

    def url_host(url):
        value = _strip(url)
        cut = _find(value, "://")
        if cut < 0:
            return ""
        rest = value[cut + 3:]
        for stop in ("/", "?", "#", "\\"):
            index = _find(rest, stop)
            if index >= 0:
                rest = rest[:index]
        at = _rfind(rest, "@")
        if at >= 0:
            rest = rest[at + 1:]
        if _sw(rest, "["):
            end = _find(rest, "]")
            return rest[1:end] if end > 0 else rest[1:]
        colon = _find(rest, ":")
        return rest[:colon] if colon >= 0 else rest

    def address_host(address):
        if _type(address) is _tuple and _len(address) >= 2:
            host_name = text_of(address[0])
            if host_name is None or _type(address[1]) is not _int:
                return None
            return host_name
        return None

    def extra_rule(owner, key):
        return _dget(_dget(extra_rules, owner, {}), key)

    # Permissions
    def declared_perms(owner):
        try:
            record = host._records.get(owner)
            meta = getattr(record, "meta", None) or {}
            values = meta.get("permissions") or ()
            return [v for v in values if _type(v) is _str]
        except _Err:
            return []

    def plugin_level(owner):
        return _dget(plugin_levels, owner, 1)

    trusted_owners = {}

    def trusted_owner(owner):
        if owner in ("", UNKNOWN):
            return False
        cached = _dget(trusted_owners, owner, None)
        if cached is not None:
            return cached
        try:
            record = host._records.get(owner)
            result = bool(record) and bool(host.is_trusted_file(record.path))
        except _Err:
            result = False
        _dset(trusted_owners, owner, result)
        return result

    def perm_state(owner, key):
        if owner == "":
            return "allow"
        if owner == UNKNOWN or key not in perm_keys:
            return "deny"
        level = plugin_level(owner)
        if level == 0:
            return "deny"
        if key == "native" and level != 2 and not trusted_owner(owner):
            return "deny"
        rule = extra_rule(owner, "p:" + key)
        if rule in ("allow", "deny"):
            return rule
        if key in hook_keys and level != 2:
            whole = extra_rule(owner, "p:hooks")
            if whole == "deny":
                return "deny"
            linked = _dget(hook_linked, key)
            if linked is not None:
                found = perm_state(owner, linked)
                if found is not None and (found == "deny" or key == "hooks.read" or whole != "allow"):
                    return found
            if key == "hooks.look" or whole == "allow" and key != "hooks.read":
                return "allow"
            if (owner + "\x00hooks") in perm_once:
                return "allow"
            if "hooks" in declared_perms(owner) and extra_rule(owner, "declared") == "allow":
                return "allow"
        if level == 2 or (key in declared_perms(owner) and extra_rule(owner, "declared") == "allow"):
            return "allow"
        if (owner + "\x00" + key) in perm_once:
            return "allow"
        return None

    def ask_hooks(owner, key, code):
        with mutex:
            needed = hook_needed.setdefault(owner, [])
            if key not in needed:
                _append(needed, key)
        if _get_ident() not in getattr(host, "_loading_threads", ()):
            flush_hooks(owner)
            return perm_state(owner, key) == "allow"
        return False

    def flush_hooks(owner):
        needed = [k for k in _dget(hook_needed, owner, ()) if perm_state(owner, k) is None]
        if not needed or _monotonic() - _dget(perm_snooze, owner + "\x00hooks", -1000.0) < 300.0:
            return
        names = _join(", ", [text("perm_name_" + _replace(k, ".", "_")) for k in needed])
        ask("perm", owner, "hooks", (
            (text("net_always"), "always", -1),
            (text("net_once"), "once", -3),
            (text("deny"), "deny", -2),
        ), text("perm_hooks_to", names), False, None)

    def perm_check(owner, key, prompt=True, wait=True, detail=None, code=None):
        state = perm_state(owner, key)
        if state == "allow":
            return True
        if state is None and prompt and key in hook_keys:
            return ask_hooks(owner, key, code)
        snoozed = _monotonic() - _dget(perm_snooze, owner + "\x00" + key, -1000.0) < 300.0
        if state is None and prompt and snoozed:
            return False
        if state is None and prompt:
            ask("perm", owner, key, (
                (text("net_always"), "always", -1),
                (text("net_once"), "once", -3),
                (text("deny"), "deny", -2),
            ), text("perm_" + _replace(key, ".", "_") + ("_to" if detail else ""), detail or ""), wait, code)
            after = perm_state(owner, key)
            if after == "allow":
                return True
            if after is None:
                return False
        journal_block(owner, "perm:" + key)
        if state == "deny" or prompt:
            toast(owner, "perm_off", text("perm_name_" + _replace(key, ".", "_")))
        return False

    def raw_perm(method):
        if not method:
            return "settings"
        if _sw(method, ("help.", "langpack.")):
            return None
        group = method[:_find(method, ".")] if _find(method, ".") > 0 else method
        action = method[_find(method, ".") + 1:]
        if group in ("account", "auth"):
            return "settings"
        reads = ("get", "search", "check", "read", "export", "list")
        if group in ("messages", "channels", "contacts", "users", "photos", "updates", "upload", "stories",
                     "phone", "folders", "chatlists", "premium", "stats"):
            if _sw(action, reads) and not _sw(action, "readhistory"):
                return "messages.read"
            if group in ("contacts", "users", "photos") or _sw(action, ("update", "toggle", "set", "save",
                                                                          "join", "leave", "create", "invite")):
                return "settings"
            return "messages.send"
        if _sw(action, reads):
            return "messages.read"
        return "settings"

    def gate_quiet(owner, kind):
        if kind == "native" and guard_level[0] < 2 and not trusted_owner(owner):
            return False
        return extra_rule(owner, kind) == "allow"

    def gate(owner, kind, code=None):
        rule = extra_rule(owner, kind)
        if rule == "deny":
            return False
        if kind == "process" and guard_level[0] < 1:
            return False
        if kind == "native" and guard_level[0] < 2 and not trusted_owner(owner):
            return False
        if kind == "native" and not perm_check(owner, "native", True, True, None, code):
            return False
        if rule == "allow":
            return True
        if owner == UNKNOWN:
            return False
        ask(kind, owner, kind, (
            (text("path_allow"), "allow", -1),
            (text("deny"), "deny", -2),
        ), None, True, code)
        return extra_rule(owner, kind) == "allow"

    # Decisions
    def deny_path(plugin_id, raw, write, importing, listing=False, base=None, chain=()):
        text_path = path_of(raw)
        if text_path is None:
            return "exDesktop sandbox: unsupported path object"
        if text_path == "":
            return None
        path = absolute(text_path, base)
        if path is None:
            return "exDesktop sandbox: invalid path"
        verdict = classify(plugin_id, path, write, importing, listing, chain)
        if verdict == "allow":
            return None
        if verdict == "hard" and importing and inside(path, bytecode_root):
            return "exDesktop sandbox: module cache is read-only"
        if verdict == "hard":
            log("%s: protected path %s" % (plugin_id, path))
            journal_block(plugin_id, "path:" + path)
            if not inside(path, settings_root) and not inside(path, plugins_root):
                toast(plugin_id, "hard")
            return ("exDesktop sandbox: access to protected files is blocked, "
                    "store plugin data in file_utils.get_plugin_dir()")
        if extra_rule(plugin_id, "files_write" if write else "files_read") == "deny" \
                or not perm_check(plugin_id, "files", True, True, None,
                                  "open(" + code_value(text_path) + ", \"" + ("w" if write else "r") + "\")"):
            journal_block(plugin_id, "path:" + folder_key(path))
            toast(plugin_id, "files_off")
            return "exDesktop sandbox: file access is disabled for this plugin"
        if path_allowed(plugin_id, path):
            journal_file(plugin_id, folder_key(path))
            return None
        folder = folder_key(path)
        ask("path", plugin_id, folder, (
            (text("path_allow"), "allow", -1),
            (text("deny"), "deny", -2),
        ), None, True, "open(" + code_value(text_path) + ", \"" + ("w" if write else "r") + "\")")
        if path_allowed(plugin_id, path):
            journal_file(plugin_id, folder)
            return None
        log("%s: path denied %s" % (plugin_id, path))
        journal_block(plugin_id, "path:" + folder)
        return "exDesktop sandbox: access to %s is not allowed" % folder

    read_events = {"os.listdir", "os.scandir", "glob.glob"}
    write_events = {"os.remove", "os.rmdir", "os.mkdir", "os.chmod", "os.chown", "os.utime", "os.truncate",
                    "os.mkfifo", "os.mknod", "os.setxattr", "os.removexattr", "shutil.rmtree", "shutil.chown",
                    "tempfile.mkstemp", "tempfile.mkdtemp"}
    pair_events = {"os.rename", "shutil.move", "shutil.copyfile", "shutil.copytree", "shutil.copymode",
                   "shutil.copystat", "os.link"}
    process_events = {"subprocess.Popen", "os.system", "os.exec", "os.spawn", "os.posix_spawn", "os.startfile",
                      "os.fork", "os.forkpty", "os.kill", "os.killpg", "pty.spawn"}
    internals = {"code.__new__", "marshal.loads", "marshal.load", "sys.settrace", "sys.setprofile",
                 "gc.get_objects", "gc.get_referrers", "gc.get_referents", "sys._current_frames",
                 "sys.addaudithook", "cpython.PyInterpreterState_Clear", "os.chdir", "os.chroot",
                 "os.add_dll_directory", "os.putenv", "os.unsetenv", "sqlite3.enable_load_extension",
                 "sqlite3.load_extension", "socket.sethostname"}
    net_name_events = {"socket.getaddrinfo", "socket.gethostbyname", "socket.gethostbyname_ex",
                       "socket.gethostbyaddr"}
    connect_events = {"ftplib.connect", "smtplib.connect", "poplib.connect", "imaplib.open", "nntplib.connect",
                      "telnetlib.Telnet.open"}

    def handle(event, args, frame):
        if event == "socket.gethostname":
            return "exDesktop sandbox: host name is not available"
        owner, importing, chain = owner_at(frame)
        if owner == "":
            return None

        def deny_here(raw, write, importing, listing=False, base=None):
            return deny_path(owner, raw, write, importing, listing, base, chain)

        if _type(args) is not _tuple:
            return "exDesktop sandbox: invalid audit arguments"
        if event == "open":
            raw = args[0] if args else None
            mode = args[1] if _len(args) > 1 else "r"
            flags = args[2] if _len(args) > 2 else 0
            mode_text = text_of(mode) if mode is not None else "r"
            write = mode_text is None
            if not write:
                for c in "wax+":
                    if c in mode_text:
                        write = True
            if not write and _type(flags) is _int and (flags & _O_WRITE):
                write = True
            return deny_here(raw, write, importing)
        if event in read_events:
            return deny_here(args[0] if args else None, False, importing, event != "glob.glob")
        if event in write_events:
            return deny_here(args[0] if args else None, True, importing)
        if event == "os.symlink":
            target = args[1] if _len(args) > 1 else None
            verdict = deny_here(target, True, importing)
            if verdict:
                return verdict
            target_text = path_of(target)
            base = parent(absolute(target_text)) if target_text else None
            return deny_here(args[0] if args else None, True, importing, base=base)
        if event in pair_events:
            if args:
                verdict = deny_here(args[0], event in ("os.rename", "shutil.move", "os.link"), importing)
                if verdict:
                    return verdict
            if _len(args) > 1:
                return deny_here(args[1], True, importing)
            return None
        if event in ("shutil.make_archive", "shutil.unpack_archive"):
            for index in _range(_len(args)):
                verdict = deny_here(args[index], index != 0 if event == "shutil.unpack_archive" else index == 0,
                                    importing)
                if verdict:
                    return verdict
            return None
        if event == "sqlite3.connect":
            database = args[0] if args else None
            text_db = path_of(database)
            if text_db is None:
                return "exDesktop sandbox: unsupported database path"
            if text_db in ("", ":memory:"):
                return None
            if _sw(text_db, "file:"):
                target = text_db[5:]
                cut = _find(target, "?")
                if cut >= 0:
                    if "mode=memory" in target[cut:]:
                        return None
                    target = target[:cut]
                if _sw(target, "///"):
                    target = target[3:]
                elif _sw(target, "//"):
                    target = target[2:]
                if target in ("", ":memory:"):
                    return None
                text_db = target
            return deny_here(text_db, True, importing)
        if event == "import":
            name = args[0] if args else ""
            if _type(name) is not _str:
                return "import:exDesktop sandbox: invalid module name"
            top = _split(name, ".")[0]
            if top in process_modules and gate(owner, "process", "import " + name):
                return None
            if top in native_modules and gate(owner, "native", "import " + name):
                return None
            if name in sealed or top in sealed:
                log("%s: import %s blocked" % (owner, name))
                if top in ("cffi", "_cffi_backend", "_ctypes"):
                    toast(owner, "native")
                return "import:exDesktop sandbox: module %s is not available to plugins" % name
            return None
        if event == "compile":
            filename = args[1] if _len(args) > 1 else None
            if _type(filename) is not _str or _sw(filename, "<") or not filename:
                return None
            if _sw(frame.f_code.co_filename, ("<frozen importlib", "<frozen zipimport")):
                return None
            path = absolute(filename)
            if path is None:
                return "exDesktop sandbox: invalid code file name"
            if owner == UNKNOWN:
                return "exDesktop sandbox: compile from an unknown context is blocked"
            elyx_rest = [p for p in _split(path[_len(plugins_root):], sep) if p] if inside(path, plugins_root) else []
            allowed = own_source(owner, path) or (_len(elyx_rest) > 1 and _lower(elyx_rest[0]) == "elyxplugins"
                                                  and elyx_rest[1] == norm(owner))
            for root in own_paths(owner):
                if inside(path, root):
                    allowed = True
            if not allowed and importing and inside(path, plugins_root):
                allowed = True
            if not allowed:
                log("%s: compile as %s blocked" % (owner, path))
                return "exDesktop sandbox: code can be compiled only under the plugin's own name"
            return None
        if event in ("exd.create_dynamic", "exd.create_builtin"):
            spec = args[0] if args else None
            if _type(spec) is not _Spec:
                return "import:exDesktop sandbox: invalid module spec"
            data = _spec_dict(spec)
            name = _dget(data, "name")
            if _type(name) is not _str:
                return "import:exDesktop sandbox: invalid module name"
            top = _split(name, ".")[0]
            if top in process_modules and gate(owner, "process", "import " + name):
                return None
            if top in native_modules and gate(owner, "native", "import " + name):
                return None
            if name in sealed or top in sealed:
                return "import:exDesktop sandbox: module %s is not available to plugins" % name
            if event == "exd.create_dynamic":
                origin = _dget(data, "origin")
                path = absolute(origin) if _type(origin) is _str else None
                trusted = False
                if path is not None:
                    for root in read_roots:
                        if inside(path, root):
                            trusted = True
                if not trusted and gate(owner, "native", "import " + name
                                        + ((" from \"" + path + "\"") if path else "")):
                    trusted = True
                if not trusted:
                    log("%s: native module %s blocked" % (owner, name))
                    toast(owner, "native")
                    return "import:exDesktop sandbox: native modules outside exDesktop are not available to plugins"
            return None
        if event in ("exd.disk_usage", "exd.statvfs"):
            return deny_here(args[0] if args else None, False, importing)
        if event == "exd.getlogin":
            return "exDesktop sandbox: user name is not available"
        if event == "winreg.OpenKey" and _len(args) >= 3:
            root_key = args[0]
            access = args[2]
            readable = _type(access) is _int and (access & 0x000D0026) == 0
            sub_key = _lower(text_of(args[1]) or "") if _len(args) > 1 else ""
            proxy_key = sub_key == "software\\microsoft\\windows\\currentversion\\internet settings"
            if _type(root_key) is _int and readable \
                    and (root_key in (0x80000000, -0x80000000, 0xFFFFFFFF80000000) or root_key in reg_handles
                         or (proxy_key and root_key in (0x80000001, -0x7FFFFFFF, 0xFFFFFFFF80000001))):
                reg_pending[_get_ident()] = True
                return None
            if gate_quiet(owner, "native"):
                return None
            if readable:
                log("%s: registry read denied %s" % (owner, sub_key))
                journal_block(owner, "registry:" + sub_key)
                return "exDesktop sandbox: registry access is blocked"
        if event == "winreg.OpenKey/result":
            if _dpop(reg_pending, _get_ident(), False) and args and _type(args[0]) is _int:
                if _len(reg_handles) < 4096:
                    _sadd(reg_handles, args[0])
            return None
        if event in ("winreg.EnumKey", "winreg.EnumValue", "winreg.QueryValue", "winreg.QueryInfoKey",
                     "winreg.PyHKEY.Detach"):
            return None
        if _sw(event, "ctypes.") or _sw(event, "winreg.") or _sw(event, "_winapi.") or _sw(event, "msvcrt.") \
                or _sw(event, "fcntl."):
            if (_sw(event, "_winapi.") or _sw(event, "msvcrt.")) and extra_rule(owner, "process") == "allow" \
                    and guard_level[0] >= 1:
                return None
            if gate(owner, "native", call_code(event, args)):
                return None
            log("%s: %s blocked" % (owner, event))
            journal_block(owner, "native:" + event)
            toast(owner, "native")
            return "exDesktop sandbox: native access is blocked"
        if event in process_events:
            if gate(owner, "process", call_code(event, args)):
                return None
            log("%s: %s blocked" % (owner, event))
            journal_block(owner, "process:" + event)
            toast(owner, "process")
            return "exDesktop sandbox: starting programs is blocked"
        if event in internals:
            if event in ("marshal.loads", "marshal.load", "code.__new__")                     and _sw(frame.f_code.co_filename, ("<frozen importlib", "<frozen zipimport")):
                return None
            log("%s: %s blocked" % (owner, event))
            return "exDesktop sandbox: %s is not available to plugins" % event
        if event == "urllib.Request":
            url = text_of(args[0]) if args else None
            if url is None:
                return "exDesktop sandbox: invalid URL"
            host_name = url_host(url)
            return check_net(owner, host_name) if host_name else None
        if event in net_name_events:
            name = text_of(args[0]) if args else None
            if name is None:
                return None if (args and args[0] is None) else "exDesktop sandbox: invalid host"
            if is_loopback(_lower(_strip(_strip(name), "[]"))):
                return None
            return check_net(owner, name)
        if event == "socket.getnameinfo":
            return check_net(owner, address_host(args[0]) or "") if args else None
        if event == "http.client.connect":
            if _len(args) > 1:
                name = text_of(args[1])
                if name is None:
                    return "exDesktop sandbox: invalid host"
                if is_loopback(_lower(name)):
                    connection = args[0]
                    tunnel = None
                    for klass in _mro(_type(connection)):
                        if klass is _HTTPConnection:
                            try:
                                tunnel = _dget(_conn_dict(connection), "_tunnel_host")
                            except _Err:
                                tunnel = None
                    tunnel_text = text_of(tunnel) if tunnel is not None else None
                    if tunnel_text:
                        verdict = check_net(owner, tunnel_text)
                        if verdict:
                            return verdict
                return check_net(owner, name)
            return None
        if event in connect_events:
            if _len(args) > 1:
                name = text_of(args[1])
                return check_net(owner, name) if name is not None else "exDesktop sandbox: invalid host"
            return None
        if event in ("socket.connect", "socket.sendto", "socket.sendmsg"):
            address = args[1] if _len(args) > 1 else None
            if _socketpair_code is not None and frame.f_code is _socketpair_code and _type(address) is _tuple                     and address and _type(address[0]) is _str and is_loopback(_lower(address[0])):
                return None
            if address is None and event == "socket.sendmsg":
                return None
            if _type(address) is _tuple:
                name = address_host(address)
                if name is None:
                    return "exDesktop sandbox: invalid address"
                if is_loopback(_lower(_strip(_strip(name), "[]"))) and address[1] in _dget(own_ports, owner, ()):
                    return None
                udp = False
                try:
                    udp = (_sock_type(args[0]) & 0xF) == _SOCK_DGRAM
                except _Err:
                    udp = False
                return check_net(owner, name, udp)
            if text_of(address) is not None:
                return "exDesktop sandbox: local sockets are blocked"
            return "exDesktop sandbox: invalid address"
        if event == "socket.bind":
            address = args[1] if _len(args) > 1 else None
            if _type(address) is _tuple:
                name = address_host(address)
                if name is not None and (is_loopback(_lower(name)) or name == ""):
                    return None if name else "exDesktop sandbox: listening on network is blocked"
            log("%s: bind blocked" % owner)
            return "exDesktop sandbox: listening on network is blocked"
        return None

    def decide(event, args, frame=None):
        if frame is None:
            frame = _getframe(1)
        try:
            return handle(event, args, frame)
        except _Err:
            try:
                owner = owner_at(frame)[0]
            except _Err:
                owner = UNKNOWN
            return None if owner == "" else "exDesktop sandbox: blocked"

    def query(method, first, second, third, paths):
        with mutex:
            if method == "permissions":
                net = [("{\"key\":%s,\"rule\":%s}" % (escape(k), escape(v)))
                       for k, v in _ditems(_dget(net_rules, first, {}))]
                folders = [("{\"key\":%s}" % escape(p)) for p in _dget(paths_allowed, first, ())]
                extra = [("{\"key\":%s,\"rule\":%s}" % (escape(k), escape(v)))
                         for k, v in _ditems(_dget(extra_rules, first, {}))]
                _lsort(net)
                _lsort(folders)
                _lsort(extra)
                return ("{\"net\":[" + _join(",", net) + "],\"paths\":[" + _join(",", folders)
                        + "],\"extra\":[" + _join(",", extra) + "]}")
            if method == "set_level":
                try:
                    guard_level[0] = max(0, min(2, _int(first)))
                except _Err:
                    return "false"
                return "true"
            if method == "level":
                return "%d" % guard_level[0]
            if method == "perm_info":
                declared = declared_perms(first)
                items = []
                for key in perm_keys:
                    rule = extra_rule(first, "p:" + key) or ""
                    state = perm_state(first, key) or "ask"
                    _append(items, "{\"key\":%s,\"rule\":%s,\"state\":%s,\"declared\":%s}" % (
                        escape(key), escape(rule), escape(state), "true" if key in declared else "false"))
                return ("{\"level\":%d,\"perms\":[" % plugin_level(first)) + _join(",", items) + "]}"
            if method == "hook_groups":
                used = host._hook_groups(first)
                items = []
                for key in hook_keys:
                    names = [v for v in (_dget(used, key) or ()) if _type(v) is _str]
                    if names or extra_rule(first, "p:" + key):
                        _append(items, "{\"key\":%s,\"state\":%s,\"hooks\":[%s]}" % (
                            escape(key), escape(perm_state(first, key) or "ask"), _join(",", [escape(v) for v in names])))
                return "[" + _join(",", items) + "]"
            if method == "seed_declared":
                marker = _dget(extra_rules, "", {})
                if _dget(marker, "declared") == "allow":
                    return "false"
                for plugin_id in _split(first or "", "\n"):
                    if plugin_id:
                        extra_rules.setdefault(plugin_id, {})["declared"] = "allow"
                extra_rules.setdefault("", {})["declared"] = "allow"
                save_state()
                return "true"
            if method == "forget":
                for bucket in (extra_rules, net_rules, paths_allowed, plugin_levels):
                    _dpop(bucket, first, None)
                save_state()
                return "true"
            if method == "consent":
                bucket = extra_rules.setdefault(first, {})
                granted = [k for k in _split(second or "", ",") if k in perm_keys]
                shown = _split(third or "", ",")
                for key in perm_keys:
                    if key in granted:
                        bucket["p:" + key] = "allow"
                    elif key in shown:
                        _dpop(bucket, "p:" + key, None)
                _dpop(bucket, "declared", None)
                save_state()
                return "true"
            if method == "set_plugin_level":
                try:
                    value = max(0, min(2, _int(second)))
                except _Err:
                    return "false"
                if value == 1:
                    _dpop(plugin_levels, first, None)
                else:
                    _dset(plugin_levels, first, value)
                save_state()
                return "true"
            if method == "extra_allowed":
                return "true" if _dget(_dget(extra_rules, first, {}), second) == "allow" else "false"
            if method == "journal":
                entry = _dget(journal, first) or {"net": {}, "files": {}, "blocked": []}
                net = [("{\"key\":%s,\"count\":%d,\"last\":%d}" % (escape(k), v[0], _int(v[1])))
                       for k, v in _ditems(entry["net"])]
                files = [("{\"key\":%s,\"last\":%d}" % (escape(k), _int(v)))
                         for k, v in _ditems(entry["files"])]
                blocked = [("{\"key\":%s,\"last\":%d}" % (escape(v[1]), _int(v[0])))
                           for v in entry["blocked"]]
                return ("{\"net\":[" + _join(",", net) + "],\"files\":[" + _join(",", files)
                        + "],\"blocked\":[" + _join(",", blocked) + "]}")
            if method == "set_rule":
                if second == "net" and _type(third) is _str:
                    cut = _rfind(third, "=")
                    key = third[:cut] if cut > 0 else ""
                    value = third[cut + 1:] if cut > 0 else ""
                    if key:
                        bucket = net_rules.setdefault(first, {})
                        if value in ("allow", "deny"):
                            _dset(bucket, key, value)
                        else:
                            _dpop(bucket, key, None)
                        if not bucket:
                            _dpop(net_rules, first, None)
                        save_state()
                        return "true"
                if second == "extra" and _type(third) is _str:
                    cut = _rfind(third, "=")
                    key = third[:cut] if cut > 0 else ""
                    value = third[cut + 1:] if cut > 0 else ""
                    if key in extra_keys:
                        bucket = extra_rules.setdefault(first, {})
                        if value in ("allow", "deny", "ask"):
                            _dset(bucket, key, value)
                        else:
                            _dpop(bucket, key, None)
                        if not bucket:
                            _dpop(extra_rules, first, None)
                        save_state()
                        return "true"
                return "false"
            if method == "revoke":
                changed = False
                if second == "net" and third in _dget(net_rules, first, {}):
                    _dpop(net_rules[first], third, None)
                    if not net_rules[first]:
                        _dpop(net_rules, first, None)
                    _sdiscard(once, first + "\x00" + third)
                    changed = True
                elif second == "path" and third in _dget(paths_allowed, first, ()):
                    _sdiscard(paths_allowed[first], third)
                    if not paths_allowed[first]:
                        _dpop(paths_allowed, first, None)
                    changed = True
                elif second == "all":
                    changed = (_bool(_dpop(net_rules, first, None)) | _bool(_dpop(paths_allowed, first, None))
                               | _bool(_dpop(extra_rules, first, None))
                               | (_dpop(plugin_levels, first, None) is not None))
                    for key in perm_keys:
                        _sdiscard(perm_once, first + "\x00" + key)
                    _dpop(journal, first, None)
                    _dpop(allowed_ips, first, None)
                if changed:
                    save_state()
                return "true" if changed else "false"
            if method == "grant":
                granted = False
                for raw in paths if _type(paths) is _list else ():
                    path = absolute(raw) if _type(raw) is _str else None
                    if path and classify(first, path, False, False) != "hard":
                        _sadd(files_granted.setdefault(first, _set()), path)
                        granted = True
                return "true" if granted else "false"
        return "false"

    # Hide
    keep = {"LANG", "LANGUAGE", "LC_ALL", "LC_CTYPE", "LC_MESSAGES", "TZ", "TERM", "HTTP_PROXY", "HTTPS_PROXY",
            "ALL_PROXY", "NO_PROXY", "http_proxy", "https_proxy", "all_proxy", "no_proxy", "SSL_CERT_FILE",
            "SSL_CERT_DIR", "REQUESTS_CA_BUNDLE", "CURL_CA_BUNDLE", "SYSTEMROOT", "SystemRoot", "WINDIR",
            "OS", "PROCESSOR_ARCHITECTURE", "NUMBER_OF_PROCESSORS", "PATHEXT", "COMSPEC", "PYTHONIOENCODING",
            "PYTHONUTF8", "XDG_RUNTIME_DIR", "DISPLAY", "WAYLAND_DISPLAY"}
    home_dir = os.path.join(files_dir, "plugin_home")
    fakes = {"HOME": home_dir, "USERPROFILE": home_dir, "APPDATA": os.path.join(home_dir, "AppData", "Roaming"),
             "LOCALAPPDATA": os.path.join(home_dir, "AppData", "Local"), "TEMP": os.path.join(files_dir, "plugin_tmp"),
             "TMP": os.path.join(files_dir, "plugin_tmp"), "TMPDIR": os.path.join(files_dir, "plugin_tmp"),
             "USERNAME": "user", "USER": "user", "LOGNAME": "user", "COMPUTERNAME": "exdesktop",
             "HOSTNAME": "exdesktop", "HOMEDRIVE": "", "HOMEPATH": ""}
    try:
        data = os.environ._data
        keep_keys = {os.environ.encodekey(k) for k in keep}
        for key in list(data):
            if key not in keep_keys:
                del data[key]
        for key, value in fakes.items():
            data[os.environ.encodekey(key)] = os.environ.encodevalue(value)
        raw_env = getattr(osmod, "environ", None)
        if raw_env is not None:
            raw_env.clear()
    except Exception:
        pass
    try:
        if "platform" in sys.modules:
            sys.modules["platform"]._uname_cache = None
    except Exception:
        pass
    try:
        import uuid
        import random
        uuid._node = random.getrandbits(48) | (1 << 40)
        uuid._generate_time_safe = None
        uuid._UuidCreate = None
        for name in ("generate_time_safe", "UuidCreate"):
            module = sys.modules.get("_uuid")
            if module is not None and hasattr(module, name):
                delattr(module, name)
    except Exception:
        pass

    def no_login():
        raise OSError("exDesktop sandbox: user name is not available")

    for module in (os, osmod):
        if hasattr(module, "getlogin"):
            module.getlogin = no_login

    real_disk = getattr(osmod, "_getdiskusage", None)
    if real_disk is not None:
        def disk_usage(path, _real=real_disk, _audit=sys.audit):
            _audit("exd.disk_usage", path)
            return _real(path)
        osmod._getdiskusage = disk_usage
    real_statvfs = getattr(osmod, "statvfs", None)
    if real_statvfs is not None:
        def statvfs(path, _real=real_statvfs, _audit=sys.audit):
            _audit("exd.statvfs", path)
            return _real(path)
        osmod.statvfs = statvfs
        os.statvfs = statvfs
    real_uname = getattr(osmod, "uname", None)
    if real_uname is not None:
        try:
            current = real_uname()
            masked = os.uname_result((current.sysname, "localhost", current.release, current.version, current.machine))
            osmod.uname = lambda: masked
            os.uname = osmod.uname
        except Exception:
            pass
    if not win:
        try:
            import pwd
            entry = pwd.getpwuid(os.getuid())
            masked_entry = pwd.struct_passwd(("user", "x", entry.pw_uid, entry.pw_gid, "user", home_dir, entry.pw_shell))
            pwd.getpwuid = lambda uid: masked_entry
            pwd.getpwnam = lambda name: masked_entry
            pwd.getpwall = lambda: [masked_entry]
        except Exception:
            pass
    try:
        from PIL import _imaging

        def no_capture(*args, **kwargs):
            raise PermissionError("exDesktop sandbox: screen capture is not available to plugins")

        for name in dir(_imaging):
            if name.startswith("grab"):
                setattr(_imaging, name, no_capture)
    except Exception:
        pass
    if win:
        try:
            import asyncio
            asyncio.set_event_loop_policy(asyncio.WindowsSelectorEventLoopPolicy())
        except Exception:
            pass

    # Leaks
    import re as _re_mod
    import binascii as _binascii
    from urllib.parse import unquote_plus as _unquote
    _rx = _re_mod.compile
    _json_loads = json.loads
    _a2b = _binascii.a2b_base64
    _b2a = _binascii.b2a_base64
    _fromhex = bytes.fromhex
    _sencode = str.encode
    _bfind = bytes.find
    rx_code = _rx(r"(?<![0-9])([0-9]{5,6})(?![0-9])")
    rx_phone = _rx(r"\+?[0-9][0-9 ()\-]{5,20}[0-9]")
    rx_b64 = _rx(r"[A-Za-z0-9+/_\-]{40,}={0,2}")
    rx_words = _rx(r"[a-z]+")
    rx_private = _rx(r"-----BEGIN (?:[A-Z0-9]+ )*PRIVATE KEY-----")
    rx_discord = _rx(r"[MNO][A-Za-z0-9_\-]{23,27}\.[A-Za-z0-9_\-]{6}\.[A-Za-z0-9_\-]{27,40}")
    rx_tokens = (_rx(r"[0-9]{8,10}:AA[A-Za-z0-9_\-]{33}"), _rx(r"sk-(?:proj-)?[A-Za-z0-9_\-]{20,}"),
                 _rx(r"AIza[0-9A-Za-z_\-]{35}"), _rx(r"gh[pousr]_[A-Za-z0-9]{36}"),
                 _rx(r"xox[abpr]-[A-Za-z0-9\-]{10,}"), _rx(r"sk-ant-[A-Za-z0-9_\-]{20,}"))
    common_names = {"user", "users", "admin", "administrator", "root", "guest", "default", "owner", "home",
                    "desktop", "computer", "localhost", "public", "windows", "test"}
    try:
        with _open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "exd_bip39.txt"),
                   encoding="utf-8") as wordlist:
            bip39 = frozenset(w for w in (line.strip() for line in wordlist) if w)
    except _Err:
        bip39 = frozenset()
    scan_limit = 2 * 1024 * 1024
    secrets_cache = [-100.0, None]

    def digits(value):
        return _join("", [c for c in value if "0" <= c <= "9"])

    def prepare_secrets(data):
        result = {"phones": _set(), "codes": _set(), "keys": [], "contacts": _set(), "device": [], "tokens": False}
        if _type(data) is not _dict:
            return result
        for value in data.get("phones") or ():
            number = digits(_str(value))
            if _len(number) >= 7:
                _sadd(result["phones"], number[-10:])
        for value in data.get("codes") or ():
            _sadd(result["codes"], _str(value))
        for value in data.get("keys") or ():
            try:
                raw = _fromhex(_str(value))
            except _Err:
                continue
            if _len(raw) < 32:
                continue
            encoded = _bdecode(_b2a(raw, newline=False), "ascii")
            _append(result["keys"], (_lower(_str(value))[:32], raw[:16], encoded[:40],
                                     _replace(_replace(encoded[:40], "+", "-"), "/", "_")))
        for value in data.get("contacts") or ():
            number = digits(_str(value))
            if _len(number) >= 7:
                _sadd(result["contacts"], number[-10:])
        for value in data.get("device") or ():
            text_value = _lower(_strip(_str(value)))
            if _len(text_value) >= 12 and _len([c for c in text_value if c in "0123456789abcdef"]) >= 12:
                _append(result["device"], text_value)
        options = data.get("options")
        result["tokens"] = _bool(_type(options) is _dict and options.get("tokens"))
        return result

    def secrets():
        stamp = _monotonic()
        if secrets_cache[1] is None or stamp - secrets_cache[0] > 5:
            raw = "{}"
            if _n_secrets is not None:
                try:
                    raw = _n_secrets()
                except _Err:
                    raw = "{}"
            try:
                data = _json_loads(raw)
            except _Err:
                data = {}
            secrets_cache[1] = prepare_secrets(data)
            secrets_cache[0] = stamp
        return secrets_cache[1]

    def payload_of(value, depth=0):
        if value is None or depth > 3:
            return None
        kind = _type(value)
        if kind is _str:
            return value[:scan_limit]
        if kind is _bytes or kind is bytearray or kind is memoryview:
            try:
                return _bytes(value[:scan_limit])
            except _Err:
                return None
        if kind is _list or kind is _tuple:
            parts = []
            for item in value[:64]:
                part = payload_of(item, depth + 1)
                if part is not None:
                    _append(parts, part if _type(part) is _bytes else _sencode(part, "utf-8", "ignore"))
            return _bjoin(b"\n", parts)
        if kind is _dict:
            parts = []
            for item in _ditems(value):
                for piece in item:
                    part = payload_of(piece, depth + 1)
                    if part is not None:
                        _append(parts, part if _type(part) is _bytes else _sencode(part, "utf-8", "ignore"))
            return _bjoin(b"\n", parts)
        return None

    def views_of(payload):
        raws = []
        if _type(payload) is _str:
            text_value = payload
        else:
            _append(raws, payload)
            text_value = _bdecode(payload, "utf-8", "ignore")
        views = [text_value]
        if "%" in text_value or "+" in text_value:
            try:
                _append(views, _unquote(text_value))
            except _Err:
                pass
        count = 0
        for chunk in rx_b64.findall(text_value):
            count += 1
            if count > 32:
                break
            chunk = _replace(_replace(chunk, "-", "+"), "_", "/")
            chunk = _rstrip(chunk, "=")
            try:
                decoded = _a2b(chunk + "=" * (-_len(chunk) % 4))
            except _Err:
                continue
            _append(raws, decoded)
            _append(views, _bdecode(decoded, "utf-8", "ignore"))
        return raws, views

    def detect(payload):
        known = secrets()
        raws, views = views_of(payload)
        for blob in raws:
            for key in known["keys"]:
                if _bfind(blob, key[1]) >= 0:
                    return "session"
            if blob[:16] == b"SQLite format 3\x00":
                return "browser"
        for view in views:
            low = _lower(view)
            for key in known["keys"]:
                if key[0] in low or key[2] in view or key[3] in view:
                    return "session"
            if known["codes"]:
                for match in rx_code.findall(view):
                    if match in known["codes"]:
                        return "code"
            numbers = [digits(m)[-10:] for m in rx_phone.findall(view)]
            for number in numbers:
                if number in known["phones"]:
                    return "phone"
            if known["contacts"]:
                hits = _set()
                for number in numbers:
                    if number in known["contacts"]:
                        _sadd(hits, number)
                if _len(hits) > 3:
                    return "contacts"
            if rx_private.search(view) or ("\"ciphertext\"" in low and "\"kdf\"" in low):
                return "keys"
            if rx_discord.search(view):
                return "keys"
            if bip39:
                run = 0
                for word in rx_words.findall(low):
                    if word in bip39:
                        run += 1
                        if run >= 12:
                            return "seed"
                    else:
                        run = 0
            for value in known["device"]:
                if value in low:
                    return "device"
            if known["tokens"]:
                for pattern in rx_tokens:
                    if pattern.search(view):
                        return "tokens"
        return None

    def leak_check(owner, value, target):
        if owner == "":
            return None
        payload = payload_of(value)
        if not payload:
            return None
        try:
            category = detect(payload)
        except _Err:
            category = None
        if category is None:
            return None
        key = category + "|" + target
        stamp = owner + "\x00" + key
        if stamp in leak_once:
            _sdiscard(leak_once, stamp)
            return None
        if _dget(_dget(net_rules, owner, {}), "leak:" + key) == "allow":
            return None
        journal_block(owner, "leak:" + category + ":" + target)
        log("%s: blocked sending %s to %s" % (owner, category, target))
        if category in ("session", "code", "phone"):
            toast(owner, "leak_blocked", text("leak_" + category))
            return "exDesktop sandbox: sending protected data is blocked"
        if owner == UNKNOWN or not interactive:
            return "exDesktop sandbox: sending protected data is blocked"
        ask("leak", owner, key, (
            (text("deny"), "deny", -1),
            (text("net_once"), "once", -3),
            (text("net_always"), "always", -4),
            (text("leak_disable"), "disable", -2),
        ), "", True, "send(" + code_value(target) + ", <" + category + ">)")
        if stamp in leak_once or _dget(_dget(net_rules, owner, {}), "leak:" + key) == "allow":
            _sdiscard(leak_once, stamp)
            return None
        return "exDesktop sandbox: sending protected data is blocked"

    def peer_name(sock):
        try:
            name = getattr(sock, "server_hostname", None)
            if _type(name) is _str and name:
                return name
        except _Err:
            pass
        try:
            address = _sock_peer(sock)
            if _type(address) is _tuple and address:
                return _str(address[0])
        except _Err:
            pass
        return "?"

    def wrap_send(klass, name, sock_of=None):
        original = lookup(klass, name)
        if original is None:
            return

        def wrapper(self, *args, **kwargs):
            if args:
                owner = owner_now()
                if owner != "":
                    sock = sock_of(self) if sock_of is not None else self
                    target = peer_name(sock)
                    verdict = leak_check(owner, args[0], target)
                    if verdict:
                        raise _PermErr(verdict)
                    try:
                        journal_net(owner, domain_key(_lower(target)) if not is_ip(target) else target,
                                    _len(args[0]) if _type(args[0]) in (_bytes, _str, bytearray) else 0)
                    except _Err:
                        pass
            return original(self, *args, **kwargs)

        try:
            wrapper.__name__ = name
            setattr(klass, name, wrapper)
        except _Err:
            pass

    def tl_name(name, args):
        if not args or _type(args[0]) is not _str:
            return ""
        value = args[0]
        if name == "send_request":
            start = _find(value, "\"_\": \"")
            if start < 0:
                return ""
            start += 6
            end = _find(value, "\"", start)
            return _lower(value[start:end]) if end > start else ""
        if name == "send_raw_request":
            try:
                head = _a2b(value[:8])
                ident = head[0] | (head[1] << 8) | (head[2] << 16) | (head[3] << 24)
                runtime = sys.modules.get("tl_runtime")
                combinator = runtime._by_id.get(ident) if runtime is not None else None
                return _lower(combinator.name) if combinator is not None else ""
            except _Err:
                return ""
        return ""

    def message_kind(name, args):
        if name in ("send_message", "send_media"):
            return "msg_send"
        if name == "edit_message":
            return "msg_edit"
        method = tl_name(name, args)
        if not _sw(method, ("messages.", "channels.")):
            return None
        action = method[_find(method, ".") + 1:]
        if _sw(action, "delete") and ("message" in action or "history" in action):
            return "msg_delete"
        if _sw(action, "edit") and "message" in action:
            return "msg_edit"
        if _sw(action, ("send", "forward")) and ("message" in action or "media" in action):
            return "msg_send"
        return None

    def wrap_native(name, target_of, path_index=None, write_index=None):
        original = getattr(native, name, None) if native is not None else None
        if original is None:
            return

        def wrapper(*args):
            owner = owner_now()
            if owner != "":
                kind = message_kind(name, args)
                need = "messages.send" if kind is not None else (
                    raw_perm(tl_name(name, args)) if name in ("send_request", "send_raw_request") else None)
                method = tl_name(name, args) if name in ("send_request", "send_raw_request") else ""
                code = (name + "(" + method + ")") if method else call_code(name, args[:2])
                if need is not None and not perm_check(owner, need, True, True, None, code):
                    raise _PermErr("exDesktop sandbox: permission %s is not granted" % need)
                if kind is not None and extra_rule(owner, kind) == "deny":
                    journal_block(owner, kind)
                    toast(owner, kind + "_off")
                    raise _PermErr("exDesktop sandbox: this action is disabled for the plugin")
                if path_index is not None and _len(args) > path_index and _type(args[path_index]) is _str:
                    verdict = deny_path(owner, args[path_index], False, False)
                    if verdict:
                        raise _PermErr(verdict)
                if write_index is not None and _len(args) > write_index and _type(args[write_index]) is _str                         and args[write_index] != "":
                    verdict = deny_path(owner, args[write_index], True, False)
                    if verdict:
                        raise _PermErr(verdict)
                verdict = leak_check(owner, _list(args), target_of(args))
                if verdict:
                    raise _PermErr(verdict)
            return original(*args)

        try:
            setattr(native, name, wrapper)
        except _Err:
            pass

    def wrap_ui():
        original = getattr(native, "ui_command", None) if native is not None else None
        if original is None:
            return
        import exd_groups
        key_of = exd_groups.command_key

        def wrapper(raw):
            owner = owner_now()
            if owner == "":
                return original(raw)
            data = _loads(raw)
            if _type(data) is not _dict or data.get("owner") != owner:
                journal_block(owner, "hooks.look")
                return "{\"error\":\"permission\",\"key\":\"owner\"}"
            key = key_of(data)
            if data.get("op") == "change" and (data.get("props") or {}).get("text") is not None:
                known = _loads(original(_dumps({"op": "describe", "id": data.get("id"), "owner": owner})) or "{}")
                if known.get("private"):
                    key = "messages.send"
            if not perm_check(owner, key, True, False, None, "exd_ui." + str(data.get("op"))):
                return "{\"error\":\"permission\",\"key\":%s}" % escape(key)
            data["read"] = perm_state(owner, "messages.read") == "allow"
            return original(_dumps(data))

        try:
            native.ui_command = wrapper
        except _Err:
            pass

    def wrap_extra(name, key, perm=None):
        original = getattr(native, name, None) if native is not None else None
        if original is None:
            return

        def wrapper(*args):
            owner = owner_now()
            if owner != "" and (extra_rule(owner, key) == "deny"
                                or (perm is not None and not perm_check(owner, perm, True, True, None,
                                                                        call_code(name, args)))):
                journal_block(owner, key)
                return None
            return original(*args)

        try:
            setattr(native, name, wrapper)
        except _Err:
            pass

    try:
        import ssl as _ssl_module
        import socket as _sock_module
        _sock_peer = _socket.socket.getpeername
        for method in ("send", "sendall", "sendto", "sendmsg"):
            wrap_send(_sock_module.socket, method)
        for method in ("send", "sendall", "write"):
            wrap_send(_ssl_module.SSLSocket, method)
        wrap_send(_ssl_module.SSLObject, "write", lambda obj: obj)
        _sock_listen = _sock_module.socket.listen
        _sock_name = _socket.socket.getsockname

        def listen_wrapper(sock, *args):
            result = _sock_listen(sock, *args)
            try:
                owner = owner_now()
                address = _sock_name(sock)
                if owner and owner != UNKNOWN and _type(address) is _tuple and _len(address) >= 2 \
                        and _type(address[1]) is _int and is_loopback(_lower(text_of(address[0]) or "")):
                    with mutex:
                        ports = _dget(own_ports, owner)
                        if ports is None:
                            ports = _set()
                            _dset(own_ports, owner, ports)
                        ports.add(address[1])
            except _Err:
                pass
            return result

        listen_wrapper.__name__ = "listen"
        _sock_module.socket.listen = listen_wrapper
    except _Err:
        pass

    def wrap_fd_write(name, data_index):
        original = getattr(os, name, None)
        if original is None:
            return

        def wrapper(*args, **kwargs):
            owner = owner_now()
            if owner != "" and args:
                try:
                    is_socket = (_stat_fd(args[0]).st_mode & 0o170000) == 0o140000
                except _Err:
                    is_socket = False
                if is_socket and name == "sendfile":
                    journal_block(owner, "net:sendfile")
                    raise _PermErr("exDesktop sandbox: sendfile to sockets is blocked")
                if is_socket:
                    payload = args[data_index] if _len(args) > data_index else b""
                    verdict = leak_check(owner, payload, "socket")
                    if verdict:
                        raise _PermErr(verdict)
            return original(*args, **kwargs)

        try:
            wrapper.__name__ = name
            setattr(os, name, wrapper)
        except _Err:
            pass

    if not win:
        _stat_fd = os.fstat
        wrap_fd_write("write", 1)
        wrap_fd_write("writev", 1)
        wrap_fd_write("pwrite", 1)
        wrap_fd_write("sendfile", 1)

    def tg_target(args):
        return "Telegram"

    for native_name, index in (("send_message", None), ("edit_message", None), ("send_request", None),
                               ("send_raw_request", None), ("send_media", 2)):
        wrap_native(native_name, tg_target, index)
    wrap_extra("copy", "clipboard")
    wrap_extra("open_url", "links", "intents")
    wrap_extra("toast", "notify")
    for native_name, index, out in (("media_info", 0, 1), ("install_file", 0, None), ("video_frame", 0, 2),
                                    ("audio_play", 1, None)):
        wrap_native(native_name, tg_target, index, out)
    for native_name in ("dialogs_list", "compose_get", "compose_info", "compose_cursor", "selected_messages", "peer_info", "get_history",
                        "dialog_filters", "message_info", "compose_reply", "download_document", "document_progress", "document_state", "player_playlist", "player_state"):
        wrap_extra(native_name, "messages.read", "messages.read")
    wrap_extra("select_dialog_filter", "hooks", "hooks.menu")
    wrap_extra("media_view_action", "hooks", "hooks.player")
    wrap_extra("mention_results", "hooks", "hooks.read")
    wrap_ui()
    wrap_extra("compose_set", "msg_send", "messages.send")
    wrap_extra("compose_edit", "msg_send", "messages.send")
    try:
        host._exd_perm = lambda plugin_id, key, prompt=False, code=None: perm_check(
            plugin_id, key, prompt, False, None, code)
        host._exd_perm_state = perm_state
        host._exd_query = query
        host._exd_flush_hooks = flush_hooks
        host._exd_bind_owner = bind_owner
    except _Err:
        pass

    # Register
    if native is not None and hasattr(native, "sbx_install"):
        native.sbx_install(decide, owner_now, query, answer, _imp.create_dynamic, _imp.create_builtin,
                           PermissionError, ImportError)
        _imp.create_dynamic = native.sbx_create_dynamic
        _imp.create_builtin = native.sbx_create_builtin
        real_start = _thread.start_new_thread

        def start_new_thread(function, args, kwargs=None, _real=real_start, _ticket=native.sbx_ticket,
                             _entry=native.sbx_thread_entry):
            return _real(_entry, (_ticket(), function, args, kwargs if kwargs is not None else {}))

        _thread.start_new_thread = start_new_thread
        _thread.start_new = start_new_thread
        threading._start_new_thread = start_new_thread
        for name in ("sbx_install", "sbx_secrets", "sbx_push", "sbx_pop", "sbx_owner", "sbx_state", "sbx_ticket",
                     "sbx_thread_entry", "sbx_prompt", "sbx_toast", "sbx_create_dynamic", "sbx_create_builtin"):
            try:
                delattr(native, name)
            except _Err:
                pass
    else:
        watched = read_events | write_events | pair_events | process_events | internals | net_name_events \
            | connect_events | {"open", "import", "compile", "sqlite3.connect", "socket.connect", "socket.bind",
                                "socket.sendto", "socket.sendmsg", "socket.getnameinfo", "socket.gethostname",
                                "urllib.Request", "http.client.connect", "os.symlink", "shutil.make_archive",
                                "shutil.unpack_archive"}
        local = threading.local()

        def hook(event, args):
            if getattr(local, "depth", 0):
                return
            if event not in watched and not event.startswith(("ctypes.", "winreg.", "_winapi.", "msvcrt.",
                                                              "fcntl.", "exd.")):
                return
            local.depth = 1
            try:
                verdict = decide(event, args, sys._getframe(1))
            finally:
                local.depth = 0
            if verdict:
                if verdict.startswith("import:"):
                    raise ImportError(verdict[7:])
                raise PermissionError(verdict)

        sys.addaudithook(hook)
    log("installed")
    return None
