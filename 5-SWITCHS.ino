#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <DNSServer.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <Adafruit_PN532.h>
#include <SPI.h>
#include <SD.h>
#include "Audio.h"

// =====================================================
// PUM PLAYER - ESP32 RFID + MAX98357A I2S AUDIO + AP APP
// =====================================================
//
// Required Arduino libraries:
// - ESPAsyncWebServer
// - AsyncTCP
// - Adafruit PN532
// - ESP32-audioI2S (schreibfaul1)
//
// Wiring used by this sketch:
// PN532 I2C: SDA=21, SCL=22
// MAX98357A I2S: BCLK=14, LRC=27, DIN=4 (tie MAX98357A SD pin to 3.3V or HIGH)
// SD Card SPI: CS=5, MOSI=23, MISO=19, SCK=18
// Buttons: GPIO 32 play/pause, GPIO 33 volume up, GPIO 15 volume down, GPIO 25 next, GPIO 26 back, each to GND
//
// SD Card: place files named /1.mp3, /2.mp3, /3.mp3, /4.mp3 in the root.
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
// MAX98357A I2S AUDIO SETUP
// =====================================================

#define I2S_BCLK 14
#define I2S_LRC  27
#define I2S_DOUT 4

// =====================================================
// SD CARD SPI SETUP
// =====================================================

#define SD_CS   5
#define SD_MOSI 23
#define SD_MISO 19
#define SD_SCK  18

Audio audio;

// =====================================================
// BUTTON PINS  (LOW = pressed, INPUT_PULLUP)
// =====================================================

#define BTN_PLAYPAUSE 32
#define BTN_VOL_UP 33
#define BTN_VOL_DOWN 15
#define BTN_NEXT 25
#define BTN_BACK 26

// =====================================================
// PLAYER VARIABLES
// =====================================================

bool isPlaying = false;
bool isPaused = false;
bool cardUnlocked = false;

int currentTrack = 1;
int currentVolume = 18; // ESP32-audioI2S volume range is 0-21

int TOTAL_TRACKS = 0;
const int MAX_TRACKS = 200; // increase if you have more songs
const int MAX_VOLUME = 21;
const int VOLUME_STEP = 3;
const int FADE_STEPS = 6;
const int FADE_DELAY_MS = 30;
const int DEBOUNCE_MS = 200;

unsigned long lastPressPlayPause = 0;
unsigned long lastPressVolUp = 0;
unsigned long lastPressVolDown = 0;
unsigned long lastPressNext = 0;
unsigned long lastPressBack = 0;
bool lastStatePP = HIGH;
bool lastStateVolUp = HIGH;
bool lastStateVolDown = HIGH;
bool lastStateNEXT = HIGH;
bool lastStateBACK = HIGH;

String lastUid = "";
String lastMessage = "Tap NFC card to unlock playback";

String trackNames[MAX_TRACKS];
String trackFiles[MAX_TRACKS];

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
      --bg:#2b2f3a;
      --text:#e8eaf0;
      --muted:#8b93a7;
      --accent:#9b8cff;
      --accent2:#7c6af2;
      --green:#3ecf8e;
      --red:#ff6b6b;
      --shadow-d:#1f222b;
      --shadow-l:#373c4a;
      --radius:18px;
    }
    html,body{margin:0;min-height:100%;background:var(--bg);color:var(--text);font-family:Inter,system-ui,-apple-system,Segoe UI,Roboto,Arial,sans-serif}
    button,input{font:inherit}

    /* Neumorphic raised surface */
    .neu{
      background:var(--bg);
      border-radius:var(--radius);
      box-shadow:8px 8px 16px var(--shadow-d), -8px -8px 16px var(--shadow-l);
    }
    /* Neumorphic pressed/inset surface */
    .neu-in{
      background:var(--bg);
      border-radius:var(--radius);
      box-shadow:inset 5px 5px 10px var(--shadow-d), inset -5px -5px 10px var(--shadow-l);
    }

    .wrap{display:flex;align-items:flex-start;justify-content:center;gap:20px;padding:28px 16px;min-height:100vh;flex-wrap:wrap;background:var(--bg)}
    .panel{overflow:hidden;flex-shrink:0}
    .player-panel{width:min(100%,340px);padding:20px}
    .side-panel{width:min(100%,280px);display:flex;flex-direction:column;gap:16px}

    .p-header{padding:4px 4px 18px;display:flex;align-items:center;justify-content:space-between}
    .logo-row{display:flex;align-items:center;gap:10px}
    .logo-sq{width:36px;height:36px;border-radius:12px;display:flex;align-items:center;justify-content:center;color:var(--accent);font-size:17px;font-weight:800}
    .logo-label{font-size:13px;font-weight:800;color:var(--text);letter-spacing:1.5px}
    .live-dot{width:9px;height:9px;border-radius:50%;transition:all .3s;box-shadow:inset 2px 2px 4px rgba(0,0,0,.15)}
    .live-dot.on{background:var(--green);box-shadow:0 0 8px var(--green)}
    .live-dot.off{background:var(--red);box-shadow:0 0 8px var(--red)}
    .live-row{display:flex;align-items:center;gap:6px;padding:6px 12px;border-radius:99px}
    .live-txt{font-size:9px;color:var(--muted);letter-spacing:1.5px;font-weight:700}

    .vinyl-section{padding:18px 4px 18px;display:flex;flex-direction:column;align-items:center}
    .vinyl-outer{position:relative;width:170px;height:170px;margin-bottom:18px;border-radius:50%;display:flex;align-items:center;justify-content:center}
    .vinyl-disc{width:142px;height:142px;border-radius:50%;background:linear-gradient(145deg,#3a3f4d,#23262f);position:relative;display:flex;align-items:center;justify-content:center;transition:box-shadow .4s}
    .vinyl-disc.spin .vinyl-spinner{animation:vspin 6s linear infinite}
    .vinyl-disc.glow{box-shadow:8px 8px 18px var(--shadow-d), -8px -8px 18px var(--shadow-l), 0 0 0 4px rgba(124,106,242,.15)}
    .vinyl-disc.idle{box-shadow:8px 8px 18px var(--shadow-d), -8px -8px 18px var(--shadow-l)}
    .vinyl-spinner{width:100%;height:100%;border-radius:50%;display:flex;align-items:center;justify-content:center;position:relative}
    @keyframes vspin{to{transform:rotate(360deg)}}
    .groove{position:absolute;border-radius:50%;border:1px solid rgba(255,255,255,.05)}
    .g1{width:112px;height:112px}.g2{width:84px;height:84px}.g3{width:56px;height:56px}
    .vinyl-center{position:absolute;width:34px;height:34px;border-radius:50%;background:var(--bg);box-shadow:inset 3px 3px 6px var(--shadow-d), inset -3px -3px 6px var(--shadow-l);z-index:2;display:flex;align-items:center;justify-content:center}
    .vinyl-note{position:relative;z-index:1;color:var(--accent);font-size:14px;font-weight:800}

    .track-info{text-align:center;margin-bottom:14px;width:100%}
    .t-name{font-size:18px;font-weight:800;color:var(--text);margin-bottom:4px;overflow-wrap:anywhere;padding:0 8px}
    .t-sub{font-size:12px;color:var(--muted);margin-bottom:12px;min-height:18px}
    .nfc-badge{display:inline-flex;align-items:center;gap:6px;padding:6px 14px;border-radius:99px;font-size:10px;font-weight:800;letter-spacing:1.2px;transition:all .3s}
    .nfc-badge.locked{color:var(--red)}
    .nfc-badge.unlocked{color:var(--green)}
    .badge-dot{width:6px;height:6px;border-radius:50%;background:currentColor;box-shadow:0 0 6px currentColor}

    .eq-section{display:flex;align-items:flex-end;justify-content:center;gap:5px;height:32px;padding:0 16px 16px;width:100%}
    .eq-b{width:6px;border-radius:4px;background:linear-gradient(to top,var(--accent),#a59cf7);min-height:3px;transition:height .3s}
    .eq-section.on .eq-b:nth-child(1){animation:eb1 .75s ease-in-out infinite}
    .eq-section.on .eq-b:nth-child(2){animation:eb2 .55s ease-in-out infinite}
    .eq-section.on .eq-b:nth-child(3){animation:eb3 .9s ease-in-out infinite}
    .eq-section.on .eq-b:nth-child(4){animation:eb4 .65s ease-in-out infinite}
    .eq-section.on .eq-b:nth-child(5){animation:eb5 .95s ease-in-out infinite}
    .eq-section.on .eq-b:nth-child(6){animation:eb2 .4s ease-in-out infinite}
    .eq-section.on .eq-b:nth-child(7){animation:eb1 .7s ease-in-out infinite}
    @keyframes eb1{0%,100%{height:3px}50%{height:26px}}
    @keyframes eb2{0%,100%{height:14px}50%{height:30px}}
    @keyframes eb3{0%,100%{height:24px}50%{height:4px}}
    @keyframes eb4{0%,100%{height:18px}50%{height:3px}}
    @keyframes eb5{0%,100%{height:7px}50%{height:23px}}

    .ctrl-row{display:flex;align-items:center;justify-content:center;padding:6px 4px 20px;gap:18px}
    .btn-skip{width:50px;height:50px;border-radius:50%;border:0;cursor:pointer;display:flex;align-items:center;justify-content:center;color:var(--text);font-size:18px;font-weight:900;transition:all .15s;background:var(--bg)}
    .btn-skip:active:not(:disabled){box-shadow:inset 4px 4px 8px var(--shadow-d), inset -4px -4px 8px var(--shadow-l);transform:scale(.98)}
    .btn-skip:disabled{opacity:.35;cursor:not-allowed}
    .btn-pp{width:64px;height:64px;border-radius:50%;border:0;cursor:pointer;display:flex;align-items:center;justify-content:center;color:var(--accent);font-size:20px;font-weight:900;transition:all .15s;background:var(--bg)}
    .btn-pp:active:not(:disabled){box-shadow:inset 4px 4px 8px var(--shadow-d), inset -4px -4px 8px var(--shadow-l);transform:scale(.98)}
    .btn-pp:disabled{opacity:.30;cursor:not-allowed}

    .vol-row{padding:0 8px 18px;display:flex;align-items:center;gap:12px}
    .vol-ico{font-size:9px;color:var(--muted);width:34px;text-align:center;font-weight:900;letter-spacing:1px}
    .vol-range{flex:1;appearance:none;height:8px;border-radius:99px;outline:none;cursor:pointer;border:none;background:var(--bg);box-shadow:inset 3px 3px 6px var(--shadow-d), inset -3px -3px 6px var(--shadow-l)}
    .vol-range::-webkit-slider-thumb{appearance:none;width:20px;height:20px;border-radius:50%;background:var(--bg);cursor:pointer;box-shadow:3px 3px 6px var(--shadow-d), -3px -3px 6px var(--shadow-l), inset 0 0 0 2px var(--accent)}
    .vol-range::-moz-range-thumb{appearance:none;border:0;width:20px;height:20px;border-radius:50%;background:var(--bg);cursor:pointer;box-shadow:3px 3px 6px var(--shadow-d), -3px -3px 6px var(--shadow-l), inset 0 0 0 2px var(--accent)}
    .vol-num{font-size:12px;color:var(--muted);width:24px;text-align:right;font-weight:800}

    .tlist-header{padding:8px 8px 10px;font-size:10px;letter-spacing:2px;color:var(--muted);font-weight:800}
    .tlist-scroll{max-height:260px;overflow-y:auto;padding:4px;border-radius:14px}
    .tlist-scroll::-webkit-scrollbar{width:6px}
    .tlist-scroll::-webkit-scrollbar-thumb{background:var(--shadow-d);border-radius:99px}
    .tr{display:flex;align-items:center;gap:10px;padding:10px 12px;cursor:pointer;transition:all .15s;border-radius:12px;margin-bottom:6px}
    .tr:hover{box-shadow:2px 2px 6px var(--shadow-d), -2px -2px 6px var(--shadow-l)}
    .tr.active{box-shadow:inset 3px 3px 6px var(--shadow-d), inset -3px -3px 6px var(--shadow-l)}
    .tr-num{width:30px;height:30px;border-radius:50%;display:flex;align-items:center;justify-content:center;font-size:11px;font-weight:800;color:var(--muted);flex-shrink:0;transition:all .2s;background:var(--bg);box-shadow:2px 2px 5px var(--shadow-d), -2px -2px 5px var(--shadow-l)}
    .tr.active .tr-num{color:var(--accent);box-shadow:inset 2px 2px 4px var(--shadow-d), inset -2px -2px 4px var(--shadow-l)}
    .tr-info{flex:1;min-width:0}
    .tr-name{font-size:12px;font-weight:700;color:var(--text);white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
    .tr-tag{font-size:10px;color:var(--muted);font-weight:700;margin-top:1px}
    .tr-st{font-size:9px;color:var(--accent);font-weight:800;letter-spacing:1px}

    .side-card{padding:16px 18px}
    .sc-title{font-size:10px;letter-spacing:2px;color:var(--muted);font-weight:800;margin-bottom:12px}
    .nfc-btn,.vol-step-btn{width:100%;min-height:46px;border-radius:14px;border:0;cursor:pointer;font-size:12px;font-weight:800;letter-spacing:.5px;transition:all .15s;background:var(--bg);color:var(--text);box-shadow:5px 5px 10px var(--shadow-d), -5px -5px 10px var(--shadow-l)}
    .nfc-btn{color:var(--accent);position:relative;overflow:hidden}
    .nfc-btn.stop{color:var(--red)}
    .nfc-btn:active,.vol-step-btn:active{box-shadow:inset 4px 4px 8px var(--shadow-d), inset -4px -4px 8px var(--shadow-l);transform:scale(.99)}
    .nfc-ripple{position:absolute;inset:0;background:rgba(124,106,242,.15);border-radius:inherit;animation:ripple .5s ease-out forwards}
    @keyframes ripple{0%{transform:scale(.5);opacity:1}100%{transform:scale(2.5);opacity:0}}

    .stat-grid{display:grid;grid-template-columns:1fr 1fr;gap:10px}
    .stat-item{border-radius:14px;padding:12px;min-width:0;box-shadow:inset 4px 4px 8px var(--shadow-d), inset -4px -4px 8px var(--shadow-l)}
    .stat-lbl{font-size:9px;letter-spacing:1.5px;color:var(--muted);font-weight:800;margin-bottom:6px}
    .stat-val{font-size:17px;font-weight:850;color:var(--text)}
    .stat-val.sm{font-size:12px;margin-top:2px;overflow-wrap:anywhere}

    .conn-card{border-radius:14px;padding:12px 14px;display:flex;align-items:center;justify-content:space-between;gap:10px;box-shadow:inset 4px 4px 8px var(--shadow-d), inset -4px -4px 8px var(--shadow-l)}
    .conn-info{font-size:10px;color:var(--muted);letter-spacing:.5px}
    .conn-addr{font-size:12px;font-weight:800;color:var(--text);margin-top:2px}
    .ws-status{font-size:9px;padding:5px 10px;border-radius:99px;letter-spacing:1px;font-weight:800;white-space:nowrap;background:var(--bg);box-shadow:2px 2px 5px var(--shadow-d), -2px -2px 5px var(--shadow-l)}
    .ws-status.ok{color:var(--green)}
    .ws-status.no{color:var(--red)}
    .msg{font-size:12px;line-height:1.4;color:var(--muted);overflow-wrap:anywhere}

    @media(max-width:700px){.wrap{padding:16px 10px}.side-panel,.player-panel{width:100%;max-width:400px}}
  </style>
</head>
<body>
  <div class="wrap">
    <div class="panel player-panel neu">
      <div class="p-header">
        <div class="logo-row">
          <div class="logo-sq neu-in">P</div>
          <span class="logo-label">PUM PLAYER</span>
        </div>
        <div class="live-row neu-in">
          <span class="live-txt">LIVE</span>
          <div class="live-dot off" id="liveDot"></div>
        </div>
      </div>

      <div class="vinyl-section">
        <div class="vinyl-outer">
          <div class="vinyl-disc idle" id="vinylDisc">
            <div class="vinyl-spinner">
              <div class="groove g1"></div>
              <div class="groove g2"></div>
              <div class="groove g3"></div>
              <div class="vinyl-center neu-in">
                <div class="vinyl-note">P</div>
              </div>
            </div>
          </div>
        </div>

        <div class="track-info">
          <div class="t-name" id="tname">No Track</div>
          <div class="t-sub" id="tsub">Tap NFC card to begin</div>
          <span class="nfc-badge locked neu-in" id="badge">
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
        <button class="btn-skip neu" id="btnBack" disabled title="Back" aria-label="Back">&lt;</button>
        <button class="btn-pp neu" id="btnPP" disabled title="Play / Pause" aria-label="Play / Pause">&gt;</button>
        <button class="btn-skip neu" id="btnNext" disabled title="Next" aria-label="Next">&gt;&gt;</button>
      </div>

      <div class="vol-row">
        <span class="vol-ico" id="volIco">VOL</span>
        <input type="range" class="vol-range" id="volR" min="0" max="21" value="18" step="1" aria-label="Volume">
        <span class="vol-num" id="volN">18</span>
      </div>

      <div class="tlist-header">QUEUE</div>
      <div class="tlist-scroll neu-in" id="tlist"></div>
    </div>

    <div class="side-panel">
      <div class="side-card neu">
        <div class="sc-title">STATUS</div>
        <div class="stat-grid">
          <div class="stat-item">
            <div class="stat-lbl">TRACK</div>
            <div class="stat-val" id="stTrack">-</div>
          </div>
          <div class="stat-item">
            <div class="stat-lbl">VOLUME</div>
            <div class="stat-val" id="stVol">18</div>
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

      <div class="side-card neu">
        <div class="sc-title">CONNECTION</div>
        <div class="conn-card" style="margin-bottom:10px">
          <div>
            <div class="conn-info">AP ADDRESS</div>
            <div class="conn-addr">192.168.4.1</div>
          </div>
          <span class="ws-status no" id="wsStatus">WS</span>
        </div>
        <div class="conn-card">
          <div>
            <div class="conn-info">NETWORK</div>
            <div class="conn-addr">PUM PLAYER</div>
          </div>
          <span class="ws-status ok">AP</span>
        </div>
      </div>

      <div class="side-card neu">
        <div class="sc-title">NFC SIMULATOR</div>
        <button class="nfc-btn" id="nfcBtn" onclick="tapNFC()">TAP CARD</button>
      </div>

      <div class="side-card neu">
        <div class="sc-title">QUICK CONTROLS</div>
        <div style="display:flex;flex-direction:column;gap:10px">
          <div style="display:flex;gap:10px">
            <button class="vol-step-btn" onclick="send({cmd:'voldown'})" style="flex:1">VOL −</button>
            <button class="vol-step-btn" onclick="send({cmd:'volup'})" style="flex:1">VOL +</button>
          </div>
          <button class="vol-step-btn" onclick="send({cmd:'playpause'})">PLAY / PAUSE</button>
          <button class="vol-step-btn" onclick="send({cmd:'next'})">NEXT TRACK</button>
          <button class="vol-step-btn" onclick="send({cmd:'back'})">BACK TRACK</button>
        </div>
      </div>

      <div class="side-card neu">
        <div class="sc-title">LAST EVENT</div>
        <div class="msg" id="lastMsg">Connecting...</div>
      </div>
    </div>
  </div>

  <script>
    let ws;
    let S = { playing:false, paused:false, track:1, volume:18, unlocked:false, uid:'', message:'Connecting...', total:0, tracks:[] };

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
      disc.className = 'vinyl-disc ' + (active ? 'spin glow' : 'idle');

      document.getElementById('tname').textContent = S.unlocked ? (S.tracks[S.track - 1] || 'Track ' + S.track) : 'No Track';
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
      S.tracks.forEach((name, idx) => {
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
  json += "\",\"total\":";
  json += TOTAL_TRACKS;
  json += ",\"tracks\":[";
  for (int i = 0; i < TOTAL_TRACKS; i++) {
    if (i > 0) json += ",";
    json += "\"";
    json += jsonEscape(trackNames[i]);
    json += "\"";
  }
  json += "]}";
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
// SD CARD TRACK SCANNER
// =====================================================

bool isAudioFile(const String &name) {
  String lower = name;
  lower.toLowerCase();
  return lower.endsWith(".mp3") || lower.endsWith(".wav") || lower.endsWith(".m4a") || lower.endsWith(".aac") || lower.endsWith(".flac");
}

String fileNameWithoutExtension(const String &name) {
  int dot = name.lastIndexOf('.');
  if (dot < 0) return name;
  return name.substring(0, dot);
}

void scanTracks() {
  TOTAL_TRACKS = 0;

  File root = SD.open("/");
  if (!root) {
    Serial.println("FAILED TO OPEN SD ROOT");
    return;
  }

  File entry = root.openNextFile();
  while (entry && TOTAL_TRACKS < MAX_TRACKS) {
    if (!entry.isDirectory()) {
      String name = String(entry.name());
      // Some cores return "/file.mp3", others "file.mp3"
      if (!name.startsWith("/")) name = "/" + name;

      if (isAudioFile(name)) {
        trackFiles[TOTAL_TRACKS] = name;
        trackNames[TOTAL_TRACKS] = fileNameWithoutExtension(name.substring(1));
        TOTAL_TRACKS++;
      }
    }
    entry.close();
    entry = root.openNextFile();
  }
  root.close();

  // Simple insertion sort by filename so playback order is predictable
  for (int i = 1; i < TOTAL_TRACKS; i++) {
    String fileKey = trackFiles[i];
    String nameKey = trackNames[i];
    int j = i - 1;
    while (j >= 0 && trackFiles[j] > fileKey) {
      trackFiles[j + 1] = trackFiles[j];
      trackNames[j + 1] = trackNames[j];
      j--;
    }
    trackFiles[j + 1] = fileKey;
    trackNames[j + 1] = nameKey;
  }

  Serial.print("FOUND ");
  Serial.print(TOTAL_TRACKS);
  Serial.println(" TRACK(S) ON SD CARD:");
  for (int i = 0; i < TOTAL_TRACKS; i++) {
    Serial.print("  ");
    Serial.print(i + 1);
    Serial.print(": ");
    Serial.print(trackFiles[i]);
    Serial.print("  (");
    Serial.print(trackNames[i]);
    Serial.println(")");
  }
}



void setPlayerVolume(int volume) {
  currentVolume = constrain(volume, 0, MAX_VOLUME);
  audio.setVolume(currentVolume);
  lastMessage = "Volume: " + String(currentVolume);
  notifyClients();
}

void fadeOutAndStop() {
  Serial.println("Fading out...");

  int step = max(1, MAX_VOLUME / FADE_STEPS);
  for (int vol = currentVolume; vol >= 0; vol -= step) {
    audio.setVolume(vol);
    delay(FADE_DELAY_MS);
  }

  audio.setVolume(0);
  audio.stopSong();
  delay(100);
  audio.setVolume(currentVolume);
}

void playTrackFile(int track) {
  audio.connecttoFS(SD, trackFiles[track - 1].c_str());
}

void startFromTrackOne() {
  currentTrack = 1;
  cardUnlocked = true;
  isPlaying = true;
  isPaused = false;

  playTrackFile(currentTrack);
  lastMessage = "NFC unlocked. Playing track 1.";
  notifyClients();

  Serial.println("NFC unlocked! Playing track 1...");
}

void stopPlaybackAndLock() {
  fadeOutAndStop();
  audio.stopSong();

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
    audio.pauseResume();
    isPaused = true;
    setMessage("[BTN] PAUSED");
  } else if (isPlaying && isPaused) {
    audio.pauseResume();
    isPaused = false;
    setMessage("[BTN] RESUMED");
  } else {
    setMessage("[BTN] Tap NFC card to start again!");
  }
}

void handleVolumeUp() {
  currentVolume = min(currentVolume + VOLUME_STEP, MAX_VOLUME);
  audio.setVolume(currentVolume);
  setMessage("[BTN] Volume: " + String(currentVolume));
}

void handleVolumeDown() {
  currentVolume = max(currentVolume - VOLUME_STEP, 0);
  audio.setVolume(currentVolume);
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
  playTrackFile(currentTrack);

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
    playTrackFile(currentTrack);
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
  playTrackFile(currentTrack);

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

unsigned long lastRfidPoll = 0;
const unsigned long RFID_POLL_INTERVAL_MS = 300;
const unsigned long RFID_TAP_COOLDOWN_MS = 1000;
unsigned long lastRfidTap = 0;

void pollRfid() {
  unsigned long now = millis();
  if (now - lastRfidPoll < RFID_POLL_INTERVAL_MS) return;
  lastRfidPoll = now;

  if (now - lastRfidTap < RFID_TAP_COOLDOWN_MS) return;

  uint8_t uid[7];
  uint8_t uidLength = 0;

  // 60ms is enough for PN532 InListPassiveTarget without blocking audio for too long
  bool success = nfc.readPassiveTargetID(PN532_MIFARE_ISO14443A, uid, &uidLength, 60);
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
  lastRfidTap = now;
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

  bool stateVolUp = digitalRead(BTN_VOL_UP);

  if (stateVolUp == LOW && lastStateVolUp == HIGH) {
    unsigned long now = millis();

    if (now - lastPressVolUp > DEBOUNCE_MS) {
      lastPressVolUp = now;
      handleVolumeUp();
    }
  }

  lastStateVolUp = stateVolUp;

  bool stateVolDown = digitalRead(BTN_VOL_DOWN);

  if (stateVolDown == LOW && lastStateVolDown == HIGH) {
    unsigned long now = millis();

    if (now - lastPressVolDown > DEBOUNCE_MS) {
      lastPressVolDown = now;
      handleVolumeDown();
    }
  }

  lastStateVolDown = stateVolDown;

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

// =====================================================
// AUDIO TRACK-FINISHED CALLBACK (ESP32-audioI2S)
// =====================================================

void audio_eof_mp3(const char *info) {
  (void)info;

  if (!isPlaying || isPaused) return;

  Serial.print("Track ");
  Serial.print(currentTrack);
  Serial.println(" finished.");

  if (currentTrack < TOTAL_TRACKS) {
    currentTrack++;

    Serial.print("Playing track ");
    Serial.println(currentTrack);

    playTrackFile(currentTrack);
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
  } else if (message.indexOf("\"cmd\":\"volup\"") >= 0) {
    handleVolumeUp();
  } else if (message.indexOf("\"cmd\":\"voldown\"") >= 0) {
    handleVolumeDown();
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
  pinMode(BTN_VOL_UP, INPUT_PULLUP);
  pinMode(BTN_VOL_DOWN, INPUT_PULLUP);
  pinMode(BTN_NEXT, INPUT_PULLUP);
  pinMode(BTN_BACK, INPUT_PULLUP);

  Wire.begin(PN532_SDA, PN532_SCL);
  nfc.begin();

  uint32_t versiondata = nfc.getFirmwareVersion();
  if (!versiondata) {
    Serial.println("PN532 NOT DETECTED - check wiring (SDA=21, SCL=22), I2C jumpers/DIP switches on module, and power (5V or 3.3V per module spec)");
    while (1) {
      delay(1000);
    }
  }

  Serial.print("PN532 FOUND - Chip PN5");
  Serial.print((versiondata >> 24) & 0xFF, HEX);
  Serial.print(" Firmware v");
  Serial.print((versiondata >> 16) & 0xFF, DEC);
  Serial.print(".");
  Serial.println((versiondata >> 8) & 0xFF, DEC);

  nfc.SAMConfig();
  Serial.println("PN532 SAM CONFIGURED - ready to read cards");

  Serial.println();
  Serial.println("================================");
  Serial.println(" PUM PLAYER ");
  Serial.println("================================");

  // SD card init (SPI)
  SPI.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);
  if (!SD.begin(SD_CS)) {
    Serial.println("SD CARD NOT DETECTED");
    while (1) {
      delay(1000);
    }
  }
  Serial.println("SD CARD READY");

  scanTracks();
  if (TOTAL_TRACKS == 0) {
    Serial.println("NO AUDIO FILES FOUND ON SD CARD");
    while (1) {
      delay(1000);
    }
  }

  // MAX98357A I2S init
  audio.setPinout(I2S_BCLK, I2S_LRC, I2S_DOUT);
  audio.setVolume(currentVolume);
  Serial.println("MAX98357A I2S READY");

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
  pollRfid();
  audio.loop();
}
