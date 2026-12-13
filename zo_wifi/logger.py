#!/usr/bin/env python3
"""設定 A 並把一組量測存成 CSV。用法: logger.py S|D b|g|n 角度 距離"""
import argparse
import os
import sys
import time

from serial_io import open_port, read_line, reset_board


# 流程：重置 A → 送模式與包數 → 等 B 連上 → 等按鈕 → 收資料
def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("experiment", choices=["S", "D"])
    ap.add_argument("mode", choices=["b", "g", "n"])
    ap.add_argument("angle", type=int)
    ap.add_argument("distance", type=int)
    ap.add_argument("--port", help="例如 COM3 或 /dev/ttyUSB0，省略則自動尋找")
    args = ap.parse_args()

    # 動態量測的距離補零到三位，檔名排序才會照距離
    distance = f"{args.distance:03d}" if args.experiment == "D" else str(args.distance)
    name = f"{args.experiment}_{args.mode}_{args.angle}deg_{distance}m.csv"
    if os.path.exists(name):
        sys.exit(f"{name} 已存在")

    # 重置可清掉序列埠洪水，也讓 A 回到已知狀態
    port = open_port(args.port)
    reset_board(port)
    count = "s" if args.experiment == "S" else "d"
    # 每送一個指令就等 A 回 OK，忽略開機訊息等其他內容
    for cmd in (args.mode, count):
        port.write(f"!{cmd}\n".encode())
        while not (reply := read_line(port)).startswith("OK "):
            pass
    # A 剛重置過，B 要幾秒才重連
    while reply.endswith("stations=0"):
        print("等待 B 連上 A ...")
        time.sleep(2)
        port.write(b"!?\n")
        while not (reply := read_line(port)).startswith("OK "):
            pass
    print(reply)
    print("按 A 的 FLASH 鍵開始")

    # 按下按鈕後 A 會印 START，裡面帶本次總包數
    while not (line := read_line(port)).startswith("START "):
        pass
    total = int(line.rsplit("count=", 1)[1])
    record(port, name, total)


# 收到 END 或連續 5 秒沒有新資料就結束；邊收邊寫，中斷也不會全部遺失
def record(port, name, total):
    # 每個 seq 不論結果都剛好一列，以此檢查重複與遺漏
    seen = set()
    last = time.time()
    with open(name, "x") as f:
        f.write("seq,rtt_ms,status,rssi,rx_count\n")
        while time.time() - last < 5:
            line = read_line(port)
            if line == "END":
                break
            # 資料列固定五欄，其他輸出略過
            if line.count(",") != 4:
                continue
            seq = line.split(",")[0]
            if not (seq.isdigit() and 1 <= int(seq) <= total) or int(seq) in seen:
                print(f"\n丟棄異常列: {line}")
                continue
            seen.add(int(seq))
            last = time.time()
            f.write(line + "\n")
            f.flush()
            print(f"\r{len(seen)}", end="", flush=True)
    # 不完整的檔案改名，避免被當成正式資料
    if len(seen) != total:
        os.replace(name, name + ".bad")
        sys.exit(f"\n缺 {total - len(seen)} 列，改存 {name}.bad，請重測")
    print(f"\n{name}: {total} 列")


if __name__ == "__main__":
    main()
