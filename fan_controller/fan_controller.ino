/*
 * ============================================================
 *  ESP32 Smart Fan Controller
 *  Sensor  : DHT11 (temperature + humidity)
 *  Display : I2C 16x2 LCD
 *  Control : Relay (NO voltage switching only — no PWM)
 *              Relay OFF → NC → 5V  = Normal speed
 *              Relay ON  → NO → 12V = High speed
 *  Network : WiFi + Web Dashboard (port 80)
 * ============================================================
 *
 *  WIRING
 *  ┌─────────────────┬───────────┐
 *  │ Component       │ ESP32 Pin │
 *  ├─────────────────┼───────────┤
 *  │ DHT11 DATA      │ GPIO 4    │
 *  │ DHT11 VCC       │ 3.3V      │
 *  │ DHT11 GND       │ GND       │
 *  │ LCD SDA         │ GPIO 21   │
 *  │ LCD SCL         │ GPIO 22   │
 *  │ LCD VCC         │ 5V        │
 *  │ LCD GND         │ GND       │
 *  │ Relay IN        │ GPIO 26   │
 *  │ Relay VCC       │ 5V        │
 *  │ Relay GND       │ GND       │
 *  └─────────────────┴───────────┘
 *
 *  RELAY POWER WIRING
 *  Fan(+) ──► Relay COM
 *  5V     ──► Relay NC   ← connected when relay OFF (normal)
 *  12V    ──► Relay NO   ← connected when relay ON  (high speed)
 *  Fan(-) ──► Common GND
 *
 *  LIBRARIES NEEDED (Arduino Library Manager)
 *  - DHT sensor library  (Adafruit)
 *  - Adafruit Unified Sensor
 *  - LiquidCrystal I2C   (Frank de Brabander)
 * ============================================================
 */

#include <WiFi.h>
#include <WebServer.h>
#include <DHT.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// ─── USER CONFIG ──────────────────────────────────────────────
const char* WIFI_SSID     = "FAN";
const char* WIFI_PASSWORD = "12345678";

const float TEMP_THRESHOLD = 35.0;   // °C — relay trips to 12V above this
const float HYSTERESIS     = 2.0;    // °C — relay resets below (threshold - hysteresis)
// ─────────────────────────────────────────────────────────────

#define DHT_PIN    4
#define DHT_TYPE   DHT11
#define RELAY_PIN  26       // HIGH = relay ON = NO contact = 12V = high speed

// LCD I2C address: 0x27 most common; try 0x3F if display stays blank
LiquidCrystal_I2C lcd(0x27, 16, 2);
DHT      dht(DHT_PIN, DHT_TYPE);
WebServer server(80);

// ─── Runtime state ───────────────────────────────────────────
float    g_temp       = 0.0;
float    g_hum        = 0.0;
bool     g_relayOn    = false;
bool     g_manualMode = false;
bool     g_manualHigh = false;

unsigned long g_lastRead = 0;
const unsigned long READ_MS = 2000;

// ─── Helpers ─────────────────────────────────────────────────
void applyRelay() {
  bool desired;
  if (g_manualMode) {
    desired = g_manualHigh;
  } else {
    if (!g_relayOn && g_temp >= TEMP_THRESHOLD) {
      desired = true;
    } else if (g_relayOn && g_temp < (TEMP_THRESHOLD - HYSTERESIS)) {
      desired = false;
    } else {
      desired = g_relayOn;  // hold current state (hysteresis zone)
    }
  }
  g_relayOn = desired;
  digitalWrite(RELAY_PIN, g_relayOn ? HIGH : LOW);
}

void readDHT() {
  float t = dht.readTemperature();
  float h = dht.readHumidity();
  if (!isnan(t)) g_temp = t;
  if (!isnan(h)) g_hum  = h;
}

void updateLCD() {
  lcd.clear();
  // Row 0: temp + humidity
  lcd.setCursor(0, 0);
  lcd.print("T:");
  lcd.print(g_temp, 1);
  lcd.print((char)223);  // ° symbol
  lcd.print("C");
  lcd.setCursor(9, 0);
  lcd.print("H:");
  lcd.print((int)g_hum);
  lcd.print("%");
  // Row 1: fan status + mode
  lcd.setCursor(0, 1);
  if (g_relayOn) {
    lcd.print("Fan: HIGH  12V  ");
  } else {
    lcd.print("Fan: NORM  5V   ");
  }
}

// ─── Web handlers ────────────────────────────────────────────
void handleRoot() {
  // Inline the HTML (defined below as a raw string)
  extern const char HTML_PAGE[];
  server.send_P(200, "text/html", HTML_PAGE);
}

void handleData() {
  String json = "{";
  json += "\"temp\":"     + String(g_temp, 1)  + ",";
  json += "\"hum\":"      + String(g_hum, 1)   + ",";
  json += "\"relay\":"    + String(g_relayOn    ? "true" : "false") + ",";
  json += "\"manual\":"   + String(g_manualMode ? "true" : "false") + ",";
  json += "\"threshold\":" + String(TEMP_THRESHOLD, 1);
  json += "}";
  server.send(200, "application/json", json);
}

void handleControl() {
  if (server.hasArg("mode")) {
    String m = server.arg("mode");
    if      (m == "auto") { g_manualMode = false; }
    else if (m == "high") { g_manualMode = true;  g_manualHigh = true;  }
    else if (m == "low")  { g_manualMode = true;  g_manualHigh = false; }
    applyRelay();
  }
  server.send(200, "text/plain", "OK");
}

// ══════════════════════════════════════════════════════════════
//  HTML DASHBOARD
// ══════════════════════════════════════════════════════════════
const char HTML_PAGE[] PROGMEM = R"rawhtml(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>Fan Controller</title>
<style>
  @import url('https://fonts.googleapis.com/css2?family=Rajdhani:wght@400;600;700&family=Share+Tech+Mono&display=swap');

  :root {
    --bg:      #090d12;
    --panel:   #0f1923;
    --border:  #1c2b3a;
    --accent:  #00e5ff;
    --orange:  #ff6b35;
    --green:   #39ff14;
    --muted:   #3d5568;
    --text:    #cdd9e5;
  }
  * { box-sizing: border-box; margin: 0; padding: 0; }

  body {
    background: var(--bg);
    color: var(--text);
    font-family: 'Rajdhani', sans-serif;
    min-height: 100vh;
    padding: 24px 14px 40px;
    background-image: radial-gradient(ellipse 70% 40% at 50% 0%,
      rgba(0,229,255,0.07) 0%, transparent 65%);
  }

  /* ── Header ── */
  header { text-align:center; margin-bottom:28px; }
  header h1 {
    font-size: clamp(1.4rem, 5vw, 2.2rem);
    font-weight: 700;
    letter-spacing: 6px;
    text-transform: uppercase;
    color: var(--accent);
    text-shadow: 0 0 24px rgba(0,229,255,0.35);
  }
  header p {
    font-family: 'Share Tech Mono', monospace;
    font-size: 0.7rem;
    letter-spacing: 4px;
    color: var(--muted);
    margin-top: 5px;
  }

  /* ── Card base ── */
  .card {
    background: var(--panel);
    border: 1px solid var(--border);
    border-radius: 14px;
    padding: 22px;
    position: relative;
    overflow: hidden;
  }
  .card::after {
    content:'';
    position:absolute; top:0; left:0; right:0; height:2px;
    background: linear-gradient(90deg, transparent, var(--accent), transparent);
    opacity: .35;
  }
  .lbl {
    font-family: 'Share Tech Mono', monospace;
    font-size: .65rem;
    letter-spacing: 3px;
    color: var(--muted);
    text-transform: uppercase;
    margin-bottom: 8px;
  }

  /* ── Sensor grid ── */
  .sensor-grid {
    display: grid;
    grid-template-columns: 1fr 1fr;
    gap: 14px;
    max-width: 860px;
    margin: 0 auto 16px;
  }
  .big-val {
    font-size: clamp(2.2rem, 8vw, 3.4rem);
    font-weight: 700;
    line-height: 1;
  }
  .unit { font-size: 1.1rem; color: var(--muted); margin-left:3px; }
  #temp-val { color: var(--accent); }
  #hum-val  { color: #7ec8f5; }

  /* ── Fan status card ── */
  .fan-card {
    max-width: 860px;
    margin: 0 auto 16px;
    display: flex;
    align-items: center;
    gap: 20px;
    flex-wrap: wrap;
  }
  .fan-card::after { background: linear-gradient(90deg,transparent,var(--orange),transparent); }

  .fan-icon {
    font-size: 3rem;
    flex-shrink: 0;
  }
  .fan-icon.spin { animation: rotate .45s linear infinite; }
  @keyframes rotate { to { transform: rotate(360deg); } }

  .fan-info { flex: 1; min-width: 140px; }
  .fan-state {
    font-size: clamp(1.3rem, 4vw, 1.8rem);
    font-weight: 700;
    letter-spacing: 2px;
    transition: color .4s;
  }
  .fan-state.high   { color: var(--orange); text-shadow: 0 0 14px rgba(255,107,53,.45); }
  .fan-state.normal { color: var(--green);  text-shadow: 0 0 14px rgba(57,255,20,.35); }

  .vbadge {
    display: inline-block;
    font-family: 'Share Tech Mono', monospace;
    font-size: .75rem;
    letter-spacing: 2px;
    padding: 3px 12px;
    border-radius: 20px;
    margin-top: 8px;
    transition: all .4s;
  }
  .vbadge.v12 { background:rgba(255,107,53,.15); color:var(--orange); border:1px solid rgba(255,107,53,.3); }
  .vbadge.v5  { background:rgba(57,255,20,.1);  color:var(--green);  border:1px solid rgba(57,255,20,.25);}

  .fan-meta {
    text-align: right;
    font-family: 'Share Tech Mono', monospace;
    font-size: .7rem;
    color: var(--muted);
  }
  .fan-meta .thresh-val {
    font-size: 1.4rem;
    font-weight: 700;
    color: var(--orange);
    font-family: 'Rajdhani', sans-serif;
    display: block;
    margin: 3px 0;
  }

  /* ── Bar ── */
  .bar-card { max-width:860px; margin: 0 auto 16px; }
  .bar-track {
    background: #131e2a;
    border-radius: 99px;
    height: 13px;
    margin: 10px 0 6px;
    position: relative;
    overflow: hidden;
  }
  .bar-fill {
    height: 100%;
    border-radius: 99px;
    transition: width .9s ease, background .5s;
  }
  .thresh-line {
    position: absolute;
    top:0; bottom:0; width:2px;
    background: var(--orange);
    opacity: .85;
    transition: left .9s ease;
  }
  .bar-row {
    display: flex;
    justify-content: space-between;
    font-family: 'Share Tech Mono', monospace;
    font-size: .65rem;
    color: var(--muted);
  }

  /* ── Controls ── */
  .ctrl-card { max-width:860px; margin: 0 auto 10px; }
  .ctrl-card::after { background: linear-gradient(90deg,transparent,#7eb8f7,transparent); }
  .ctrl-title {
    display: flex; align-items: center; gap:10px;
    margin-bottom: 14px;
  }
  .mode-pill {
    font-family: 'Share Tech Mono', monospace;
    font-size: .65rem;
    letter-spacing: 2px;
    padding: 3px 10px;
    border-radius: 20px;
    background: rgba(0,229,255,.1);
    color: var(--accent);
    border: 1px solid rgba(0,229,255,.2);
    transition: all .3s;
  }
  .mode-pill.manual { background:rgba(255,107,53,.15); color:var(--orange); border-color:rgba(255,107,53,.3); }

  .btn-row { display:flex; gap:12px; flex-wrap:wrap; }
  .btn {
    padding: 9px 20px;
    border-radius: 8px;
    border: none;
    font-family: 'Rajdhani', sans-serif;
    font-size: .95rem;
    font-weight: 700;
    letter-spacing: 2px;
    cursor: pointer;
    text-transform: uppercase;
    transition: all .2s;
  }
  .btn-auto { background:rgba(0,229,255,.12); color:var(--accent);  border:1px solid rgba(0,229,255,.3); }
  .btn-high { background:rgba(255,107,53,.12); color:var(--orange); border:1px solid rgba(255,107,53,.3); }
  .btn-norm { background:rgba(57,255,20,.08); color:var(--green);  border:1px solid rgba(57,255,20,.25); }
  .btn:hover  { filter:brightness(1.35); transform:translateY(-2px); box-shadow:0 4px 16px rgba(0,0,0,.4); }
  .btn:active { transform:translateY(0); }

  footer {
    text-align:center;
    font-family:'Share Tech Mono',monospace;
    font-size:.6rem;
    letter-spacing:2px;
    color:var(--muted);
    margin-top:18px;
    opacity:.5;
  }
</style>
</head>
<body>

<header>
  <h1>⚙ FAN CONTROLLER</h1>
  <p>ESP32 · DHT11 · RELAY · SMART THERMAL CONTROL</p>
</header>

<!-- Sensor cards -->
<div class="sensor-grid">
  <div class="card">
    <div class="lbl">// TEMPERATURE</div>
    <div class="big-val"><span id="temp-val">--</span><span class="unit">°C</span></div>
  </div>
  <div class="card">
    <div class="lbl">// HUMIDITY</div>
    <div class="big-val"><span id="hum-val">--</span><span class="unit">%</span></div>
  </div>
</div>

<!-- Fan status -->
<div class="card fan-card">
  <div class="fan-icon" id="fan-icon">🌀</div>
  <div class="fan-info">
    <div class="lbl">// FAN STATUS</div>
    <div class="fan-state" id="fan-state">LOADING</div>
    <div class="vbadge" id="vbadge">-- V</div>
  </div>
  <div class="fan-meta">
    <span>TRIP THRESHOLD</span>
    <span class="thresh-val" id="thresh-val">--°C</span>
    <span id="mode-txt">AUTO MODE</span>
  </div>
</div>

<!-- Temp bar -->
<div class="card bar-card">
  <div class="lbl">// THERMAL LEVEL</div>
  <div class="bar-track">
    <div class="bar-fill" id="bar-fill" style="width:0%"></div>
    <div class="thresh-line" id="thresh-line" style="left:70%"></div>
  </div>
  <div class="bar-row">
    <span>0°C</span>
    <span id="bar-mid">Threshold --°C</span>
    <span>50°C</span>
  </div>
</div>

<!-- Controls -->
<div class="card ctrl-card">
  <div class="ctrl-title">
    <div class="lbl" style="margin:0">// OVERRIDE</div>
    <div class="mode-pill" id="mode-pill">AUTO</div>
  </div>
  <div class="btn-row">
    <button class="btn btn-auto" onclick="cmd('auto')">⟳ AUTO</button>
    <button class="btn btn-high" onclick="cmd('high')">▲ FORCE 12V</button>
    <button class="btn btn-norm" onclick="cmd('low')">▼ FORCE 5V</button>
  </div>
</div>

<footer>AUTO REFRESH: 2s · RELAY NC=5V(NORMAL) NO=12V(HIGH)</footer>

<script>
function cmd(m) {
  fetch('/control?mode=' + m).then(() => poll());
}

function poll() {
  fetch('/data')
    .then(r => r.json())
    .then(d => {
      document.getElementById('temp-val').textContent = parseFloat(d.temp).toFixed(1);
      document.getElementById('hum-val').textContent  = parseInt(d.hum);

      // Fan
      const icon  = document.getElementById('fan-icon');
      const state = document.getElementById('fan-state');
      const badge = document.getElementById('vbadge');
      if (d.relay) {
        icon.className  = 'fan-icon spin';
        state.textContent = 'HIGH SPEED';
        state.className = 'fan-state high';
        badge.textContent = '12 V';
        badge.className = 'vbadge v12';
      } else {
        icon.className  = 'fan-icon';
        state.textContent = 'NORMAL SPEED';
        state.className = 'fan-state normal';
        badge.textContent = '5 V';
        badge.className = 'vbadge v5';
      }

      // Threshold + bar
      const thr = parseFloat(d.threshold);
      document.getElementById('thresh-val').textContent = thr.toFixed(0) + '°C';
      document.getElementById('bar-mid').textContent = 'Threshold ' + thr.toFixed(0) + '°C';
      document.getElementById('thresh-line').style.left = (thr / 50 * 100) + '%';

      const pct = Math.min(Math.max(parseFloat(d.temp) / 50 * 100, 0), 100);
      const fill = document.getElementById('bar-fill');
      fill.style.width = pct + '%';
      fill.style.background = d.relay
        ? 'linear-gradient(90deg,#ff6b35,#ff2200)'
        : 'linear-gradient(90deg,#00e5ff,#39ff14)';

      // Mode pill
      const pill = document.getElementById('mode-pill');
      const mtxt = document.getElementById('mode-txt');
      if (d.manual) {
        pill.textContent = 'MANUAL';
        pill.className   = 'mode-pill manual';
        mtxt.textContent = 'MANUAL MODE';
      } else {
        pill.textContent = 'AUTO';
        pill.className   = 'mode-pill';
        mtxt.textContent = 'AUTO MODE';
      }
    }).catch(() => {});
}

poll();
setInterval(poll, 2000);
</script>
</body>
</html>
)rawhtml";

// ══════════════════════════════════════════════════════════════
//  SETUP & LOOP
// ══════════════════════════════════════════════════════════════
void setup() {
  Serial.begin(115200);

  // Relay — default OFF → NC → 5V → normal speed
  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, LOW);

  // DHT
  dht.begin();

  // I2C LCD
  Wire.begin(21, 22);
  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0); lcd.print("Fan Controller");
  lcd.setCursor(0, 1); lcd.print("Connecting WiFi");

  // WiFi
  Serial.printf("\nConnecting to: %s\n", WIFI_SSID);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  int tries = 0;
  while (WiFi.status() != WL_CONNECTED && tries < 30) {
    delay(500); Serial.print("."); tries++;
  }

  lcd.clear();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nConnected! IP: " + WiFi.localIP().toString());
    lcd.setCursor(0, 0); lcd.print("IP:");
    lcd.setCursor(0, 1); lcd.print(WiFi.localIP().toString());
    delay(2500);
  } else {
    Serial.println("\nWiFi failed — standalone mode.");
    lcd.setCursor(0, 0); lcd.print("WiFi Failed");
    lcd.setCursor(0, 1); lcd.print("Standalone OK");
    delay(2000);
  }

  // Routes
  server.on("/",        handleRoot);
  server.on("/data",    handleData);
  server.on("/control", handleControl);
  server.begin();
  Serial.println("HTTP server started.");

  // Prime sensor
  readDHT();
  applyRelay();
  updateLCD();
}

void loop() {
  server.handleClient();

  if (millis() - g_lastRead >= READ_MS) {
    g_lastRead = millis();
    readDHT();
    applyRelay();
    updateLCD();

    Serial.printf("[%.1f°C  %.0f%%]  Relay:%s  Mode:%s\n",
      g_temp, g_hum,
      g_relayOn    ? "ON →12V HIGH" : "OFF→5V NORM",
      g_manualMode ? "MANUAL"       : "AUTO");
  }
}
