## send
Change or cancel outgoing messages:
```python
def on_plugin_load(self):
    self.add_on_send_message_hook()

def on_send_message_hook(self, account, params):
    params.message = params.message.upper()
    return HookResult(strategy=HookStrategy.MODIFY, params=params)
```
`HookStrategy.CANCEL` cancels sending. `params` has `message`, `peer`, `entities`, `replyToMsg`.

## requests
Change or block any Telegram API request (TL names from the schema):
```python
def on_plugin_load(self):
    self.add_hook("TL_messages_sendReaction")

def pre_request_hook(self, request_name, account, request):
    request.big = True
    return HookResult(strategy=HookStrategy.MODIFY, request=request)

def post_request_hook(self, request_name, account, response, error):
    return HookResult()
```
Send a request: `client_utils.send_request(request, callback)` where `callback(response, error)`.

## updates
React to incoming updates:
```python
def on_plugin_load(self):
    self.add_hook("TL_updateNewMessage")
    self.add_hook("TL_updateNewChannelMessage")

def on_update_hook(self, update_name, account, update):
    return HookResult()
```

## menus
```python
self.add_menu_item(MenuItemData(menu_type=MenuItemType.MESSAGE_CONTEXT_MENU, text=..., on_click=lambda context: ...))
```
Types: MESSAGE_CONTEXT_MENU (context has message, dialog_id, account), CHAT_ACTION_MENU (dialog_id), DRAWER_MENU, PROFILE_ACTION_MENU (dialog_id).

## settings
```python
from ui.settings import Header, Divider, Switch, Selector, Input, Text

def create_settings(self):
    return [Header(text="Main"), Switch(key="enabled", text="Enabled", default=True),
            Selector(key="mode", text="Mode", default=0, items=["A", "B"]),
            Input(key="token", text="Token", default="")]
```
Read with `self.get_setting("enabled", True)`, write with `self.set_setting(key, value)`.

## ui
`from ui.bulletin import BulletinHelper` and `BulletinHelper.show_info(text)`, `show_error`, `show_success`.
`from ui.alert import AlertDialogBuilder`: `builder = AlertDialogBuilder(None)`, `set_title`, `set_message`, `set_items(items, on_click)`, `set_view(view)`, `set_positive_button(text, on_click)`, `show()`.
`from android_utils import run_on_ui_thread, copy_to_clipboard`.
Android views work and are shown in client windows: LinearLayout, FrameLayout, ScrollView, TextView, EditText, Button, Switch, CheckBox, SeekBar, ProgressBar, ImageView, Canvas with Paint, BottomSheet, AlertDialog.Builder with setView, Dialog, PopupWindow, WindowManager.addView for floating windows, Telegram cells (TextCell, TextCheckCell, TextSettingsCell, HeaderCell, UserCell), BaseFragment and UniversalFragment screens opened with presentFragment. android.webkit.WebView and ui.webapp.WebApp open web pages.

## md3
Ready elements in the client style. The client draws them, so the theme, fonts and hover states match the application. They exist only on desktop: import them inside a desktop branch.
```python
def _desktop_show(self, stats):
    import exd_ui
    m = exd_ui.md3
    self.sheet = m.show("Statistics", m.Column(
        m.Header("Main"),
        m.Row("Messages", value="1284", icon="chat"),
        m.Row("Export", "Saves a file", icon="download", on_click=self.export),
        m.SwitchRow("Show in profile", self.get_setting("profile", True), lambda value: self.set_setting("profile", value)),
        m.Slider("Days", 30, 1, 365, on_change=self.set_days, format=lambda value: "%d d" % value),
        m.Chips(["Day", "Week", "Month"], selected=1, on_change=self.set_period),
        m.Buttons(m.Button("Close", lambda view: self.sheet.dismiss(), look="tonal"), m.Button("Update", self.refresh))))
```
- `Header(text)`; `Row(title, subtitle="", icon="", value="", on_click=None, danger=False)`; `SwitchRow(title, checked, on_change, subtitle, icon)`; `Slider(title, value, minimum, maximum, on_change, on_release, format)`; `Chips(items, selected, on_change, multiple=False)`; `Button(text, on_click, look, icon)` with look filled, tonal, text or danger; `Buttons(...)` puts buttons in one line; `Card(...)` is a rounded block for any Android views; `Column(...)` is a vertical list with `add(view)`.
- `on_click` gets the pressed view, `on_change` gets the new value. `row.set(title=..., value=...)` changes a shown element.
- Neighbouring rows join into one rounded group by themselves. Do not set sizes, colours, backgrounds or margins.
- `show(title, view)` opens a window and returns a sheet with `dismiss()`. The elements are Android views, so they also work in BottomSheet, AlertDialog.setView and next to TextView or ImageView.

## client
`from client_utils import send_text, send_message, send_photo, send_document, edit_message, run_on_queue, get_last_fragment, get_selected_account`.
`send_text(dialog_id, text)`, `run_on_queue(fn)` runs work in background.

## files
`file_utils.get_plugin_dir()`, `get_cache_dir()`, `get_files_dir()` and plain `open` inside them. FileLoader.loadFile downloads Telegram documents to getPathToAttach and posts NotificationCenter.fileLoaded. MediaMetadataRetriever reads duration, size and frames of local media. MediaPlayer plays local audio files.

## hooks
These Android hooks work on desktop with `self.hook_all_methods(find_class("org.telegram.ui.ChatActivity"), "onResume", Handler())` or `self.hook_method(cls.getDeclaredMethod("onResume"), Handler())`, where Handler has before_hooked_method(self, param) and after_hooked_method(self, param):
- SendMessagesHelper.sendMessage: param.args[0].message is the outgoing text, param.setResult(None) cancels sending.
- MessagesController.processNewMessages: param.args[0] is a list with one MessageObject.
- ChatActivity onResume/createView (chat opened), onPause/onFragmentDestroy (chat left): param.thisObject.getDialogId().
- ProfileActivity onResume/createView (profile opened), onPause (profile closed).
- DialogsActivity onResume (chat list shown), onPause (chat opened from the list).
- LaunchActivity onCreate (plugin loaded), onResume (window activated), onPause (window deactivated).
- Browser.openUrl: param.args[1] is the url of every clicked link, param.setResult(None) stops opening it.
- LaunchActivity.handleIntent: param.args[0].getData() is the tg:// link, param.setResult(True) stops handling it.
- MediaController.playMessage: param.args[0] is the MessageObject being played, param.setResult(False) stops playback. AudioPlayerAlert.updateTitle runs after playback starts.
- ChatActivityEnterView.setReplyingMessageObject: param.args[0] is the MessageObject chosen for reply, param.setResult(None) cancels.
- VoIPHelper.startCall: param.args[0] is the TL_user, param.args[1] is True for video, param.setResult(None) cancels the call.
- PluginsController.setPluginEnabled(id, enabled), PythonPluginsEngine.loadPlugin/unloadPlugin(id), LocaleController.applyLanguage run on real client actions.
- ChatMessageCell.setMessageObject: assign param.args[0].messageText to change the text shown in the chat (display only).
- ChatAvatarContainer.updateSubtitle: param.thisObject.setSubtitle(text) replaces the chat header status.
- android.webkit.WebView and ui.webapp.WebApp(title, html=..., on_message=...) open an HTML window; JS uses exd.send(data) and exd.onMessage(fn). Prefer it over Android popups with custom views.
- Methods and constructors of emulated classes (AlertDialog.Builder, BottomSheet, AndroidUtilities, Browser and others in section java), with hook filters (HookFilter, hook_filters) and XposedHelpers.findAndHookMethod.
Other targets have no desktop counterpart: such a hook is skipped and does not break the plugin.

## java
Emulated: java.lang basics, java.util collections, File, FileInputStream, FileOutputStream, ByteArrayOutputStream, ByteBuffer, android.graphics.Color, BitmapFactory (decodeFile, decodeByteArray, Options), Bitmap (getWidth, compress), PorterDuff, android.os.Build, Handler, Looper, Bundle, Log, Base64, InputType, DialogInterface, Context (getSystemService(Context.CLIPBOARD_SERVICE) with setPrimaryClip(ClipData.newPlainText(label, text))), R (R.drawable.name gives the name), UserObject, ChatObject, LocaleController, MessageObject fields.
Working Telegram classes: NotificationCenter.getInstance(account).addObserver(delegate, NotificationCenter.didReceiveNewMessages) delivers new messages to didReceivedNotification(id, account, dialog_id, messages, scheduled); postNotificationName works between plugins. SendMessagesHelper.getInstance(account).sendMessage(SendMessagesHelper.SendMessageParams.of(text, dialog_id)) sends text. PluginsController.getInstance().plugins, getPlugin(id), isPluginEnabled(id), setPluginEnabled(id, bool). Utilities.Callback, Utilities.stageQueue.postRunnable. FileLoader paths point to the plugin cache: files are not downloaded. Prefer plain Python.

## network
`requests` and `urllib` work. The user approves each host on first use.

## dex
The original carries compiled Java code (a base64, zlib, bz2 or lzma blob loaded with InMemoryDexClassLoader or DexClassLoader). Desktop has no Java, so the logic of that code moves into the Python plugin itself. The request contains a summary of the DEX: its classes and methods, the hooks it sets, the Telegram API it calls, its strings and the disassembly of the key methods.
1. Read the summary first. Every hook the DEX sets is a feature: port each one with hook_method or hook_all_methods on the same class and method, the desktop maps them to its own hook points.
2. Translate the key methods line by line into Python: conditions, loops, string handling, settings keys, texts and the Telegram calls (MessagesController, SendMessagesHelper, MediaDataController, NotificationCenter and the rest work on desktop).
3. Keep the settings, texts and behaviour of the original. Do not replace a feature with a settings field or a text input.
4. Drop a part only when desktop physically has no such thing (vibration, Android camera, home screen widgets, Android system services) and name it with the reason in the report.
5. The original blob and its loader stay in the Android branch. The desktop branch must not load it.

## native
The original loads a native library (.so) with ctypes: emulators, audio processing, Android system tools. Desktop blocks native code.
1. If a pure Python package from PyPI does the same work, use it and list it in __requirements__.
2. Otherwise leave the call in the Android branch only and list the feature in the report. Never load .so, .dll or .pyd files on desktop.

## libraries
A library plugin has no BasePlugin class: other plugins import it by its id (for example cactuslib, zwylib, plugins_manager).
1. Keep every public function and class name and signature. Add desktop branches only inside them.
2. A plugin that depends on a library keeps its import unchanged.
