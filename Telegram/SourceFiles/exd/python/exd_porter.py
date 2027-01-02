import ast
import os
import re
import tempfile
import urllib.parse
import zipfile

import exd_port_edit

_MAX_SOURCE = 8 * 1024 * 1024
_MAX_DEX = 240 * 1024
_OS_NAMES = {"windows": "Windows", "linux": "Linux", "macos": "macOS"}
_MISSING_ON = {
    "windows": {"termios", "pwd", "grp", "resource", "posix"},
    "linux": {"msvcrt", "winsound", "winreg", "_winapi", "nt"},
    "macos": {"msvcrt", "winsound", "winreg", "_winapi", "nt"},
}



def _client_version():
    import sys
    host = sys.modules.get("extera_host")
    return str(getattr(host, "_client_version", "") or "7.5.4.1")

def current_os():
    import sys
    if sys.platform.startswith("win"):
        return "windows"
    if sys.platform == "darwin":
        return "macos"
    return "linux"
_ID_LIMIT = 32
_FORBIDDEN_MODULES = {"subprocess", "ctypes", "cffi", "_cffi_backend", "winreg", "_winreg", "marshal",
                      "_winapi", "dalvik", "pty", "gc"}
_MOBILE_HOOKS = {"onDraw", "dispatchDraw", "onMeasure", "onLayout", "onTouchEvent", "dispatchTouchEvent",
                 "onInterceptTouchEvent", "drawChild", "onSizeChanged", "onDrawForeground", "drawableStateChanged"}
_FORBIDDEN_CALLS = {"os.system",
                    "os.startfile", "os.popen", "os.execv", "os.execl", "os.spawnl", "os.spawnv",
                    "InMemoryDexClassLoader", "DexClassLoader", "PathClassLoader", "loadLibrary",
                    "sys.settrace", "sys.setprofile", "sys.addaudithook", "LoadLibrary"}
_ANDROID_PATHS = ("/sdcard", "/storage/emulated", "/data/user/", "/data/data/")
NL = chr(10)
_URL = re.compile(r"https?://[^\s'\"<>)]+")


# Prompt

def _here(name):
    return os.path.join(os.path.dirname(os.path.abspath(__file__)), name)


def _read_doc(name):
    try:
        with open(_here(name), encoding="utf-8") as f:
            return f.read()
    except Exception:
        return ""


_KIND_TEXT = {
    "send": "the user sends a text message; param.args[0] is SendMessageParams (message, peer, entities), "
            "param.setResult(None) cancels sending",
    "incoming": "a new message arrives; param.args[0] is a list of MessageObject",
    "chat_open": "a chat is opened; param.thisObject.getDialogId(), getChatActivityEnterView(), getTopicId()",
    "chat_close": "the open chat is left",
    "profile_open": "a profile is opened; param.thisObject.getDialogId()",
    "profile_close": "the profile is closed",
    "dialogs_open": "the chat list is shown",
    "dialogs_close": "a chat is opened from the chat list",
    "app_create": "the plugin is loaded",
    "app_resume": "the client window is activated",
    "app_pause": "the client window is deactivated",
    "activity_result": "a file or media picker returns; param.args are requestCode, resultCode, Intent",
    "intent": "a tg:// link is handled; param.args[0].getData(), param.setResult(True) stops handling",
    "play_message": "a voice message or song starts playing; param.args[0] is the MessageObject, "
                    "param.setResult(False) stops playback",
    "player_title": "the music player shows a track",
    "player_next": "the player switches to the next track, param.setResult(None) cancels",
    "player_prev": "the player switches to the previous track, param.setResult(None) cancels",
    "player_stop": "the player stops",
    "player_playlist": "a playlist is set",
    "reply": "the user chooses a message to reply to; param.args[0] is the MessageObject, "
             "param.setResult(None) cancels",
    "start_call": "a call starts; param.args[0] is TL_user, param.args[1] is True for video, "
                  "param.setResult(None) cancels",
    "message_text": "a message is shown in the chat; assign param.args[0].messageText to change the shown text",
    "chat_subtitle": "the chat header status is updated; param.thisObject.setSubtitle(text)",
    "chat_title": "the chat header title is set; change param.args[0]",
    "dialog_name": "a chat list row is built; change param.thisObject.nameString",
    "copy_text": "a message is copied; param.setResult(text) replaces the copied text",
    "settings_fill": "the plugin settings screen is built",
    "settings_main": "the main settings screen is built",
    "settings_main_click": "a main settings row is clicked",
    "profile_rows": "profile rows are built",
    "profile_bind": "a profile row is shown",
    "transcribe": "voice transcription is requested, param.setResult(None) cancels",
    "message_menu": "the message context menu opens; param.args[0] is the cell with getMessageObject()",
    "send_reaction": "a reaction is sent; param.args[0] is the MessageObject, param.setResult(None) cancels",
    "notification": "a notification is shown; param.thisObject.pushMessages, param.setResult(None) hides it",
    "avatar_click": "the chat avatar is clicked, param.setResult(None) cancels opening the profile",
    "file_open": "a file is opened, param.setResult(True) stops opening",
    "select_message": "a message is selected; param.args[0] is the MessageObject",
    "send_media": "media is sent; param.args[5] is the list of PhotoEntry with path and caption",
    "send_menu": "the send button menu opens; param.args[0] (or thisObject for ItemOptions.show) is ItemOptions, "
                 "options.add(icon, text, runnable) adds a menu item",
    "selection_start": "message selection mode starts",
    "selection_end": "message selection mode ends",
    "compose_changed": "the text in the input field changes; param.thisObject is ChatActivityEnterView "
                       "with getFieldText() and setFieldText(text)",
    "dialogs_search": "the chat list search opens or closes; param.args[0] is True when it opens",
    "link_click": "a link in a message is clicked; param.args[0].getURL(), param.setResult(None) stops opening",
    "media_view_open": "the photo and video viewer opens; param.args[0] is the MessageObject, "
                       "param.setResult(None) stops opening",
}

_SITE_TEXT = {
    "bot_verify": "bot verification badge",
    "profile_color": "profile color",
    "profile_collectible": "collectible profile background",
    "admin_rank": "member tag",
    "phone_format": "phone number in a profile",
    "dialog_date": "date in the chat list",
    "last_seen": "last seen time",
    "app_title": "client window title",
    "stars_balance": "star balance",
    "peer_row": "name in people lists",
    "link_open": "opening a link",
    "hashtag": "hashtag click",
    "reply_jump": "jump to a reply in another chat",
    "bot_callback": "inline button click",
    "inline_result": "sending an inline bot result",
    "webapp_show": "mini app opened",
    "webapp_close": "mini app closed",
    "webapp_url": "mini app address",
    "call_state": "call state",
    "group_call": "joining a group call",
    "record_start": "voice or round video recording started",
    "record_stop": "recording stopped",
    "dialog_action": "chat action: pin, read, archive, delete",
    "dialogs_back": "going back in the chat list",
    "filter_open": "folder editor opened",
    "filter_save": "saving a folder",
    "filter_delete": "deleting a folder",
    "filter_pick": "choosing chats for a folder",
    "filter_picked": "folder chat selection finished",
    "folder_invite": "folder invitation",
    "folder_join": "adding a folder by link",
    "folder_close": "folder invitation closed",
    "join_alert": "chat invitation",
    "unread_count": "unread counter",
    "reactions": "reactions below a message",
    "service_text": "service message text",
    "service_visible": "service message visibility",
    "sticker_favorite": "favorite sticker",
    "double_tap": "double click reaction",
    "summarizable": "summary availability",
    "summarize": "summary request",
    "feed_ads": "ads in channels",
    "ai_button": "AI button in the message field",
    "forum_tabs": "forum topic tabs",
    "select_limit": "message selection limit",
    "screen_contacts": "contacts screen",
    "screen_members": "member list",
    "screen_admin_log": "recent actions",
    "screen_admin_log_close": "recent actions closed",
    "screen_members_close": "member list closed",
    "screen_exd": "exDesktop settings screen",
    "devices_count": "device count in settings",
    "sessions_rows": "session list",
    "chat_search": "search in a chat: query",
    "chat_search_toggle": "search in a chat opened and closed",
    "dialogs_message_search": "message search in all chats",
    "draft_apply": "applying a draft",
    "selection_title": "number of selected messages",
    "chat_preview": "chat preview",
    "chat_empty": "empty chat",
    "chat_theme": "chat theme",
    "send_video": "sending a video",
    "badge_bulletin": "badge click",
    "player_mini": "mini player",
    "attach_buttons": "attachment menu buttons",
    "attach_click": "attachment menu click",
    "field_menu": "text field menu",
    "settings_row_menu": "settings row menu",
    "base_onFragmentDestroy": "screen closed",
    "base_onFragmentCreate": "screen created",
    "screen_settings_close": "settings closed",
    "screen_plugin_settings": "plugin settings opened",
    "screen_plugin_settings_close": "plugin settings closed",
    "screen_storage": "storage usage screen",
    "shared_media": "shared chat media",
    "article_open": "instant View opened",
    "proxy_changed": "proxy changed",
    "sticker_used": "recent stickers",
    "send_photo": "sending a photo",
    "send_document": "sending a file",
    "emoji_status": "emoji status",
    "user_premium": "user Premium flag",
    "forward_allowed": "whether a message can be forwarded",
    "share_button": "quick share button",
    "inline_query": "inline bot query",
    "app_config": "server configuration",
    "sticker_preview": "sticker preview",
    "short_name": "short name in lists",
    "install_opened": "plugin install window opened",
    "install_closed": "plugin install window closed",
    "stories_bar": "stories bar",
    "player_lyrics": "loading lyrics",
    "player_modes": "repeat and shuffle",
    "center_event": "screen notifications",
    "player_layout": "full-screen player layout",
    "player_track": "track change in the player",
    "dialogs_items": "chat list update",
    "messages_stored": "storing messages",
    "plugin_delete": "plugin removed",
    "plugin_setting": "plugin setting changed",
    "plugin_file": "plugin file in a chat",
}


def _site_lines():
    try:
        import exd_hook_sites
    except Exception:
        return []
    lines = []
    for site, hooks in exd_hook_sites.SITES.items():
        if site in exd_hook_sites.NOTIFY:
            how = "event only, the action cannot be cancelled"
        elif site in ("attach_buttons", "field_menu"):
            how = "change the menu object or the button view, the client applies it"
        elif any(hook.out is not None for hook in hooks):
            how = "param.setResult(value) or a changed argument replaces the value shown by the client"
        else:
            how = "param.setResult(None) in before_hooked_method cancels the action"
        lines.append("- %s: %s; %s." % (", ".join("%s.%s" % (h.cls, h.method) for h in hooks),
                                        _SITE_TEXT.get(site, site.replace("_", " ")), how))
    return lines


def _generated_hooks():
    try:
        import base_plugin
        table = dict(getattr(base_plugin, "_VIRTUAL_HOOKS", {}))
    except Exception:
        return ""
    groups = {}
    for (clazz, method), kind in sorted(table.items()):
        if not kind.startswith("site_"):
            groups.setdefault(kind, []).append("%s.%s" % (clazz, method))
    lines = ["Hooks that fire on desktop, generated from the client tables. "
             "Use self.hook_all_methods(find_class(\"org.telegram.ui.ChatActivity\"), \"onResume\", Handler()) "
             "or self.hook_method(cls.getDeclaredMethod(name, ...), Handler()); Handler has "
             "before_hooked_method(self, param) and after_hooked_method(self, param). Keep these hooks as they are."]
    for kind, targets in sorted(groups.items()):
        lines.append("- %s: %s." % (", ".join(targets), _KIND_TEXT.get(kind, kind.replace("_", " "))))
    lines.extend(_site_lines())
    lines.append("- Browser.openUrl: param.args[1] is the url of every clicked link, param.setResult(None) "
                 "stops opening it.")
    lines.append("- Every method of an emulated class from section java can be hooked: the hook runs when the "
                 "plugin or the client calls that method.")
    lines.append("Remove only hooks on Android drawing, touch, measure and layout (onDraw, onTouchEvent, "
                 "onMeasure, onLayout, dispatchDraw) and list them as dropped.")
    return "\n".join(lines)


def _generated_java():
    try:
        import exd_java
        classes = dict(exd_java._CLASSES)
        import _compat
        for module, values in _compat.SHIMS.items():
            for name, value in values.items():
                if isinstance(value, type):
                    classes.setdefault(module + "." + name, value)
    except Exception:
        return ""
    packages = {}
    for name, cls in classes.items():
        if not isinstance(name, str) or not isinstance(cls, type) or cls.__dict__.get("_exd_stub") is True:
            continue
        package, _, short = name.rpartition(".")
        if not package or not short or short.startswith("_"):
            continue
        packages.setdefault(package, set()).add(short.replace("$", "."))
    lines = ["Emulated Java and Android classes with working methods, generated from the client. "
             "Import them as on Android (from android.widget import LinearLayout) and keep the original code "
             "that uses them:"]
    for package in sorted(packages):
        lines.append("- %s: %s." % (package, ", ".join(sorted(packages[package]))))
    return "\n".join(lines)


def sections():
    result = {}
    current = None
    for line in _read_doc("exd_port_reference.md").splitlines():
        if line.startswith("## "):
            current = line[3:].strip().lower()
            result[current] = []
        elif current:
            result[current].append(line)
    result = {k: "\n".join(v).strip() for k, v in result.items()}
    hooks = _generated_hooks()
    if hooks:
        result["hooks"] = hooks
    java = _generated_java()
    if java:
        result["java"] = java + ("\n" + result["java"] if result.get("java") else "")
    return result


def export_markdown():
    import _sdk_version
    version = getattr(_sdk_version, "__version__", "")
    core = _read_doc("exd_port_core.md")
    rules = "## Rules" + NL + NL + core.split("Hints for this plugin")[0].strip()
    blocks = []
    for name, text in sections().items():
        blocks.append("## " + name.capitalize() + NL + NL + text)
    template = _read_doc("exd_port_skill.md") or "{rules}" + NL + NL + "{sections}"
    head = NL.join([
        "# exDesktop plugins",
        "",
        "exDesktop runs exteraGram plugins (Python, SDK %s) on Windows, Linux and macOS. The plugin API is the "
        "same as on Android. Java, Android and Telegram classes are emulated, Android views are shown in client "
        "windows, and the hooks listed below fire on desktop client events. This document is generated from the "
        "client code and matches the current version." % version,
        "",
        "Full documentation: https://exdesktop.xyz/docs/",
        "",
    ])
    body = template.replace("{rules}", rules).replace("{sections}", (NL + NL).join(blocks))
    body = body.replace("Sections: {sections}.", "Sections: %s." % ", ".join(sections()))
    return head + NL + body.strip() + NL


def system_prompt():
    names = ", ".join(sections())
    return _read_doc("exd_port_core.md").replace("{sections}", names)


_HINTS = (
    (("sendMessage",), "send",
     "Xposed hook on SendMessagesHelper.sendMessage: replace it with the send hook."),
    (("sendReaction",), "requests",
     "Hook on sendReaction: use add_hook(\"TL_messages_sendReaction\") and change the request in pre_request_hook."),
    (("processNewMessages", "didReceivedNewMessages", "processUpdates", "processUpdateArray"), "updates",
     "Hook on incoming messages: use add_hook(\"TL_updateNewMessage\") and on_update_hook."),
    (("sendRequest", "performRequest"), "requests",
     "Hook on a network request: use add_hook(\"TL_<request>\") with pre_request_hook or post_request_hook."),
    (("isPremium", "premiumFeaturesBlocked", "hasPremiumOnAccounts", "isPremiumFeatureAvailable"), None,
     "Premium checks: keep the hooks; exDesktop also has local Premium settings."),
    (("onDraw", "onLayout", "onMeasure", "dispatchDraw", "onTouchEvent", "dispatchTouchEvent",
      "onInterceptTouchEvent", "drawChild"), "hooks",
     "Hooks on Android drawing, touch and layout: drop only these hooks. If such a hook only adds a button "
     "or an action, add a menu item instead."),
    (("createView", "onResume", "onPause", "onBindViewHolder", "fillItems", "updateRowsIds", "updateTitle",
      "updateSubtitle", "setMessageObject", "setItemOptions", "didPressMessageUrl", "startMultiselect",
      "hideActionMode", "checkSendButton", "showSearch", "openPhoto"), "hooks",
     "Hooks on screens and client actions: keep them, section hooks lists the targets that fire on desktop."),
    (("onActivityResult", "openForView", "show", "dismiss"), "ui",
     "Android dialogs, sheets and views work on desktop: keep them as in the original."),
)

_FEATURES = (
    ("create_settings", "settings"),
    ("MenuItemData", "menus"),
    ("add_menu_item", "menus"),
    ("on_send_message_hook", "send"),
    ("add_hook", "requests"),
    ("send_request", "requests"),
    ("BulletinHelper", "ui"),
    ("AlertDialog", "ui"),
    ("send_text", "client"),
    ("send_message", "client"),
    ("requests.", "network"),
    ("urllib", "network"),
    ("open(", "files"),
    ("sqlite3", "files"),
    ("hook_method", "hooks"),
    ("hook_all_methods", "hooks"),
    ("NotificationCenter", "java"),
    ("SendMessagesHelper", "java"),
    ("PluginsController", "java"),
    ("BitmapFactory", "java"),
    ("getSystemService", "java"),
    ("FileOutputStream", "java"),
)

_METHOD_RE = re.compile(r"""(?:getDeclaredMethod|getMethod|hook_all_methods\s*\([^,]+,)\s*\(?\s*["'](\w+)["']""")


def _hints(source):
    methods = set(_METHOD_RE.findall(source))
    chosen = []
    lines = []
    for names, section, text in _HINTS:
        if methods & set(names):
            lines.append(text)
            if section and section not in chosen:
                chosen.append(section)
    for needle, section in _FEATURES:
        if needle in source and section not in chosen:
            chosen.append(section)
    return lines, chosen[:5]


def _is_library(source):
    try:
        tree = ast.parse(source)
    except SyntaxError:
        return False
    return not any(isinstance(n, ast.ClassDef) and any(_dotted(b).endswith("BasePlugin") for b in n.bases)
                   for n in tree.body)


def _dex_source(path):
    try:
        import exd_dex
        return exd_dex.dex_summary(path, _MAX_DEX)
    except Exception:
        return ""


def _hosts(source):
    result = set()
    for match in _URL.findall(source or ""):
        try:
            host = urllib.parse.urlsplit(match.rstrip(".,;")).hostname
        except ValueError:
            host = None
        if host and "{" not in host:
            result.add(host.lower())
    return result


def _files(path):
    if not zipfile.is_zipfile(path):
        with open(path, "rb") as f:
            return {"": f.read().decode("utf-8", "replace").replace("\r\n", "\n")}
    with zipfile.ZipFile(path) as archive:
        return {name: archive.read(name).decode("utf-8", "replace").replace("\r\n", "\n")
                for name in sorted(archive.namelist()) if name.lower().endswith(".py")}


def _blob_spans(source):
    try:
        tree = ast.parse(source)
    except SyntaxError:
        return []
    spans = {(n.lineno, n.col_offset, n.end_lineno, n.end_col_offset) for n in ast.walk(tree)
             if isinstance(n, ast.Constant) and isinstance(n.value, (str, bytes)) and len(n.value) > 1500}
    lines = source.split("\n")
    starts = [0]
    for line in lines:
        starts.append(starts[-1] + len(line) + 1)

    def place(row, column):
        return starts[row - 1] + len(lines[row - 1].encode("utf-8")[:column].decode("utf-8", "ignore"))
    return sorted((place(a, b), place(c, d)) for a, b, c, d in spans)


def _hide(files):
    shown, blobs = {}, {}
    for name, source in files.items():
        parts, last = [], 0
        for start, end in _blob_spans(source):
            if start < last:
                continue
            key = '"<data %d>"' % (len(blobs) + 1)
            blobs[key] = source[start:end]
            parts.append(source[last:start] + key)
            last = end
        shown[name] = "".join(parts) + source[last:]
    return shown, blobs


def _reveal(source, blobs):
    for key, value in blobs.items():
        source = source.replace(key, value)
    return source


def prepare(path, meta, capabilities, out_dir, language="", again=False):
    files = _files(path)
    if not files or not any(text.strip() for text in files.values()):
        return {"error": "format"}
    shown, blobs = _hide(files)
    if sum(map(len, shown.values())) > _MAX_SOURCE:
        return {"error": "size"}
    ident = str(meta.get("id") or "")
    kept = os.path.join(out_dir, "original", (re.sub(r"[^A-Za-z0-9_.-]", "_", ident).lstrip(".") or "plugin")
                        + ("_ported" if again else "") + os.path.splitext(path)[1])
    os.makedirs(os.path.dirname(kept), exist_ok=True)
    if os.path.abspath(kept) != os.path.abspath(path):
        with open(path, "rb") as f:
            data = f.read()
        with open(kept, "wb") as f:
            f.write(data)
    source = "\n".join(shown.values())
    library = _is_library(source)
    hint_lines, chosen = _hints(source)
    extra = ["md3"] if re.search(r"BottomSheet|AlertDialog|Dialog\b|LinearLayout|setContentView", source) else []
    if library:
        extra.append("libraries")
        hint_lines.append("This is a library plugin: other plugins import it.")
    if re.search(r"DexClassLoader|InMemoryDexClassLoader", source):
        extra.append("dex")
        hint_lines.append("The original loads compiled Android code. Follow the dex section.")
    if re.search(r"\bctypes\b|\.so[\"']", source):
        extra.append("native")
        hint_lines.append("The original loads a native library. Follow the native section.")
    chosen = (extra + [c for c in chosen if c not in extra])[:7]
    docs = sections()
    notes = ["Plugin: %s %s" % (ident, meta.get("version") or ""),
             "Language of THOUGHTS and REPORT: %s" % (language or "English"),
             "The user runs exDesktop on %s." % _OS_NAMES[current_os()]]
    static = [error for text in shown.values() for error in check(text, {"hosts": sorted(_hosts(source))})]
    if static:
        notes.append("What the code check says about the original on desktop:\n- " + "\n- ".join(static[:15]))
    if hint_lines:
        notes.append("Hints:\n- " + "\n- ".join(hint_lines))
    user = "\n".join(notes)
    included = "\n\n".join("## %s\n%s" % (name, docs[name]) for name in chosen if name in docs)
    if included:
        user += "\n\nDocumentation:\n\n" + included
    for name, text in shown.items():
        user += "\n\nCurrent file %s:\n\n```python\n%s\n```\n" % (name or os.path.basename(path), text)
    if len(shown) > 1:
        user += "\nThe plugin has several files: write a line `FILE: <name>` before the edits of each file.\n"
    if blobs:
        user += "\n\"<data N>\" stands for embedded binary data. Never edit these lines.\n"
    dex = _dex_source(path)
    if dex:
        user += ("\n\nCompiled Android code of the original: summary of its classes, the hooks it sets, the "
                 "Telegram API it calls, its strings, then the disassembly of the key methods. It does not run on "
                 "desktop. Write the same logic in Python for the desktop branch:\n\n```smali\n" + dex + "\n```\n")
    return {
        "system": system_prompt(),
        "user": user,
        "original": kept,
        "current": shown,
        "id": ident,
        "file": os.path.basename(path),
        "library": library,
        "hosts": sorted(_hosts("\n".join(files.values()))),
        "features": _features(source),
        "sections": chosen,
        "hints": hint_lines,
        "size": len(user) + len(system_prompt()),
        "lines": source.count("\n") + 1,
        "language": language,
    }


def needed(answer, prepared):
    text = str(answer or "")
    if "```" in text:
        return []
    docs = sections()
    have = set(prepared.get("sections") or [])
    result = []
    for match in re.findall(r"(?im)^\s*NEED:\s*([\w ,-]+)$", text):
        for name in re.split(r"[ ,]+", match.strip().lower()):
            if name in docs and name not in have and name not in result:
                result.append(name)
    return result


def need_prompt(names):
    docs = sections()
    return "\n\n".join("## %s\n%s" % (name, docs[name]) for name in names) + (
        "\n\nNow return the complete ported plugin in the answer format.")


# Check

def extract(answer):
    text = str(answer or "").replace("\r\n", "\n")
    head = re.split(r"(?m)^(?:<{5,9} ?FIND|FILE:|```|NOTHING\b|REPORT\b|NEED:|REFUSE:)", text, 1)[0]
    thoughts = re.sub(r"^\W*THOUGHTS\W*:?\W*", "", head.strip(), flags=re.I).strip()
    marker = re.search(r"(?m)^\W*REPORT\b", text)
    report = text[marker.end():].strip(" :*\n`") if marker else ""
    refuse = re.search(r"(?m)^\s*REFUSE:\s*(.+)$", text)
    return {
        "thoughts": thoughts[:1500],
        "report": parse_report(report[:4000]),
        "refuse": refuse.group(1).strip()[:400] if refuse else "",
        "nothing": bool(re.search(r"(?m)^\W*NOTHING\W*$", text)),
        "edits": exd_port_edit.parse(text),
    }


def _dotted(node):
    parts = []
    while isinstance(node, ast.Attribute):
        parts.append(node.attr)
        node = node.value
    if isinstance(node, ast.Name):
        parts.append(node.id)
    return ".".join(reversed(parts))


def _guard_errors(code):
    try:
        import plugin_guard
    except Exception:
        return []
    handle, temp = tempfile.mkstemp(suffix=".plugin")
    try:
        with os.fdopen(handle, "w", encoding="utf-8") as f:
            f.write(code)
        result = plugin_guard.scan(temp)
    except Exception:
        return []
    finally:
        try:
            os.remove(temp)
        except OSError:
            pass
    errors = []
    for finding in result.get("findings") or []:
        if str(finding.get("level", "")).upper() == "CRITICAL":
            errors.append("PluginGuard critical finding %s: %s" % (finding.get("rule"), finding.get("detail")))
    return errors


_SETTING_CALLS = {"Switch", "Input", "Selector", "Text", "EditText", "Divider", "Header", "Custom"}
_VIEW_MARKERS = ("WebView", "WebApp", "BottomSheet", "BaseFragment", "UniversalFragment", "setView")


def _features(source):
    try:
        tree = ast.parse(source)
    except Exception:
        return {}
    keys = set()
    menus = set()
    for node in ast.walk(tree):
        if not isinstance(node, ast.Call):
            continue
        name = getattr(node.func, "id", getattr(node.func, "attr", ""))
        if name in _SETTING_CALLS:
            for keyword in node.keywords:
                if keyword.arg == "key" and isinstance(keyword.value, ast.Constant) and isinstance(keyword.value.value, str):
                    keys.add(keyword.value.value)
        if name in ("MenuItemData", "add_menu_item"):
            for keyword in node.keywords:
                if keyword.arg == "text" and isinstance(keyword.value, ast.Constant) and isinstance(keyword.value.value, str):
                    menus.add(keyword.value.value)
    views = sorted({marker for marker in _VIEW_MARKERS if marker in source})
    return {"keys": sorted(keys), "menus": sorted(menus), "views": views}


def _retention_errors(code, prepared):
    features = prepared.get("features") or {}
    errors = []
    lost_keys = [key for key in features.get("keys") or () if key not in code]
    if lost_keys:
        errors.append("The desktop variant lost settings: %s. Keep every setting with the same key." % (
            ", ".join(lost_keys[:12])))
    lost_menus = [text for text in features.get("menus") or () if text not in code]
    if lost_menus:
        errors.append("The desktop variant lost menu items: %s. Keep them." % ", ".join(lost_menus[:8]))
    return errors


def check(code, prepared):
    try:
        ast.parse(code)
        compile(code, "plugin", "exec")
    except SyntaxError as e:
        lines = code.splitlines()
        text = lines[e.lineno - 1].strip() if e.lineno and 0 < e.lineno <= len(lines) else ""
        return ["SyntaxError at line %s: %s. The line is: %s." % (e.lineno, e.msg, text[:200])]
    errors = []
    tree = exd_port_edit.desktop_tree(code)
    guarded = set()
    for node in ast.walk(tree):
        if isinstance(node, ast.Try):
            for inner in node.body:
                for sub in ast.walk(inner):
                    guarded.add(id(sub))
    for node in ast.walk(tree):
        if isinstance(node, (ast.Import, ast.ImportFrom)) and id(node) not in guarded:
            names = [a.name for a in node.names] if isinstance(node, ast.Import) else [node.module or ""]
            for name in names:
                root = name.split(".")[0]
                if root in _MISSING_ON[current_os()]:
                    errors.append("Line %d: module %s does not exist on %s. Remove it, use a portable "
                                  "alternative or import it inside try/except ImportError." % (
                                      node.lineno, root, _OS_NAMES[current_os()]))
                elif any(root in v for v in _MISSING_ON.values()):
                    errors.append("Line %d: module %s does not exist on every system. Import it inside "
                                  "try/except ImportError so the plugin also loads elsewhere." % (node.lineno, root))
    portable = set()
    for node in ast.walk(tree):
        if isinstance(node, ast.Constant) and isinstance(node.value, str):
            value = node.value
            if "backslash" not in portable and re.search(r"\w\\\w+\.\w{1,5}$|^\w+\\\w+\\", value) and "\n" not in value:
                portable.add("backslash")
                errors.append("Line %d: path %r uses backslashes and breaks on Linux and macOS. Use os.path.join." % (
                    node.lineno, value[:40]))
            if "envpath" not in portable and re.search(r"%(APPDATA|LOCALAPPDATA|USERPROFILE|TEMP)%|^/home/|^~/Library|^/Users/", value):
                portable.add("envpath")
                errors.append("Line %d: system-specific path %r. Use file_utils.get_plugin_dir() or os.path.expanduser." % (
                    node.lineno, value[:40]))
        if isinstance(node, ast.Subscript) and _dotted(node.value) == "os.environ" and "environ" not in portable:
            key = getattr(node.slice, "value", None)
            if key in ("APPDATA", "LOCALAPPDATA", "USERPROFILE", "PROGRAMFILES"):
                portable.add("environ")
                errors.append("Line %d: os.environ[%r] exists only on Windows. Use file_utils.get_plugin_dir()." % (
                    node.lineno, key))
        if isinstance(node, ast.Attribute) and node.attr in ("windll", "WinDLL", "oledll") and "windll" not in portable:
            portable.add("windll")
            errors.append("Line %d: ctypes.%s exists only on Windows and is blocked on desktop. Remove it." % (
                node.lineno, node.attr))
    for node in ast.walk(tree):
        if isinstance(node, ast.Constant) and isinstance(node.value, str) and re.match(r"^[A-Za-z]:[\\/]", node.value):
            errors.append("Line %d: hard-coded drive path %r. Use file_utils.get_plugin_dir() or os.path." % (
                node.lineno, node.value[:40]))
            break
    seen = set()
    for node in ast.walk(tree):
        if isinstance(node, ast.Import):
            for alias in node.names:
                root = alias.name.split(".")[0]
                if root in _FORBIDDEN_MODULES and root not in seen:
                    seen.add(root)
                    errors.append("Module %s is forbidden on desktop: import it only when not IS_DESKTOP." % root)
        elif isinstance(node, ast.ImportFrom):
            root = (node.module or "").split(".")[0]
            if root in _FORBIDDEN_MODULES and root not in seen:
                seen.add(root)
                errors.append("Module %s is forbidden on desktop: import it only when not IS_DESKTOP." % root)
        elif isinstance(node, ast.Call) and _dotted(node.func).endswith("add_hook") and (
                len(node.args) > 1 or (node.args and not (
                    isinstance(node.args[0], ast.Constant) and isinstance(node.args[0].value, str)
                    and node.args[0].value.startswith("TL_")))):
            errors.append("Line %d: add_hook takes one Telegram request or update name, for example "
                          "self.add_hook(\"TL_updateNewMessage\"). It cannot hook Android classes or methods." % node.lineno)
        elif isinstance(node, ast.Call):
            name = _dotted(node.func)
            last = name.split(".")[-1]
            if name in ("eval", "exec") or last in _FORBIDDEN_CALLS or name in _FORBIDDEN_CALLS:
                if name not in seen:
                    seen.add(name)
                    errors.append("Line %d: %s does not work on desktop. Keep the line for Android under "
                                  "`if not IS_DESKTOP:` and add a desktop variant without it." % (
                                      node.lineno, name or last))
        elif isinstance(node, ast.Constant) and isinstance(node.value, str):
            lowered = node.value.lower()
            for prefix in _ANDROID_PATHS:
                if prefix in lowered and prefix not in seen:
                    seen.add(prefix)
                    errors.append("Line %d: Android path %s. Use file_utils.get_plugin_dir()." % (
                        node.lineno, prefix))
    errors.extend(_import_errors(tree))
    errors.extend(_undefined_names(tree))
    errors.extend(_retention_errors(ast.unparse(tree), prepared))
    allowed = set(prepared.get("hosts") or [])
    for host in sorted(_hosts(code) - allowed):
        errors.append("Network host %s is not used by the original plugin. Remove it." % host)
    return errors


def _plain(error):
    return re.sub(r"^Line \d+: ", "", error)


def new_errors(code, original, prepared):
    known = {_plain(error) for error in check(original, prepared)}
    return [error for error in check(code, prepared) if _plain(error) not in known]


_SDK_MODULES = ("base_plugin", "hook_utils", "client_utils", "android_utils", "file_utils",
                "ui.settings", "ui.bulletin", "ui.alert", "markdown_utils", "intents",
                "extera_utils.text_formatting")


def _import_errors(tree):
    import importlib
    errors = []
    for node in ast.walk(tree):
        if not isinstance(node, ast.ImportFrom) or node.level or node.module not in _SDK_MODULES:
            continue
        try:
            module = importlib.import_module(node.module)
        except Exception:
            continue
        for alias in node.names:
            if alias.name in ("add_hook", "add_on_send_message_hook", "add_menu_item", "get_setting",
                              "set_setting", "log"):
                errors.append("Line %d: %s is a plugin method, call it as self.%s()." % (
                    node.lineno, alias.name, alias.name))
                continue
            if alias.name != "*" and not hasattr(module, alias.name):
                owner = next((m for m in _SDK_MODULES if _has(m, alias.name)), None)
                errors.append("Line %d: %s does not exist in %s. %s" % (
                    node.lineno, alias.name, node.module,
                    ("Write: from %s import %s" % (owner, alias.name)) if owner
                    else "Remove %s from this import." % alias.name))
    return errors


def _has(module_name, name):
    import importlib
    import inspect
    try:
        value = getattr(importlib.import_module(module_name), name, None)
    except Exception:
        return False
    if value is None or inspect.ismodule(value) or name.startswith("_"):
        return False
    return getattr(value, "__module__", module_name).split(".")[0] == module_name.split(".")[0]


def _missing_names(tree):
    import builtins
    bound = set(dir(builtins)) | {"__file__", "__name__", "__builtins__"}
    for node in ast.walk(tree):
        if isinstance(node, (ast.Import, ast.ImportFrom)):
            for alias in node.names:
                bound.add((alias.asname or alias.name).split(".")[0])
        elif isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef)):
            bound.add(node.name)
        elif isinstance(node, ast.arg):
            bound.add(node.arg)
        elif isinstance(node, ast.Name) and isinstance(node.ctx, (ast.Store, ast.Del)):
            bound.add(node.id)
        elif isinstance(node, ast.ExceptHandler) and node.name:
            bound.add(node.name)
        elif isinstance(node, (ast.Global, ast.Nonlocal)):
            bound.update(node.names)
    result = []
    for node in ast.walk(tree):
        if isinstance(node, ast.Name) and isinstance(node.ctx, ast.Load) and node.id not in bound \
                and node.id not in result:
            result.append(node.id)
    return result


_IMPORT_OWNERS = ("base_plugin", "hook_utils", "android_utils", "client_utils", "file_utils",
                  "ui.settings", "ui.bulletin", "ui.alert", "markdown_utils", "intents", "java")


def _owner_of(name):
    import importlib
    for module_name in _IMPORT_OWNERS:
        try:
            module = importlib.import_module(module_name)
        except Exception:
            continue
        if name.startswith("_") or not hasattr(module, name):
            continue
        if module_name in ("java", "base_plugin") or _has(module_name, name):
            return module_name
    return None


def autofix(code):
    try:
        tree = ast.parse(code)
    except SyntaxError:
        return code
    additions = []
    for name in _missing_names(tree):
        owner = _owner_of(name)
        if owner:
            additions.append("    from %s import %s\n" % (owner, name))
    if not additions or not any(isinstance(n, ast.Name) and n.id == exd_port_edit.FLAG for n in ast.walk(tree)):
        return code
    lines = code.splitlines(keepends=True)
    flag = next((n for n in tree.body if exd_port_edit._is_flag(n)), None)
    if flag is None:
        return code
    return "".join(lines[:flag.end_lineno]) + "if IS_DESKTOP:\n" + "".join(additions) + "".join(lines[flag.end_lineno:])


def _undefined_names(tree):
    import builtins
    bound = set(dir(builtins)) | {"__file__", "__name__", "__builtins__", "BasePlugin", "MethodHook",
                                  "MethodReplacement", "HookResult", "HookStrategy", "MenuItemData",
                                  "MenuItemType", "AppEvent", "XposedHook"}
    for node in ast.walk(tree):
        if isinstance(node, (ast.Import, ast.ImportFrom)):
            for alias in node.names:
                bound.add((alias.asname or alias.name).split(".")[0])
        elif isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef)):
            bound.add(node.name)
        elif isinstance(node, ast.arg):
            bound.add(node.arg)
        elif isinstance(node, ast.Name) and isinstance(node.ctx, (ast.Store, ast.Del)):
            bound.add(node.id)
        elif isinstance(node, ast.ExceptHandler) and node.name:
            bound.add(node.name)
        elif isinstance(node, (ast.Global, ast.Nonlocal)):
            bound.update(node.names)
        elif isinstance(node, ast.MatchAs) and node.name:
            bound.add(node.name)
    errors = []
    seen = set()
    for node in ast.walk(tree):
        if isinstance(node, ast.Name) and isinstance(node.ctx, ast.Load) and node.id not in bound \
                and node.id not in seen:
            seen.add(node.id)
            errors.append("Line %d: name %s is not defined. Import it or remove the code that uses it." % (
                node.lineno, node.id))
    return errors[:10]


def parse_report(report):
    result = {"kept": [], "changed": [], "dropped": []}
    current = None
    for raw in str(report or "").splitlines():
        line = raw.strip().strip("*").strip()
        lowered = line.lower()
        matched = None
        for key in result:
            if lowered.startswith(key + ":") or lowered.startswith(key + " :") or lowered == key:
                matched = key
        if matched:
            current = matched
            rest = line.split(":", 1)[1].strip() if ":" in line else ""
            if rest and rest.lower() not in ("none", "-", "nothing", "none."):
                result[current].append(rest.lstrip("-*• ").strip())
            continue
        if current and line:
            item = line.lstrip("-*•0123456789. ").strip()
            if item and item.lower() not in ("none", "nothing"):
                result[current].append(item)
    for key in result:
        result[key] = result[key][:20]
    return result


def fix_prompt(errors, rejected=True):
    return (
        ("The edits were not applied:\n- " if rejected else "The edits are applied, but the check found problems:\n- ")
        + "\n- ".join(errors[:20])
        + ("\n\nReturn all edits again, corrected, in the same answer format. The file is the same as before them."
           if rejected else "\n\nReturn new edits for the current file in the same answer format.")
    )


# Answer

def _diff(old, new):
    import difflib
    lines = [line for line in difflib.unified_diff(old.splitlines(), new.splitlines(), lineterm="", n=1)
             if not line.startswith(("---", "+++"))]
    return "\n".join(line[:200] for line in lines[:160])


def handle(answer, prepared, free=False):
    parsed = extract(answer)
    result = {"thoughts": parsed["thoughts"], "report": parsed["report"], "refuse": parsed["refuse"],
              "errors": [], "fix": "", "nothing": False, "applied": False}
    need = needed(answer, prepared)
    if need:
        return dict(result, need=need, fix=need_prompt(need))
    if parsed["refuse"] and not parsed["edits"]:
        return result
    current = prepared.get("current") or {}
    if not parsed["edits"]:
        if parsed["nothing"]:
            return dict(result, nothing=True)
        errors = ["The requested sections are already given above."] if re.search(r"(?m)^\s*NEED:", str(answer)) else [
            "The answer has no FIND and REPLACE edits. If nothing has to change, write the line NOTHING."]
        return dict(result, errors=errors, fix=fix_prompt(errors))
    files, errors = exd_port_edit.apply(current, parsed["edits"])
    if errors:
        return dict(result, errors=errors, fix=fix_prompt(errors))
    originals, blobs = _hide(_files(prepared["original"]))
    changed, diff = 0, []
    for name in list(files):
        if files[name] == current.get(name):
            continue
        code = exd_port_edit.complete(files[name], _client_version(), "__id__" in files[name])
        code = autofix(code)
        found = exd_port_edit.android_errors(originals[name], code) or (
            [] if free else new_errors(code, originals[name], prepared))
        if name and found:
            found = ["%s: %s" % (name, text) for text in found]
        errors.extend(found)
        files[name] = code
        diff.append(_diff(originals[name], code))
        old = set(originals[name].splitlines())
        changed += sum(line not in old for line in code.splitlines())
    if errors:
        return dict(result, errors=errors, fix=fix_prompt(errors))
    if not free and not zipfile.is_zipfile(prepared["original"]):
        known = set(_guard_errors(_reveal(originals[""], blobs)))
        errors = [error for error in _guard_errors(_reveal(files[""], blobs)) if error not in known]
        if errors:
            return dict(result, errors=errors, fix=fix_prompt(errors))
    return dict(result, applied=True, current=files, added=changed, diff="\n".join(diff))


# Detailed check

_STEP_NAMES = {"load": "start", "hooks": "hooks", "menu": "menu items", "settings": "settings",
               "windows": "windows", "unload": "unload"}


def describe_run(result, crash="", hang="", first=False):
    if not result:
        text = "The plugin hung and was stopped. Where it was:\n" + hang[-1200:] if hang.strip() else \
            "The check process failed:\n" + crash[-900:]
        return text, 1
    lines, count = [], 0
    for step in result.get("steps") or []:
        errors = step.get("errors") or []
        for error in errors:
            count += 1
            place = " (line %d, %s)" % (error["line"], error["function"]) if error.get("line") else ""
            lines.append("- %s: %s%s\n%s" % (_STEP_NAMES.get(step["key"], step["key"]), error["text"], place,
                                           error.get("trace") or ""))
        if step["key"] == "hooks":
            if step.get("missing"):
                lines.append("- hooks without a desktop counterpart: %s" % ", ".join(step["missing"][:20]))
            if step.get("silent"):
                lines.append("- hooks that are connected but were not called by test events: %s" % (
                    ", ".join(step["silent"][:20])))
    if result.get("warnings"):
        lines.append("- messages in the log: " + " | ".join(result["warnings"][:8]))
    speed = result.get("speed") or {}
    if speed.get("worst", 0) > 100:
        count += 1
        lines.append("- one call took %d ms on the main thread, move the work to run_on_queue" % speed["worst"])
    for scene in (result.get("scenes") or [])[:6]:
        lines.append("- window %r:\n%s" % (scene["title"], scene["outline"][:1500]))
    head = "The plugin was started on test data without network and sending" + (
        ", before any changes" if first else "") + ". Errors: %d." % count
    return head + "\n" + "\n".join(lines), count


def write(prepared, target):
    os.makedirs(os.path.dirname(os.path.abspath(target)), exist_ok=True)
    original = prepared["original"]
    _, blobs = _hide(_files(original))
    current = {name: _reveal(text, blobs) for name, text in (prepared.get("current") or {}).items()}
    if not zipfile.is_zipfile(original):
        with open(target, "w", encoding="utf-8", newline="\n") as f:
            f.write(current[""])
        return target
    with zipfile.ZipFile(original) as source, zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as out:
        for item in source.infolist():
            data = current[item.filename].encode("utf-8") if item.filename in current else source.read(item.filename)
            out.writestr(item, data)
    return target


def save(prepared, out_dir):
    name = re.sub(r"[^A-Za-z0-9_.-]", "_", str(prepared.get("id") or "")).lstrip(".") or "plugin"
    return write(prepared, os.path.join(out_dir, name + os.path.splitext(prepared["original"])[1]))


# Check folder

def stage(prepared, out_dir, extra):
    import json
    import shutil
    folder = os.path.join(out_dir, "check")
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(os.path.join(folder, "settings"))
    write(prepared, os.path.join(folder, "plugins", os.path.basename(prepared["original"])))
    with open(os.path.join(folder, "job.json"), "w", encoding="utf-8") as f:
        json.dump(extra, f)
    return folder


def collect(folder, first):
    import json
    import shutil

    def text(name):
        try:
            with open(os.path.join(folder, name), encoding="utf-8", errors="replace") as f:
                return f.read()
        except OSError:
            return ""
    try:
        result = json.loads(text("result.json") or "null")
    except ValueError:
        result = None
    import exd_port_run
    message, errors = describe_run(result, exd_port_run.private(text("crash.txt")),
                                   exd_port_run.private(text("hang.txt")), first)
    shutil.rmtree(folder, ignore_errors=True)
    return {"result": result, "message": message, "errors": errors}


def next_prompt(message, errors, first=False):
    if first:
        return "\n\nResult of the detailed check:\n" + message
    return ("Result of the detailed check:\n" + message + (
        "\n\nFix the problems with new edits for the current file in the same answer format. If a problem cannot be "
        "fixed on desktop, write NOTHING and explain it in REPORT." if errors else ""))
