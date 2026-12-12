// 同一份 sketch：預設是 A（固定端），加 -DROLE_B 編成 B（移動端）
#include <ESP8266WiFi.h>
#include <WiFiUdp.h>

const char *SSID = "zo_wifi_test";
const char *PASS = "zo_wifi_1234";
const int CHANNEL = 6;
const float TX_DBM = 20.5;
const uint16_t PORT = 4210;
const IPAddress IP_A(192, 168, 4, 1), IP_B(192, 168, 4, 2), MASK(255, 255, 255, 0);

enum : uint8_t { PING = 1, PONG = 2 };

struct __attribute__((packed)) Packet {
  uint8_t type;
  int8_t rssi;
  uint32_t run;
  uint32_t seq;
  uint32_t rx_count;
  uint8_t pad[50];
};
static_assert(sizeof(Packet) == 64, "payload 需為 64 B");

WiFiUDP udp;

void led(bool on) { digitalWrite(LED_BUILTIN, on ? LOW : HIGH); }
void blink() { led((millis() / 100) & 1); }

#ifndef ROLE_B

const uint32_t INTERVAL_MS = 100;
const uint32_t TIMEOUT_US = 1000000;
const int BUTTON = 0;  // FLASH 鍵
const int SLOTS = 16;  // 同時在途最多約 11 包

struct Pending {
  bool active;
  uint32_t seq;
  uint32_t send_us;
} pending[SLOTS];

char mode = 'b';
uint32_t total = 1000;
uint32_t sent = 0, run_id = 0, next_ms = 0;
bool running = false;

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

void printStatus() {
  Serial.printf("OK mode=%c count=%u phy=%d stations=%d\n",
                mode, total, WiFi.getPhyMode(), WiFi.softAPgetStationNum());
}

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
int readCommand() {
  static bool armed = false, line_start = true;
  int c = Serial.read();
  if (c < 0) return -1;
  int cmd = armed ? c : -1;
  armed = line_start && c == '!';
  line_start = c == '\n';
  return cmd;
}

bool pressed() {
  static bool last = false;
  static uint32_t changed = 0;
  bool now = digitalRead(BUTTON) == LOW;
  if (now == last || millis() - changed < 30) return false;
  last = now;
  changed = millis();
  return now;
}

void startRun() {
  memset(pending, 0, sizeof(pending));
  run_id = ESP.random();
  sent = 0;
  next_ms = millis();
  running = true;
  Serial.printf("START mode=%c count=%u\n", mode, total);
}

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
uint8_t seen[1024 / 8 + 1];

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
  ticker.attach_ms(50, updateLed);
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleepMode(WIFI_NONE_SLEEP);
  WiFi.setOutputPower(TX_DBM);
  reportAp();
  WiFi.config(IP_B, IP_A, MASK);
  WiFi.begin(SSID, PASS);
  udp.begin(PORT);
}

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
