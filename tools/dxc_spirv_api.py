#!/usr/bin/env python3
"""burnout-nx (2026-11-22): dxc's command line for a SPIR-V header, through a dxcompiler.dll's API.

The Windows SDK's dxc.exe and dxcompiler.dll are built without SPIR-V code generation ("SPIR-V CodeGen not available"),
and dxc.exe rejects -spirv in its own option parser whatever library it loads. RenderDoc 1.46 ships the DirectX Shader
Compiler's release library (plugins/d3d12/dxcompiler.dll, 1.8.2407), which has it. This calls that library's
IDxcCompiler3::Compile with the arguments dxc.exe would get and writes what `-Fh OUT -Vn NAME` writes: a C header
holding the object as `const unsigned char NAME[]`. No download: the library is on this PC already.

  python tools/dxc_spirv_api.py --dll <dxcompiler.dll> -T vs_6_0 -E main [dxc options] -Fh OUT.h -Vn NAME SRC.hlsl
  python tools/dxc_spirv_api.py --dll <dxcompiler.dll> ... -Fo OUT.spv SRC.hlsl

Includes resolve next to SRC (the library's default include handler). Exit code 1 with the compiler's messages on
an error.
"""
import ctypes
import os
import sys
import uuid
from ctypes import POINTER, byref, c_long, c_size_t, c_uint32, c_void_p, c_wchar_p

CLSID_COMPILER = '73e22d93-e6ce-47f3-b5bf-f0664f39c1b0'
CLSID_UTILS = '6245d6af-66e0-48fd-80b4-4d271796748c'
IID_COMPILER3 = '228b4687-5a6a-4730-900c-9702b2203f54'
IID_UTILS = '4605c4cb-2019-492a-ada4-65f20bb7d67f'
IID_RESULT = '58346cda-dde7-4497-9461-6f87af5e0659'


def guid(s):
    return (ctypes.c_ubyte * 16)(*uuid.UUID(s).bytes_le)


def method(obj, index, restype, *argtypes):
    vtable = ctypes.cast(obj, POINTER(c_void_p)).contents.value
    fn = ctypes.cast(vtable + index * ctypes.sizeof(c_void_p), POINTER(c_void_p)).contents.value
    return ctypes.WINFUNCTYPE(restype, c_void_p, *argtypes)(fn)


class DxcBuffer(ctypes.Structure):
    _fields_ = [('Ptr', c_void_p), ('Size', c_size_t), ('Encoding', c_uint32)]


def blob_bytes(blob):
    if not blob:
        return b''
    size = method(blob, 4, c_size_t)(blob)
    ptr = method(blob, 3, c_void_p)(blob)
    return ctypes.string_at(ptr, size) if size else b''


def compile_source(dll_path, src, args):
    dll = ctypes.WinDLL(dll_path)
    dll.DxcCreateInstance.restype = c_long
    compiler, utils = c_void_p(), c_void_p()
    if dll.DxcCreateInstance(guid(CLSID_COMPILER), guid(IID_COMPILER3), byref(compiler)) < 0:
        raise RuntimeError('no IDxcCompiler3 in ' + dll_path)
    if dll.DxcCreateInstance(guid(CLSID_UTILS), guid(IID_UTILS), byref(utils)) < 0:
        raise RuntimeError('no IDxcUtils in ' + dll_path)
    includes = c_void_p()
    if method(utils, 9, c_long, POINTER(c_void_p))(utils, byref(includes)) < 0:  # CreateDefaultIncludeHandler
        raise RuntimeError('no default include handler')
    with open(src, 'rb') as f:
        text = f.read()
    keep = ctypes.create_string_buffer(text, len(text) or 1)
    buffer = DxcBuffer(ctypes.cast(keep, c_void_p), len(text), 0)  # DXC_CP_ACP: the library detects a BOM
    full = list(args) + [os.path.abspath(src)]
    argv = (c_wchar_p * len(full))(*full)
    result = c_void_p()
    iid = guid(IID_RESULT)
    hr = method(compiler, 3, c_long, POINTER(DxcBuffer), POINTER(c_wchar_p), c_uint32, c_void_p, c_void_p,
                POINTER(c_void_p))(compiler, byref(buffer), argv, len(full), includes, ctypes.cast(iid, c_void_p),
                                   byref(result))
    if hr < 0 or not result:
        raise RuntimeError('IDxcCompiler3::Compile failed: %08X' % (hr & 0xFFFFFFFF))
    status = c_long()
    method(result, 3, c_long, POINTER(c_long))(result, byref(status))
    errors = c_void_p()
    method(result, 5, c_long, POINTER(c_void_p))(result, byref(errors))
    messages = blob_bytes(errors).rstrip(b'\0').decode('utf-8', 'replace')
    obj = c_void_p()
    method(result, 4, c_long, POINTER(c_void_p))(result, byref(obj))
    return status.value, blob_bytes(obj), messages


def main(argv):
    dll = header = name = obj_out = None
    rest = []
    i = 0
    while i < len(argv):
        a = argv[i]
        if a in ('--dll', '-Fh', '-Vn', '-Fo'):
            v = argv[i + 1]
            i += 2
            if a == '--dll':
                dll = v
            elif a == '-Fh':
                header = v
            elif a == '-Vn':
                name = v
            else:
                obj_out = v
            continue
        rest.append(a)
        i += 1
    if not dll or not rest or not (header or obj_out):
        sys.stderr.write(__doc__)
        return 2
    src, args = rest[-1], rest[:-1]
    status, data, messages = compile_source(dll, src, args)
    if messages:
        sys.stderr.write(messages + '\n')
    if status < 0 or not data:
        sys.stderr.write('dxc_spirv_api: %s failed (%08X)\n' % (src, status & 0xFFFFFFFF))
        return 1
    if obj_out:
        with open(obj_out, 'wb') as f:
            f.write(data)
    if header:
        lines = ['const unsigned char %s[] = {' % (name or 'g_shader')]
        for off in range(0, len(data), 16):
            lines.append('  ' + ', '.join('0x%02x' % b for b in data[off:off + 16]) + ',')
        lines.append('};')
        with open(header, 'w', newline='\n') as f:
            f.write('\n'.join(lines) + '\n')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
