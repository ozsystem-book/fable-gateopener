// =============================================================================
// web_console.cpp
//   HTTP server on port 8080. 5-tab SPA skeleton + /api/status + /api/log working.
// =============================================================================
#include "web_console.h"
#include "app_config.h"
#include "app_log.h"
#include "hap_lock.h"
#include "door_sensor.h"
#include "wifi_config.h"
#include "sys_watchdog.h"
#include "log_ring.h"
#include "serial_cli.h"
#include "mail_notifier.h"
#include "led_ctrl.h"
#include "time_provider.h"
#include "HomeSpan.h"

#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>

#define WEB_PORT  8080

static WebServer    s_http(WEB_PORT);
static DevDoorLock* s_lock = nullptr;

// =====================================================================
// Main SPA HTML (automatic dark/light + manual toggle)
// =====================================================================
// 5-tab SPA - every tab is filled with real data
// the remaining tabs are a "coming soon" placeholder
static const char SPA_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en" data-theme="auto">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
<title>FABLE GateOpener Console</title>
<style>
:root{
  --bg:#0b1220; --card:#111a2e; --card2:#0e1729; --fg:#e5edff; --muted:#7d8aa8;
  --accent:#38bdf8; --accent-dim:rgba(56,189,248,.15); --border:#1f2a44;
  --danger:#dc2626; --warn:#f59e0b; --ok:#10b981;
}
[data-theme=light]{
  --bg:#f8fafc; --card:#ffffff; --card2:#f1f5f9; --fg:#0f172a; --muted:#64748b;
  --accent:#0284c7; --accent-dim:rgba(2,132,199,.1); --border:#e2e8f0;
}
@media(prefers-color-scheme:light){
  [data-theme=auto]{
    --bg:#f8fafc; --card:#ffffff; --card2:#f1f5f9; --fg:#0f172a; --muted:#64748b;
    --accent:#0284c7; --accent-dim:rgba(2,132,199,.1); --border:#e2e8f0;
  }
}
*{box-sizing:border-box}
body{
  margin:0; padding:16px; font-family:-apple-system,'SF Pro Text',system-ui,sans-serif;
  background:var(--bg); color:var(--fg); line-height:1.5;
  max-width:640px; margin-left:auto; margin-right:auto;
}
.head{display:flex; justify-content:space-between; align-items:flex-start; margin-bottom:8px}
h1{font-size:24px; margin:0 0 2px 0}
.sub{color:var(--muted); margin:0 0 16px 0; font-size:13px}
.theme-btn{
  background:transparent; border:1px solid var(--border); color:var(--fg);
  padding:8px 12px; border-radius:8px; cursor:pointer; font-size:14px;
}
.theme-btn:hover{border-color:var(--accent)}
.tabs{
  display:flex; gap:4px; background:var(--card2); padding:4px; border-radius:10px;
  margin-bottom:16px; overflow-x:auto;
}
.tab{
  flex:1; min-width:60px; padding:10px 12px; text-align:center; cursor:pointer;
  border-radius:7px; font-size:14px; color:var(--muted); transition:.15s;
  white-space:nowrap;
}
.tab:hover{color:var(--fg)}
.tab.active{background:var(--card); color:var(--accent); font-weight:600}
.panel{display:none}
.panel.active{display:block}
.card{
  background:var(--card); border:1px solid var(--border); border-radius:12px;
  padding:14px 16px; margin-bottom:12px;
}
.card h2{font-size:13px; color:var(--accent); margin:0 0 10px 0; font-weight:600;
  text-transform:uppercase; letter-spacing:.5px}
.row{display:flex; justify-content:space-between; align-items:center; padding:6px 0;
  border-bottom:1px solid var(--border);}
.row:last-child{border-bottom:none}
.row .k{color:var(--muted); font-size:13px}
.row .v{font-family:'SF Mono',Menlo,monospace; font-size:13px}
.v.ok{color:var(--ok)}
.v.warn{color:var(--warn)}
.v.err{color:var(--danger)}
.dot{display:inline-block; width:8px; height:8px; border-radius:50%; margin-right:6px;
  vertical-align:middle;}
.dot.ok{background:var(--ok); box-shadow:0 0 6px var(--ok)}
.dot.warn{background:var(--warn)}
.dot.err{background:var(--danger)}
.placeholder{
  text-align:center; color:var(--muted); padding:40px 20px; font-size:14px;
}
.foot{
  text-align:center; color:var(--muted); font-size:11px; margin-top:20px;
  padding-bottom:20px;
}
.refresh-info{font-size:11px; color:var(--muted); text-align:right; margin-top:-8px; margin-bottom:8px}

/* Control tab */
.big-btn{
  width:100%; padding:24px; border-radius:14px; border:none;
  background:linear-gradient(135deg, var(--accent), color-mix(in srgb, var(--accent) 70%, #fff));
  color:#0b1220; cursor:pointer; transition:.15s;
  display:flex; flex-direction:column; align-items:center; gap:6px;
  box-shadow:0 4px 16px rgba(56,189,248,.2);
}
.big-btn:hover{transform:translateY(-1px); box-shadow:0 6px 20px rgba(56,189,248,.3)}
.big-btn:active{transform:translateY(0)}
.big-btn:disabled{opacity:.6; cursor:not-allowed; transform:none}
.big-icon{font-size:36px}
.big-label{font-size:18px; font-weight:700}
.big-sub{font-size:12px; opacity:.7}
.row-buttons{display:flex; gap:8px; margin-top:12px}
.row-buttons button{flex:1}
.secondary{
  padding:10px 14px; border-radius:8px; border:1px solid var(--border);
  background:transparent; color:var(--fg); cursor:pointer; font-size:14px;
  transition:.15s;
}
.secondary:hover{border-color:var(--accent); color:var(--accent)}
.secondary.mini{padding:6px 10px; font-size:12px}
.status-line{
  margin-top:12px; padding:10px; border-radius:8px;
  background:var(--accent-dim); color:var(--accent);
  font-size:13px; min-height:18px; text-align:center;
  display:none;
}
.status-line.show{display:block}
.status-line.err{background:rgba(220,38,38,.12); color:var(--danger)}
.note{color:var(--muted); font-size:12px; margin:8px 0 0 0}

/* Log tab */
.log-toolbar{
  display:flex; align-items:center; gap:12px; flex-wrap:wrap;
  padding-bottom:10px; border-bottom:1px solid var(--border); margin-bottom:10px;
}
.toggle{
  display:inline-flex; align-items:center; gap:6px; cursor:pointer;
  user-select:none; font-size:13px; color:var(--muted);
}
.toggle input{margin:0}
.log-info{margin-left:auto; font-size:11px; color:var(--muted); font-family:'SF Mono',Menlo,monospace}
.log-view{
  background:var(--card2); border-radius:8px; padding:10px 12px;
  font-family:'SF Mono','Monaco',Menlo,monospace; font-size:11px;
  line-height:1.5; max-height:400px; overflow-y:auto;
  margin:0; white-space:pre-wrap; word-break:break-all;
  color:var(--fg);
}
.log-view .log-err{color:var(--danger)}
.log-view .log-warn{color:var(--warn)}
.log-view .log-info{color:var(--fg); margin-left:0}
.log-view .log-dbg{color:var(--muted)}
.log-view .log-vrb{color:var(--muted); opacity:.7}

/* CLI */
.cli-input{
  display:flex; gap:6px; align-items:center;
  background:var(--card2); border:1px solid var(--border);
  border-radius:8px; padding:6px 10px;
}
.cli-input:focus-within{border-color:var(--accent)}
.cli-prompt{color:var(--accent); font-family:'SF Mono',Menlo,monospace; font-weight:600}
.cli-input input{
  flex:1; background:transparent; border:none; outline:none;
  color:var(--fg); font-family:'SF Mono',Menlo,monospace; font-size:13px;
  padding:6px 0;
}
.cli-hint{
  margin-top:8px; font-size:11px; color:var(--muted);
  display:flex; flex-wrap:wrap; gap:8px; align-items:center;
}
.quick-cmds{display:inline-flex; gap:4px; align-items:center; flex-wrap:wrap}
.chip{
  padding:3px 8px; border-radius:6px; background:var(--card2);
  border:1px solid var(--border); cursor:pointer; font-family:'SF Mono',Menlo,monospace;
  font-size:11px; color:var(--accent); transition:.1s;
}
.chip:hover{background:var(--accent-dim); border-color:var(--accent)}

/* Settings tab */
.setting-block{margin-top:8px}
.setting-block label{
  display:block; font-size:12px; color:var(--muted); margin:10px 0 6px;
}
.setting-block input[type=text],
.setting-block input[type=password]{
  width:100%; padding:10px 12px; border-radius:8px;
  border:1px solid var(--border); background:var(--card2); color:var(--fg);
  font-size:14px; outline:none; transition:.15s;
}
.setting-block input[type=text]:focus,
.setting-block input[type=password]:focus{border-color:var(--accent)}
.setting-block input[type=range]{
  width:100%; margin-top:6px; accent-color:var(--accent);
}
.range-marks{
  display:flex; justify-content:space-between;
  font-size:10px; color:var(--muted); margin-top:-4px;
}
.slider-val{
  font-family:'SF Mono',Menlo,monospace; color:var(--accent);
  font-weight:600; margin-left:6px;
}
.primary{
  width:100%; padding:12px; border-radius:8px; border:none;
  background:var(--accent); color:#0b1220; font-size:14px; font-weight:600;
  cursor:pointer; transition:.15s; margin-top:14px;
}
.primary:hover{filter:brightness(1.1)}
.primary:disabled{opacity:.5; cursor:not-allowed}

/* Log level chip group */
.chip-group{display:flex; flex-wrap:wrap; gap:6px; margin-top:8px}
.chip-btn{
  padding:8px 14px; border-radius:8px; cursor:pointer;
  background:var(--card2); border:1px solid var(--border);
  color:var(--fg); font-size:13px; transition:.1s;
  font-family:'SF Mono',Menlo,monospace;
}
.chip-btn:hover{border-color:var(--accent); color:var(--accent)}
.chip-btn.active{background:var(--accent); color:#0b1220; border-color:var(--accent); font-weight:600}

/* Reset rows */
.reset-row{
  display:flex; justify-content:space-between; align-items:center;
  padding:12px 0; border-bottom:1px solid var(--border); gap:12px;
}
.reset-row:last-child{border-bottom:none}
.reset-title{font-size:14px; color:var(--fg); margin-bottom:2px}
.reset-desc{font-size:11px; color:var(--muted)}
.warn{
  padding:8px 14px; border-radius:8px; border:1px solid var(--warn);
  background:transparent; color:var(--warn); cursor:pointer; font-size:13px;
  transition:.15s; white-space:nowrap;
}
.warn:hover{background:rgba(245,158,11,.1)}
.danger{
  padding:8px 14px; border-radius:8px; border:1px solid var(--danger);
  background:transparent; color:var(--danger); cursor:pointer; font-size:13px;
  transition:.15s; white-space:nowrap;
}
.danger:hover{background:rgba(220,38,38,.1)}

/* Devices tab */
.ctrl-list{margin-top:8px}
.ctrl-item{
  display:flex; justify-content:space-between; align-items:center;
  padding:10px; border-radius:8px; background:var(--card2);
  border:1px solid var(--border); margin-bottom:6px;
}
.ctrl-item:last-child{margin-bottom:0}
.ctrl-icon{font-size:20px; margin-right:10px}
.ctrl-info{flex:1}
.ctrl-info .name{font-size:13px; color:var(--fg)}
.ctrl-info .meta{font-size:11px; color:var(--muted); font-family:'SF Mono',Menlo,monospace}
.tag{
  display:inline-block; padding:2px 6px; border-radius:4px;
  font-size:10px; font-weight:600; vertical-align:middle; margin-left:6px;
}
.warn-tag{background:rgba(245,158,11,.15); color:var(--warn)}
.ok-tag{background:rgba(16,185,129,.15); color:var(--ok)}
.placeholder.small{padding:20px; font-size:13px}
.warn.full{width:100%}

/* Door sensor + email notifications */
.tag-inline{
  display:inline-block; padding:2px 8px; border-radius:4px;
  font-size:10px; font-weight:600; vertical-align:middle; margin-left:8px;
  background:var(--card2); color:var(--muted);
}
.tag-inline.ok{background:rgba(16,185,129,.15); color:var(--ok)}
.tag-inline.warn{background:rgba(245,158,11,.15); color:var(--warn)}
.tag-inline.err{background:rgba(220,38,38,.12); color:var(--danger)}
.evt-toggles{
  display:grid; grid-template-columns:1fr 1fr; gap:8px; margin-top:8px;
}
.evt-toggles label{
  display:flex; align-items:center; gap:6px; padding:8px 10px;
  background:var(--card2); border:1px solid var(--border); border-radius:6px;
  font-size:12px; cursor:pointer; color:var(--fg);
  user-select:none;
}
.evt-toggles label:hover{border-color:var(--accent)}
.evt-toggles label input{margin:0; accent-color:var(--accent)}
@media(max-width:480px){.evt-toggles{grid-template-columns:1fr}}

/* Help expander (app password guide etc.) */
.help-details{
  margin-top:14px;
  border:1px solid var(--border); border-radius:8px;
  background:var(--card2); overflow:hidden;
}
.help-details > summary{
  padding:10px 12px; cursor:pointer;
  font-size:12px; color:var(--accent);
  user-select:none; list-style:none;
  position:relative;
}
.help-details > summary::-webkit-details-marker{display:none}
.help-details > summary::after{
  content:'▾'; position:absolute; right:14px; top:50%;
  transform:translateY(-50%); transition:transform .2s; opacity:.6;
}
.help-details[open] > summary::after{transform:translateY(-50%) rotate(180deg)}
.help-details > summary:hover{background:rgba(56,189,248,.05)}
.help-body{
  padding:4px 14px 14px; font-size:12px; line-height:1.7; color:var(--muted);
  border-top:1px solid var(--border);
}
.help-body p{margin:10px 0}
.help-body b{color:var(--fg)}
.help-body a{
  color:var(--accent); text-decoration:none;
  word-break:break-all;       /* wrap long URLs on mobile */
}
.help-body a:hover{text-decoration:underline}
.help-body code{
  background:var(--card); padding:1px 6px; border-radius:4px;
  font-family:'SF Mono',Menlo,monospace; font-size:11px; color:var(--fg);
}
.help-body ul{margin:6px 0 12px 20px; padding:0}
.help-body li{margin:4px 0}
.help-body .warn-note{
  background:rgba(245,158,11,.08); border-left:3px solid var(--warn);
  padding:8px 12px; margin:14px 0 6px;
  border-radius:4px; color:var(--fg);
}

/* Sub-group label inside a card */
.sub-label{
  display:block; font-size:12px; font-weight:600;
  color:var(--accent); margin-bottom:6px; letter-spacing:.3px;
}

/* Wi-Fi scan list */
.wifi-scan-list{
  margin-top:8px; max-height:280px; overflow-y:auto;
}
.wifi-scan-list:empty{display:none}
.wifi-item{
  display:flex; align-items:center; gap:10px;
  padding:10px 12px; margin-bottom:4px;
  background:var(--card2); border:1px solid var(--border); border-radius:6px;
  cursor:pointer; user-select:none; transition:border-color .15s;
}
.wifi-item:hover{border-color:var(--accent)}
.wifi-item.selected{
  border-color:var(--accent);
  background:rgba(56,189,248,.08);
}
.wifi-item.current{
  border-color:var(--ok);
  background:rgba(16,185,129,.06);
}
.wifi-bars{
  font-family:'SF Mono',Menlo,monospace; font-size:11px;
  color:var(--muted); width:36px; flex-shrink:0;
}
.wifi-bars.strong{color:var(--ok)}
.wifi-bars.medium{color:var(--accent)}
.wifi-bars.weak{color:var(--warn)}
.wifi-name{flex:1; font-size:13px; color:var(--fg); word-break:break-all}
.wifi-name .current-mark{
  font-size:10px; color:var(--ok); margin-left:6px;
  background:rgba(16,185,129,.15); padding:1px 5px; border-radius:3px;
}
.wifi-lock{font-size:12px; color:var(--muted); flex-shrink:0}
.wifi-empty{
  padding:20px; text-align:center; color:var(--muted); font-size:13px;
}
</style>
</head>
<body>
<div class="head">
  <div>
    <h1>FABLE GateOpener</h1>
    <p class="sub">Entry door controller · Web Console</p>
  </div>
  <button class="theme-btn" onclick="toggleTheme()" id="themeBtn">🌓</button>
</div>

<div class="tabs">
  <div class="tab active" onclick="showTab('status')">Status</div>
  <div class="tab" onclick="showTab('devices')">Devices</div>
  <div class="tab" onclick="showTab('control')">Control</div>
  <div class="tab" onclick="showTab('logs')">Log</div>
  <div class="tab" onclick="showTab('settings')">Settings</div>
</div>

<div class="panel active" id="panel-status">
  <div class="refresh-info" id="refreshInfo">refreshes every 1 s</div>

  <div class="card">
    <h2>Door status</h2>
    <div class="row"><span class="k">Current state</span><span class="v" id="lockState">-</span></div>
    <div class="row"><span class="k">Time left</span><span class="v" id="lockRemain">-</span></div>
    <div class="row"><span class="k">Pulse length</span><span class="v" id="pulseMs">-</span></div>
    <div class="row"><span class="k">Auto relock</span><span class="v" id="relockMs">-</span></div>
  </div>

  <div class="card">
    <h2>System</h2>
    <div class="row"><span class="k">Firmware</span><span class="v" id="fwVer">-</span></div>
    <div class="row"><span class="k">Uptime</span><span class="v" id="uptime">-</span></div>
    <div class="row"><span class="k">Current time</span><span class="v" id="ntpNow">-</span></div>
    <div class="row"><span class="k">Free Heap</span><span class="v" id="heap">-</span></div>
    <div class="row"><span class="k">Min Heap</span><span class="v" id="minHeap">-</span></div>
    <div class="row"><span class="k">Last boot reason</span><span class="v" id="bootReason">-</span></div>
    <div class="row"><span class="k">Boot #</span><span class="v" id="bootCount">-</span></div>
  </div>

  <div class="card">
    <h2>Network</h2>
    <div class="row"><span class="k">WiFi</span><span class="v" id="wifiState">-</span></div>
    <div class="row"><span class="k">SSID</span><span class="v" id="ssid">-</span></div>
    <div class="row"><span class="k">IP</span><span class="v" id="ip">-</span></div>
    <div class="row"><span class="k">RSSI</span><span class="v" id="rssi">-</span></div>
  </div>

  <div class="card">
    <h2>HomeKit</h2>
    <div class="row"><span class="k">Paired</span><span class="v" id="hapPaired">-</span></div>
    <div class="row"><span class="k">Controllers</span><span class="v" id="hapCtrls">-</span></div>
  </div>
</div>

<div class="panel" id="panel-devices">
  <div class="card">
    <h2>Accessory information</h2>
    <div class="row"><span class="k">Display name</span><span class="v" id="devName">Hyeongwan-Door</span></div>
    <div class="row"><span class="k">Category</span><span class="v">Lock</span></div>
    <div class="row"><span class="k">Firmware</span><span class="v" id="devFw">-</span></div>
    <div class="row"><span class="k">Setup Code</span><span class="v">466-37-726 <span class="tag warn-tag">default</span></span></div>
  </div>

  <div class="card">
    <h2>Paired controllers</h2>
    <div id="ctrlList" class="ctrl-list">
      <div class="placeholder small">Loading...</div>
    </div>
    <p class="note" id="ctrlNote">Controller = a paired Apple device such as an iPhone, Apple Watch or Apple TV (home hub)</p>
    <button class="warn full" onclick="doReset('hap', 'Remove all pairings?\\nThe accessory will disappear from the Home app.')" style="margin-top:12px">Remove all pairings</button>
  </div>

  <div class="card">
    <h2>Notes</h2>
    <p class="note">
      HomeSpan does not support removing individual controllers.<br>
      To remove a particular user, remove them in Home app → Home Settings → People.<br>
      The Apple system then cleans up that controller's pairing automatically.
    </p>
  </div>
</div>

<div class="panel" id="panel-control">
  <div class="card">
    <h2>Door control</h2>
    <button class="big-btn" onclick="ctrl('unlock', this)" id="btnUnlock">
      <div class="big-icon">🔓</div>
      <div class="big-label">Manual door open</div>
      <div class="big-sub">Same pulse trigger as HomeKit</div>
    </button>
    <div class="row-buttons">
      <button class="secondary" onclick="ctrl('relock', this)">Relock now</button>
      <button class="secondary" onclick="ctrl('test_relay', this)">Relay test (200ms)</button>
    </div>
    <div id="ctrlStatus" class="status-line"></div>
  </div>

  <div class="card">
    <h2>Current settings</h2>
    <div class="row"><span class="k">Pulse length</span><span class="v" id="ctrlPulse">-</span></div>
    <div class="row"><span class="k">Auto relock</span><span class="v" id="ctrlRelock">-</span></div>
    <p class="note">Settings can be changed in the "Settings" tab.</p>
  </div>
</div>

<div class="panel" id="panel-logs">
  <div class="card">
    <div class="log-toolbar">
      <label class="toggle"><input type="checkbox" id="logAutoScroll" checked> Auto-scroll</label>
      <label class="toggle"><input type="checkbox" id="logPause"> Pause</label>
      <button class="secondary mini" onclick="clearLogView()">Clear</button>
      <span class="log-info" id="logInfo">seq 0 · 0 lines</span>
    </div>
    <pre class="log-view" id="logView"></pre>
  </div>

  <div class="card">
    <h2>CLI</h2>
    <div class="cli-input">
      <span class="cli-prompt">&gt;</span>
      <input type="text" id="cliInput" placeholder="Enter a command (e.g. status, help, unlock)"
             autocomplete="off" autocapitalize="off" autocorrect="off"
             onkeydown="handleCliKey(event)">
      <button class="secondary mini" onclick="runCli()">Run</button>
    </div>
    <div class="cli-hint">
      <span>↑↓ previous commands · Tab autocomplete</span>
      <span class="quick-cmds">
        Quick commands:
        <span class="chip" onclick="quickCli('status')">status</span>
        <span class="chip" onclick="quickCli('wdt status')">wdt status</span>
        <span class="chip" onclick="quickCli('wdt history')">wdt history</span>
        <span class="chip" onclick="quickCli('wifi status')">wifi status</span>
        <span class="chip" onclick="quickCli('time')">time</span>
        <span class="chip" onclick="quickCli('get all')">get all</span>
        <span class="chip" onclick="quickCli('help')">help</span>
      </span>
    </div>
  </div>
</div>

<div class="panel" id="panel-settings">
  <div class="card">
    <h2>WiFi</h2>
    <div class="row"><span class="k">Current SSID</span><span class="v" id="setSsid">-</span></div>

    <div class="setting-block">
      <button class="secondary" onclick="scanWifi()" id="scanBtn" style="margin-top:10px">
        🔍 Scan nearby Wi-Fi
      </button>
      <div id="wifiScanList" class="wifi-scan-list"></div>

      <label style="margin-top:14px">New SSID</label>
      <input type="text" id="newSsid" placeholder="Network name (or pick one above)" autocomplete="off">
      <label>New password</label>
      <input type="password" id="newPass" placeholder="Password" autocomplete="off">
      <label class="toggle"><input type="checkbox" onchange="document.getElementById('newPass').type=this.checked?'text':'password'"> Show password</label>
      <button class="primary" onclick="saveWifi()">Change and reboot</button>
      <p class="note">After the change it tries to connect to the new Wi-Fi. If that fails, it enters captive portal mode automatically after 90 seconds.</p>
    </div>
  </div>

  <div class="card">
    <h2>Door timing</h2>
    <div class="setting-block">
      <label>Pulse length <span class="slider-val" id="pulseVal">- ms</span></label>
      <input type="range" id="pulseSlider" min="100" max="2000" step="50"
             oninput="document.getElementById('pulseVal').textContent = this.value + ' ms'"
             onchange="saveConfig('pulse_ms', this.value)">
      <div class="range-marks"><span>100ms</span><span>2000ms</span></div>

      <label>Auto relock <span class="slider-val" id="relockVal">- s</span></label>
      <input type="range" id="relockSlider" min="1" max="30" step="1"
             oninput="document.getElementById('relockVal').textContent = this.value + ' s'"
             onchange="saveConfig('relock_ms', this.value * 1000)">
      <div class="range-marks"><span>1 s</span><span>30 s</span></div>
    </div>
  </div>

  <div class="card">
    <h2>Time zone (GMT Offset)</h2>
    <div class="setting-block">
      <label>Time-zone offset <span class="slider-val" id="gmtVal">-</span></label>
      <select id="gmtSelect" onchange="saveGmtOffset(this.value)"
              style="width:100%;padding:10px;border-radius:8px;margin-top:6px;
                     background:var(--card2,#1a2233);color:inherit;
                     border:1px solid var(--line,#2a3550);font-size:15px">
        <option value="-43200">UTC-12:00</option>
        <option value="-36000">UTC-10:00 (Hawaii)</option>
        <option value="-28800">UTC-08:00 (US West)</option>
        <option value="-18000">UTC-05:00 (US East)</option>
        <option value="0">UTC±00:00 (London)</option>
        <option value="3600">UTC+01:00 (Central Europe)</option>
        <option value="19800">UTC+05:30 (India)</option>
        <option value="28800">UTC+08:00 (China · Singapore)</option>
        <option value="32400">UTC+09:00 (Korea · Japan)</option>
        <option value="36000">UTC+10:00 (Australia East)</option>
        <option value="43200">UTC+12:00 (New Zealand)</option>
      </select>
      <p class="note">Applied to the times shown in logs and mails. Takes effect as soon as it is saved (no reboot needed).</p>
      <p class="note" id="gmtMsg" style="color:var(--accent,#4ade80);visibility:hidden">Setting saved.</p>
    </div>
  </div>

  <div class="card">
    <h2>Log level</h2>

    <label class="sub-label">Firmware log (our code's LOGI/LOGE etc.)</label>
    <p class="note">INFO recommended normally. DEBUG or higher when diagnosing a problem.</p>
    <div class="chip-group" id="logLvlChips">
      <span class="chip-btn" onclick="setLogLevel(0)" data-lvl="0">0 · NONE</span>
      <span class="chip-btn" onclick="setLogLevel(1)" data-lvl="1">1 · ERR</span>
      <span class="chip-btn" onclick="setLogLevel(2)" data-lvl="2">2 · INFO</span>
      <span class="chip-btn" onclick="setLogLevel(3)" data-lvl="3">3 · DEBUG</span>
      <span class="chip-btn" onclick="setLogLevel(4)" data-lvl="4">4 · VRB</span>
      <span class="chip-btn" onclick="setLogLevel(5)" data-lvl="5">5 · ALL</span>
    </div>

    <label class="sub-label" style="margin-top:18px">HomeSpan log (library pairing/communication)</label>
    <p class="note">0 recommended normally. Raise it temporarily to 1 or 2 when debugging pairing.<br>Applied at once and kept across reboots.</p>
    <div class="chip-group" id="hsLogLvlChips">
      <span class="chip-btn" onclick="setHsLogLevel(0)" data-hslvl="0">0 · Minimal</span>
      <span class="chip-btn" onclick="setHsLogLevel(1)" data-hslvl="1">1 · Basic</span>
      <span class="chip-btn" onclick="setHsLogLevel(2)" data-hslvl="2">2 · Verbose</span>
    </div>
  </div>

  <div class="card">
    <h2>LED brightness</h2>
    <div class="setting-block">
      <label>Brightness <span class="slider-val" id="ledVal">- / 255</span></label>
      <input type="range" id="ledSlider" min="0" max="255" step="5"
             oninput="document.getElementById('ledVal').textContent = this.value + ' / 255'"
             onchange="saveConfig('led_bright', this.value)">
      <div class="range-marks"><span>Off</span><span>Max</span></div>
      <p class="note">Applied at once. 30~50 recommended at night.</p>
    </div>
  </div>

  <div class="card">
    <h2>Door sensor <span class="tag-inline" id="sensorStatus">-</span></h2>
    <div class="setting-block">
      <label class="toggle">
        <input type="checkbox" id="sensorEn" onchange="saveSensorEnabled(this.checked)"> Use the sensor
      </label>
      <p class="note" style="margin-top:8px">
        ⚠️ A change needs a reboot (it changes the HomeKit database).<br>
        When enabled, a magnetic reed sensor must be wired to GPIO12.
      </p>

      <div id="sensorOptions" style="opacity:.5; pointer-events:none; margin-top:12px">
        <label>Door-open wait timeout <span class="slider-val" id="sensorOpenVal">- s</span></label>
        <input type="range" id="sensorOpenSlider" min="3" max="60" step="1"
               oninput="document.getElementById('sensorOpenVal').textContent = this.value + ' s'"
               onchange="saveConfig('sensor_open_to', this.value * 1000)">
        <div class="range-marks"><span>3 s</span><span>60 s</span></div>
        <p class="note">How long to wait for the door to actually open after the pulse. ERROR if exceeded.</p>

        <label>Maximum time the door may stay open <span class="slider-val" id="sensorStuckVal">- s</span></label>
        <input type="range" id="sensorStuckSlider" min="3" max="60" step="1"
               oninput="document.getElementById('sensorStuckVal').textContent = this.value + ' s'"
               onchange="saveConfig('sensor_stuck_to', this.value * 1000)">
        <div class="range-marks"><span>3 s</span><span>60 s</span></div>
        <p class="note">If the door stays open longer than this, a STUCK_OPEN warning + mail notice.</p>
      </div>
    </div>
  </div>

  <div class="card">
    <h2>Email notifications (Gmail SMTP)</h2>
    <div class="setting-block">
      <label class="toggle">
        <input type="checkbox" id="mailEn" onchange="saveConfig('mail_enabled', this.checked ? '1' : '0')"> Use mail notifications
      </label>

      <label>Sender mail</label>
      <input type="email" id="mailFrom" placeholder="me@gmail.com" autocomplete="off"
             onchange="saveConfig('mail_from', this.value)">

      <label>App password <span class="slider-val" id="mailPassStatus" style="font-size:11px">-</span></label>
      <input type="password" id="mailPass" placeholder="Only when entering a new password" autocomplete="off">
      <label class="toggle"><input type="checkbox" onchange="document.getElementById('mailPass').type=this.checked?'text':'password'"> Show password</label>
      <button class="secondary mini" onclick="saveMailPass()" style="margin-top:6px">Change password</button>

      <details class="help-details">
        <summary>📖 How to issue/renew an app password</summary>
        <div class="help-body">
          <p><b>Step 1: Turn on 2-Step Verification (required first)</b><br>
          <a href="https://myaccount.google.com/signinoptions/twosv" target="_blank" rel="noopener">https://myaccount.google.com/signinoptions/twosv</a><br>
          Skip this if it is already on.</p>

          <p><b>Step 2: Open the app password page</b><br>
          <a href="https://myaccount.google.com/apppasswords" target="_blank" rel="noopener">https://myaccount.google.com/apppasswords</a><br>
          (if searching: Google Account → Security → App passwords)</p>

          <p><b>Step 3: Create a new password</b><br>
          App name: <code>GateOpener-DoorLock</code> (anything you like)<br>
          → a 16-character password is shown (e.g. <code>abcd efgh ijkl mnop</code>)</p>

          <p><b>Step 4: Paste it into the field above</b><br>
          Spaces are removed automatically even if you paste it with them.<br>
          → click the "Change password" button</p>

          <p class="warn-note">⚠️ <b>When does it need renewing?</b></p>
          <ul>
            <li>When you changed your Google account password (revoked automatically)</li>
            <li>When you turned 2-Step Verification off and on again</li>
            <li>When SMTP 535/AUTH errors keep appearing in the Log tab</li>
            <li>When Google revoked it automatically because of suspicious activity</li>
          </ul>

          <p class="warn-note">ℹ️ <b>Not your normal Gmail password ❌ — always an app password ⭕</b><br>
          An app password only has permission to send mail, so the account stays protected even if it leaks.<br>
          If it is lost or stolen, delete the entry on the page above at once.</p>
        </div>
      </details>

      <label>Recipient mail (empty = same as sender)</label>
      <input type="email" id="mailTo" placeholder="alert@example.com" autocomplete="off"
             onchange="saveConfig('mail_to', this.value)">

      <button class="primary" onclick="testMail()" id="mailTestBtn" style="margin-top:14px">📧 Send test mail</button>
      <div id="mailTestStatus" class="status-line"></div>
    </div>

    <h2 style="margin-top:20px">Notification event toggles</h2>
    <p class="note">Mail ON/OFF for each event type</p>
    <div id="evtToggles" class="evt-toggles">
      <label><input type="checkbox" data-bit="0" onchange="updateEvtMask()"> First IP notice</label>
      <label><input type="checkbox" data-bit="1" onchange="updateEvtMask()"> IP change</label>
      <label><input type="checkbox" data-bit="2" onchange="updateEvtMask()"> Abnormal boot</label>
      <label><input type="checkbox" data-bit="3" onchange="updateEvtMask()"> Factory reset</label>
      <label><input type="checkbox" data-bit="4" onchange="updateEvtMask()"> HomeKit unpairing</label>
      <label><input type="checkbox" data-bit="5" onchange="updateEvtMask()"> Door STUCK_OPEN</label>
      <label><input type="checkbox" data-bit="6" onchange="updateEvtMask()"> Web password change</label>
      <label><input type="checkbox" data-bit="7" onchange="updateEvtMask()"> Test mail</label>
    </div>
  </div>

  <div class="card">
    <h2>Advanced / Reset</h2>
    <p class="note">Use with care. Every action takes effect at once.</p>

    <div class="reset-row">
      <div>
        <div class="reset-title">Reboot</div>
        <div class="reset-desc">Keeps both settings and pairing</div>
      </div>
      <button class="secondary" onclick="doReset('reboot', 'Reboot now?')">Reboot</button>
    </div>

    <div class="reset-row">
      <div>
        <div class="reset-title">Reset HomeKit pairing</div>
        <div class="reset-desc">Removes every controller pairing. The accessory must be added again in the Home app.</div>
      </div>
      <button class="warn" onclick="doReset('hap', 'Remove all HomeKit pairings?\\nThe accessory will disappear from the Home app.')">Reset pairing</button>
    </div>

    <div class="reset-row">
      <div>
        <div class="reset-title">Reset Wi-Fi credentials</div>
        <div class="reset-desc">Deletes the Wi-Fi settings. Enters the captive portal on the next boot.</div>
      </div>
      <button class="warn" onclick="doReset('wifi', 'Delete the Wi-Fi settings?\\nIt will enter captive portal mode.')">Reset Wi-Fi</button>
    </div>

    <div class="reset-row">
      <div>
        <div class="reset-title">Factory reset</div>
        <div class="reset-desc">Deletes settings + Wi-Fi + pairing. Back to the first-boot state.</div>
      </div>
      <button class="danger" onclick="doReset('factory', 'Factory reset?\\nAll data will be deleted.\\nThis cannot be undone.')">Factory reset</button>
    </div>
  </div>
</div>

<div class="foot">FABLE GateOpener · Web Console</div>

<script>
// ===== Theme toggle =====
function applyTheme(t){
  document.documentElement.setAttribute('data-theme', t);
  try{ localStorage.setItem('theme', t); }catch(e){}
  document.getElementById('themeBtn').textContent =
    t === 'dark' ? '🌙' : t === 'light' ? '☀️' : '🌓';
}
function toggleTheme(){
  const cur = document.documentElement.getAttribute('data-theme') || 'auto';
  const next = cur === 'auto' ? 'light' : cur === 'light' ? 'dark' : 'auto';
  applyTheme(next);
}
try {
  const saved = localStorage.getItem('theme');
  if(saved) applyTheme(saved);
  else applyTheme('auto');
} catch(e){ applyTheme('auto'); }

// ===== Tab switching =====
function showTab(name){
  document.querySelectorAll('.tab').forEach(t => t.classList.remove('active'));
  document.querySelectorAll('.panel').forEach(p => p.classList.remove('active'));
  event.target.classList.add('active');
  document.getElementById('panel-' + name).classList.add('active');
}

// ===== Status polling =====
function fmtBytes(n){
  if(n < 1024) return n + ' B';
  if(n < 1024*1024) return (n/1024).toFixed(1) + ' KB';
  return (n/1024/1024).toFixed(2) + ' MB';
}
function fmtUptime(sec){
  const d = Math.floor(sec / 86400);
  const h = Math.floor((sec % 86400) / 3600);
  const m = Math.floor((sec % 3600) / 60);
  const s = sec % 60;
  return d + 'd ' + String(h).padStart(2,'0') + ':' +
         String(m).padStart(2,'0') + ':' + String(s).padStart(2,'0');
}
function rssiClass(r){
  if(r >= -65) return 'ok';
  if(r >= -75) return '';
  return 'warn';
}
function setText(id, text, cls){
  const el = document.getElementById(id);
  if(!el) return;
  el.textContent = text;
  el.className = 'v' + (cls ? ' ' + cls : '');
}

async function refreshStatus(){
  try{
    const r = await fetch('/api/status', {cache:'no-store'});
    if(!r.ok) throw 0;
    const d = await r.json();

    // door
    const stateClass = d.lock.state === 'SECURED' ? 'ok' :
                       d.lock.state === 'PULSING' ? 'warn' : 'err';
    setText('lockState',
      '<span class="dot ' + stateClass + '"></span>' + d.lock.state, stateClass);
    document.getElementById('lockState').innerHTML =
      '<span class="dot ' + stateClass + '"></span>' + d.lock.state;
    setText('lockRemain', d.lock.remain_ms > 0 ? d.lock.remain_ms + ' ms' : '-');
    setText('pulseMs', d.lock.pulse_ms + ' ms');
    setText('relockMs', d.lock.relock_ms + ' ms');

    // system
    setText('fwVer', d.sys.fw + ' (' + d.sys.build + ')');
    setText('uptime', fmtUptime(d.sys.uptime_sec));
    setText('ntpNow', d.sys.ntp_synced ? d.sys.now : 'waiting for sync');
    setText('heap', fmtBytes(d.sys.heap));
    setText('minHeap', fmtBytes(d.sys.min_heap));
    setText('bootReason', d.sys.last_boot_reason);
    setText('bootCount', '#' + d.sys.boot_count);

    // network
    if(d.wifi.connected){
      document.getElementById('wifiState').innerHTML = '<span class="dot ok"></span>connected';
      document.getElementById('wifiState').className = 'v ok';
    } else {
      document.getElementById('wifiState').innerHTML = '<span class="dot err"></span>disconnected';
      document.getElementById('wifiState').className = 'v err';
    }
    setText('ssid', d.wifi.ssid || '-');
    setText('ip', d.wifi.ip || '-');
    setText('rssi', d.wifi.rssi + ' dBm', rssiClass(d.wifi.rssi));

    // HomeKit
    const paired = d.hap.controllers > 0;
    document.getElementById('hapPaired').innerHTML =
      '<span class="dot ' + (paired ? 'ok' : 'warn') + '"></span>' +
      (paired ? 'paired' : 'not paired');
    document.getElementById('hapPaired').className = 'v ' + (paired ? 'ok' : 'warn');
    setText('hapCtrls', d.hap.controllers);

    // sync the pulse/relock times into the Control tab
    updateCtrlPanel(d);

  }catch(e){
    document.getElementById('refreshInfo').textContent = '⚠️ communication failed';
  }
}
refreshStatus();
setInterval(refreshStatus, 1000);

// ===== Control tab =====
async function ctrl(action, btn){
  const s = document.getElementById('ctrlStatus');
  s.className = 'status-line show';
  s.textContent = '⏳ ' + action + ': requesting...';
  if(btn) btn.disabled = true;
  try{
    const fd = new FormData();
    fd.append('action', action);
    const r = await fetch('/api/control', {method:'POST', body:fd});
    const d = await r.json();
    if(d.ok){
      s.className = 'status-line show';
      s.textContent = '✓ ' + action + ' done';
    } else {
      s.className = 'status-line show err';
      s.textContent = '✗ ' + (d.error || 'failed');
    }
  } catch(e){
    s.className = 'status-line show err';
    s.textContent = '✗ communication failed';
  }
  if(btn) btn.disabled = false;
  setTimeout(() => { s.className = 'status-line'; }, 3000);
}

// Show the pulse/relock times in the Control tab (reuses the status polling result)
function updateCtrlPanel(d){
  const e1 = document.getElementById('ctrlPulse');
  const e2 = document.getElementById('ctrlRelock');
  if(e1) e1.textContent = d.lock.pulse_ms + ' ms';
  if(e2) e2.textContent = d.lock.relock_ms + ' ms';
}

// ===== Log polling =====
let logLastSeq = 0;
let logLines = [];
const LOG_MAX_LINES = 500;

function colorClassFor(line){
  // decide the colour from the [LVL] pattern in the line
  if(line.includes('[ERR]')) return 'log-err';
  if(line.includes('[INF]')) return '';
  if(line.includes('[DBG]')) return 'log-dbg';
  if(line.includes('[VRB]')) return 'log-vrb';
  return '';
}
function appendLogLines(lines){
  if(!lines || lines.length === 0) return;
  for(const item of lines){
    logLines.push({s: item.s, t: item.t, m: item.m});
    if(item.s > logLastSeq) logLastSeq = item.s;
  }
  // memory protection - the client also keeps at most 500 lines
  if(logLines.length > LOG_MAX_LINES){
    logLines = logLines.slice(-LOG_MAX_LINES);
  }
  renderLog();
}
function renderLog(){
  const view = document.getElementById('logView');
  if(!view) return;
  // render as HTML (escaping + colour classes)
  const html = logLines.map(l => {
    const cls = colorClassFor(l.m);
    const esc = l.m.replace(/[&<>]/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;'}[c]));
    return cls ? '<span class="' + cls + '">' + esc + '</span>' : esc;
  }).join('\n');
  view.innerHTML = html;

  document.getElementById('logInfo').textContent = 'seq ' + logLastSeq + ' · ' + logLines.length + ' lines';

  if(document.getElementById('logAutoScroll').checked){
    view.scrollTop = view.scrollHeight;
  }
}
function clearLogView(){
  logLines = [];
  renderLog();
}
async function pollLog(){
  if(document.getElementById('logPause') && document.getElementById('logPause').checked){
    return;
  }
  try{
    const r = await fetch('/api/log?since=' + logLastSeq, {cache:'no-store'});
    if(!r.ok) return;
    const d = await r.json();
    if(d.lines && d.lines.length > 0){
      appendLogLines(d.lines);
    }
  } catch(e){}
}
// Poll only while the Log tab is active (protects performance)
let logTimer = null;
function startLogPolling(){
  if(logTimer) return;
  logTimer = setInterval(pollLog, 1000);
  pollLog();   // once, immediately
}
function stopLogPolling(){
  if(logTimer){ clearInterval(logTimer); logTimer = null; }
}

// Tab-switch hook - start polling when the Log tab is active, load data on entering the Settings/Devices tabs
const origShowTab = showTab;
showTab = function(name){
  origShowTab.apply(this, arguments);
  if(name === 'logs') startLogPolling();
  else stopLogPolling();
  if(name === 'settings') loadSettings();
  if(name === 'devices') loadDevices();
};

// ===== Wi-Fi scan =====
function rssiBars(rssi){
  if(rssi >= -55) return {bars:'●●●●', cls:'strong'};
  if(rssi >= -65) return {bars:'●●●○', cls:'strong'};
  if(rssi >= -75) return {bars:'●●○○', cls:'medium'};
  return {bars:'●○○○', cls:'weak'};
}
async function scanWifi(){
  const btn = document.getElementById('scanBtn');
  const list = document.getElementById('wifiScanList');
  btn.disabled = true;
  btn.textContent = '⏳ Scanning... (5 s)';
  list.innerHTML = '<div class="wifi-empty"><span class="spinner"></span>Searching for nearby networks...</div>';

  try{
    const r = await fetch('/api/wifi-scan', {cache:'no-store'});
    const d = await r.json();
    const cur = d.current || '';
    const nets = d.networks || [];

    if(nets.length === 0){
      list.innerHTML = '<div class="wifi-empty">No networks found.<br>Try scanning again.</div>';
      btn.disabled = false;
      btn.textContent = '🔍 Scan again';
      return;
    }

    // sort the current SSID to the top
    nets.sort((a, b) => {
      if(a.ssid === cur) return -1;
      if(b.ssid === cur) return 1;
      return b.rssi - a.rssi;   // strongest RSSI first
    });

    list.innerHTML = '';
    for(const n of nets){
      const div = document.createElement('div');
      div.className = 'wifi-item' + (n.ssid === cur ? ' current' : '');
      const r = rssiBars(n.rssi);
      div.innerHTML =
        '<span class="wifi-bars ' + r.cls + '">' + r.bars + '</span>' +
        '<span class="wifi-name">' +
          escapeHtml(n.ssid) +
          (n.ssid === cur ? '<span class="current-mark">current</span>' : '') +
        '</span>' +
        '<span class="wifi-lock">' + (n.secure ? '🔒' : '') + '</span>';
      div.onclick = () => selectWifi(n.ssid, div);
      list.appendChild(div);
    }
  } catch(e){
    list.innerHTML = '<div class="wifi-empty">⚠️ Scan failed</div>';
  }
  btn.disabled = false;
  btn.textContent = '🔍 Scan again';
}

function selectWifi(ssid, el){
  document.getElementById('newSsid').value = ssid;
  // visual feedback
  document.querySelectorAll('.wifi-item').forEach(i => i.classList.remove('selected'));
  el.classList.add('selected');
  document.getElementById('newPass').focus();
}

function escapeHtml(s){
  return s.replace(/&/g, '&amp;')
          .replace(/</g, '&lt;')
          .replace(/>/g, '&gt;')
          .replace(/"/g, '&quot;')
          .replace(/'/g, '&#039;');
}

// ===== Devices tab =====
async function loadDevices(){
  // firmware information comes from status
  try{
    const r = await fetch('/api/status', {cache:'no-store'});
    const d = await r.json();
    document.getElementById('devFw').textContent = d.sys.fw + ' (' + d.sys.build + ')';
  } catch(e){}

  // paired controllers
  const list = document.getElementById('ctrlList');
  list.innerHTML = '<div class="placeholder small">Loading...</div>';

  try{
    const r = await fetch('/api/devices', {cache:'no-store'});
    const d = await r.json();

    if(d.count === 0){
      list.innerHTML = '<div class="placeholder small">No controllers are paired yet.<br>Add the accessory in the Home app.</div>';
      document.getElementById('ctrlNote').textContent = 'Not paired';
      return;
    }

    list.innerHTML = '';
    for(const c of d.controllers){
      const div = document.createElement('div');
      div.className = 'ctrl-item';
      const adminTag = c.admin
        ? '<span class="tag ok-tag">admin</span>'
        : '<span class="tag warn-tag">guest</span>';
      div.innerHTML =
        '<div class="ctrl-icon">📱</div>' +
        '<div class="ctrl-info">' +
          '<div class="name">Controller #' + (c.slot + 1) + '</div>' +
          '<div class="meta">' + c.id + '... · ' + (c.admin ? 'admin' : 'guest') + '</div>' +
        '</div>' +
        adminTag;
      list.appendChild(div);
    }
    document.getElementById('ctrlNote').textContent =
      'Total ' + d.count + ' controller(s) paired. Only the first 8 characters of each ID are shown (36 in full).';
  } catch(e){
    list.innerHTML = '<div class="placeholder small">⚠️ Loading failed</div>';
  }
}

// ===== Settings tab =====
async function loadSettings(){
  try{
    const r = await fetch('/api/config', {cache:'no-store'});
    if(!r.ok) return;
    const d = await r.json();

    // WiFi
    document.getElementById('setSsid').textContent = d.wifi_ssid || '-';

    // slider - pulse
    const ps = document.getElementById('pulseSlider');
    ps.value = d.pulse_ms;
    document.getElementById('pulseVal').textContent = d.pulse_ms + ' ms';

    // slider - relock (stored in ms, shown in seconds)
    const rs = document.getElementById('relockSlider');
    rs.value = Math.round(d.relock_ms / 1000);
    document.getElementById('relockVal').textContent = rs.value + ' s';
    // initialise the time-zone dropdown
    const gs = document.getElementById('gmtSelect');
    if (gs && d.gmt_off_sec !== undefined) {
      gs.value = String(d.gmt_off_sec);
      const gv = document.getElementById('gmtVal');
      if (gv) {
        const off = d.gmt_off_sec;
        const sign = off < 0 ? '-' : '+';
        const a = Math.abs(off);
        const hh = Math.floor(a / 3600);
        const mm = Math.floor((a % 3600) / 60);
        gv.textContent = 'UTC' + sign +
          String(hh).padStart(2,'0') + ':' + String(mm).padStart(2,'0');
      }
    }

    // slider - LED
    const ls = document.getElementById('ledSlider');
    ls.value = d.led_bright;
    document.getElementById('ledVal').textContent = d.led_bright + ' / 255';

    // activate the log-level chip - firmware
    document.querySelectorAll('#logLvlChips .chip-btn').forEach(c => {
      c.classList.toggle('active', parseInt(c.dataset.lvl) === d.log_level);
    });
    // activate the HomeSpan log chip
    document.querySelectorAll('#hsLogLvlChips .chip-btn').forEach(c => {
      c.classList.toggle('active', parseInt(c.dataset.hslvl) === d.hs_log_level);
    });

    // door sensor
    const sEn = document.getElementById('sensorEn');
    sEn.checked = d.sensor_enabled;
    const sOpts = document.getElementById('sensorOptions');
    sOpts.style.opacity = d.sensor_enabled ? '1' : '.5';
    sOpts.style.pointerEvents = d.sensor_enabled ? 'auto' : 'none';

    document.getElementById('sensorOpenSlider').value = Math.round(d.sensor_open_to / 1000);
    document.getElementById('sensorOpenVal').textContent = Math.round(d.sensor_open_to / 1000) + ' s';
    document.getElementById('sensorStuckSlider').value = Math.round(d.sensor_stuck_to / 1000);
    document.getElementById('sensorStuckVal').textContent = Math.round(d.sensor_stuck_to / 1000) + ' s';

    // sensor status tag
    const sTag = document.getElementById('sensorStatus');
    if(!d.sensor_enabled){
      sTag.className = 'tag-inline'; sTag.textContent = 'not used';
    } else if(!d.sensor_available){
      sTag.className = 'tag-inline warn'; sTag.textContent = 'enabled/not initialised (reboot needed)';
    } else {
      sTag.className = 'tag-inline ok';
      sTag.textContent = d.sensor_is_open ? 'active · door open' : 'active · door closed';
    }

    // email
    document.getElementById('mailEn').checked = d.mail_enabled;
    document.getElementById('mailFrom').value = d.mail_from || '';
    document.getElementById('mailTo').value = d.mail_to || '';
    document.getElementById('mailPassStatus').textContent =
      d.mail_pass_set ? '✓ saved (enter a new one only to change it)' : '✗ not set';
    document.getElementById('mailPass').value = '';

    // event mask
    const mask = d.mail_evt_mask || 0;
    document.querySelectorAll('#evtToggles input[data-bit]').forEach(cb => {
      const bit = parseInt(cb.dataset.bit);
      cb.checked = (mask >> bit) & 1;
    });
  } catch(e){
    console.error('Settings load failed', e);
  }
}

// Door sensor toggle - reboot notice on change
async function saveSensorEnabled(checked){
  if(!confirm(
    (checked ? 'Enable the door sensor?' : 'Disable the door sensor?') +
    '\n\nThe device will reboot to apply the change.\nA magnetic reed sensor must be wired to GPIO12.'
  )){
    // cancelled - restore the checkbox
    document.getElementById('sensorEn').checked = !checked;
    return;
  }
  await saveConfig('sensor_enabled', checked ? '1' : '0');
  // trigger the reboot
  setTimeout(() => {
    fetch('/api/reset', {method:'POST', body:new URLSearchParams({scope:'reboot'})});
    document.body.innerHTML = '<div style="text-align:center;padding:60px;color:var(--accent);font-family:-apple-system,sans-serif">Applying the sensor setting...<br>Reconnect in about 10 seconds.</div>';
  }, 500);
}

// Change the mail app password (separate button - prevents auto-saving an empty value)
//
// [Gmail app password handling]
//   The app password Google issues is shown as 'xxxx xxxx xxxx xxxx' (spaces between
//   4 groups of 4 = 19 chars with spaces). If the user copies it straight from the screen
//   it is entered with the spaces. Real SMTP authentication must use only the 16 chars
//   without spaces, so it is cleaned up automatically at input.
//
// [User confirmation dialog]
//   - if spaces are detected: ask the user to confirm, stating the length after clean-up
//   - if there are no spaces: just a plain change confirmation
//   both take the user's explicit consent with confirm() (prevents saving an empty value by mistake).
async function saveMailPass(){
  let v = document.getElementById('mailPass').value;
  if(v.length === 0){
    alert('Enter a new password');
    return;
  }
  // a Gmail app password is 16 chars. Remove the spaces of the display format automatically
  const cleaned = v.replace(/\s+/g, '');
  if(cleaned !== v){
    if(!confirm(
      'Spaces will be removed from the input before saving.\n' +
      'Saved length: ' + cleaned.length + ' chars\n' +
      '(a Gmail app password is usually 16 chars)\n\nContinue?'
    )){
      return;
    }
    v = cleaned;
    document.getElementById('mailPass').value = cleaned;
  } else {
    if(!confirm('Change the app password?')) return;
  }
  await saveConfig('mail_pass', v);
  document.getElementById('mailPass').value = '';
  document.getElementById('mailPassStatus').textContent = '✓ saved (enter a new one only to change it)';
}

// Update the event mask - 8 checkboxes into 1 byte
function updateEvtMask(){
  let mask = 0;
  document.querySelectorAll('#evtToggles input[data-bit]').forEach(cb => {
    if(cb.checked) mask |= (1 << parseInt(cb.dataset.bit));
  });
  saveConfig('mail_evt_mask', mask);
}

// Test mail
async function testMail(){
  const btn = document.getElementById('mailTestBtn');
  const s = document.getElementById('mailTestStatus');
  btn.disabled = true;
  s.className = 'status-line show';
  s.textContent = '⏳ Adding to the mail queue...';
  try{
    const r = await fetch('/api/mail-test', {method:'POST'});
    const d = await r.json();
    if(d.ok){
      s.className = 'status-line show';
      s.textContent = '✓ Queued. Check your inbox in 5~10 seconds';
    } else {
      s.className = 'status-line show err';
      // English error message → friendlier guidance
      let msg = d.error || 'failed';
      if(msg === 'missing credentials'){
        msg = 'The sender mail or password is not saved. Fill in the fields above and press the "Change password" button.';
      } else if(msg === 'mail disabled'){
        msg = 'Mail notifications are disabled. Turn on the toggle above.';
      } else if(msg === 'queue full or rate limited'){
        msg = 'The mail queue is full or waiting for a moment.';
      }
      s.textContent = '✗ ' + msg;
    }
  } catch(e){
    s.className = 'status-line show err';
    s.textContent = '✗ communication failed';
  }
  btn.disabled = false;
  // keep errors visible a little longer - the user needs time to read them
  setTimeout(() => { s.className = 'status-line'; }, 8000);
}

async function saveConfig(key, value){
  const fd = new FormData();
  fd.append('key', key);
  fd.append('value', value);
  try{
    const r = await fetch('/api/config', {method:'POST', body:fd});
    const d = await r.json();
    if(!d.ok){
      alert('Save failed: ' + (d.error || 'error'));
      loadSettings();   // on failure, reload the current values
      return false;
    }
    return true;
  } catch(e){
    alert('Communication failed');
    return false;
  }
}

// Save the time zone — on success show an inline message (no popup/toast, safe in the captive portal)
async function saveGmtOffset(value){
  const msg = document.getElementById('gmtMsg');
  const ok = await saveConfig('gmt_off_sec', value);
  if(ok){
    // update the label
    const gv = document.getElementById('gmtVal');
    if(gv){
      const off = parseInt(value);
      const sign = off < 0 ? '-' : '+';
      const a = Math.abs(off);
      const hh = Math.floor(a/3600), mm = Math.floor((a%3600)/60);
      gv.textContent = 'UTC'+sign+String(hh).padStart(2,'0')+':'+String(mm).padStart(2,'0');
    }
    if(msg){
      msg.style.visibility = 'visible';
      clearTimeout(msg._t);
      msg._t = setTimeout(()=>{ msg.style.visibility='hidden'; }, 2500);
    }
  }
}

function setLogLevel(lvl){
  saveConfig('log_level', lvl).then(() => {
    document.querySelectorAll('#logLvlChips .chip-btn').forEach(c => {
      c.classList.toggle('active', parseInt(c.dataset.lvl) === lvl);
    });
  });
}

function setHsLogLevel(lvl){
  saveConfig('hs_log_level', lvl).then(() => {
    document.querySelectorAll('#hsLogLvlChips .chip-btn').forEach(c => {
      c.classList.toggle('active', parseInt(c.dataset.hslvl) === lvl);
    });
  });
}

async function saveWifi(){
  const ssid = document.getElementById('newSsid').value.trim();
  const pass = document.getElementById('newPass').value;
  if(!ssid){ alert('Enter an SSID'); return; }
  if(!confirm('Change the Wi-Fi settings and reboot?\nIf it cannot connect to the new Wi-Fi, it enters the captive portal automatically after 90 seconds.')) return;

  const fd = new FormData();
  fd.append('ssid', ssid);
  fd.append('pass', pass);
  try{
    const r = await fetch('/api/wifi', {method:'POST', body:fd});
    const d = await r.json();
    if(d.ok){
      document.body.innerHTML = '<div style="text-align:center;padding:60px;color:var(--accent);font-family:-apple-system,sans-serif">Rebooting...<br><br>Reconnect after it joins the new Wi-Fi.</div>';
    } else {
      alert('Failed: ' + (d.error || ''));
    }
  } catch(e){
    // a disconnect caused by the reboot = normal
    document.body.innerHTML = '<div style="text-align:center;padding:60px;color:var(--accent)">Rebooting...</div>';
  }
}

async function doReset(scope, confirmMsg){
  if(!confirm(confirmMsg)) return;
  const fd = new FormData();
  fd.append('scope', scope);
  try{
    const r = await fetch('/api/reset', {method:'POST', body:fd});
    document.body.innerHTML = '<div style="text-align:center;padding:60px;color:var(--accent);font-family:-apple-system,sans-serif">' +
      (scope === 'reboot' ? 'Rebooting...' :
       scope === 'hap' ? 'Removing HomeKit pairings...' :
       scope === 'wifi' ? 'Resetting Wi-Fi... it will enter the captive portal shortly.' :
       'Factory resetting...') +
      '</div>';
  } catch(e){
    // a disconnect caused by the reboot = normal
    document.body.innerHTML = '<div style="text-align:center;padding:60px;color:var(--accent)">Processing...</div>';
  }
}

// ===== CLI =====
const cliHistory = [];
let cliHistoryIdx = -1;

async function runCli(){
  const inp = document.getElementById('cliInput');
  const cmd = inp.value.trim();
  if(!cmd) return;

  // add to history (removing duplicates)
  if(cliHistory.length === 0 || cliHistory[cliHistory.length-1] !== cmd){
    cliHistory.push(cmd);
    if(cliHistory.length > 50) cliHistory.shift();
  }
  cliHistoryIdx = -1;

  // show the input in the log area
  logLines.push({s: 0, t: Date.now(), m: '> ' + cmd});
  renderLog();

  inp.value = '';
  inp.disabled = true;

  try{
    const fd = new FormData();
    fd.append('cmd', cmd);
    const r = await fetch('/api/cli', {method:'POST', body:fd});
    const d = await r.json();
    if(d.output){
      // append the output to the log view line by line
      const lines = d.output.split(/\r?\n/);
      for(const ln of lines){
        if(ln.length === 0) continue;
        logLines.push({s: 0, t: Date.now(), m: '  ' + ln});
      }
    }
    if(!d.ok){
      logLines.push({s: 0, t: Date.now(), m: '  [ERR] exit code ' + d.code});
    }
    renderLog();
  } catch(e){
    logLines.push({s: 0, t: Date.now(), m: '  [ERR] CLI communication failed'});
    renderLog();
  }

  inp.disabled = false;
  inp.focus();
}

function quickCli(cmd){
  document.getElementById('cliInput').value = cmd;
  runCli();
}

function handleCliKey(e){
  if(e.key === 'Enter'){
    e.preventDefault();
    runCli();
    return;
  }
  if(e.key === 'ArrowUp'){
    e.preventDefault();
    if(cliHistory.length === 0) return;
    if(cliHistoryIdx === -1) cliHistoryIdx = cliHistory.length - 1;
    else if(cliHistoryIdx > 0) cliHistoryIdx--;
    e.target.value = cliHistory[cliHistoryIdx] || '';
    return;
  }
  if(e.key === 'ArrowDown'){
    e.preventDefault();
    if(cliHistoryIdx === -1) return;
    cliHistoryIdx++;
    if(cliHistoryIdx >= cliHistory.length){
      cliHistoryIdx = -1;
      e.target.value = '';
    } else {
      e.target.value = cliHistory[cliHistoryIdx];
    }
    return;
  }
  if(e.key === 'Tab'){
    // autocompletion - CLI command prefix match
    e.preventDefault();
    const prefix = e.target.value.trim();
    if(!prefix) return;
    const candidates = ['help','status','unlock','relock','set','get','log',
      'reboot','factory','test','hap','wifi','wdt'].filter(c => c.startsWith(prefix));
    if(candidates.length === 1){
      e.target.value = candidates[0] + ' ';
    } else if(candidates.length > 1){
      logLines.push({s: 0, t: Date.now(), m: '  Candidates: ' + candidates.join(', ')});
      renderLog();
    }
  }
}
</script>
</body>
</html>
)rawliteral";

// =====================================================================
// JSON builder helper - simple inline writing
// =====================================================================
static void writeJsonString(Print& p, const char* s) {
  p.print('"');
  for (size_t i = 0; s && s[i]; i++) {
    char c = s[i];
    if (c == '"' || c == '\\') p.print('\\');
    p.print(c);
  }
  p.print('"');
}

// =====================================================================
// Route: /
// =====================================================================
static void handleRoot() {
  s_http.send_P(200, "text/html; charset=utf-8", SPA_HTML);
}

// =====================================================================
// Route: /api/status
// =====================================================================
static void handleApiStatus() {
  // The HomeSpan paired-controller count is counted exactly with the official controllerListBegin/End API.
  // (handled in the hap section later in this function)

  String body;
  body.reserve(800);

  // 1. door state
  body += "{\"lock\":{";
  body += "\"state\":\"";
  body += s_lock ? s_lock->stateName() : "n/a";
  body += "\",\"remain_ms\":";
  body += s_lock ? String(s_lock->remainingMs()) : "0";
  body += ",\"pulse_ms\":";
  body += String(settings.pulseMs());
  body += ",\"relock_ms\":";
  body += String(settings.relockMs());
  body += "},";

  // 2. system
  body += "\"sys\":{";
  body += "\"fw\":\"" FW_VERSION "\",";
  body += "\"build\":\"" FW_BUILD_DATE "\",";
  body += "\"uptime_sec\":";
  body += String(millis() / 1000);
  body += ",\"heap\":";
  body += String(ESP.getFreeHeap());
  body += ",\"min_heap\":";
  body += String(ESP.getMinFreeHeap());
  body += ",\"last_boot_reason\":\"";
  body += Watchdog::reasonName(Watchdog::lastBootReason());
  body += "\",\"boot_count\":";
  body += String(Watchdog::bootCount());

  // NTP time sync state
  body += ",\"ntp_synced\":";
  body += TimeProvider::isSynced() ? "true" : "false";
  body += ",\"now\":\"";
  if (TimeProvider::isSynced()) {
    char ts[24];
    TimeProvider::formatTimestamp(ts, sizeof(ts));
    body += ts;
  }
  body += "\"";
  body += "},";

  // 3. WiFi
  bool wc = (WiFi.status() == WL_CONNECTED);
  body += "\"wifi\":{\"connected\":";
  body += wc ? "true" : "false";
  body += ",\"ssid\":\"";
  body += wc ? WiFi.SSID() : WifiManager::ssid();
  body += "\",\"ip\":\"";
  body += wc ? WiFi.localIP().toString() : "";
  body += "\",\"rssi\":";
  body += wc ? String(WiFi.RSSI()) : "0";
  body += "},";

  // 4. HomeKit - number of paired controllers
  //    official HomeSpan v1.9+ API: uses the controllerListBegin/End iterators
  uint8_t controllerCount = 0;
  for (auto it = homeSpan.controllerListBegin();
       it != homeSpan.controllerListEnd(); ++it) {
    controllerCount++;
  }

  body += "\"hap\":{\"controllers\":";
  body += String(controllerCount);
  body += "}";

  body += "}";

  s_http.sendHeader("Cache-Control", "no-store");
  s_http.send(200, "application/json", body);
}

// =====================================================================
// Route: /api/log?since=N
// =====================================================================
static void handleApiLog() {
  uint32_t since = 0;
  if (s_http.hasArg("since")) {
    since = (uint32_t)strtoul(s_http.arg("since").c_str(), nullptr, 10);
  }

  // limit the chunk size (memory safety)
  const size_t MAX_LINES = 80;

  // RingLog::dumpJson takes a Print&. To write the WebServer response through a Print&,
  // the response body must be built as a String or sendContent must be used.
  // Simply build it as a String (80 lines * 100B on average = 8KB - no burden)
  class StringPrint : public Print {
  public:
    String s;
    size_t write(uint8_t b) override { s += (char)b; return 1; }
    size_t write(const uint8_t* buf, size_t sz) override {
      for (size_t i = 0; i < sz; i++) s += (char)buf[i];
      return sz;
    }
  };
  StringPrint sp;
  sp.s.reserve(8192);

  RingLog::dumpJson(since, sp, MAX_LINES);

  s_http.sendHeader("Cache-Control", "no-store");
  s_http.send(200, "application/json", sp.s);
}

// =====================================================================
// Route: /api/devices
//   returns the list of paired HomeKit controllers.
//   official HomeSpan v1.9+ API: uses the controllerListBegin/End iterators
//
//   Example response:
//     {
//       "controllers": [
//         {"slot":0, "id":"E3BDBFA1...", "admin":true},
//         ...
//       ],
//       "count": 1,
//       "ok": true
//     }
// =====================================================================
static void handleApiDevices() {
  String body;
  body.reserve(512);
  body += "{\"controllers\":[";

  uint8_t controllerCount = 0;
  bool first = true;
  for (auto it = homeSpan.controllerListBegin();
       it != homeSpan.controllerListEnd(); ++it) {
    if (!first) body += ",";
    first = false;

    // the ID is 36 bytes - show only the first 8 chars (short form for identifying the user)
    const uint8_t* id = it->getID();
    char idShort[9];
    for (int i = 0; i < 8; i++) {
      // the ID is stored as hex chars (UUID, 36 chars including hyphens)
      idShort[i] = (char)id[i];
    }
    idShort[8] = '\0';

    body += "{\"slot\":";
    body += String(controllerCount);
    body += ",\"id\":\"";
    body += idShort;
    body += "\",\"admin\":";
    body += it->isAdmin() ? "true" : "false";
    body += "}";

    controllerCount++;
  }

  body += "],\"count\":";
  body += String(controllerCount);
  body += ",\"ok\":true}";

  s_http.sendHeader("Cache-Control", "no-store");
  s_http.send(200, "application/json", body);
}
//   GET  - current settings JSON
//   POST - save settings (single or multiple key=value)
// =====================================================================
static void handleApiConfigGet() {
  String body;
  body.reserve(640);
  body += "{";
  body += "\"pulse_ms\":";    body += String(settings.pulseMs());
  body += ",\"relock_ms\":";  body += String(settings.relockMs());
  body += ",\"gmt_off_sec\":"; body += String(settings.gmtOffsetSec());
  body += ",\"log_level\":";  body += String((int)settings.logLevel());
  body += ",\"hs_log_level\":"; body += String((int)settings.hsLogLevel());
  body += ",\"led_bright\":"; body += String(settings.ledBrightness());
  body += ",\"web_user\":\""; body += settings.webUser(); body += "\"";
  // web_pass is never exposed
  body += ",\"wifi_ssid\":\""; body += WifiManager::ssid(); body += "\"";

  // door sensor
  body += ",\"sensor_enabled\":";    body += settings.sensorEnabled() ? "true" : "false";
  body += ",\"sensor_open_to\":";    body += String(settings.sensorOpenTimeoutMs());
  body += ",\"sensor_stuck_to\":";   body += String(settings.sensorStuckTimeoutMs());
  body += ",\"sensor_available\":";  body += DoorSensor::isAvailable() ? "true" : "false";
  body += ",\"sensor_is_open\":";    body += DoorSensor::isOpen() ? "true" : "false";

  // email notifications
  body += ",\"mail_enabled\":";      body += settings.mailEnabled() ? "true" : "false";
  body += ",\"mail_from\":\"";       body += settings.mailFrom(); body += "\"";
  // mail_pass is never exposed. Only whether it is set
  body += ",\"mail_pass_set\":";     body += settings.mailPass().length() > 0 ? "true" : "false";
  body += ",\"mail_to\":\"";         body += settings.mailTo(); body += "\"";
  body += ",\"mail_evt_mask\":";     body += String(settings.mailEventMask());

  body += "}";

  s_http.sendHeader("Cache-Control", "no-store");
  s_http.send(200, "application/json", body);
}

// Single-key update. body arguments: key, value
static void handleApiConfigPost() {
  if (!s_http.hasArg("key") || !s_http.hasArg("value")) {
    s_http.send(400, "application/json", "{\"ok\":false,\"error\":\"missing key/value\"}");
    return;
  }
  String key = s_http.arg("key");
  String val = s_http.arg("value");
  bool ok = false;
  String err = "";

  if (key == "pulse_ms") {
    ok = settings.setPulseMs((uint16_t)val.toInt());
    if (!ok) err = "out of range (100~2000)";
  } else if (key == "relock_ms") {
    ok = settings.setRelockMs((uint16_t)val.toInt());
    if (!ok) err = "out of range (1000~30000)";
  } else if (key == "gmt_off_sec") {
    ok = settings.setGmtOffsetSec((int32_t)val.toInt());
    if (!ok) err = "out of range (-43200~50400)";
    else TimeProvider::applyTimezone();   // takes effect at once without a reboot
  } else if (key == "log_level") {
    ok = settings.setLogLevel((uint8_t)val.toInt());
    if (!ok) err = "out of range (0~5)";
  } else if (key == "hs_log_level") {
    uint8_t lv = (uint8_t)val.toInt();
    ok = settings.setHsLogLevel(lv);
    if (!ok) err = "out of range (0~2)";
    else homeSpan.setLogLevel(lv);   // takes effect at once
  } else if (key == "led_bright") {
    ok = settings.setLedBrightness((uint8_t)val.toInt());
    if (ok) LedManager::setBrightness(settings.ledBrightness());   // takes effect at once
  } else if (key == "web_user") {
    ok = settings.setWebUser(val);
    if (!ok) err = "length 1~32";
  } else if (key == "web_pass") {
    ok = settings.setWebPass(val);
    if (!ok) err = "length 4~64";
    if (ok) {
      // security notice
      String body = "The FABLE GateOpener Web Console password has been changed.\r\n\r\n";
      // time display: Korea time if NTP is synced, otherwise uptime
      if (TimeProvider::isSynced()) {
        char ts[24];
        TimeProvider::formatTimestamp(ts, sizeof(ts));
        body += "Changed at : ";  body += ts; body += " (KST)\r\n";
      } else {
        body += "Changed at : uptime ";  body += String(millis() / 1000); body += " s\r\n";
      }
      body += "Changed via: Web Console (IP: ";
      body += s_http.client().remoteIP().toString();
      body += ")\r\n\r\n";
      body += "If you did not make this change, factory reset the device at once and set it up again.\r\n";
      Notifier::send(Notifier::EVT_WEB_PASS_CHG,
                     "[FABLE GateOpener] Web password change notice", body);
    }
  }
  // door sensor related
  else if (key == "sensor_enabled") {
    bool b = (val == "1" || val == "true");
    ok = settings.setSensorEnabled(b);
    // applying the change immediately is difficult - a reboot is needed. The UI explains this.
  } else if (key == "sensor_open_to") {
    ok = settings.setSensorOpenTimeoutMs((uint16_t)val.toInt());
    if (!ok) err = "out of range (3000~60000)";
  } else if (key == "sensor_stuck_to") {
    ok = settings.setSensorStuckTimeoutMs((uint16_t)val.toInt());
    if (!ok) err = "out of range (3000~60000)";
  }
  // email notifications
  else if (key == "mail_enabled") {
    bool b = (val == "1" || val == "true");
    ok = settings.setMailEnabled(b);
  } else if (key == "mail_from") {
    if (val.length() > 0 && val.indexOf('@') < 0) {
      err = "invalid email"; ok = false;
    } else {
      ok = settings.setMailFrom(val);
      if (!ok) err = "too long (max 100)";
    }
  } else if (key == "mail_pass") {
    // an empty string is rejected (prevents an unintended clear). To clear it explicitly, enter 1+ chars and use another method.
    if (val.length() == 0) {
      err = "empty not allowed"; ok = false;
    } else {
      ok = settings.setMailPass(val);
      if (!ok) err = "too long (max 100)";
    }
  } else if (key == "mail_to") {
    // empty is OK (used the same as the sender)
    ok = settings.setMailTo(val);
    if (!ok) err = "too long (max 100)";
  } else if (key == "mail_evt_mask") {
    int v = val.toInt();
    if (v < 0 || v > 255) {
      err = "invalid mask"; ok = false;
    } else {
      ok = settings.setMailEventMask((uint8_t)v);
    }
  }
  else {
    s_http.send(400, "application/json", "{\"ok\":false,\"error\":\"unknown key\"}");
    return;
  }

  String body = "{\"ok\":";
  body += ok ? "true" : "false";
  if (!ok) { body += ",\"error\":\""; body += err; body += "\""; }
  body += "}";
  s_http.send(ok ? 200 : 400, "application/json", body);

  // security: sensitive key values must not be exposed in plain text in the log (RingLog → shown in the Web Log tab)
  //
  // [Diagnostic output for sensitive keys]
  //   Passwords never leave plain text in the log, yet the following metadata is
  //   printed so that the NVS flow can be verified:
  //     - len     : length at input (Gmail app password = fixed 16 chars)
  //     - first/last character : detects leading/trailing space/control-character contamination
  //     - sum     : simple sum of all bytes. For identity comparison
  //
  //   This sum is compared with the sums at the following points to verify NVS consistency:
  //     1) at save time (here)              ← user input
  //     2) NVS load at boot (mail_notifier.cpp begin)
  //     3) right before the SMTP send (mail_notifier.cpp sendNow)
  //   If the sums at all three points are the same, it is strong evidence that NVS persistence is fine.
  if (ok) {
    bool sensitive = (key == "web_pass" || key == "mail_pass");
    if (sensitive) {
      // diagnosis - only length + first/last + checksum (no plain text)
      //   consistency can be checked by comparing with the sum when NVS is loaded after boot
      uint32_t sum = 0;
      for (size_t i = 0; i < val.length(); i++) sum += (uint8_t)val[i];
      LOGI("WEB", "Config updated: %s=*** len=%u first='%c' last='%c' sum=0x%X",
           key.c_str(), (unsigned)val.length(),
           val.length() > 0 ? val[0] : '?',
           val.length() > 0 ? val[val.length() - 1] : '?',
           sum);
    } else {
      LOGI("WEB", "Config updated: %s=%s", key.c_str(), val.c_str());
    }
  }
}

// =====================================================================
// Route: /api/wifi
//   POST  ssid + pass → save in WifiManager, then reboot
// =====================================================================
static void handleApiWifiSave() {
  if (!s_http.hasArg("ssid")) {
    s_http.send(400, "application/json", "{\"ok\":false,\"error\":\"missing ssid\"}");
    return;
  }
  String ssid = s_http.arg("ssid");
  String pass = s_http.hasArg("pass") ? s_http.arg("pass") : "";

  if (ssid.length() == 0 || ssid.length() > 32) {
    s_http.send(400, "application/json", "{\"ok\":false,\"error\":\"invalid ssid\"}");
    return;
  }
  if (pass.length() > 64) {
    s_http.send(400, "application/json", "{\"ok\":false,\"error\":\"password too long\"}");
    return;
  }

  LOGI("WEB", "WiFi credentials updated via Web Console: ssid='%s'", ssid.c_str());

  s_http.send(200, "application/json", "{\"ok\":true}");
  s_http.client().flush();
  delay(500);

  WifiManager::saveCredentialsAndReboot(ssid, pass);
}

// =====================================================================
// Route: /api/reset
//   POST  scope=reboot|hap|factory|wifi
// =====================================================================
//
// Reset/reboot actions triggered from the Web Console. Four flows depending on scope.
//
//   reboot  : a plain reboot. No NVS change.
//   hap     : remove only the HomeKit controller pairings (HomeSpan U command)
//             credentials/settings are kept. Only the pairing data is reset.
//   wifi    : delete only the Wi-Fi credentials → enter the captive portal on reboot
//   factory : reset every NVS area (settings + Wi-Fi + HomeKit pairing)
//
// [Reboot flow after the response]
//   Each branch first sends a 200 OK response, ensures it is transmitted with
//   client().flush(), then reboots. After receiving the response the client shows its own
//   reconnect screen. delay(500) gives the client time to receive the response completely.
//
// [NVS flush wait]
//   After each branch's NVS work, leave enough flush time right before the reboot.
//   See Appendix H "NVS flush guidelines".
static void handleApiReset() {
  String scope = s_http.hasArg("scope") ? s_http.arg("scope") : "";

  // -------------------------------------------------------------------
  // reboot : a plain reboot
  // -------------------------------------------------------------------
  // no NVS change. Respond at once, then reboot. The ordinary "restart" button behaviour.
  if (scope == "reboot") {
    s_http.send(200, "application/json", "{\"ok\":true,\"action\":\"reboot\"}");
    s_http.client().flush();
    delay(500);
    Watchdog::requestReboot(Watchdog::REASON_USER_REBOOT);
    return;
  }

  // -------------------------------------------------------------------
  // hap : remove the HomeKit controller pairings (credentials kept)
  // -------------------------------------------------------------------
  // The HomeSpan 'U' command deletes only the controller (iPhone etc.) pairing data and
  // keeps the accessory's own credentials. Lighter than the 'X' command (full reset).
  // Use case: the accessory was added wrongly in the Home app, or it is moving to another home.
  //
  // queue the notice mail before the reboot (the actual sending is done by the background task)
  if (scope == "hap") {
    LOGI("WEB", "HomeKit pairing reset requested");
    // the notice is sent before the reboot - it is only queued, so it returns at once
    Notifier::send(Notifier::EVT_HAP_UNPAIR,
                   "[FABLE GateOpener] All HomeKit pairings removed",
                   "All HomeKit pairings were removed from the Web Console.\r\n"
                   "Add the accessory again in the Home app.");
    s_http.send(200, "application/json", "{\"ok\":true,\"action\":\"hap_unpair\"}");
    s_http.client().flush();
    delay(500);
    homeSpan.processSerialCommand("U");   // U deletes only the controllers (lighter than X)
    delay(1000);                          // wait for HomeSpan's NVS flush
    Watchdog::requestReboot(Watchdog::REASON_USER_REBOOT);
    return;
  }

  // -------------------------------------------------------------------
  // wifi : delete only the Wi-Fi credentials → enter the captive portal
  // -------------------------------------------------------------------
  // settings and HomeKit pairing are kept. Use it when the router PW changed or you
  // move to a new router. When it reconnects to the same router the pairing is kept,
  // so it works normally at once with no extra steps for the user.
  if (scope == "wifi") {
    LOGI("WEB", "WiFi credentials reset requested");
    s_http.send(200, "application/json", "{\"ok\":true,\"action\":\"wifi_reset\"}");
    s_http.client().flush();
    delay(500);
    WifiManager::clearCredentials();
    delay(800);                           // NVS flush wait (two removes in one namespace)
    Watchdog::requestReboot(Watchdog::REASON_USER_REBOOT);
    return;
  }

  // -------------------------------------------------------------------
  // factory : reset every NVS area (same as holding boot_button for 10 s+)
  // -------------------------------------------------------------------
  // Deletes all of the following:
  //   - settings    : pulse time, relock time, mail credentials, web password
  //   - Wi-Fi creds : SSID/PW
  //   - HomeSpan    : HomeKit pairing data + HomeSpan's own NVS credentials
  //
  // [Step-by-step NVS flush waits]
  //   Several NVS writes are performed in a row before the reboot, so a flush wait is
  //   needed between the steps too. The same pattern as the factory reset branch of
  //   boot_button.cpp (consistency across the 3 entry points). See Appendix H "NVS flush guidelines".
  if (scope == "factory") {
    LOGI("WEB", "Factory reset requested");
    s_http.send(200, "application/json", "{\"ok\":true,\"action\":\"factory\"}");
    s_http.client().flush();
    delay(500);
    // perform the NVS operations step by step - a flush wait is needed between steps
    settings.resetToDefaults();
    delay(500);
    WifiManager::clearCredentials();
    delay(500);
    homeSpan.processSerialCommand("X");   // delete all pairings too (large NVS job)
    delay(1500);                          // wait for HomeSpan's NVS work to finish
    Watchdog::requestReboot(Watchdog::REASON_FACTORY);
    return;
  }

  s_http.send(400, "application/json",
              "{\"ok\":false,\"error\":\"scope must be reboot|hap|wifi|factory\"}");
}

// =====================================================================
// Route: /api/mail-test
//   sends a test mail. Only when enabled + credentials present.
//   sending is asynchronous (queue) - returns at once
// =====================================================================
static void handleApiMailTest() {
  if (!settings.mailEnabled()) {
    s_http.send(400, "application/json",
                "{\"ok\":false,\"error\":\"mail disabled\"}");
    return;
  }
  if (settings.mailFrom().length() == 0 || settings.mailPass().length() == 0) {
    s_http.send(400, "application/json",
                "{\"ok\":false,\"error\":\"missing credentials\"}");
    return;
  }

  String body = "This is a test mail from FABLE GateOpener.\r\n\r\n";
  if (TimeProvider::isSynced()) {
    char ts[24];
    TimeProvider::formatTimestamp(ts, sizeof(ts));
    body += "Sent at   : ";  body += ts; body += " (KST)\r\n";
  } else {
    body += "Sent at   : uptime ";  body += String(millis() / 1000); body += " s\r\n";
  }
  body += "Firmware  : " FW_VERSION "\r\n";
  body += "Free Heap : ";
  body += String(ESP.getFreeHeap() / 1024);
  body += " KB\r\n\r\n";
  body += "If you received this mail, the SMTP settings are working.\r\n";

  bool queued = Notifier::send(Notifier::EVT_TEST,
                                "[FABLE GateOpener] Test mail", body);

  String resp = "{\"ok\":";
  resp += queued ? "true" : "false";
  if (!queued) resp += ",\"error\":\"queue full or rate limited\"";
  resp += "}";
  s_http.send(queued ? 200 : 503, "application/json", resp);
}

// =====================================================================
// Route: /api/wifi-scan
//   scans nearby Wi-Fi networks and returns them as a JSON array.
//   synchronous scan (blocks about 5 s). It affects the main loop but stays within the watchdog threshold (30 s).
//
//   Example response:
//     {
//       "ok": true,
//       "current": "WOO&YOON 5.1",
//       "networks": [
//         {"ssid":"WOO&YOON 5.1","rssi":-69,"secure":true},
//         {"ssid":"iptime","rssi":-78,"secure":false},
//         ...
//       ]
//     }
// =====================================================================
static void handleApiWifiScan() {
  LOGI("WEB", "WiFi scan requested");

  // synchronous scan (block ~5s)
  int n = WiFi.scanNetworks(false /*async*/, false /*show hidden*/);

  String body;
  body.reserve(1024);
  body += "{\"ok\":true,\"current\":\"";
  body += WiFi.SSID();
  body += "\",\"networks\":[";

  if (n > 0) {
    // shown strongest RSSI first (the scanNetworks results already come sorted by RSSI)
    for (int i = 0; i < n; i++) {
      if (i > 0) body += ",";
      body += "{\"ssid\":\"";
      // the SSID may contain quotes/backslashes, so escape them
      String s = WiFi.SSID(i);
      String esc = "";
      for (size_t k = 0; k < s.length(); k++) {
        char c = s[k];
        if (c == '"' || c == '\\') esc += '\\';
        esc += c;
      }
      body += esc;
      body += "\",\"rssi\":";
      body += String(WiFi.RSSI(i));
      body += ",\"secure\":";
      body += (WiFi.encryptionType(i) != WIFI_AUTH_OPEN) ? "true" : "false";
      body += "}";
    }
  }

  body += "]}";

  // free the scan result memory
  WiFi.scanDelete();

  s_http.sendHeader("Cache-Control", "no-store");
  s_http.send(200, "application/json", body);
}

// Unknown path - ignore captive detection etc. and return 404
static void handleNotFound() {
  s_http.send(404, "text/plain", "Not Found");
}

// =====================================================================
// Route: /api/control
//   POST body or query: action=unlock|relock|test_relay
// =====================================================================
static void handleApiControl() {
  if (!s_lock) {
    s_http.send(503, "application/json", "{\"ok\":false,\"error\":\"lock not ready\"}");
    return;
  }

  String action = s_http.hasArg("action") ? s_http.arg("action") : "";

  if (action == "unlock") {
    s_lock->trigger(SRC_WEB);
    s_http.send(200, "application/json", "{\"ok\":true,\"action\":\"unlock\"}");
    return;
  }
  if (action == "relock") {
    s_lock->forceRelock();
    s_http.send(200, "application/json", "{\"ok\":true,\"action\":\"relock\"}");
    return;
  }
  if (action == "test_relay") {
    // short pulse only - verifies the relay circuit without changing the HomeKit state
    LOGI("WEB", "Test relay pulse 200ms (no HomeKit state change)");
    digitalWrite(PIN_RELAY, RELAY_ON);
    delay(200);
    digitalWrite(PIN_RELAY, RELAY_OFF);
    s_http.send(200, "application/json", "{\"ok\":true,\"action\":\"test_relay\"}");
    return;
  }

  s_http.send(400, "application/json",
              "{\"ok\":false,\"error\":\"unknown action\"}");
}

// =====================================================================
// Route: /api/cli
//   POST body: cmd=<command line>
//   Response: { ok, output: "...", code: 0 }
// =====================================================================
static void handleApiCli() {
  if (!s_http.hasArg("cmd")) {
    s_http.send(400, "application/json", "{\"ok\":false,\"error\":\"missing cmd\"}");
    return;
  }
  String cmd = s_http.arg("cmd");
  cmd.trim();
  if (cmd.length() == 0) {
    s_http.send(400, "application/json", "{\"ok\":false,\"error\":\"empty cmd\"}");
    return;
  }

  // String-based Print that captures the CLI output
  class StringPrint : public Print {
  public:
    String s;
    size_t write(uint8_t b) override { s += (char)b; return 1; }
    size_t write(const uint8_t* buf, size_t sz) override {
      s.reserve(s.length() + sz);
      for (size_t i = 0; i < sz; i++) s += (char)buf[i];
      return sz;
    }
  };
  StringPrint sp;
  sp.s.reserve(2048);

  int code = Cli::parseAndDispatch(cmd.c_str(), sp);

  // JSON output - the output field is a raw string, so it needs escaping
  String json;
  json.reserve(sp.s.length() + 64);
  json += "{\"ok\":";
  json += (code == 0 ? "true" : "false");
  json += ",\"code\":";
  json += String(code);
  json += ",\"output\":\"";
  for (size_t i = 0; i < sp.s.length(); i++) {
    char c = sp.s[i];
    if (c == '"' || c == '\\') json += '\\';
    else if (c == '\n') { json += "\\n"; continue; }
    else if (c == '\r') { json += "\\r"; continue; }
    else if (c == '\t') { json += "\\t"; continue; }
    json += c;
  }
  json += "\"}";

  s_http.send(200, "application/json", json);
}

// =====================================================================
// Public API
// =====================================================================
void WebConsole::begin(DevDoorLock* lock) {
  s_lock = lock;

  s_http.on("/", HTTP_GET, handleRoot);
  s_http.on("/api/status", HTTP_GET, handleApiStatus);
  s_http.on("/api/log", HTTP_GET, handleApiLog);
  s_http.on("/api/control", HTTP_POST, handleApiControl);
  s_http.on("/api/cli", HTTP_POST, handleApiCli);
  s_http.on("/api/config", HTTP_GET, handleApiConfigGet);
  s_http.on("/api/config", HTTP_POST, handleApiConfigPost);
  s_http.on("/api/wifi", HTTP_POST, handleApiWifiSave);
  s_http.on("/api/reset", HTTP_POST, handleApiReset);
  s_http.on("/api/devices", HTTP_GET, handleApiDevices);
  s_http.on("/api/mail-test", HTTP_POST, handleApiMailTest);
  s_http.on("/api/wifi-scan", HTTP_GET, handleApiWifiScan);

  s_http.onNotFound(handleNotFound);
  s_http.begin();

  LOGI("WEB", "Console started on port %u (http://%s:%u/)",
       WEB_PORT,
       WiFi.localIP().toString().c_str(),
       WEB_PORT);
}

void WebConsole::poll() {
  s_http.handleClient();
}

uint8_t WebConsole::clientCount() {
  return 0;   // WebServer is connectionless. Meaningless, but keeps the interface
}
