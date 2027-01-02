import ast
import dis
import importlib.util
import json
import os
import re
import sys

import _compat
import metadata_parser

# Settings

JAVA_ROOTS = ("org.", "com.", "android.", "androidx.", "java.", "javax.", "dalvik.", "de.robv.", "kotlin.", "me.")
SDK_MODULES = {"client_utils", "android_utils", "hook_utils", "base_plugin", "ui.settings", "ui.bulletin",
               "ui.alert", "ui.dialogs", "ui.webapp", "markdown_utils", "file_utils", "log_utils",
               "text_formatting", "plugin_settings", "intents", "extera_utils", "extera_utils.classes"}
EXCLUDED = ("android.os.Vibrator", "android.os.VibrationEffect", "android.os.VibratorManager",
            "android.hardware", "android.os.PowerManager", "android.app.NotificationChannel",
            "android.app.PendingIntent", "android.appwidget", "android.app.ActivityManager",
            "android.content.pm", "android.service", "android.telephony", "android.location",
            "android.media.projection", "android.accessibilityservice", "android.nfc", "android.bluetooth",
            "android.app.job", "android.app.AlarmManager", "android.os.Process", "android.provider.Settings",
            "com.exteragram.messenger.utils.system.VibratorUtils",
            "org.telegram.ui.bots.BotWebViewVibrationEffect")
EXCLUDED_MEMBERS = {("AndroidUtilities", "vibrate"), ("AndroidUtilities", "vibrateCursor"),
                    ("AndroidUtilities", "vibrateEffect"), ("View", "performHapticFeedback")}
CALLBACKS = ("create_settings", "on_send_message_hook", "on_update_hook", "on_updates_hook",
             "pre_request_hook", "post_request_hook", "on_app_event")
DEFAULT_RATES = {"menu": 0.86, "virtual": 0.45, "shim": 0.2, "unknown": 0.0}
SOLID = 0.9
API_PENALTY = 0.1
DEX_CAP = 20
MIN_SAMPLES = 2
DEX_RX = re.compile(r"\b(?:InMemoryDexClassLoader|DexClassLoader|PathClassLoader)\b")
REQUIREMENTS_RX = re.compile(r"^__requirements__\s*=\s*(.+)$", re.M)
TABLE = None
FIND_CLASS = ("find_class", "jclass", "JClass", "autoclass", "forName", "findClass")


EXCLUDED_SHORT = {"BotWebViewVibrationEffect", "VibratorUtils", "Vibrator", "VibrationEffect", "VibratorManager",
                  "HapticFeedbackConstants"}


def _excluded(name):
    if _short(name) in EXCLUDED_SHORT or name.replace("$", ".").split(".")[-2:-1] == ["BotWebViewVibrationEffect"]:
        return True
    return any(name == key or name.startswith(key + ".") or name.startswith(key + "$") for key in EXCLUDED)


def _short(name):
    return name.replace("$", ".").rsplit(".", 1)[-1]


# Resolve

class _Probe:
    def __init__(self):
        self.hits = 0


def _resolve_class(fullname, depth=0):
    import exd_java
    module, _, short = fullname.rpartition(".")
    value = _compat.SHIMS.get(module, {}).get(short)
    if value is None:
        value = exd_java.lookup(fullname)
    if value is None and module and depth < 3:
        outer_module, _, outer = module.rpartition(".")
        value = _compat.SHIMS.get(outer_module, {}).get(outer + "$" + short)
        if value is None:
            value = exd_java.lookup(module + "$" + short)
        if value is None:
            parent = _resolve_class(module, depth + 1)
            if parent is not None and _has_member(parent, short):
                value = getattr(parent, short)
    if value is None:
        return None
    if isinstance(value, exd_java.JavaClassInfo):
        value = value._class
    klass = value if isinstance(value, type) else type(value)
    if any(base.__dict__.get("_exd_stub") for base in getattr(klass, "__mro__", ())):
        return None
    return value


def _is_empty(func):
    func = getattr(func, "__func__", func)
    code = getattr(func, "__code__", None)
    if code is None or code.co_names or code.co_freevars:
        return False
    ops = [i for i in dis.get_instructions(code) if i.opname not in ("RESUME", "NOP", "CACHE")]
    if len(ops) == 1 and ops[0].opname == "RETURN_CONST":
        return ops[0].argval is None
    if len(ops) == 2 and ops[0].opname == "LOAD_CONST" and ops[1].opname == "RETURN_VALUE":
        return ops[0].argval is None
    return False


_probe = _Probe()


def _has_member(value, member):
    if value is None:
        return False
    _probe.hits = 0
    try:
        result = getattr(value, member)
    except Exception:
        return False
    if _probe.hits:
        return False
    if isinstance(result, _compat.AndroidClass) and not isinstance(result, getattr(_compat, "_Context", ())):
        return False
    if isinstance(result, type) and type(result) is getattr(_compat, "ClassMeta", None) and len(result.__dict__) <= 4:
        return False
    if callable(result) and not isinstance(result, type) and _is_empty(result):
        return False
    return True


def _sdk_has(module, name):
    try:
        mod = __import__(module, fromlist=["x"])
    except Exception:
        return False
    value = vars(mod).get(name)
    if value is None:
        return False
    if isinstance(value, _compat.AndroidClass):
        return False
    return not (callable(value) and not isinstance(value, type) and _is_empty(value))


def _hook_supported(fullname, method):
    import base_plugin
    short = _short(fullname)
    if (short, method) in base_plugin._VIRTUAL_HOOKS:
        return True
    if _excluded(fullname):
        return None
    cls = _resolve_class(fullname)
    if cls is None:
        return False
    if method == "<init>":
        return isinstance(cls, type)
    target = cls if isinstance(cls, type) else type(cls)
    for base in getattr(target, "__mro__", ()):
        if method in base.__dict__:
            return not _is_empty(base.__dict__[method])
    return False


# Parse

def _string(node):
    if isinstance(node, ast.Constant) and isinstance(node.value, str):
        return node.value
    return None


def _call_name(call):
    func = call.func
    return func.id if isinstance(func, ast.Name) else (func.attr if isinstance(func, ast.Attribute) else "")


def _chain_root(node):
    names = []
    while isinstance(node, ast.Attribute):
        names.append(node.attr)
        node = node.value
    if isinstance(node, ast.Call):
        inner = node.func
        if isinstance(inner, ast.Attribute) and inner.attr in ("getInstance", "getInstanceForAccount"):
            return _chain_root(inner.value)[0], list(reversed(names))
        return None, list(reversed(names))
    if isinstance(node, ast.Name):
        return node.id, list(reversed(names))
    return None, list(reversed(names))


def _desktop_test(node):
    negate = False
    while isinstance(node, ast.UnaryOp) and isinstance(node.op, ast.Not):
        negate = not negate
        node = node.operand
    name = node.id if isinstance(node, ast.Name) else (
        node.attr if isinstance(node, ast.Attribute) else (
            _call_name(node) if isinstance(node, ast.Call) else ""))
    if name.lstrip("_").upper() in ("IS_DESKTOP", "DESKTOP", "IS_EXDESKTOP", "EXDESKTOP") \
            or name in ("is_desktop", "is_exdesktop"):
        return not negate
    if isinstance(node, ast.Compare) and len(node.ops) == 1 and len(node.comparators) == 1:
        left, right = node.left, node.comparators[0]
        if isinstance(left, ast.Name) and left.id.upper() == "PLATFORM" and isinstance(right, ast.Constant):
            if isinstance(node.ops[0], ast.Eq) and right.value == "android":
                return negate
            if isinstance(node.ops[0], ast.NotEq) and right.value == "android":
                return not negate
    return None


class _DesktopBranches(ast.NodeTransformer):
    def visit_If(self, node):
        self.generic_visit(node)
        branch = _desktop_test(node.test)
        if branch is None:
            return node
        kept = node.body if branch else node.orelse
        return kept or [ast.Pass()]

    def visit_IfExp(self, node):
        self.generic_visit(node)
        branch = _desktop_test(node.test)
        if branch is None:
            return node
        return node.body if branch else node.orelse


class _Scan:
    def __init__(self):
        self.bound = {}
        self.refs = set()
        self.hooks = []
        self.globals = {}
        self.callbacks = set()
        self.functions = {}
        self.calls = {}
        self.menus = 0
        self.modules = set()
        self.dex = False
        self.requirements = ''
        self.request_hooks = set()

    def class_of(self, node):
        if isinstance(node, ast.Name):
            info = self.bound.get(node.id)
            return info[1] if info and info[0] == "java" else None
        if isinstance(node, ast.Call):
            name = _call_name(node)
            if name in FIND_CLASS and node.args:
                value = _string(node.args[0])
                if value and value.startswith(JAVA_ROOTS):
                    return value
            if name == "getClass" and isinstance(node.func, ast.Attribute):
                return self.class_of(node.func.value)
        if isinstance(node, ast.Attribute):
            if node.attr in ("_class", "class_", "klass", "TYPE"):
                return self.class_of(node.value)
            root = self.class_of(node.value)
            if root and node.attr[:1].isupper():
                return root + "$" + node.attr
        return None

    def method_target(self, node):
        if isinstance(node, ast.Call):
            name = _call_name(node)
            if name in ("getDeclaredMethod", "getMethod", "findMethodExact", "findMethodBestMatch") \
                    and isinstance(node.func, ast.Attribute):
                if name.startswith("find"):
                    if len(node.args) >= 2:
                        return self.class_of(node.args[0]), _string(node.args[1])
                    return None, None
                return self.class_of(node.func.value), _string(node.args[0]) if node.args else None
            if name in ("getDeclaredConstructor", "getConstructor") and isinstance(node.func, ast.Attribute):
                return self.class_of(node.func.value), "<init>"
        return None, None

    def deep_target(self, node):
        cls, method = self.method_target(node)
        if method:
            return cls, method
        for sub in ast.walk(node):
            if sub is node:
                continue
            cls, method = self.method_target(sub)
            if method:
                return cls, method
        cls = None
        for sub in ast.walk(node):
            found = self.class_of(sub) if isinstance(sub, (ast.Call, ast.Name, ast.Attribute)) else None
            if found:
                cls = found
                break
        for sub in ast.walk(node):
            value = _string(sub)
            if value and value.isidentifier() and value[:1].islower():
                return cls, value
        return cls, None

    def caller_args(self, name, scope):
        fn = scope.get("__fn__")
        if not fn or name not in fn[1]:
            return []
        index = fn[1].index(name)
        offset = 1 if fn[1] and fn[1][0] == "self" else 0
        result = []
        for call in self.calls.get(fn[0], [])[:16]:
            position = index - offset
            if 0 <= position < len(call.args):
                result.append(call.args[position])
            else:
                result.extend(k.value for k in call.keywords if k.arg == name)
        return result

    def resolve(self, arg, scope):
        if isinstance(arg, ast.Name):
            key = arg.id
        elif isinstance(arg, ast.Attribute) and isinstance(arg.value, ast.Name) and arg.value.id == "self":
            key = "self." + arg.attr
        else:
            return self.deep_target(arg)
        for values in (scope.get(key), self.globals.get(key)):
            for value in reversed(values or []):
                cls, method = self.deep_target(value)
                if method:
                    return cls, method
        return None, None

    def run(self, source):
        try:
            tree = _DesktopBranches().visit(ast.parse(source))
        except SyntaxError:
            return False
        for node in ast.walk(tree):
            if isinstance(node, ast.ImportFrom) and node.module:
                mod = node.module
                for alias in node.names:
                    local = alias.asname or alias.name
                    if (mod + ".").startswith(JAVA_ROOTS):
                        self.bound[local] = ("java", mod + "." + alias.name)
                    elif mod in SDK_MODULES or mod.split(".")[0] in ("ui", "extera_utils"):
                        self.bound[local] = ("sdk", mod, alias.name)
                        self.refs.add(("sdk", mod, alias.name))
        for node in ast.walk(tree):
            if isinstance(node, ast.Assign) and isinstance(node.value, (ast.Call, ast.Attribute)):
                found = self.class_of(node.value)
                if found:
                    for target in node.targets:
                        if isinstance(target, ast.Name):
                            self.bound[target.id] = ("java", found)
        self.globals = self.assignments(tree)
        self.functions = {}
        self.calls = {}
        for node in ast.walk(tree):
            if isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef)):
                self.functions[node.name] = [a.arg for a in node.args.args]
            elif isinstance(node, ast.Call):
                name = _call_name(node)
                if name:
                    self.calls.setdefault(name, []).append(node)
        if DEX_RX.search(source):
            self.dex = True
        found = REQUIREMENTS_RX.search(source)
        if found:
            self.requirements += found.group(1).lower()
        for node in tree.body:
            if isinstance(node, ast.Import):
                for alias in node.names:
                    self.modules.add(alias.name.split(".")[0])
            elif isinstance(node, ast.ImportFrom) and node.module and not node.level:
                self.modules.add(node.module.split(".")[0])
            elif isinstance(node, ast.ClassDef):
                for item in node.body:
                    if isinstance(item, (ast.FunctionDef, ast.AsyncFunctionDef)) and item.name in CALLBACKS:
                        self.callbacks.add(item.name)
        for local, info in self.bound.items():
            if info[0] == "java":
                self.refs.add(("class", info[1]))
        for node in ast.walk(tree):
            if isinstance(node, ast.Attribute):
                root, names = _chain_root(node)
                if root in self.bound and self.bound[root][0] == "java" and names:
                    member = names[0]
                    if member[:1].islower() or member.isupper():
                        self.refs.add(("member", self.bound[root][1], member))
        self.visit(tree, {})
        return True

    @staticmethod
    def assignments(root):
        result = {}
        for node in ast.walk(root):
            targets = []
            if isinstance(node, ast.Assign):
                targets = [(t, node.value) for t in node.targets]
            elif isinstance(node, (ast.AnnAssign, ast.NamedExpr)) and node.value is not None:
                targets = [(node.target, node.value)]
            elif isinstance(node, ast.For):
                targets = [(node.target, node.iter)]
            for target, value in targets:
                if isinstance(target, ast.Name):
                    result.setdefault(target.id, []).append(value)
                elif isinstance(target, ast.Attribute) and isinstance(target.value, ast.Name) \
                        and target.value.id == "self":
                    result.setdefault("self." + target.attr, []).append(value)
                elif isinstance(target, ast.Tuple):
                    for item in target.elts:
                        if isinstance(item, ast.Name):
                            result.setdefault(item.id, []).append(value)
        return result

    def visit(self, node, scope):
        for child in ast.iter_child_nodes(node):
            if isinstance(child, (ast.FunctionDef, ast.AsyncFunctionDef, ast.Lambda)):
                inner = dict(scope)
                if not isinstance(child, ast.Lambda):
                    inner["__fn__"] = (child.name, [a.arg for a in child.args.args])
                for key, values in self.assignments(child).items():
                    inner[key] = list(scope.get(key, [])) + values
                self.visit(child, inner)
                continue
            if isinstance(child, ast.Call):
                self.call(child, scope)
            self.visit(child, scope)

    def call(self, node, scope):
        name = _call_name(node)
        site = (getattr(node, "lineno", 0), getattr(node, "col_offset", 0))
        if name == "hook_method":
            arg = node.args[0] if node.args else next(
                (k.value for k in node.keywords if k.arg in ("method_or_constructor", "method")), None)
            if arg is None:
                return
            if isinstance(arg, ast.Constant) and isinstance(arg.value, str) and len(node.args) > 1:
                method = _string(node.args[1])
                if method:
                    self.hooks.append((site, arg.value, method))
                return
            cls, method = self.resolve(arg, scope)
            if not method and isinstance(arg, ast.Name):
                expanded = self.caller_args(arg.id, scope)
                for index, value in enumerate(expanded):
                    c, m = self.deep_target(value)
                    self.hooks.append((site + (index,), c or "?", m or "?"))
                if expanded:
                    return
            self.hooks.append((site, cls or "?", method or "?"))
        elif name in ("hook_all_methods", "hook_all_constructors"):
            arg = node.args[0] if node.args else next(
                (k.value for k in node.keywords if k.arg in ("hook_class", "clazz")), None)
            if arg is None:
                return
            cls = self.class_of(arg) or _string(arg)
            if cls is None and isinstance(arg, ast.Name):
                for value in reversed(scope.get(arg.id, []) + self.globals.get(arg.id, [])):
                    cls = self.class_of(value) or self.deep_target(value)[0]
                    if cls:
                        break
            if name == "hook_all_constructors":
                method = "<init>"
            else:
                method_node = node.args[1] if len(node.args) > 1 else next(
                    (k.value for k in node.keywords if k.arg == "method_name"), None)
                method = _string(method_node) if method_node is not None else None
                if method is None and isinstance(method_node, ast.Name):
                    expanded = [_string(v) for v in self.caller_args(method_node.id, scope)]
                    expanded = [v for v in expanded if v]
                    if expanded:
                        for index, value in enumerate(expanded):
                            self.hooks.append((site + (index,), cls or "?", value))
                        return
                    for value in reversed(scope.get(method_node.id, [])):
                        for sub in ast.walk(value):
                            text = _string(sub)
                            if text and text.isidentifier():
                                method = text
                                break
                        if method:
                            break
            self.hooks.append((site, cls or "?", method or "?"))
        elif name == "add_menu_item":
            self.menus += 1
        elif name == "add_hook" and node.args:
            value = _string(node.args[0])
            if value:
                self.request_hooks.add(value)


# Main

def _sources(path):
    try:
        return [metadata_parser.read_source(path)]
    except Exception:
        return []


def scan(path):
    original = getattr(_compat, "lenient", None)
    if original is not None:
        def probe(name, item):
            _probe.hits += 1
            return original(name, item)
        _compat.lenient = probe
    try:
        return _scan(path)
    finally:
        if original is not None:
            _compat.lenient = original


def hook_names(path):
    state = _Scan()
    for source in _sources(path):
        state.run(source)
    return sorted({(cls, method) for _, cls, method in state.hooks if cls not in ("", "?") and method not in ("", "?")})


def _table():
    global TABLE
    if TABLE is None:
        try:
            path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "compat_table.json")
            with open(path, encoding="utf-8") as f:
                TABLE = json.load(f)
        except Exception:
            TABLE = {}
    return TABLE


def _rate(kind, key):
    entry = _table().get(kind, {}).get(key)
    if isinstance(entry, list) and len(entry) == 2 and entry[1] >= MIN_SAMPLES:
        return entry[0] / entry[1]
    return None


def _credit(value):
    return 1. if value >= SOLID else value


def _module_available(name):
    if name in sys.builtin_module_names or name in getattr(sys, "stdlib_module_names", ()):
        return True
    if name in SDK_MODULES or name in ("ui", "extera_utils", "base_plugin", "java", "android", "org", "com",
                                       "androidx", "dalvik", "de", "kotlin", "javax", "me"):
        return True
    try:
        return importlib.util.find_spec(name) is not None
    except Exception:
        return False


def _hook_rate(cls, method):
    import base_plugin
    if method == "?":
        return 0., "hook ?"
    if cls == "?":
        rates = [r for r in (_rate("hooks", "%s.%s" % (k[0], method)) for k in base_plugin._VIRTUAL_HOOKS
                             if k[1] == method) if r is not None]
        if rates:
            return max(rates), "hook %s" % method
        virtual = any(k[1] == method for k in base_plugin._VIRTUAL_HOOKS)
        return (DEFAULT_RATES["virtual"] if virtual else 0.), "hook %s" % method
    short = _short(cls)
    label = "hook %s.%s" % (short, method if method != "<init>" else "new")
    learned = _rate("hooks", "%s.%s" % (short, method))
    if learned is not None:
        return learned, label
    if (short, method) in base_plugin._VIRTUAL_HOOKS:
        return DEFAULT_RATES["virtual"], label
    supported = _hook_supported(cls, method)
    if supported is None:
        return None, label
    return (DEFAULT_RATES["shim"] if supported else 0.), label


def _scan(path):
    state = _Scan()
    parsed = False
    for source in _sources(path):
        parsed = state.run(source) or parsed
    if not parsed:
        return {"percent": 0, "level": "none", "ok": 0, "total": 0, "missing": [], "parsed": False}
    missing = []

    def miss(label):
        if label not in missing:
            missing.append(label)

    blockers = []
    for module in sorted(state.modules):
        if not _module_available(module) and module.lower() not in state.requirements:
            blockers.append("module %s" % module)
    api_bad = 0
    stubs = _table().get("stubs", {})
    for ref in sorted(state.refs):
        kind = ref[0]
        if kind == "sdk":
            good = _sdk_has(ref[1], ref[2])
            label = ref[2]
        elif kind == "class":
            if _excluded(ref[1]):
                continue
            good = _resolve_class(ref[1]) is not None
            label = _short(ref[1])
        else:
            if (_short(ref[1]), ref[2]) in EXCLUDED_MEMBERS or _excluded(ref[1]):
                continue
            label = "%s.%s" % (_short(ref[1]), ref[2])
            good = _has_member(_resolve_class(ref[1]), ref[2]) and not stubs.get(label)
        if not good:
            api_bad += 1
            miss(label)
    credits = [1. if not api_bad else max(0., 1. - API_PENALTY * api_bad)]
    parts = {"api_bad": api_bad, "hooks": [], "callbacks": [], "menus": state.menus,
             "requests": len(state.request_hooks), "dex": state.dex,
             "modules": [b for b in blockers if b.startswith("module ")]}
    hooks_ok = hooks_total = 0
    seen = set()
    for _, cls, method in sorted(state.hooks):
        key = (_short(cls) if cls != "?" else "?", method)
        if key in seen and key[0] != "?":
            continue
        seen.add(key)
        rate, label = _hook_rate(cls, method)
        if rate is None:
            continue
        parts["hooks"].append(rate)
        credit = _credit(rate)
        credits.append(credit)
        hooks_total += 1
        if credit >= 1.:
            hooks_ok += 1
        else:
            miss(label)
    for name in sorted(state.callbacks):
        rate = _rate("callbacks", name)
        parts["callbacks"].append(1. if rate is None else rate)
        credits.append(_credit(1. if rate is None else rate))
    for _ in range(state.menus):
        credits.append(_credit(_rate("entries", "menu") or DEFAULT_RATES["menu"]))
    for name in sorted(state.request_hooks):
        credits.append(1.)
    ratio = sum(credits) / len(credits)
    if state.dex:
        ratio = min(ratio, DEX_CAP / 100.)
        missing = ["Android code (DEX)"] + missing
    if any(b.startswith("module ") for b in blockers):
        ratio = 0.
        missing = [b for b in blockers if b.startswith("module ")] + missing
    percent = int(ratio * 100 + 1e-9)
    if ratio < 1. and percent >= 100:
        percent = 99
    level = "full" if ratio >= 1. else ("partial" if percent >= 50 else "none")
    return {
        "percent": percent,
        "level": level,
        "hooks_ok": hooks_ok,
        "hooks_total": hooks_total,
        "blockers": blockers,
        "missing": missing[:40],
        "parsed": True,
        "parts": parts,
    }
