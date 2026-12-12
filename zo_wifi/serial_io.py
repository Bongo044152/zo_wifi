"""logger.py 與 check_serial.py 共用的序列埠操作。需要 pyserial。"""
import sys
import time

import serial
from serial.tools import list_ports

USB_IDS = {(0x1A86, 0x7523), (0x10C4, 0xEA60)}  # CH340、CP2102


def open_port(name=None):
    if name is None:
        found = [p.device for p in list_ports.comports() if (p.vid, p.pid) in USB_IDS]
        if len(found) != 1:
            sys.exit(f"找到 {len(found)} 個板子 {found}，請用 --port 指定")
        name = found[0]
    return serial.Serial(name, 115200, timeout=0.2)


def reset_board(port):
    # 開埠後偶爾會不停收到舊資料（見 NOTES.md），用 DTR/RTS 重置板子後恢復
    port.dtr = False
    port.rts = True
    time.sleep(0.5)
    port.rts = False
    time.sleep(2)
    port.reset_input_buffer()


_partial = bytearray()


def read_line(port):
    """回傳完整的一行；逾時仍不完整則回傳空字串。"""
    _partial.extend(port.read_until(b"\n"))
    if not _partial.endswith(b"\n"):
        return ""
    line = _partial.decode(errors="replace").strip()
    _partial.clear()
    return line


def read_for(port, sec):
    buf = bytearray()
    end = time.time() + sec
    while time.time() < end:
        buf += port.read(port.in_waiting or 1)
    return bytes(buf)
