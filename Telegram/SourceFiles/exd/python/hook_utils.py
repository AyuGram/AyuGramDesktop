from typing import Any


def find_class(class_name: str = None, **kwargs) -> Any:
    name = kwargs.get("name", class_name)
    import _compat
    import exd_java
    found = exd_java.lookup(str(name))
    if found is not None:
        return found
    return _compat.MissingClass(str(name))


def _as_class(obj):
    import exd_java
    if isinstance(obj, exd_java.JavaClassInfo) and isinstance(obj._class, type):
        return obj._class
    return obj


def get_private_field(obj: Any, field_name: str) -> Any:
    import exd_xposed
    try:
        return exd_xposed.get_field(obj, field_name)
    except Exception:
        return None


def set_private_field(obj: Any, field_name: str, new_value: Any) -> bool:
    import exd_xposed
    if obj is None:
        return False
    try:
        exd_xposed.set_field(obj, field_name, new_value)
        return True
    except Exception:
        return False


def get_static_private_field(clazz: Any, field_name: str) -> Any:
    if isinstance(clazz, str):
        clazz = find_class(clazz)
    return get_private_field(_as_class(clazz), field_name)


def set_static_private_field(clazz: Any, field_name: str, new_value: Any) -> bool:
    if isinstance(clazz, str):
        clazz = find_class(clazz)
    return set_private_field(_as_class(clazz), field_name, new_value)


def java_class(clazz: Any) -> Any:
    import exd_java
    if isinstance(clazz, str):
        name = clazz.strip()
        if name.endswith("[]"):
            return exd_java.JavaClassInfo(name, list) if java_class(name[:-2]) is not None else None
        if name in ("int", "long", "double", "float", "byte", "short", "boolean", "char", "void"):
            return exd_java._type_info(name)
        found = find_class(name)
        if found is None or not found:
            return None
        clazz = found
    if isinstance(clazz, exd_java.JavaClassInfo):
        return clazz
    if isinstance(clazz, type):
        return exd_java.JavaClassInfo(getattr(clazz, "_java_name", clazz.__name__), clazz)
    getter = getattr(clazz, "getClass", None)
    if callable(getter):
        try:
            return getter()
        except Exception:
            return None
    return None


def get_method(clazz: Any, method_name: str, *param_types: Any) -> Any:
    owner = java_class(clazz)
    if owner is None:
        return None
    try:
        method = owner.getDeclaredMethod(method_name, *param_types)
    except Exception:
        return None
    try:
        method.setAccessible(True)
    except Exception:
        pass
    return method


def get_constructor(clazz: Any, *param_types: Any) -> Any:
    owner = java_class(clazz)
    if owner is None:
        return None
    try:
        constructor = owner.getDeclaredConstructor(*param_types)
    except Exception:
        return None
    try:
        constructor.setAccessible(True)
    except Exception:
        pass
    return constructor


def get_field(clazz: Any, field_name: str = None, *args) -> Any:
    import exd_java
    owner = java_class(clazz) if isinstance(clazz, (str, type, exd_java.JavaClassInfo)) else None
    if owner is not None and field_name is not None and not args:
        try:
            field = owner.getDeclaredField(field_name)
        except Exception:
            return None
        if field is not None:
            try:
                field.setAccessible(True)
            except Exception:
                pass
            return field
        return None
    return get_private_field(clazz, field_name)


set_field = set_private_field


def jarray(kind):
    import _compat
    return lambda values: _compat._jarray(kind, values)


def __getattr__(name):
    if name in ("JavaClass", "JavaObject"):
        import exd_java
        return exd_java.JavaClassInfo if name == "JavaClass" else exd_java.JavaObject
    if name in ("MethodHook", "MethodReplacement", "XposedHook", "HookResult", "HookStrategy"):
        import base_plugin
        return getattr(base_plugin, name)
    raise AttributeError(name)
