"""ctypes wrapper around the host build of the firmware (virtual time)."""
import ctypes as C
import os
import pathlib
import shutil
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
LED_STATUS, LED_LINK, LED_FAULT, RAIL, PWRKEY, ASLEEP, CAN_RESTARTS, RESET_REQ, MODE, BACKLOG, MILLIS, BUS = range(12)
UART_LTE, UART_GNSS = 0, 1
BUS_ACTIVE, BUS_PASSIVE, BUS_OFF = 0, 1, 2
RST_POWER, RST_SOFTWARE, RST_WATCHDOG = 0, 1, 2


def find_library():
    p = os.environ.get("TCU_SIL_LIB")
    for c in ([pathlib.Path(p)] if p else []) + [ROOT / "build/sil/libtcu.so"]:
        if c.exists():
            return c
    raise FileNotFoundError("libtcu.so not found, run 'make sil' first")


class Tcu:
    """One ECU. Every instance loads a private copy of the library, so tests do not share state."""

    def __init__(self, lib=None):
        src = pathlib.Path(lib or find_library())
        fd, self._tmp = tempfile.mkstemp(suffix=".so")
        os.close(fd)
        shutil.copy(src, self._tmp)
        self.l = C.CDLL(self._tmp)
        os.unlink(self._tmp)
        self.l.sil_uart_in.argtypes = [C.c_int, C.c_char_p, C.c_size_t]
        self.l.sil_uart_in.restype = C.c_size_t
        self.l.sil_uart_out.argtypes = [C.c_int, C.c_char_p, C.c_size_t]
        self.l.sil_uart_out.restype = C.c_size_t
        self.l.sil_can_in.argtypes = [C.c_uint32, C.c_char_p, C.c_uint8]
        for n in ("sil_nvm", "sil_app", "sil_xflash"):
            getattr(self.l, n).restype = C.POINTER(C.c_uint8)
        self.log_text = ""
        self.l.sil_factory()

    def boot(self, reason=RST_POWER):
        self.l.sil_boot(reason)

    def step(self, ms=1):
        self.l.sil_step(ms)

    def get(self, what):
        return self.l.sil_get(what)

    @property
    def now(self):
        return self.get(MILLIS) & 0xFFFFFFFF

    def can_in(self, can_id, data):
        self.l.sil_can_in(can_id, bytes(data).ljust(8, b"\0"), len(data))

    def can_out(self):
        out, i, d = [], C.c_uint32(), C.create_string_buffer(8)
        while (n := self.l.sil_can_out(C.byref(i), d)) >= 0:
            out.append((i.value, d.raw[:n]))
        return out

    def uart_in(self, u, data):
        return self.l.sil_uart_in(u, data, len(data))

    def uart_out(self, u):
        b = C.create_string_buffer(4096)
        n = self.l.sil_uart_out(u, b, 4096)
        return b.raw[:n]

    def supply(self, mv, temp_dc=250):
        self.l.sil_set_supply(mv, temp_dc)

    def bus(self, state, stuck=False):
        self.l.sil_set_bus(state, int(stuck))

    def log(self):
        b = C.create_string_buffer(65536)
        n = self.l.sil_log(b, 65536)
        t = b.raw[:n].decode()
        self.log_text += t
        return t
