__version__ = "1.4.6.5"
version = tuple(int(part) for part in __version__.split("."))
version_str = __version__
__beta__ = False
beta = __beta__

_SAFE_MODE_IMPORTER_TAG = "extera.plugins_pysdk.SafeModeImporter"


class SafeModeImporter:
    IS_OLD_VERSION = False
    I = True
    E = False

    def find_spec(self, fullname, path, target=None):
        return None

    @classmethod
    def c(cls):
        return True


Z = SafeModeImporter.INSTANCE = SafeModeImporter()
Z.__safe_mode_importer_tag__ = _SAFE_MODE_IMPORTER_TAG


class X:
    BUILD_VERSION = 67000


__desktop__ = True


def check_safemode():
    return True


def __start__(*args, **kwargs):
    return None


def __stop__(*args, **kwargs):
    return None


def setup_hooks():
    return None
