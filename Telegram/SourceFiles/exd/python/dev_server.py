import enum

from base_plugin import BasePlugin

_REASON = ("The development server is not available on desktop: a local port that accepts plugin code would bypass the "
           "plugin check. Put the .plugin file into the plugins folder or open it in the client.")


class DebuggerPlatform(enum.Enum):
    PyCharm = "pycharm"
    VSCode = "vscode"


class Callback:
    def __init__(self, fn):
        self._fn = fn

    def run(self, arg):
        self._fn(arg)


class DebuggerEventListener(BasePlugin):
    def __init__(self, host, port, platform):
        super().__init__()
        self.id = "debugger_event_listener"
        self.name = "Debugger"
        self.enabled = False
        self.initialized = False
        self.host, self.port, self.platform = host, port, platform

    def on_app_event(self, event_type):
        raise RuntimeError(_REASON)


class DevServer:
    DEFAULT_HOST = "127.0.0.1"
    DEFAULT_PORT = 42690
    SOCKET_TIMEOUT = 1
    BUFFER_SIZE = 4096
    PYCHARM_DEBUGGER_DIR = None

    @classmethod
    def start_server(cls, host=None, port=None):
        raise RuntimeError(_REASON)

    @classmethod
    def stop_server(cls):
        return False

    @classmethod
    def setup_remote_debugging(cls, host, port, platform):
        raise RuntimeError(_REASON)

    @classmethod
    def stop_remote_debugging(cls, platform):
        return False
