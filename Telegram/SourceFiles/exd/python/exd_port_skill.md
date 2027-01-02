## Task

1. List every feature of the plugin from its settings, menu items, hooks and texts.
2. For each feature decide: keep as is, keep through a supported hook, rewrite with the replacement table, or drop.
3. Write the plugin with the minimal number of changes. Keep the original strings, settings keys and network hosts.
4. Check the result against the hard rules and the self check.
5. After the code, write a short REPORT with three sections: kept, changed, dropped.

## Plugin file

```python
from base_plugin import BasePlugin, HookResult, HookStrategy, MenuItemData, MenuItemType
from ui.settings import Header, Divider, Switch, Selector, Input, Text
from ui.bulletin import BulletinHelper
from client_utils import send_text, send_request, run_on_queue

__id__ = "example_exd"
__name__ = "Example"
__version__ = "1.0"
__author__ = "@author"
__description__ = "What the plugin does"
__icon__ = "exteraPlugins/1"
__desktop__ = True
__ported_from__ = "example 1.0"
__desktop_os__ = "windows"


class ExamplePlugin(BasePlugin):
    def on_plugin_load(self):
        self.add_on_send_message_hook()

    def on_send_message_hook(self, account, params):
        if params.message and params.message.startswith(".hi"):
            params.message = "Hello"
            return HookResult(strategy=HookStrategy.MODIFY, params=params)
        return HookResult()
```

Rules for the file:
- Metadata is literal: no expressions, no f-strings.
- A ported plugin keeps `__author__`, `__description__`, `__icon__`, `__requirements__`, `__name__` and `__version__`. `__id__` is the original id plus `_exd`, at most 32 characters. `__ported_from__` is `"<original id> <original version>"`.
- `__desktop_os__` is `windows`, `linux` or `macos`: the system the plugin was tested on. The same file must work on all three systems.
- Exactly one class that inherits `BasePlugin`. A library plugin (imported by other plugins, for example `zwylib`) has no such class and keeps its original id.

{rules}

{sections}

## Replacement table

| Android pattern | Desktop replacement |
|---|---|
| Hook on the send button | `add_on_send_message_hook` and `on_send_message_hook`, edit `params.message`, return `HookResult(strategy=HookStrategy.MODIFY, params=params)` |
| Hook on `processUpdates` | `self.add_hook("TL_updateNewMessage")`, `self.add_hook("TL_updateNewChannelMessage")`, `on_update_hook` |
| Hook on a TL request | `self.add_hook("TL_<request>")` and `pre_request_hook` / `post_request_hook` |
| Button added to the chat header view | `MenuItemType.CHAT_ACTION_MENU` |
| Action on a message by long press | `MenuItemType.MESSAGE_CONTEXT_MENU` |
| Drawer or profile buttons | `MenuItemType.DRAWER_MENU`, `MenuItemType.PROFILE_ACTION_MENU` |
| Custom `View` screens | keep them: Android views, `Dialog`, `BottomSheet`, `BaseFragment` and `UniversalFragment` work; `WebApp` for rich web screens |
| `Toast.makeText` | keep it, or `BulletinHelper.show_info(text)` |
| `SharedPreferences` | `self.get_setting(key, default)`, `self.set_setting(key, value)` |
| `getFilesDir()`, `/sdcard/...` | `file_utils.get_plugin_dir()` |
| `AndroidUtilities.runOnUIThread(r, delay)` | `run_on_ui_thread(fn, delay)` |
| Drawing on `Canvas` in chat cells | change text through `ChatMessageCell.setMessageObject`, drop the drawing |
| Hooks on `isPremium`, `premiumFeaturesBlocked` | keep the hook; exDesktop also has local Premium settings that unlock the same client features |
| Camera capture | drop (no camera API on desktop); `ChatAttachAlert` and `openAttachMenu` hooks are kept, they fire on the attach button |
| Embedded DEX code | find what it does from the Python call sites; rewrite all its logic in Python, including its screens with Android views, BaseFragment or WebView; drop only drawing code, delete the blob |
| DEX or native code downloaded at runtime | rewrite in Python or drop: such plugins are blocked |
| Native libraries through `ctypes` | use a pure Python package from PyPI or drop |

## Self check

- The file parses as Python 3.11 and every name used is imported or defined.
- Metadata is literal, `__desktop__ = True`, `__desktop_os__` is set, a ported `__id__` ends with `_exd`.
- No forbidden module, call, path, new host, embedded binary or runtime code download.
- `add_hook` gets one TL name. Android method hooks are kept for every target from section Hooks and for methods of emulated classes.
- Every dropped feature is listed in REPORT.
- No feature was replaced by a stub, an empty function or a "not available on desktop" message, and no screen or web page was turned into settings fields.
