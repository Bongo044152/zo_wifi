// 同一份 sketch：預設是 A（固定端），加 -DROLE_B 編成 B（移動端）
//
// A：開 AP、接電腦。按 FLASH 鍵後每 100 ms 送一個 PING，結果逐列從序列埠印出。
// B：連上 A，收到 PING 就回 PONG。不需要接電腦，也不接受任何指令。
#include <ESP8266WiFi.h>
#include <WiFiUdp.h>

// A、B 必須一致的連線參數
const char *SSID = "zo_wifi_test";
const char *PASS = "zo_wifi_1234";
const int CHANNEL = 6;
const float TX_DBM = 20.5;
const uint16_t PORT = 4210;
const IPAddress IP_A(192, 168, 4, 1), IP_B(192, 168, 4, 2), MASK(255, 255, 255, 0);

// 封包類型
enum : uint8_t { PING = 1, PONG = 2 };

// PING 與 PONG 共用同一格式；packed 讓結構大小等於實際傳送的位元組數
struct __attribute__((packed)) Packet {
  uint8_t type;       // PING 或 PONG
  int8_t rssi;        // B 端量到的訊號強度（dBm），只在 PONG 有意義
  uint32_t run;       // 本次量測的隨機編號，用來丟掉上一次殘留的封包
  uint32_t seq;       // 序號，從 1 開始
  uint32_t rx_count;  // B 在本次量測收到的不重複 PING 數，只在 PONG 有意義
  uint8_t pad[50];    // 補到 64 B
};
static_assert(sizeof(Packet) == 64, "payload 需為 64 B");

WiFiUDP udp;

// 板載 LED 是 low active
void led(bool on) { digitalWrite(LED_BUILTIN, on ? LOW : HIGH); }
// 每 100 ms 切換一次；要持續呼叫才會閃
void blink() { led((millis() / 100) & 1); }

#ifndef ROLE_B

const uint32_t INTERVAL_MS = 100;
const uint32_t TIMEOUT_US = 1000000;
const int BUTTON = 0;  // FLASH 鍵
const int SLOTS = 16;  // 同時在途最多約 11 包

// 已送出、還沒等到 PONG 的封包；用 seq % SLOTS 當索引
struct Pending {
  bool active;
  uint32_t seq;
  uint32_t send_us;  // 送出時的 micros()
} pending[SLOTS];

char mode = 'b';          // 目前的 PHY 模式：b、g、n
uint32_t total = 1000;    // 本次要送的包數
uint32_t sent = 0, run_id = 0, next_ms = 0;
bool running = false;

// 依 mode 重開 AP；B 會斷線後自動重連
void startAp() {
  WiFi.softAPdisconnect(true);
  delay(200);
  WiFi.mode(WIFI_AP);
  WiFi.setPhyMode(mode == 'b' ? WIFI_PHY_MODE_11B
                : mode == 'g' ? WIFI_PHY_MODE_11G
                              : WIFI_PHY_MODE_11N);
  WiFi.setOutputPower(TX_DBM);
  WiFi.softAPConfig(IP_A, IP_A, MASK);
  WiFi.softAP(SSID, PASS, CHANNEL);
  udp.begin(PORT);
}

// 回覆給電腦的狀態列；phy 是 1=b、2=g、3=n，stations 是已連上的裝置數
void printStatus() {
  Serial.printf("OK mode=%c count=%u phy=%d stations=%d\n",
                mode, total, WiFi.getPhyMode(), WiFi.softAPgetStationNum());
}

// 執行一個序列指令；不認得的字元直接忽略
void command(char c) {
  if (c == 'b' || c == 'g' || c == 'n') {
    mode = c;
    startAp();
  } else if (c == 's') {
    total = 1000;
  } else if (c == 'd') {
    total = 500;
  } else if (c != '?') {
    return;
  }
  printStatus();
}

// 只認 '!' 緊接著的一個字元，避免狀態行被回送時觸發指令
// 非阻塞：每次讀一個字元，回傳指令字元，沒有指令回傳 -1
int readCommand() {
  static bool armed = false, line_start = true;
  int c = Serial.read();
  if (c < 0) return -1;
  int cmd = armed ? c : -1;
  armed = line_start && c == '!';
  line_start = c == '\n';
  return cmd;
}

// 按鈕剛被按下的那一次回傳 true（30 ms 去彈跳）
bool pressed() {
  static bool last = false;
  static uint32_t changed = 0;
  bool now = digitalRead(BUTTON) == LOW;
  if (now == last || millis() - changed < 30) return false;
  last = now;
  changed = millis();
  return now;
}

// 開始一組量測
void startRun() {
  memset(pending, 0, sizeof(pending));
  run_id = ESP.random();
  sent = 0;
  next_ms = millis();
  running = true;
  Serial.printf("START mode=%c count=%u\n", mode, total);
}

// 送下一個 PING 並記下送出時間；送不出去就直接記 SEND_ERR
void sendPing() {
  Packet p = {};
  p.type = PING;
  p.run = run_id;
  p.seq = ++sent;

  Pending &slot = pending[p.seq % SLOTS];
  slot.seq = p.seq;
  slot.send_us = micros();
  udp.beginPacket(IP_B, PORT);
  udp.write(reinterpret_cast<uint8_t *>(&p), sizeof(p));
  slot.active = udp.endPacket();
  if (!slot.active) Serial.printf("%u,,SEND_ERR,,\n", p.seq);
}

// 收 PONG，對得上就印一列 seq,rtt_ms,status,rssi,rx_count
// RTT 只用 A 的時鐘計算，兩塊板子不用對時
void receivePong() {
  if (udp.parsePacket() != sizeof(Packet)) return;
  uint32_t now = micros();
  Packet p;
  udp.read(reinterpret_cast<uint8_t *>(&p), sizeof(p));
  Pending &slot = pending[p.seq % SLOTS];
  if (p.type != PONG || p.run != run_id || !slot.active || slot.seq != p.seq) return;
  if (now - slot.send_us > TIMEOUT_US) return;  // 交給逾時處理
  slot.active = false;
  Serial.printf("%u,%.2f,OK,%d,%u\n", p.seq, (now - slot.send_us) / 1000.0, p.rssi, p.rx_count);
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_BUILTIN, OUTPUT);
  pinMode(BUTTON, INPUT_PULLUP);
  WiFi.persistent(false);
  startAp();
}

// 兩種狀態：待機（收指令、等按鈕）與量測中（不收指令）
void loop() {
  int c = readCommand();
  bool button = pressed();

  if (!running) {
    led(true);
    if (c >= 0) command(c);
    if (button) startRun();
    return;
  }

  blink();
  receivePong();

  // 超過 1 s 沒回來的記為 TIMEOUT；waiting 表示還有封包在等
  bool waiting = false;
  for (Pending &slot : pending) {
    if (!slot.active) continue;
    if (micros() - slot.send_us > TIMEOUT_US) {
      slot.active = false;
      Serial.printf("%u,,TIMEOUT,,\n", slot.seq);
    } else {
      waiting = true;
    }
  }

  // 固定每 100 ms 送一包，不等上一包回來；送完且都有結果才印 END
  if (sent < total) {
    if (static_cast<int32_t>(millis() - next_ms) >= 0) {
      next_ms += INTERVAL_MS;
      sendPing();
    }
  } else if (!waiting) {
    running = false;
    Serial.println("END");
  }
}

#else  // ROLE_B

#include <Ticker.h>

Ticker ticker;
uint32_t run_id = 0, rx_count = 0, last_ping_ms = 0;
uint8_t seen[1024 / 8 + 1];  // 每個 seq 一個 bit，重複收到不重算

// 回報 A 的 beacon 實際宣告的 PHY 能力
void reportAp() {
  for (;;) {
    int n = WiFi.scanNetworks(false, false, CHANNEL, (uint8_t *)SSID);
    if (n > 0) break;
    delay(100);
  }
  const bss_info *ap = WiFi.getScanInfoByIndex(0);
  Serial.printf("AP phy_11b=%d phy_11g=%d phy_11n=%d\n", ap->phy_11b, ap->phy_11g, ap->phy_11n);
}

// 沒連上 A：慢閃；收 PING 中：快閃；其餘長亮
void updateLed() {
  if (WiFi.status() != WL_CONNECTED) led((millis() / 1000) & 1);
  else if (last_ping_ms && millis() - last_ping_ms < 1000) blink();
  else led(true);
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_BUILTIN, OUTPUT);
  // LED 用計時器更新，掃描與連線期間也會閃
  ticker.attach_ms(50, updateLed);
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleepMode(WIFI_NONE_SLEEP);  // 省電模式會拉高延遲，必須關閉
  WiFi.setOutputPower(TX_DBM);
  reportAp();
  WiFi.config(IP_B, IP_A, MASK);
  WiFi.begin(SSID, PASS);
  udp.begin(PORT);
}

// 收到 PING 就原封包改成 PONG 回給來源
void loop() {
  if (udp.parsePacket() != sizeof(Packet)) return;
  Packet p;
  udp.read(reinterpret_cast<uint8_t *>(&p), sizeof(p));
  if (p.type != PING || p.seq > 1024) return;

  if (p.run != run_id) {
    run_id = p.run;
    rx_count = 0;
    memset(seen, 0, sizeof(seen));
  }
  uint8_t bit = 1 << (p.seq % 8);
  if (!(seen[p.seq / 8] & bit)) {
    seen[p.seq / 8] |= bit;
    rx_count++;
  }
  last_ping_ms = millis();

  p.type = PONG;
  p.rssi = WiFi.RSSI();
  p.rx_count = rx_count;
  udp.beginPacket(udp.remoteIP(), udp.remotePort());
  udp.write(reinterpret_cast<uint8_t *>(&p), sizeof(p));
  udp.endPacket();
}

#endif
