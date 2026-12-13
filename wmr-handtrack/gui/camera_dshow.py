# -*- coding: utf-8 -*-
"""DirectShow 摄像头枚举（纯 ctypes，无需 pywin32）

只读设备列表，不打开任何设备，顺序与 OpenCV 的 DSHOW 后端一致。
"""
import ctypes
from ctypes import (POINTER, byref, c_int, c_uint, c_ulong, c_ushort, c_void_p,
                    c_wchar_p, Structure, Union)
from ctypes.wintypes import LPCWSTR

ole32 = ctypes.WinDLL("ole32")
oleaut32 = ctypes.WinDLL("oleaut32")

CLSCTX_INPROC_SERVER = 1


class GUID(Structure):
    _fields_ = [("Data1", c_ulong), ("Data2", c_ushort), ("Data3", c_ushort),
                ("Data4", ctypes.c_ubyte * 8)]

    def __init__(self, s):
        super().__init__()
        s = s.strip("{}")
        a, b, c, d, e = s.split("-")
        self.Data1 = int(a, 16)
        self.Data2 = int(b, 16)
        self.Data3 = int(c, 16)
        rest = bytes.fromhex(d + e)
        for i in range(8):
            self.Data4[i] = rest[i]


CLSID_SystemDeviceEnum = GUID("{62BE5D10-60EB-11D0-BD3B-00A0C911CE86}")
CLSID_VideoInputDeviceCategory = GUID("{860BB310-5D01-11D0-BD3B-00A0C911CE86}")
IID_ICreateDevEnum = GUID("{29840822-5B84-11D0-BD3B-00A0C911CE86}")
IID_IPropertyBag = GUID("{55272A00-42CB-11CE-8135-00AA004BB851}")

VT_BSTR = 8


class VARIANT(Structure):
    _fields_ = [("vt", c_ushort), ("r1", c_ushort), ("r2", c_ushort), ("r3", c_ushort),
                ("data", ctypes.c_byte * 16)]


def _vt_call(obj, index, restype, *argtypes):
    """Build a COM method from an interface pointer."""
    vtable = ctypes.cast(obj, POINTER(POINTER(c_void_p)))[0]
    func_ptr = vtable[index]
    proto = ctypes.WINFUNCTYPE(restype, c_void_p, *argtypes)
    return proto(func_ptr)


def list_cameras():
    """Return [(index, friendly_name), ...] for every DirectShow video input."""
    names = []
    hr = ole32.CoInitialize(None)
    try:
        p_enum = c_void_p()
        hr = ole32.CoCreateInstance(byref(CLSID_SystemDeviceEnum), None, CLSCTX_INPROC_SERVER,
                                    byref(IID_ICreateDevEnum), byref(p_enum))
        if hr < 0 or not p_enum:
            raise OSError("CoCreateInstance failed 0x%08X" % (hr & 0xFFFFFFFF))

        # ICreateDevEnum::CreateClassEnumerator (vtable 3)
        p_moniker_enum = c_void_p()
        create = _vt_call(p_enum, 3, ctypes.HRESULT, POINTER(GUID), POINTER(c_void_p), c_ulong)
        hr = create(p_enum, byref(CLSID_VideoInputDeviceCategory), byref(p_moniker_enum), 0)
        if hr < 0 or not p_moniker_enum:
            # S_FALSE (=1) means the category is empty
            return []

        try:
            # IEnumMoniker::Next (vtable 3)
            next_fn = _vt_call(p_moniker_enum, 3, ctypes.HRESULT, c_ulong,
                               POINTER(c_void_p), POINTER(c_ulong))
            while True:
                p_moniker = c_void_p()
                fetched = c_ulong(0)
                if next_fn(p_moniker_enum, 1, byref(p_moniker), byref(fetched)) != 0 or not p_moniker:
                    break

                try:
                    # IMoniker::BindToStorage (vtable 9)
                    bind = _vt_call(p_moniker, 9, ctypes.HRESULT, c_void_p, c_void_p,
                                    POINTER(GUID), POINTER(c_void_p))
                    p_bag = c_void_p()
                    if bind(p_moniker, None, None, byref(IID_IPropertyBag), byref(p_bag)) == 0 and p_bag:
                        var = VARIANT()
                        read = _vt_call(p_bag, 3, ctypes.HRESULT, LPCWSTR, POINTER(VARIANT), c_void_p)
                        if read(p_bag, "FriendlyName", byref(var), None) == 0 and var.vt == VT_BSTR:
                            bstr = ctypes.cast(ctypes.byref(var, 8), POINTER(c_void_p)).contents
                            if bstr:
                                name = ctypes.cast(bstr, c_wchar_p).value
                                names.append(name)
                                oleaut32.SysFreeString(bstr)
                        _vt_call(p_bag, 2, ctypes.HRESULT)(p_bag)  # Release
                finally:
                    _vt_call(p_moniker, 2, ctypes.HRESULT)(p_moniker)  # Release
        finally:
            _vt_call(p_moniker_enum, 2, ctypes.HRESULT)(p_moniker_enum)
            _vt_call(p_enum, 2, ctypes.HRESULT)(p_enum)
    finally:
        if hr >= 0:
            ole32.CoUninitialize()
    return list(enumerate(names))


if __name__ == "__main__":
    for i, n in list_cameras():
        print("%d: %s" % (i, n))
