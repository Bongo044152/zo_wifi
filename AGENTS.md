# ESP8266 Wi-Fi 通訊實驗

量測兩塊 ESP8266（NodeMCU v3）間 UDP 的失敗率、RTT、RSSI，用來替無人機群飛選通訊設定。

## 回覆與編碼
- 繁體中文（台灣用語），簡潔直接，不加 emoji，結尾不總結做過的事。
- 正確且簡單的代碼，不過度設計，不主動加功能或重構。
- C++ 禁止 `using namespace std;`。

## 工作規則
- 編譯、燒錄、寫程式可以自行推進。
- **實驗量測要使用者同意才能做**。
- 不改動使用者電腦的網路設定；電腦不連板子的 AP。
- 代碼放 `zo_wifi/`，不要自行在外面開新資料夾。
- 代碼不能假設在特定主機或 OS 上執行。

## 檔案
| 路徑 | 內容 |
|---|---|
| `實驗計畫.md` | 現行計畫（以此為準） |
| `WiFi實驗計畫v3.pdf` | 舊版計畫，僅供參考 |
| `NOTES.md` | 實測結果與已知問題 |
| `zo_wifi/zo_wifi.ino` | A、B 共用韌體，`-DROLE_B` 編成 B |
| `zo_wifi/logger.py` | 設定 A、把一組量測存成 CSV |
| `zo_wifi/check_serial.py` | 實驗前檢查序列埠（只適用 A） |
| `zo_wifi/serial_io.py` | 序列埠共用操作 |

## 量測流程
使用者確認過的分工，每組照做。

1. 使用者擺好 A、B 和角度，告知條件，例如「b, 0, 100m, static」。
2. **由 agent 啟動** `logger.py`（背景執行，在 `zo_wifi/` 內），不要叫使用者自己跑。啟動前送 `!?` 確認 A 的埠號。
3. 等腳本印出「按 A 的 FLASH 鍵開始」（代表 B 已連上），才告訴使用者可以按。
4. 使用者按 A 的按鈕。
5. 跑完後檢查 CSV 完整性、算指標，填進 `實驗計畫.md` 第 8 節。
6. 使用者換下一組。

## LED 與按鈕
使用者定的規則：**長亮 = 有電但沒在工作，閃爍 = 工作中**。封包發送由 A 的按鈕觸發，B 收到就回覆。

| 板子 | 狀態 | LED |
|---|---|---|
| A | 待機 | 長亮 |
| A | 按鈕後量測中，直到最後一包有結果 | 閃爍（每 100 ms 切換） |
| B | 找不到 A（搜尋中或斷線） | 慢閃（亮 1 s、滅 1 s） |
| B | 已連上、超過 1 s 沒收到 PING | 長亮 |
| B | 最近 1 s 內收到 PING | 快閃（每 100 ms 切換） |

- LED 是模組上的 GPIO2（low active）。
- 按鈕是 FLASH 鍵（GPIO0），開機時按住會進燒錄模式。
- 量測中 B 快閃變長亮代表超過 1 s 沒收到封包，變慢閃代表斷線。

## 硬體規格書
參考用，不一定是最新版。

| 對象 | 連結 |
|---|---|
| 晶片 ESP8266EX | https://documentation.espressif.com/0a-esp8266ex_datasheet_cn.pdf |
| 模組 ESP-12E | https://components101.com/sites/default/files/2021-09/ESP12E-Datasheet.pdf |
| 板子 NodeMCU v3 | https://mischianti.org/nodemcu-v3-high-resolution-pinout-and-specs/#nodemcu-v3-esp8266-details |
| 板子電路圖 | https://mischianti.org/wp-content/uploads/2024/01/nodemcu-v3-ch340-schematics.pdf |

Wi-Fi 省電模式會影響量測，B（STA）必須維持 `WiFi.setSleepMode(WIFI_NONE_SLEEP)`。

## 指令
Arduino core `esp8266:esp8266`（3.1.2）。Python 用專案根目錄的 `.venv`。

```bash
# A（固定端，接電腦）
arduino-cli compile -b esp8266:esp8266:nodemcuv2 -u -p <埠> zo_wifi
# B（移動端）
arduino-cli compile -b esp8266:esp8266:nodemcuv2 --build-property "compiler.cpp.extra_flags=-DROLE_B" -u -p <埠> zo_wifi

python -m venv .venv          # 之後啟用 .venv
pip install -r zo_wifi/requirements.txt
python zo_wifi/check_serial.py <埠>
python zo_wifi/logger.py S b 0 100 --port <埠>   # S|D 模式 角度 距離
```

兩塊板子的 USB ID 相同，埠號重插後會變，燒錄前用 MAC 認板子（`esptool.py --port <埠> read_mac`）。板子上已貼好的角色：

| 角色 | MAC 結尾 |
|---|---|
| A | `71:73` |
| B | `4a:08` |

實驗韌體的 A 會回應 `!?`。使用者只想用燈認板子時，另寫最小程式放暫存目錄（一份開燈、一份關燈），不要往實驗代碼加功能，認完燒回實驗韌體。

## 現況要點
- 比較 b、g。SoftAP 沒有 n；g 模式實際是 b/g 混合。
- 靜態每組 1000 包、動態每點 500 包，每組只量一次。
- A 的序列指令：`!b` `!g` `!n` 切模式，`!s` `!d` 設包數，`!?` 查狀態。按 FLASH 鍵開始量測。
- CSV 欄位：`seq,rtt_ms,status,rssi,rx_count`，條件寫在檔名。
- 整理數據時剔除每組頭尾的異常包，原始 CSV 不改（見 `NOTES.md`）。
- `WiFi實驗計畫v3.pdf` 未放進 repo。
