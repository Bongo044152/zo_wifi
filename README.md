# zo_wifi

量測兩塊 ESP8266（NodeMCU v3）之間 UDP 的失敗率、RTT、RSSI，用來替無人機群飛選通訊設定。實驗設計見 [實驗計畫.md](實驗計畫.md)，實測結果與已知問題見 [NOTES.md](NOTES.md)。

## 架構

```
電腦 logger.py  ──USB 序列埠──>  A（SoftAP）  ──Wi-Fi UDP──>  B（STA）
              <──結果逐列────             <──PONG──────
```

- A 是固定端，接電腦。電腦只跟 A 溝通，不需要連上 Wi-Fi。
- B 是移動端，只要供電。
- 兩塊板子共用 `zo_wifi/zo_wifi.ino`，加 `-DROLE_B` 編成 B。

## 安裝

需要 [arduino-cli](https://arduino.github.io/arduino-cli/) 與 Python 3.8 以上。以下指令都在專案根目錄執行。

```bash
# ESP8266 core
arduino-cli config init
arduino-cli config add board_manager.additional_urls https://arduino.esp8266.com/stable/package_esp8266com_index.json
arduino-cli core update-index
arduino-cli core install esp8266:esp8266@3.1.2

# Python
python -m venv .venv
source .venv/bin/activate        # Windows: .venv\Scripts\activate
pip install -r zo_wifi/requirements.txt
```

## 燒錄

只有改了韌體才需要重燒，切換模式不用。

```bash
arduino-cli board list           # 查埠名

# A
arduino-cli compile -b esp8266:esp8266:nodemcuv2 -u -p <A 的埠> zo_wifi
# B
arduino-cli compile -b esp8266:esp8266:nodemcuv2 --build-property "compiler.cpp.extra_flags=-DROLE_B" -u -p <B 的埠> zo_wifi
```

兩塊板子的 USB ID 相同，重插後埠名可能改變。建議在板子上貼標籤，燒錄前只接要燒的那一塊。

## 量測

1. A 接電腦，B 供電，擺到定位。
2. 執行 `logger.py`。CSV 存在執行時的目錄。

   ```bash
   cd zo_wifi
   python logger.py S b 0 100 --port <A 的埠>
   ```

3. 出現「按 A 的 FLASH 鍵開始」後按下按鈕。
4. 等腳本印出檔名與列數。靜態 1000 包約 100 秒，動態 500 包約 50 秒。

| 參數 | 值 | 意義 |
|---|---|---|
| experiment | `S`、`D` | 靜態（1000 包）、動態（500 包） |
| mode | `b`、`g`、`n` | PHY 模式；SoftAP 沒有 n，實驗只比較 b、g |
| angle | 整數 | 角度（度），只用於檔名 |
| distance | 整數 | 距離（公尺），只用於檔名 |
| `--port` | 埠名 | 只接一塊板子時可省略 |

## 輸出

檔名例如 `S_b_0deg_100m.csv`、`D_b_0deg_040m.csv`。同名檔案已存在時不會覆蓋。

| 欄位 | 內容 |
|---|---|
| `seq` | 封包序號 |
| `rtt_ms` | 來回時間，失敗時為空 |
| `status` | `OK`、`TIMEOUT`（超過 1 秒）、`SEND_ERR`（A 送不出去） |
| `rssi` | B 端量到的訊號強度（dBm） |
| `rx_count` | B 到目前為止收到的不重複 PING 數 |

資料不完整時檔案改名為 `.csv.bad`，該組需重測。

## 序列指令

平常由 `logger.py` 代送。手動測試時：

```bash
arduino-cli monitor -p <A 的埠> -c baudrate=115200
```

| 指令 | 作用 |
|---|---|
| `!b`、`!g`、`!n` | 切換模式 |
| `!s`、`!d` | 設 1000 包、500 包 |
| `!?` | 查狀態，回 `OK mode=b count=1000 phy=1 stations=1` |

量測中不接受指令。跑 `logger.py` 前要先關掉 monitor。

## LED

長亮代表有電但沒在工作，閃爍代表工作中。

| 板子 | 狀態 | LED |
|---|---|---|
| A | 待機 | 長亮 |
| A | 量測中 | 快閃 |
| B | 找不到 A | 慢閃（亮 1 秒、滅 1 秒） |
| B | 已連上、沒收到 PING | 長亮 |
| B | 收 PING 中 | 快閃 |

## 疑難排解

| 狀況 | 處理 |
|---|---|
| 序列埠不停收到重複資料 | `python zo_wifi/check_serial.py <A 的埠>` 檢查；按 reset 或重插 USB |
| 一直停在「等待 B 連上 A」 | 確認 B 有電且燒的是 B 版韌體（LED 慢閃代表找不到 A） |
| 埠開不起來 | 關掉佔用該埠的 monitor；Windows 上另見 NOTES.md 的 CH340 驅動問題 |
