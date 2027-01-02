import dis
import functools
import re
import sys
import types

_LISTENER = re.compile(
    r"(^|\$|\.)(\w*(Listener|Callback\w*|Delegate|Runnable|Observer|Watcher|Handler|Comparator|Adapter|Client|Provider"
    r"|MethodHook|MethodReplacement|Interceptor))$")
_OVERRIDE = re.compile(
    r"^(on[A-Z]\w*|did[A-Z]\w*|will[A-Z]\w*|before\w*|after\w*|replace\w*|run|draw|fillItems|dispatchDraw|createView|call"
    r"|setClipChildren|setClipToPadding|setWillNotDraw|setChildrenDrawingOrderEnabled|flush|close|closeEntry|finalize"
    r"|poll|start|clear|release|recycle|destroy|cleanup|init|reset|invalidateSelf|_\w*)$")
_noted = set()


# Journal

def note(name):
    import extera_host
    owner = extera_host.owner_now()
    if not owner or (owner, name) in _noted:
        return
    _noted.add((owner, name))
    extera_host.log("[%s] %s has no desktop equivalent, the call was skipped" % (owner, name))


# Marks

def _empty(function):
    if not isinstance(function, types.FunctionType):
        return False
    code = function.__code__
    if code.co_names or code.co_freevars or code.co_flags & 0x20:
        return False
    steps = [step for step in dis.get_instructions(code) if step.opname not in ("RESUME", "NOP", "CACHE")]
    return all(step.opname.startswith(("RETURN_", "LOAD_CONST")) and (
        step.argval is None or step.opname == "RETURN_VALUE") for step in steps)


def _marked(name, function):
    @functools.wraps(function)
    def skipped(*args, **kwargs):
        note(name)
        return function(*args, **kwargs)
    skipped._exd_absent = name
    return skipped


def is_listener(cls, method):
    return bool(_LISTENER.search(str(cls)) or _OVERRIDE.match(method))


def mark(names=None):
    import exd_java
    result = {"marked": [], "listeners": []}
    seen = set()
    for full, cls in list(exd_java._CLASSES.items()):
        if not isinstance(cls, type):
            continue
        for owner in cls.__mro__:
            if owner in seen or owner.__module__ not in sys.modules or not owner.__module__.startswith(
                    ("exd_", "android_views", "_compat", "tgnet_bridge")):
                continue
            seen.add(owner)
            java = str(owner.__dict__.get("_java_name") or full)
            for method, value in list(owner.__dict__.items()):
                static = isinstance(value, staticmethod)
                function = value.__func__ if static else value
                if method.startswith("__") or not _empty(function):
                    continue
                name = java.rpartition(".")[2] + "." + method
                if is_listener(java, method):
                    result["listeners"].append(name)
                    continue
                wrapped = _marked(name, function)
                try:
                    setattr(owner, method, staticmethod(wrapped) if static else wrapped)
                except (AttributeError, TypeError):
                    continue
                result["marked"].append(name)
    return result
