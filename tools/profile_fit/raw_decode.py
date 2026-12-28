import contextlib
import ctypes
import functools
import glob
import os

import numpy as np

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")


class UnsupportedRaw(RuntimeError):
    pass


class _Info(ctypes.Structure):
    _fields_ = [("make", ctypes.c_char * 64), ("model", ctypes.c_char * 64),
                ("width", ctypes.c_int32), ("height", ctypes.c_int32), ("orientation", ctypes.c_int32),
                ("crop", ctypes.c_int32 * 4), ("cfa_size", ctypes.c_int32), ("cfa", ctypes.c_int32 * 36),
                ("black", ctypes.c_float * 36), ("white", ctypes.c_float),
                ("baseline_exposure", ctypes.c_float), ("wb_gain", ctypes.c_float * 3),
                ("has_maker_matrix", ctypes.c_int32), ("maker_matrix", ctypes.c_float * 9)]


@functools.lru_cache(None)
def _library():
    path = os.environ.get("RAWDECODE_DLL")
    if not path:
        found = glob.glob(os.path.join(ROOT, "build", "**", "rawdecode_c.dll"), recursive=True)
        if not found:
            raise UnsupportedRaw("rawdecode_c not found: build submodules/rawdecode or set RAWDECODE_DLL")
        path = max(found, key=os.path.getmtime)
    lib = ctypes.CDLL(os.path.abspath(path))
    lib.rawdecode_extensions.restype = ctypes.c_char_p
    lib.rawdecode_open.argtypes = [ctypes.c_char_p, ctypes.POINTER(ctypes.c_void_p)]
    lib.rawdecode_get_info.argtypes = [ctypes.c_void_p, ctypes.POINTER(_Info)]
    lib.rawdecode_decode.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    lib.rawdecode_message.argtypes = [ctypes.c_void_p]
    lib.rawdecode_message.restype = ctypes.c_char_p
    lib.rawdecode_close.argtypes = [ctypes.c_void_p]
    lib.rawdecode_close.restype = None
    return lib


def extensions():
    return _library().rawdecode_extensions().decode().split()


def supported(path):
    return os.path.splitext(path)[1].lower() in extensions()


@contextlib.contextmanager
def _opened(path):
    lib, handle, info = _library(), ctypes.c_void_p(), _Info()

    def check(status):
        if status:
            raise UnsupportedRaw(f"{path}: {(lib.rawdecode_message(handle) or b'').decode()}")

    try:
        check(lib.rawdecode_open(os.fsencode(path) if os.name != "nt" else path.encode("mbcs"), ctypes.byref(handle)))
        check(lib.rawdecode_get_info(handle, ctypes.byref(info)))
        yield lib, handle, info, check
    finally:
        lib.rawdecode_close(handle)


def camera_model(path):
    with _opened(path) as (_, _, info, _):
        return info.model.decode("latin1")


def decode(path):
    with _opened(path) as (lib, handle, info, check):
        bayer = np.empty((info.height, info.width), np.uint16)
        check(lib.rawdecode_decode(handle, bayer.ctypes.data))
    matrix = np.array(info.maker_matrix, float).reshape(3, 3)
    return {"bayer": bayer, "cfa": np.array(info.cfa)[:info.cfa_size ** 2].reshape(info.cfa_size, -1),
            "crop": tuple(info.crop), "orientation": info.orientation, "model": info.model.decode("latin1"),
            "black": float(np.mean(info.black[:info.cfa_size ** 2])), "white": float(info.white), "wb": np.array(info.wb_gain, float),
            "baseline_exposure": float(info.baseline_exposure),
            "maker_matrix": matrix if info.has_maker_matrix else None}
