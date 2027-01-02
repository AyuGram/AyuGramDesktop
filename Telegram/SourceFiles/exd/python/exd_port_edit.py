import ast
import re

FLAG = "IS_DESKTOP"
FLAG_LINE = 'IS_DESKTOP = getattr(client_utils, "IS_DESKTOP", False)'
MARK = "__desktop__ = True"
_HELPER = "_desktop_"
_BLOCK = re.compile(
    r"^<{5,9} ?FIND[^\n]*\n(.*?)^={5,9}[^\n]*\n(.*?)^>{5,9} ?REPLACE[^\n]*$", re.S | re.M)
_FILE = re.compile(r"^FILE:\s*(\S.*?)\s*$", re.M)


# Edits

def parse(answer):
    text = str(answer or "").replace("\r\n", "\n")
    result = []
    for match in _BLOCK.finditer(text):
        names = _FILE.findall(text[:match.start()])
        result.append((names[-1].strip("`\"'") if names else "", match.group(1), match.group(2)))
    return result


def _locate(source, find):
    count = source.count(find)
    if count == 1:
        start = source.index(find)
        return start, start + len(find), 1
    if count > 1 or not find.strip():
        return 0, 0, count
    lines = source.splitlines(keepends=True)
    wanted = [line.rstrip() for line in find.strip("\n").split("\n")]
    hits = [i for i in range(len(lines) - len(wanted) + 1)
            if all(lines[i + j].rstrip() == wanted[j] for j in range(len(wanted)))]
    if len(hits) != 1:
        return 0, 0, len(hits)
    start = sum(len(line) for line in lines[:hits[0]])
    return start, start + sum(len(line) for line in lines[hits[0]:hits[0] + len(wanted)]), 1


def apply(files, edits):
    result = dict(files)
    errors = []
    for number, (name, find, replace) in enumerate(edits, 1):
        if not name and len(files) == 1:
            name = next(iter(files))
        if name not in result:
            errors.append("Edit %d: unknown file %r. Files: %s." % (number, name, ", ".join(files)))
            continue
        start, end, count = _locate(result[name], find)
        if count != 1:
            errors.append("Edit %d: the FIND text %s. It must be copied from the current file exactly and occur "
                          "once. It starts with: %s" % (
                              number, "was not found" if not count else "occurs %d times" % count,
                              find.strip().split("\n")[0][:120]))
            continue
        result[name] = result[name][:start] + replace + result[name][end:]
    return result, errors


# Metadata

def _top_names(tree):
    names = {}
    for node in tree.body:
        if isinstance(node, ast.Assign) and len(node.targets) == 1 and isinstance(node.targets[0], ast.Name):
            names[node.targets[0].id] = node
    return names


def _insert_after_imports(source, tree, line):
    lines = source.splitlines(keepends=True)
    position = 0
    for node in tree.body:
        if isinstance(node, (ast.Import, ast.ImportFrom)):
            position = node.end_lineno
        elif position:
            break
        elif isinstance(node, ast.Expr) and isinstance(node.value, ast.Constant):
            continue
    return "".join(lines[:position]) + line + "\n" + "".join(lines[position:])


def complete(source, version="", mark=True):
    try:
        tree = ast.parse(source)
    except SyntaxError:
        return source
    names = _top_names(tree)
    if mark and "__desktop__" not in names:
        anchor = names.get("__version__") or names.get("__id__")
        if anchor is not None:
            lines = source.splitlines(keepends=True)
            lines[anchor.end_lineno - 1] = lines[anchor.end_lineno - 1].rstrip("\r\n") + "\n" + MARK + "\n"
            if version and "__desktop_min_version__" not in names:
                lines[anchor.end_lineno - 1] += '__desktop_min_version__ = "%s"\n' % version
            source = "".join(lines)
            tree = ast.parse(source)
    used = any(isinstance(node, ast.Name) and node.id == FLAG for node in ast.walk(tree))
    if used and FLAG not in names:
        source = _insert_after_imports(source, tree, "import client_utils\n" + FLAG_LINE)
    return source


# Folding

class _Known(ast.Constant):
    pass


def _known(value):
    return _Known(value=value)


class _Fold(ast.NodeTransformer):
    def __init__(self, value):
        self.value = value

    def visit_Name(self, node):
        if node.id == FLAG and isinstance(node.ctx, ast.Load):
            return _known(self.value)
        return node

    def visit_UnaryOp(self, node):
        self.generic_visit(node)
        if isinstance(node.op, ast.Not) and isinstance(node.operand, _Known):
            return _known(not node.operand.value)
        return node

    def visit_BoolOp(self, node):
        self.generic_visit(node)
        stop = isinstance(node.op, ast.Or)
        if not any(isinstance(value, _Known) for value in node.values):
            return node
        values = []
        for value in node.values:
            if isinstance(value, _Known):
                if bool(value.value) == stop:
                    if not values:
                        return _known(stop)
                    values.append(ast.copy_location(ast.Constant(value=stop), node))
                    break
                continue
            values.append(value)
        if not values:
            return _known(not stop)
        if len(values) == 1:
            return values[0]
        node.values = values
        return node

    def visit_If(self, node):
        node.test = self.visit(node.test)
        if isinstance(node.test, _Known):
            result = []
            for item in (node.body if node.test.value else node.orelse):
                value = self.visit(item)
                result.extend(value if isinstance(value, list) else [] if value is None else [value])
            return result
        self.generic_visit(node)
        return node

    def visit_IfExp(self, node):
        node.test = self.visit(node.test)
        if isinstance(node.test, _Known):
            chosen = self.visit(node.body if node.test.value else node.orelse)
            if isinstance(chosen, (ast.List, ast.Tuple)) and not chosen.elts:
                chosen._exd_empty = True
            return chosen
        self.generic_visit(node)
        return node

    def _items(self, items):
        return [item for item in items
                if not (isinstance(item, ast.Starred) and getattr(item.value, "_exd_empty", False))]

    def visit_List(self, node):
        self.generic_visit(node)
        node.elts = self._items(node.elts)
        return node

    visit_Tuple = visit_Set = visit_List

    def visit_Call(self, node):
        self.generic_visit(node)
        node.args = self._items(node.args)
        return node


class _FillEmpty(ast.NodeTransformer):
    def generic_visit(self, node):
        super().generic_visit(node)
        if getattr(node, "body", None) == [] and not isinstance(node, ast.Module):
            node.body = [ast.copy_location(ast.Pass(), node)]
        return node


def desktop_tree(source):
    return ast.fix_missing_locations(_FillEmpty().visit(_Fold(True).visit(ast.parse(source))))


# Android branch

def _is_flag(node):
    return isinstance(node, ast.Assign) and any(
        isinstance(target, ast.Name) and target.id == FLAG for target in node.targets)


def _is_mark(node):
    return isinstance(node, ast.Assign) and len(node.targets) == 1 and isinstance(node.targets[0], ast.Name) \
        and node.targets[0].id.startswith("__desktop") and isinstance(node.value, ast.Constant)


def _imports(node, name):
    return isinstance(node, ast.Import) and [(a.name, a.asname) for a in node.names] == [(name, None)]


class _DropHelpers(ast.NodeTransformer):
    def visit_FunctionDef(self, node):
        if node.name.startswith(_HELPER):
            return None
        return self.generic_visit(node)

    visit_AsyncFunctionDef = visit_FunctionDef


def android_tree(source, original=None):
    tree = ast.parse(source)
    if original is None:
        original = ast.Module(body=[], type_ignores=[])
    flags = [node for node in tree.body if _is_flag(node)]
    stored = [node for node in ast.walk(tree)
              if isinstance(node, ast.Name) and node.id == FLAG and not isinstance(node.ctx, ast.Load)]
    own = any(_is_flag(node) for node in original.body)
    if own:
        tree.body = [node for node in tree.body if not _is_flag(node)]
    else:
        if len(stored) != len(flags) or len(flags) > 1:
            raise ValueError("IS_DESKTOP must be assigned once, at the top of the file: %s" % FLAG_LINE)
        if flags and ast.dump(flags[0]) != ast.dump(ast.parse(FLAG_LINE).body[0]):
            raise ValueError("IS_DESKTOP must be defined exactly as: %s" % FLAG_LINE)
        tree.body = [node for node in tree.body if not _is_flag(node)]
    tree.body = [node for node in tree.body if not _is_mark(node)]
    if not any(_imports(node, "client_utils") for node in original.body):
        tree.body = [node for node in tree.body if not _imports(node, "client_utils")]
    tree = _DropHelpers().visit(tree)
    return _Fold(False).visit(tree)


def _difference(old, new, line=0):
    if type(old) is not type(new) and not (isinstance(old, ast.Constant) and isinstance(new, ast.Constant)):
        return getattr(new, "lineno", line) or line, old, new
    if isinstance(old, ast.AST):
        line = getattr(new, "lineno", line) or line
        for name in old._fields:
            found = _difference(getattr(old, name, None), getattr(new, name, None), line)
            if found:
                return found
        return None
    if isinstance(old, list):
        for a, b in zip(old, new):
            found = _difference(a, b, line)
            if found:
                return found
        if len(old) != len(new):
            rest = old[len(new):] or new[len(old):]
            place = getattr(rest[0], "lineno", line) if len(new) > len(old) else line
            return place or line, (old[len(new):] or [None])[0], (new[len(old):] or [None])[0]
        return None
    return None if old == new and type(old) is type(new) else (line, old, new)


def _short(value):
    if value is None:
        return "nothing"
    if not isinstance(value, ast.AST):
        return repr(value)[:100]
    try:
        return ast.unparse(value).split("\n")[0][:100]
    except Exception:
        return type(value).__name__


def android_errors(original, ported):
    try:
        source = ast.parse(original)
        before = android_tree(original, source)
    except SyntaxError:
        return ["The original plugin has a syntax error."]
    try:
        after = android_tree(ported, source)
    except (SyntaxError, ValueError) as error:
        return [str(error)]
    for node in ast.walk(after):
        name = getattr(node, "id", getattr(node, "attr", ""))
        if isinstance(node, (ast.Name, ast.Attribute)) and str(name).startswith(_HELPER):
            return ["Line %d: %s is used outside of an IS_DESKTOP branch." % (node.lineno, name)]
    found = _difference(before, after)
    if found is None:
        return []
    line, old, new = found
    return ["Line %d: the Android code has changed. Original: %s. Now: %s. Keep the original code as it is and put "
            "the desktop variant next to it: if IS_DESKTOP: ... else: <original code>. New methods must have names "
            "that start with _desktop_." % (line, _short(old), _short(new))]
