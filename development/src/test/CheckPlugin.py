"""Check the built DLL's exported SKSE query ABI without calling SKSEPlugin_Load."""
import ctypes as ct
import sys
from pathlib import Path


class Interface(ct.Structure):
    _fields_ = [('skse', ct.c_uint32), ('runtime', ct.c_uint32),
                ('editorVersion', ct.c_uint32), ('editor', ct.c_uint32),
                ('callbacks', ct.c_void_p * 4)]


class Info(ct.Structure):
    _fields_ = [('schema', ct.c_uint32), ('name', ct.c_char_p), ('version', ct.c_uint32)]


class Version(ct.Structure):
    _fields_ = [('schema', ct.c_uint32), ('version', ct.c_uint32), ('name', ct.c_char * 256),
                ('author', ct.c_char * 256), ('email', ct.c_char * 252), ('flags', ct.c_uint32 * 2),
                ('games', ct.c_uint32 * 16), ('minimum', ct.c_uint32)]


def check(path):
    library = ct.CDLL(str(path.resolve(strict=True)))
    assert library.SKSEPlugin_Load
    query = library.SKSEPlugin_Query
    query.argtypes = [ct.POINTER(Interface), ct.POINTER(Info)]
    query.restype = ct.c_bool
    data = Version.in_dll(library, 'SKSEPlugin_Version')
    assert data.name == b'TIC' and data.version == 0x00030010 and data.schema == 1
    games = (0x01070680, 0x010400f0)
    assert list(data.games) == [*games] + [0] * 14
    info = Info()
    assert not query(None, ct.byref(info))
    accepted = (*games, 0x010400f1)
    for runtime in (*accepted, 0x010400f2, 0, 0x01050610, 0x010400e0, 0x01070690):
        interface = Interface(runtime=runtime)
        assert query(ct.byref(interface), ct.byref(info)) == (runtime in accepted)
        assert info.name == b'TIC' and info.schema == 1
        assert not query(ct.byref(interface), None)
        interface.editor = 1
        assert not query(ct.byref(interface), ct.byref(info))
    print('SKSE query accepted SE 1.7.104 and VR 1.4.15 only. Load export present.')


if __name__ == '__main__':
    check(Path(sys.argv[1]))
