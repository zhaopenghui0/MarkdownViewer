"""Verify every ICO image is embedded unchanged in the Windows executable."""

import ctypes
import struct
import sys
from ctypes import wintypes
from pathlib import Path


def main():
    executable, icon_path = map(Path, sys.argv[1:])
    icon = icon_path.read_bytes()
    reserved, kind, count = struct.unpack_from("<HHH", icon)
    assert (reserved, kind) == (0, 1)
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.LoadLibraryExW.argtypes = (wintypes.LPCWSTR, wintypes.HANDLE, wintypes.DWORD)
    kernel.LoadLibraryExW.restype = wintypes.HMODULE
    kernel.FindResourceW.argtypes = (wintypes.HMODULE, ctypes.c_void_p, ctypes.c_void_p)
    kernel.FindResourceW.restype = ctypes.c_void_p
    kernel.SizeofResource.argtypes = (wintypes.HMODULE, ctypes.c_void_p)
    kernel.SizeofResource.restype = wintypes.DWORD
    kernel.LoadResource.argtypes = (wintypes.HMODULE, ctypes.c_void_p)
    kernel.LoadResource.restype = ctypes.c_void_p
    kernel.LockResource.argtypes = (ctypes.c_void_p,)
    kernel.LockResource.restype = ctypes.c_void_p
    kernel.FreeLibrary.argtypes = (wintypes.HMODULE,)
    module = kernel.LoadLibraryExW(str(executable.resolve()), None, 2)
    if not module:
        raise ctypes.WinError(ctypes.get_last_error())

    def resource(name, resource_type):
        info = kernel.FindResourceW(module, name, resource_type)
        if not info:
            raise ctypes.WinError(ctypes.get_last_error())
        size = kernel.SizeofResource(module, info)
        data = kernel.LockResource(kernel.LoadResource(module, info))
        assert data and size
        return ctypes.string_at(data, size)

    try:
        group = resource(101, 14)
        assert struct.unpack_from("<HHH", group) == (0, 1, count)
        for index in range(count):
            entry = struct.unpack_from("<BBBBHHII", icon, 6 + index * 16)
            embedded = struct.unpack_from("<BBBBHHIH", group, 6 + index * 14)
            # Pillow uses planes=0 for PNG-backed frames; windres normalizes
            # the resource directory to planes=1 without changing image data.
            assert entry[:4] == embedded[:4], (index, entry, embedded)
            assert embedded[4] == (entry[4] or 1), (index, entry, embedded)
            assert entry[5:7] == embedded[5:7], (index, entry, embedded)
            size, offset = entry[-2:]
            assert resource(embedded[-1], 3) == icon[offset:offset + size]
        print(f"PASS: {count} icon sizes embedded byte-for-byte in {executable}")
    finally:
        kernel.FreeLibrary(module)


if __name__ == "__main__":
    main()
