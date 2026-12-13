#!/usr/bin/env python3
"""實驗前檢查序列埠是否有洪水（見 NOTES.md）。用法: check_serial.py [埠]"""
import sys

from serial_io import open_port, read_for


def main():
    # 刻意不先重置板子，重置會讓異常消失
    port = open_port(sys.argv[1] if len(sys.argv) > 1 else None)
    read_for(port, 1.5)  # 丟掉開埠可能產生的開機訊息

    # 待機中的 A 不會主動輸出，有資料就是異常
    idle = read_for(port, 2)
    if idle:
        sys.exit(f"FAIL: 閒置時仍收到 {len(idle) / 2:.0f} B/s: {idle[:60]!r}")

    # 再確認指令能通，且回覆只有一行
    port.write(b"!?\n")
    reply = read_for(port, 1)
    if reply.count(b"\n") != 1 or not reply.startswith(b"OK "):
        sys.exit(f"FAIL: 查詢應回一行 OK，實際收到 {len(reply)} B: {reply[:60]!r}")
    print(f"PASS: {reply.decode().strip()}")


if __name__ == "__main__":
    main()
