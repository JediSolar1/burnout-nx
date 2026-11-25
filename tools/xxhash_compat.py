"""Offline XXH3 subset backed by the repository's vendored xxHash.

Used only when the optional Python xxhash package is absent. Build the local
DLL with tools/build_python_xxhash.bat; no installation or download is needed.
"""
import ctypes
from pathlib import Path

_path = Path(__file__).resolve().parents[1] / 'out/python/xxhash.dll'
if not _path.is_file():
    raise ImportError('Run tools/build_python_xxhash.bat for offline XXH3 support')
_lib = ctypes.CDLL(str(_path))
_hash = _lib.XXH3_64bits
_hash.argtypes = (ctypes.c_void_p, ctypes.c_size_t)
_hash.restype = ctypes.c_uint64


def xxh3_64_intdigest(data):
    data = bytes(data)
    return _hash(data, len(data))


def xxh3_64_hexdigest(data):
    return f'{xxh3_64_intdigest(data):016x}'
