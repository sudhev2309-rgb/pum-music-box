#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <DNSServer.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <Adafruit_PN532.h>
#include <HardwareSerial.h>
#include <DFRobotDFPlayerMini.h>

// =====================================================
// PUM PLAYER - ESP32 RFID + DFPLAYER + AP COMPANION APP
// =====================================================
//
// Required Arduino libraries:
// - ESPAsyncWebServer
// - AsyncTCP
// - Adafruit PN532
// - DFRobotDFPlayerMini
//
// Wiring used by this sketch:
// PN532 I2C: SDA=21, SCL=22
// DFPlayer: ESP32 RX2=16 to DFPlayer TX, ESP32 TX2=17 to DFPlayer RX
// Buttons: GPIO 32 play/pause, GPIO 33 volume, GPIO 25 next, GPIO 26 back, each to GND
//
// AP WiFi:
// SSID: PUM PLAYER
// Password: pum12345
// URL: http://192.168.4.1

// =====================================================
// AP MODE + WEB APP
// =====================================================

const char *AP_SSID = "PUM PLAYER";
const char *AP_PASSWORD = "pum12345";
const byte DNS_PORT = 53;

DNSServer dnsServer;
AsyncWebServer server(80);
AsyncWebSocket ws("/ws");

// =====================================================
// PN532 NFC SETUP - I2C
// =====================================================

#define PN532_SDA 21
#define PN532_SCL 22

Adafruit_PN532 nfc(PN532_SDA, PN532_SCL);

// =====================================================
// DFPLAYER SETUP
// =====================================================

HardwareSerial mySerial(2);
DFRobotDFPlayerMini player;

// =====================================================
// BUTTON PINS  (LOW = pressed, INPUT_PULLUP)
// =====================================================

#define BTN_PLAYPAUSE 32
#define BTN_VOLUME 33
#define BTN_NEXT 25
#define BTN_BACK 26

// =====================================================
// PLAYER VARIABLES
// =====================================================

bool isPlaying = false;
bool isPaused = false;
bool cardUnlocked = false;

int currentTrack = 1;
int currentVolume = 30;

const int TOTAL_TRACKS = 4;
const int MAX_VOLUME = 30;
const int VOLUME_STEP = 5;
const int FADE_STEPS = 15;
const int FADE_DELAY_MS = 80;
const int DEBOUNCE_MS = 200;

unsigned long lastPressPlayPause = 0;
unsigned long lastPressVolume = 0;
unsigned long lastPressNext = 0;
unsigned long lastPressBack = 0;
bool lastStatePP = HIGH;
bool lastStateVOL = HIGH;
bool lastStateNEXT = HIGH;
bool lastStateBACK = HIGH;

String lastUid = "";
String lastMessage = "Tap NFC card to unlock playback";

const char *TRACK_NAMES[TOTAL_TRACKS] = {
  "Morning Drift",
  "Neon Haze",
  "Deep Pulse",
  "Stellar Rise"
};

// =====================================================
// EMBEDDED COMPANION APP
// =====================================================

const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width,initial-scale=1">
  <title>PUM PLAYER</title>
  <style>
    *{box-sizing:border-box}
    :root{
      --bg:#ffffff;
      --panel:#ffffff;
      --soft:#f5f7fb;
      --line:#e3e7ef;
      --text:#172033;
      --muted:#667085;
      --purple:#7c3aed;
      --purple2:#6d28d9;
      --blue:#0284c7;
      --green:#16a34a;
      --red:#dc2626;
      --shadow:0 16px 40px rgba(23,32,51,.10);
    }
    html,body{margin:0;min-height:100%;background:#fff;color:var(--text);font-family:Inter,system-ui,-apple-system,Segoe UI,Roboto,Arial,sans-serif}
    button,input{font:inherit}
    .wrap{display:flex;align-items:flex-start;justify-content:center;gap:16px;padding:24px 16px;min-height:100vh;flex-wrap:wrap;background:#fff}
    .panel{background:var(--panel);border:1px solid var(--line);border-radius:8px;overflow:hidden;box-shadow:var(--shadow);flex-shrink:0}
    .player-panel{width:min(100%,320px)}
    .side-panel{width:min(100%,260px);display:flex;flex-direction:column;gap:12px}
    .p-header{padding:14px 16px;border-bottom:1px solid var(--line);display:flex;align-items:center;justify-content:space-between}
    .logo-row{display:flex;align-items:center;gap:8px}
    .logo-sq{width:28px;height:28px;border-radius:7px;background:var(--purple);display:flex;align-items:center;justify-content:center;color:#fff;font-size:15px;font-weight:800}
    .logo-label{font-size:13px;font-weight:800;color:var(--text);letter-spacing:.5px}
    .live-dot{width:7px;height:7px;border-radius:50%;transition:all .3s}
    .live-dot.on{background:var(--green)}
    .live-dot.off{background:var(--red)}
    .live-row{display:flex;align-items:center;gap:6px}
    .live-txt{font-size:10px;color:var(--muted);letter-spacing:1px;font-weight:700}
    .vinyl-section{padding:22px 16px 14px;display:flex;flex-direction:column;align-items:center;background:#fff}
    .vinyl-outer{position:relative;width:152px;height:152px;margin-bottom:14px}
    .vinyl-ring{position:absolute;inset:-10px;border-radius:50%;background:radial-gradient(circle,rgba(124,58,237,.10) 0%,transparent 70%);transition:all .4s}
    .vinyl-ring.glow{background:radial-gradient(circle,rgba(124,58,237,.24) 0%,transparent 70%)}
    .vinyl-disc{width:152px;height:152px;border-radius:50%;background:conic-gradient(from 0deg,#5b21b6,#1d4ed8,#0891b2,#7c3aed);position:relative;display:flex;align-items:center;justify-content:center;transition:box-shadow .4s}
    .vinyl-disc.spin{animation:vspin 7s linear infinite}
    .vinyl-disc.glow{box-shadow:0 0 0 3px rgba(124,58,237,.22),0 0 42px rgba(124,58,237,.24)}
    .vinyl-disc.idle{box-shadow:0 0 0 3px rgba(23,32,51,.08),0 8px 24px rgba(23,32,51,.12)}
    @keyframes vspin{to{transform:rotate(360deg)}}
    .groove{position:absolute;border-radius:50%;border:1px solid rgba(0,0,0,.22)}
    .g1{width:118px;height:118px}.g2{width:90px;height:90px}.g3{width:62px;height:62px}
    .vinyl-center{position:absolute;width:38px;height:38px;border-radius:50%;background:#fff;box-shadow:0 0 0 3px rgba(255,255,255,.25);z-index:2}
    .vinyl-note{position:relative;z-index:1;color:rgba(255,255,255,.90);font-size:22px;font-weight:800}
    .track-info{text-align:center;margin-bottom:12px;width:100%}
    .t-name{font-size:18px;font-weight:800;color:var(--text);margin-bottom:4px}
    .t-sub{font-size:12px;color:var(--muted);margin-bottom:10px;min-height:18px}
    .nfc-badge{display:inline-flex;align-items:center;gap:5px;padding:4px 10px;border-radius:999px;font-size:10px;font-weight:800;letter-spacing:1.1px;transition:all .3s}
    .nfc-badge.locked{background:#fff1f2;border:1px solid #fecdd3;color:var(--red)}
    .nfc-badge.unlocked{background:#f0fdf4;border:1px solid #bbf7d0;color:var(--green)}
    .badge-dot{width:5px;height:5px;border-radius:50%;background:currentColor}
    .eq-section{display:flex;align-items:flex-end;justify-content:center;gap:4px;height:30px;padding:0 16px 10px;width:100%}
    .eq-b{width:5px;border-radius:3px;background:linear-gradient(to top,var(--purple),#38bdf8);min-height:3px;transition:height .3s}
    .eq-section.on .eq-b:nth-child(1){animation:eb1 .75s ease-in-out infinite}
    .eq-section.on .eq-b:nth-child(2){animation:eb2 .55s ease-in-out infinite}
    .eq-section.on .eq-b:nth-child(3){animation:eb3 .9s ease-in-out infinite}
    .eq-section.on .eq-b:nth-child(4){animation:eb4 .65s ease-in-out infinite}
    .eq-section.on .eq-b:nth-child(5){animation:eb5 .95s ease-in-out infinite}
    .eq-section.on .eq-b:nth-child(6){animation:eb2 .4s ease-in-out infinite}
    .eq-section.on .eq-b:nth-child(7){animation:eb1 .7s ease-in-out infinite}
    @keyframes eb1{0%,100%{height:3px}50%{height:24px}}
    @keyframes eb2{0%,100%{height:13px}50%{height:29px}}
    @keyframes eb3{0%,100%{height:23px}50%{height:4px}}
    @keyframes eb4{0%,100%{height:17px}50%{height:3px}}
    @keyframes eb5{0%,100%{height:7px}50%{height:22px}}
    .ctrl-row{display:flex;align-items:center;justify-content:center;padding:4px 16px 14px;gap:12px}
    .btn-skip{width:46px;height:46px;border-radius:50%;background:#f5f7fb;border:1px solid #e3e7ef;cursor:pointer;display:flex;align-items:center;justify-content:center;color:#172033;font-size:18px;font-weight:900;transition:all .15s}
    .btn-skip:hover:not(:disabled){background:#fff;border-color:#cfd5e2}
    .btn-skip:active:not(:disabled){transform:scale(.95)}
    .btn-skip:disabled{opacity:.35;cursor:not-allowed}
    .btn-pp{width:56px;height:56px;border-radius:50%;background:var(--purple);border:0;cursor:pointer;display:flex;align-items:center;justify-content:center;color:#fff;font-size:18px;font-weight:900;transition:all .15s;box-shadow:0 8px 22px rgba(124,58,237,.28)}
    .btn-pp:hover:not(:disabled){transform:scale(1.05);box-shadow:0 10px 26px rgba(124,58,237,.36)}
    .btn-pp:active:not(:disabled){transform:scale(.95)}
    .btn-pp:disabled{opacity:.30;cursor:not-allowed;background:#d8dce5;box-shadow:none}
    .vol-row{padding:0 16px 15px;display:flex;align-items:center;gap:9px}
    .vol-ico{font-size:10px;color:var(--muted);width:34px;text-align:center;font-weight:900}
    .vol-range{flex:1;appearance:none;height:4px;background:#e8ebf2;border-radius:99px;outline:none;cursor:pointer;border:none}
    .vol-range::-webkit-slider-thumb{appearance:none;width:15px;height:15px;border-radius:50%;background:var(--purple);cursor:pointer;box-shadow:0 1px 7px rgba(124,58,237,.35)}
    .vol-num{font-size:12px;color:var(--muted);width:24px;text-align:right;font-weight:800}
    .tlist-header{padding:10px 16px 6px;font-size:10px;letter-spacing:1.5px;color:var(--muted);font-weight:800}
    .tr{display:flex;align-items:center;gap:10px;padding:9px 14px;cursor:pointer;transition:all .15s;border-top:1px solid var(--line)}
    .tr:hover{background:var(--soft)}
    .tr.active{background:#faf5ff}
    .tr-num{width:28px;height:28px;border-radius:50%;background:var(--soft);display:flex;align-items:center;justify-content:center;font-size:11px;font-weight:800;color:var(--muted);flex-shrink:0;transition:all .2s}
    .tr.active .tr-num{background:var(--purple);color:#fff}
    .tr-info{flex:1;min-width:0}
    .tr-name{font-size:12px;font-weight:700;color:var(--text);white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
    .tr-tag{font-size:10px;color:var(--muted);font-weight:700;margin-top:1px}
    .tr-st{font-size:10px;color:var(--purple);font-weight:800}
    .side-card{background:#fff;border:1px solid var(--line);border-radius:8px;padding:14px 16px;box-shadow:var(--shadow)}
    .sc-title{font-size:10px;letter-spacing:1.5px;color:var(--muted);font-weight:800;margin-bottom:10px}
    .nfc-btn,.vol-step-btn{width:100%;min-height:42px;border-radius:7px;border:0;cursor:pointer;font-size:13px;font-weight:800;transition:all .15s}
    .nfc-btn{background:var(--purple);color:#fff;position:relative;overflow:hidden}
    .nfc-btn:hover{background:var(--purple2)}
    .nfc-btn.stop{background:var(--red)}
    .vol-step-btn{background:var(--soft);border:1px solid var(--line);color:var(--text)}
    .vol-step-btn:hover{background:#fff;border-color:#cfd5e2}
    .nfc-btn:active,.vol-step-btn:active{transform:scale(.98)}
    .nfc-ripple{position:absolute;inset:0;background:rgba(255,255,255,.30);border-radius:inherit;animation:ripple .5s ease-out forwards}
    @keyframes ripple{0%{transform:scale(.5);opacity:1}100%{transform:scale(2.5);opacity:0}}
    .stat-grid{display:grid;grid-template-columns:1fr 1fr;gap:8px}
    .stat-item{background:var(--soft);border-radius:7px;padding:10px;min-width:0}
    .stat-lbl{font-size:9px;letter-spacing:1px;color:var(--muted);font-weight:800;margin-bottom:4px}
    .stat-val{font-size:17px;font-weight:850;color:var(--text)}
    .stat-val.sm{font-size:12px;margin-top:2px;overflow-wrap:anywhere}
    .conn-card{background:var(--soft);border-radius:7px;padding:10px 12px;display:flex;align-items:center;justify-content:space-between;gap:10px}
    .conn-info{font-size:11px;color:var(--muted)}
    .conn-addr{font-size:12px;font-weight:800;color:var(--text)}
    .ws-status{font-size:9px;padding:3px 7px;border-radius:20px;letter-spacing:.8px;font-weight:800;white-space:nowrap}
    .ws-status.ok{background:#f0fdf4;color:var(--green);border:1px solid #bbf7d0}
    .ws-status.no{background:#fff1f2;color:var(--red);border:1px solid #fecdd3}
    .msg{font-size:12px;line-height:1.35;color:var(--muted);overflow-wrap:anywhere}
    @media(max-width:620px){.wrap{padding:16px 10px}.side-panel,.player-panel{width:100%}}
  </style>
</head>
<body>
  <div class="wrap">
    <div class="panel player-panel">
      <div class="p-header">
        <div class="logo-row">
          <div class="logo-sq">P</div>
          <span class="logo-label">PUM PLAYER</span>
        </div>
        <div class="live-row">
          <span class="live-txt">LIVE</span>
          <div class="live-dot off" id="liveDot"></div>
        </div>
      </div>

      <div class="vinyl-section">
        <div class="vinyl-outer">
          <div class="vinyl-ring" id="vinylRing"></div>
          <div class="vinyl-disc idle" id="vinylDisc">
            <div class="groove g1"></div>
            <div class="groove g2"></div>
            <div class="groove g3"></div>
            <div class="vinyl-center"></div>
            <div class="vinyl-note">P</div>
          </div>
        </div>

        <div class="track-info">
          <div class="t-name" id="tname">No Track</div>
          <div class="t-sub" id="tsub">Tap NFC card to begin</div>
          <span class="nfc-badge locked" id="badge">
            <span class="badge-dot"></span>
            <span id="badgeTxt">NFC LOCKED</span>
          </span>
        </div>
      </div>

      <div class="eq-section" id="eq">
        <div class="eq-b"></div><div class="eq-b"></div><div class="eq-b"></div>
        <div class="eq-b"></div><div class="eq-b"></div><div class="eq-b"></div>
        <div class="eq-b"></div>
      </div>

      <div class="ctrl-row">
        <button class="btn-skip" id="btnBack" disabled title="Back" aria-label="Back">&lt;</button>
        <button class="btn-pp" id="btnPP" disabled title="Play / Pause" aria-label="Play / Pause">&gt;</button>
        <button class="btn-skip" id="btnNext" disabled title="Next" aria-label="Next">&gt;&gt;</button>
      </div>

      <div class="vol-row">
        <span class="vol-ico" id="volIco">VOL</span>
        <input type="range" class="vol-range" id="volR" min="0" max="30" value="30" step="1" aria-label="Volume">
        <span class="vol-num" id="volN">30</span>
      </div>

      <div class="tlist-header">QUEUE</div>
      <div id="tlist"></div>
    </div>

    <div class="side-panel">
      <div class="side-card">
        <div class="sc-title">STATUS</div>
        <div class="stat-grid">
          <div class="stat-item">
            <div class="stat-lbl">TRACK</div>
            <div class="stat-val" id="stTrack">-</div>
          </div>
          <div class="stat-item">
            <div class="stat-lbl">VOLUME</div>
            <div class="stat-val" id="stVol">30</div>
          </div>
          <div class="stat-item">
            <div class="stat-lbl">STATE</div>
            <div class="stat-val sm" id="stState">IDLE</div>
          </div>
          <div class="stat-item">
            <div class="stat-lbl">NFC</div>
            <div class="stat-val sm" id="stNfc">LOCKED</div>
          </div>
        </div>
      </div>

      <div class="side-card">
        <div class="sc-title">CONNECTION</div>
        <div class="conn-card" style="margin-bottom:8px">
          <div>
            <div class="conn-info">AP Address</div>
            <div class="conn-addr">192.168.4.1</div>
          </div>
          <span class="ws-status no" id="wsStatus">WS</span>
        </div>
        <div class="conn-card">
          <div>
            <div class="conn-info">Network</div>
            <div class="conn-addr">PUM PLAYER</div>
          </div>
          <span class="ws-status ok">AP</span>
        </div>
      </div>

      <div class="side-card">
        <div class="sc-title">NFC SIMULATOR</div>
        <button class="nfc-btn" id="nfcBtn" onclick="tapNFC()">TAP CARD</button>
      </div>

      <div class="side-card">
        <div class="sc-title">GPIO BUTTONS</div>
        <div style="display:flex;flex-direction:column;gap:6px">
          <button class="vol-step-btn" onclick="send({cmd:'volstep'})">GPIO 33 - Volume Step</button>
          <button class="vol-step-btn" onclick="send({cmd:'playpause'})">GPIO 32 - Play / Pause</button>
          <button class="vol-step-btn" onclick="send({cmd:'next'})">GPIO 25 - Next Track</button>
          <button class="vol-step-btn" onclick="send({cmd:'back'})">GPIO 26 - Back Track</button>
        </div>
      </div>

      <div class="side-card">
        <div class="sc-title">LAST EVENT</div>
        <div class="msg" id="lastMsg">Connecting...</div>
      </div>
    </div>
  </div>

  <script>
    const TRACKS = ['Morning Drift','Neon Haze','Deep Pulse','Stellar Rise'];
    let ws;
    let S = { playing:false, paused:false, track:1, volume:30, unlocked:false, uid:'', message:'Connecting...' };

    function connect() {
      ws = new WebSocket('ws://' + location.host + '/ws');
      ws.onopen = () => {
        document.getElementById('liveDot').className = 'live-dot on';
        document.getElementById('wsStatus').className = 'ws-status ok';
        document.getElementById('wsStatus').textContent = 'WS OK';
        send({cmd:'state'});
      };
      ws.onclose = () => {
        document.getElementById('liveDot').className = 'live-dot off';
        document.getElementById('wsStatus').className = 'ws-status no';
        document.getElementById('wsStatus').textContent = 'WS';
        setTimeout(connect, 1000);
      };
      ws.onmessage = (event) => {
        try {
          S = JSON.parse(event.data);
          render();
        } catch (err) {}
      };
    }

    function send(data) {
      if (ws && ws.readyState === WebSocket.OPEN) {
        ws.send(JSON.stringify(data));
      }
    }

    function render() {
      const active = S.playing && !S.paused;
      const disc = document.getElementById('vinylDisc');
      const ring = document.getElementById('vinylRing');
      disc.className = 'vinyl-disc ' + (active ? 'spin glow' : 'idle');
      ring.className = 'vinyl-ring ' + (active ? 'glow' : '');

      document.getElementById('tname').textContent = S.unlocked ? TRACKS[S.track - 1] : 'No Track';
      document.getElementById('tsub').textContent = !S.unlocked ? 'Tap NFC card to begin' : S.paused ? 'Paused' : S.playing ? 'Now Playing - Auto Advance' : 'Ready';

      const badge = document.getElementById('badge');
      badge.className = 'nfc-badge ' + (S.unlocked ? 'unlocked' : 'locked');
      document.getElementById('badgeTxt').textContent = S.unlocked ? 'NFC UNLOCKED' : 'NFC LOCKED';

      document.getElementById('eq').className = 'eq-section ' + (active ? 'on' : '');

      const pp = document.getElementById('btnPP');
      pp.disabled = !S.unlocked;
      pp.textContent = active ? '||' : '>';
      pp.onclick = () => send({cmd:'playpause'});

      const back = document.getElementById('btnBack');
      back.disabled = !S.unlocked;
      back.onclick = () => send({cmd:'back'});

      const next = document.getElementById('btnNext');
      next.disabled = !S.unlocked;
      next.onclick = () => send({cmd:'next'});

      document.getElementById('volR').value = S.volume;
      document.getElementById('volN').textContent = S.volume;
      document.getElementById('volIco').textContent = S.volume === 0 ? 'MUTE' : 'VOL';

      document.getElementById('stTrack').textContent = S.unlocked ? String(S.track).padStart(2,'0') : '-';
      document.getElementById('stVol').textContent = S.volume;
      document.getElementById('stState').textContent = !S.unlocked ? 'IDLE' : S.paused ? 'PAUSED' : S.playing ? 'PLAYING' : 'READY';
      document.getElementById('stNfc').textContent = S.unlocked ? 'UNLOCKED' : 'LOCKED';
      document.getElementById('lastMsg').textContent = S.message || '';

      const nfcBtn = document.getElementById('nfcBtn');
      nfcBtn.className = 'nfc-btn ' + (S.playing ? 'stop' : '');
      nfcBtn.textContent = S.playing ? 'STOP' : 'TAP CARD';

      renderList();
    }

    function renderList() {
      const list = document.getElementById('tlist');
      list.innerHTML = '';
      TRACKS.forEach((name, idx) => {
        const i = idx + 1;
        const isA = i === S.track && S.unlocked;
        const d = document.createElement('div');
        d.className = 'tr' + (isA ? ' active' : '');
        d.onclick = () => send({cmd:'track', value:i});
        const st = isA ? (S.playing ? (S.paused ? 'PAUSED' : 'PLAYING') : '') : '';
        d.innerHTML =
          '<div class="tr-num">' + (isA && S.playing && !S.paused ? 'ON' : i) + '</div>' +
          '<div class="tr-info"><div class="tr-name">' + name + '</div><div class="tr-tag">TRACK ' + String(i).padStart(2,'0') + '</div></div>' +
          '<div class="tr-st">' + st + '</div>';
        list.appendChild(d);
      });
    }

    function tapNFC() {
      const btn = document.getElementById('nfcBtn');
      const rip = document.createElement('div');
      rip.className = 'nfc-ripple';
      btn.appendChild(rip);
      setTimeout(() => rip.remove(), 500);
      send({cmd:'nfc'});
    }

    document.getElementById('volR').addEventListener('input', function() {
      send({cmd:'volume', value:Number(this.value)});
    });

    connect();
    render();
  </script>
</body>
</html>
)rawliteral";

// =====================================================
// STATE + WEBSOCKET HELPERS
// =====================================================

String jsonEscape(const String &value) {
  String out;
  out.reserve(value.length() + 8);

  for (size_t i = 0; i < value.length(); i++) {
    char c = value.charAt(i);
    if (c == '"' || c == '\\') out += '\\';
    if (c == '\n') {
      out += "\\n";
    } else if (c == '\r') {
      out += "\\r";
    } else {
      out += c;
    }
  }

  return out;
}

String stateJson() {
  String json = "{";
  json += "\"playing\":";
  json += isPlaying ? "true" : "false";
  json += ",\"paused\":";
  json += isPaused ? "true" : "false";
  json += ",\"unlocked\":";
  json += cardUnlocked ? "true" : "false";
  json += ",\"track\":";
  json += currentTrack;
  json += ",\"volume\":";
  json += currentVolume;
  json += ",\"uid\":\"";
  json += jsonEscape(lastUid);
  json += "\",\"message\":\"";
  json += jsonEscape(lastMessage);
  json += "\"}";
  return json;
}

void notifyClients() {
  ws.textAll(stateJson());
}

void setMessage(const String &message) {
  lastMessage = message;
  Serial.println(message);
  notifyClients();
}

// =====================================================
// PLAYER HELPERS
// =====================================================

void setPlayerVolume(int volume) {
  currentVolume = constrain(volume, 0, MAX_VOLUME);
  player.volume(currentVolume);
  lastMessage = "Volume: " + String(currentVolume);
  notifyClients();
}

void fadeOutAndStop() {
  Serial.println("Fading out...");

  int step = max(1, MAX_VOLUME / FADE_STEPS);
  for (int vol = currentVolume; vol >= 0; vol -= step) {
    player.volume(vol);
    delay(FADE_DELAY_MS);
  }

  player.volume(0);
  delay(100);
  player.volume(currentVolume);
}

void startFromTrackOne() {
  currentTrack = 1;
  cardUnlocked = true;
  isPlaying = true;
  isPaused = false;

  player.play(currentTrack);
  lastMessage = "NFC unlocked. Playing track 1.";
  notifyClients();

  Serial.println("NFC unlocked! Playing track 1...");
}

void stopPlaybackAndLock() {
  fadeOutAndStop();
  player.stop();

  isPlaying = false;
  isPaused = false;
  cardUnlocked = false;
  currentTrack = 1;

  lastMessage = "Stopped. Tap NFC card to start again.";
  notifyClients();

  Serial.println(">>> Tap NFC card to start again <<<");
}

void handleNfcTap() {
  if (!isPlaying) {
    startFromTrackOne();
  } else {
    Serial.println("NFC tapped while playing - stopping.");
    stopPlaybackAndLock();
  }
}

void handlePlayPauseButton() {
  if (!cardUnlocked) {
    setMessage("[BTN] Tap NFC card first to start playback!");
    return;
  }

  if (isPlaying && !isPaused) {
    player.pause();
    isPaused = true;
    setMessage("[BTN] PAUSED");
  } else if (isPlaying && isPaused) {
    player.start();
    isPaused = false;
    setMessage("[BTN] RESUMED");
  } else {
    setMessage("[BTN] Tap NFC card to start again!");
  }
}

void handleVolumeStep() {
  currentVolume += VOLUME_STEP;
  if (currentVolume > MAX_VOLUME) currentVolume = 0;

  player.volume(currentVolume);
  setMessage("[BTN] Volume: " + String(currentVolume));
}

void playSelectedTrack(int track) {
  if (!cardUnlocked) {
    setMessage("[APP] Tap NFC card first to unlock tracks.");
    return;
  }

  currentTrack = constrain(track, 1, TOTAL_TRACKS);
  isPlaying = true;
  isPaused = false;
  player.play(currentTrack);

  setMessage("[APP] Playing track " + String(currentTrack));
}

void playNextTrack() {
  if (!cardUnlocked) {
    setMessage("[NEXT] Tap NFC card first to start playback!");
    return;
  }

  if (currentTrack < TOTAL_TRACKS) {
    fadeOutAndStop();
    currentTrack++;
    isPlaying = true;
    isPaused = false;
    player.play(currentTrack);
    setMessage("[NEXT] Playing track " + String(currentTrack));
  } else {
    setMessage("[NEXT] Last track reached. Stopping.");
    stopPlaybackAndLock();
  }
}

void playBackTrack() {
  if (!cardUnlocked) {
    setMessage("[BACK] Tap NFC card first to start playback!");
    return;
  }

  fadeOutAndStop();

  if (currentTrack > 1) {
    currentTrack--;
  } else {
    currentTrack = 1;
  }

  isPlaying = true;
  isPaused = false;
  player.play(currentTrack);

  setMessage("[BACK] Playing track " + String(currentTrack));
}

// =====================================================
// PN532 NFC HELPERS
// =====================================================

String uidToString(uint8_t *uidBytes, uint8_t uidLength) {
  String uidText = "";

  for (uint8_t i = 0; i < uidLength; i++) {
    if (uidBytes[i] < 0x10) uidText += "0";
    uidText += String(uidBytes[i], HEX);
    if (i + 1 < uidLength) uidText += ":";
  }

  uidText.toUpperCase();
  return uidText;
}

void pollRfid() {
  uint8_t uid[7];
  uint8_t uidLength = 0;

  bool success = nfc.readPassiveTargetID(PN532_MIFARE_ISO14443A, uid, &uidLength, 50);
  if (!success) return;

  Serial.println();
  Serial.println("CARD DETECTED");

  Serial.print("UID: ");
  for (uint8_t i = 0; i < uidLength; i++) {
    if (uid[i] < 0x10) Serial.print("0");
    Serial.print(uid[i], HEX);
    if (i + 1 < uidLength) Serial.print(":");
  }
  Serial.println();

  lastUid = uidToString(uid, uidLength);
  handleNfcTap();
  delay(1000);
}

// =====================================================
// HARDWARE POLLING
// =====================================================

void pollButtons() {
  bool statePP = digitalRead(BTN_PLAYPAUSE);

  if (statePP == LOW && lastStatePP == HIGH) {
    unsigned long now = millis();

    if (now - lastPressPlayPause > DEBOUNCE_MS) {
      lastPressPlayPause = now;
      handlePlayPauseButton();
    }
  }

  lastStatePP = statePP;

  bool stateVOL = digitalRead(BTN_VOLUME);

  if (stateVOL == LOW && lastStateVOL == HIGH) {
    unsigned long now = millis();

    if (now - lastPressVolume > DEBOUNCE_MS) {
      lastPressVolume = now;
      handleVolumeStep();
    }
  }

  lastStateVOL = stateVOL;

  bool stateNEXT = digitalRead(BTN_NEXT);

  if (stateNEXT == LOW && lastStateNEXT == HIGH) {
    unsigned long now = millis();

    if (now - lastPressNext > DEBOUNCE_MS) {
      lastPressNext = now;
      playNextTrack();
    }
  }

  lastStateNEXT = stateNEXT;

  bool stateBACK = digitalRead(BTN_BACK);

  if (stateBACK == LOW && lastStateBACK == HIGH) {
    unsigned long now = millis();

    if (now - lastPressBack > DEBOUNCE_MS) {
      lastPressBack = now;
      playBackTrack();
    }
  }

  lastStateBACK = stateBACK;
}

void pollDfPlayer() {
  if (!isPlaying || isPaused || !player.available()) return;

  uint8_t type = player.readType();
  int value = player.read();
  (void)value;

  if (type != DFPlayerPlayFinished) return;

  Serial.print("Track ");
  Serial.print(currentTrack);
  Serial.println(" finished.");

  if (currentTrack < TOTAL_TRACKS) {
    fadeOutAndStop();
    currentTrack++;

    Serial.print("Playing track ");
    Serial.println(currentTrack);

    player.play(currentTrack);
    lastMessage = "Auto advanced to track " + String(currentTrack) + ".";
    notifyClients();
  } else {
    Serial.println("All tracks finished. Stopping.");
    stopPlaybackAndLock();
  }
}

// =====================================================
// WEBSOCKET + HTTP HANDLERS
// =====================================================

int extractNumberValue(const String &message, const String &key, int fallback) {
  int keyIndex = message.indexOf("\"" + key + "\"");
  if (keyIndex < 0) return fallback;

  int colonIndex = message.indexOf(':', keyIndex);
  if (colonIndex < 0) return fallback;

  int endIndex = colonIndex + 1;
  while (endIndex < (int)message.length() && (isDigit(message[endIndex]) || message[endIndex] == '-')) {
    endIndex++;
  }

  return message.substring(colonIndex + 1, endIndex).toInt();
}

void handleWsCommand(const String &message) {
  if (message.indexOf("\"cmd\":\"state\"") >= 0) {
    notifyClients();
  } else if (message.indexOf("\"cmd\":\"nfc\"") >= 0) {
    lastUid = "APP:SIMULATED";
    handleNfcTap();
  } else if (message.indexOf("\"cmd\":\"playpause\"") >= 0) {
    handlePlayPauseButton();
  } else if (message.indexOf("\"cmd\":\"volstep\"") >= 0) {
    handleVolumeStep();
  } else if (message.indexOf("\"cmd\":\"next\"") >= 0) {
    playNextTrack();
  } else if (message.indexOf("\"cmd\":\"back\"") >= 0) {
    playBackTrack();
  } else if (message.indexOf("\"cmd\":\"volume\"") >= 0) {
    setPlayerVolume(extractNumberValue(message, "value", currentVolume));
  } else if (message.indexOf("\"cmd\":\"track\"") >= 0) {
    playSelectedTrack(extractNumberValue(message, "value", currentTrack));
  }
}

void onWebSocketEvent(AsyncWebSocket *serverRef, AsyncWebSocketClient *client, AwsEventType type, void *arg, uint8_t *data, size_t len) {
  (void)serverRef;
  (void)arg;

  if (type == WS_EVT_CONNECT) {
    client->text(stateJson());
    return;
  }

  if (type != WS_EVT_DATA) return;

  String message = "";
  message.reserve(len + 1);
  for (size_t i = 0; i < len; i++) {
    message += (char)data[i];
  }

  handleWsCommand(message);
}

void handleRoot(AsyncWebServerRequest *request) {
  request->send_P(200, "text/html", INDEX_HTML);
}

void handleCaptivePortalProbe(AsyncWebServerRequest *request) {
  request->redirect("http://192.168.4.1/");
}

void handleState(AsyncWebServerRequest *request) {
  request->send(200, "application/json", stateJson());
}

void handleNotFound(AsyncWebServerRequest *request) {
  request->redirect("http://192.168.4.1/");
}

void setupWebServer() {
  ws.onEvent(onWebSocketEvent);
  server.addHandler(&ws);

  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/state", HTTP_GET, handleState);

  server.on("/generate_204", HTTP_GET, handleCaptivePortalProbe);
  server.on("/hotspot-detect.html", HTTP_GET, handleCaptivePortalProbe);
  server.on("/connecttest.txt", HTTP_GET, handleCaptivePortalProbe);
  server.on("/ncsi.txt", HTTP_GET, handleCaptivePortalProbe);

  server.onNotFound(handleNotFound);
  server.begin();
}

// =====================================================
// SETUP
// =====================================================

void setup() {
  Serial.begin(115200);
  delay(300);

  pinMode(BTN_PLAYPAUSE, INPUT_PULLUP);
  pinMode(BTN_VOLUME, INPUT_PULLUP);
  pinMode(BTN_NEXT, INPUT_PULLUP);
  pinMode(BTN_BACK, INPUT_PULLUP);

  Wire.begin(PN532_SDA, PN532_SCL);
  nfc.begin();

  uint32_t versiondata = nfc.getFirmwareVersion();
  if (!versiondata) {
    Serial.println("PN532 NOT DETECTED");
    while (1) {
      delay(1000);
    }
  }

  nfc.SAMConfig();

  Serial.println();
  Serial.println("================================");
  Serial.println(" PUM PLAYER ");
  Serial.println("================================");

  mySerial.begin(9600, SERIAL_8N1, 16, 17);

  if (!player.begin(mySerial)) {
    Serial.println("DFPLAYER NOT DETECTED");
    while (1) {
      delay(1000);
    }
  }

  Serial.println("DFPLAYER READY");
  player.volume(currentVolume);

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASSWORD);
  dnsServer.start(DNS_PORT, "*", WiFi.softAPIP());
  setupWebServer();

  Serial.println("AP MODE READY");
  Serial.print("SSID: ");
  Serial.println(AP_SSID);
  Serial.print("PASSWORD: ");
  Serial.println(AP_PASSWORD);
  Serial.print("OPEN: http://");
  Serial.println(WiFi.softAPIP());

  Serial.println("SYSTEM READY");
  Serial.println(">>> Tap NFC card to unlock playback <<<");
}

// =====================================================
// LOOP
// =====================================================

void loop() {
  dnsServer.processNextRequest();
  ws.cleanupClients();

  pollButtons();
  pollDfPlayer();
  pollRfid();
}