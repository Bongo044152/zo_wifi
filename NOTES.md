# 筆記

## b / g / n（2026-12-12 實測）
ESP8266 當 SoftAP 時沒有 n：設 `WIFI_PHY_MODE_11N`，beacon 宣告的最高速率仍與 g 相同。

| A 的設定 | `getPhyMode()` | 掃描到的最高速率 |
|---|---|---|
| b | 1 | 11 Mbit/s |
| g | 2 | 54 Mbit/s |
| n | 3 | 54 Mbit/s |

- 方法：筆電 `nmcli` 掃描，b、g、n 輪流兩次。掃描結果會落後一次，取穩定後的值。
- 對照：同一台筆電掃到房間路由器為 270 Mbit/s，代表 `nmcli` 看得出 11n 以上的速率。
- 限制：依最高速率推斷，沒有直接讀 beacon 的 HT capabilities。
- `getPhyMode()` 回 3 只是設定值，不能當證據。
- B 掃描 A 的 `bss_info`（2026-12-12，兩輪一致）：b 模式 `11b=1 11g=0 11n=0`；g 模式與 n 模式都是 `11b=1 11g=1 11n=0`。
- g 模式其實是 b/g 混合，訊號弱時可能降到 b 的速率（未實測）。
- B 不重置時，A 切換模式後自動重連約 3 s（一次 16 s）。

## 序列埠洪水（2026-12-12，根因未找到）
- 現象：ch341 不停送出重複資料，速率遠超過 115200 baud（約 200～530 KB/s）；板子壓在 reset 時仍持續。
- 觸發：看到的幾次都緊接在燒錄之後；燒完不重置直接開埠就會出現。
- 與插孔、hub、板子個體無關：1-9.2、1-9.4、1-11.1 與兩塊板子都出現過（先前「換孔即解決」的判斷是錯的）。
- 解法：DTR/RTS 重置板子後歸零。
- 防護：logger.py 開埠時重置板子，並檢查 seq 重複與缺漏。
- 實驗前檢查：`python zo_wifi/check_serial.py`（只適用 A 韌體；需先 `pip install -r zo_wifi/requirements.txt`）。FAIL 時先重插 USB 或換孔。
- 復發時定位（僅 Linux，需 root）：`sudo modprobe usbmon && sudo tshark -i usbmon1 -a duration:2 -w /tmp/ch341.pcapng`。bulk IN 一直有資料代表晶片端在送；USB 安靜但 `/dev/ttyUSB0` 仍有資料代表核心端。
