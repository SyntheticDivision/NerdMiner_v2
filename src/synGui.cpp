#include "synGui.h"

#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <WiFi.h>

#include "monitor.h"
#include "version.h"
#include "drivers/storage/nvMemory.h"
#include "drivers/storage/storage.h"

extern TSettings Settings;
extern nvMemory nvMem;

static WebServer synServer(80);
static DNSServer synDns;
static bool synStarted = false;
static bool synDnsOn = false;
static bool synMdnsOn = false;
static String synPrice = "--";
static String synHeight = "--";
static unsigned long synMarketMs = 0;

static String jsonEscape(const String &in)
{
  String out;
  out.reserve(in.length() + 8);
  for (unsigned i = 0; i < in.length(); i++)
  {
    char c = in[i];
    if (c == '"' || c == '\\')
      out += '\\';
    if (c == '\n' || c == '\r')
      continue;
    out += c;
  }
  return out;
}

static void handleStatus()
{
  mining_data data = getMiningData(millis());
  String ip = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : WiFi.softAPIP().toString();
  String json = "{";
  json += "\"hash\":\"" + jsonEscape(data.currentHashRate) + "\",";
  json += "\"shares\":\"" + jsonEscape(data.completedShares) + "\",";
  json += "\"best\":\"" + jsonEscape(data.bestDiff) + "\",";
  json += "\"temp\":\"" + jsonEscape(data.temp) + "\",";
  json += "\"uptime\":\"" + jsonEscape(data.timeMining) + "\",";
  json += "\"time\":\"" + jsonEscape(data.currentTime) + "\",";
  json += "\"price\":\"" + jsonEscape(synPrice) + "\",";
  json += "\"height\":\"" + jsonEscape(synHeight) + "\",";
  json += "\"pool\":\"" + jsonEscape(Settings.PoolAddress) + "\",";
  json += "\"port\":" + String(Settings.PoolPort) + ",";
  json += "\"worker\":\"" + jsonEscape(String(Settings.BtcWallet)) + "\",";
  json += "\"ip\":\"" + ip + "\",";
  json += "\"host\":\"synminer.local\",";
  json += "\"ssid\":\"" + jsonEscape(WiFi.SSID()) + "\",";
  json += "\"rssi\":" + String((WiFi.status() == WL_CONNECTED) ? WiFi.RSSI() : 0) + ",";
  json += "\"version\":\"" + String(CURRENT_VERSION) + "\"";
  json += "}";
  synServer.send(200, "application/json", json);
}

static void handlePool()
{
  String host = synServer.arg("host");
  host.trim();
  String worker = synServer.arg("worker");
  worker.trim();
  int port = synServer.arg("port").toInt();
  if (host.length() == 0 || host.indexOf(' ') >= 0 || worker.length() == 0 || port < 1 || port > 65535)
  {
    synServer.send(400, "text/plain", "Pool host, port, and worker are required.");
    return;
  }
  Settings.PoolAddress = host;
  Settings.PoolPort = port;
  strncpy(Settings.BtcWallet, worker.c_str(), sizeof(Settings.BtcWallet) - 1);
  Settings.BtcWallet[sizeof(Settings.BtcWallet) - 1] = 0;
  nvMem.saveConfig(&Settings);
  synServer.send(200, "text/html", "<!doctype html><meta http-equiv=\"refresh\" content=\"4;url=/\">"
                                   "<body style=\"background:#07080d;color:#22f0ff;font-family:monospace\">"
                                   "<p>Saved. SynMiner is restarting.</p></body>");
  delay(400);
  ESP.restart();
}

static void handleWifi()
{
  String ssid = synServer.arg("ssid");
  ssid.trim();
  String pass = synServer.arg("pass");
  if (ssid.length() == 0 || ssid.length() > 32)
  {
    synServer.send(400, "text/plain", "Wi-Fi name is required.");
    return;
  }
  synServer.send(200, "text/html", "<!doctype html><meta http-equiv=\"refresh\" content=\"8;url=/\">"
                                   "<body style=\"background:#07080d;color:#22f0ff;font-family:monospace\">"
                                   "<p>Joining Wi-Fi. Then open http://synminer.local</p></body>");
  delay(300);
  WiFi.persistent(true);
  WiFi.mode(WIFI_AP_STA);
  WiFi.begin(ssid.c_str(), pass.c_str());
  delay(400);
  ESP.restart();
}

static void handleRestart()
{
  synServer.send(200, "text/html", "<!doctype html><meta http-equiv=\"refresh\" content=\"6;url=/\">"
                                   "<body style=\"background:#07080d;color:#22f0ff;font-family:monospace\">"
                                   "<p>SynMiner is restarting.</p></body>");
  delay(300);
  ESP.restart();
}

static const char PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>SynMiner</title>
<link rel="preconnect" href="https://fonts.googleapis.com">
<link href="https://fonts.googleapis.com/css2?family=IBM+Plex+Mono:wght@400;600&family=Orbitron:wght@500;700&display=swap" rel="stylesheet">
<style>
:root{--void:#07080d;--panel:#0e1118;--panel2:#141922;--line:#243044;--cyan:#22f0ff;--mag:#ff2ea6;--yel:#ffe14a;--ink:#e7f4ff;--mute:#7d8ea3}
*{box-sizing:border-box}
html,body{margin:0;min-height:100%;background:#07080d;color:var(--ink);font-family:Orbitron,"Segoe UI",sans-serif}
body{background-image:linear-gradient(rgba(34,240,255,.04) 1px,transparent 1px),linear-gradient(90deg,rgba(34,240,255,.04) 1px,transparent 1px);background-size:28px 28px}
.mono,input,button,label,.k,.sub,.line,.nav button,.foot{font-family:"IBM Plex Mono",ui-monospace,monospace}
.shell{display:flex;gap:16px;max-width:1152px;margin:0 auto;padding:16px 20px 28px;min-height:100vh}
aside{width:224px;flex:none;display:flex;flex-direction:column;gap:12px;background:var(--panel);border:1px solid var(--yel);border-radius:14px;padding:12px;box-shadow:0 0 16px rgba(255,225,74,.22)}
.brand{display:flex;gap:12px;align-items:center;padding:4px}
.brand b{display:block;letter-spacing:.18em;color:var(--cyan);font-weight:500}
.brand span,.foot{color:var(--mute);font-size:11px;letter-spacing:.16em;text-transform:uppercase}
nav{display:flex;flex-direction:column;gap:4px}
nav button{display:flex;align-items:center;gap:8px;min-height:44px;border:0;background:transparent;color:var(--mute);text-align:left;padding:0 12px;border-radius:12px;font-size:13px;font-weight:600;cursor:pointer}
nav button.on{color:var(--cyan);background:rgba(34,240,255,.1);box-shadow:inset 0 0 0 1px var(--cyan)}
.foot{margin-top:auto;padding:4px}
main{flex:1;min-width:0}
header{display:flex;justify-content:space-between;align-items:flex-end;gap:12px;flex-wrap:wrap;margin-bottom:16px}
.eye{color:var(--mute);font-size:11px;letter-spacing:.16em;text-transform:uppercase}
h1{margin:2px 0 0;font-size:30px;font-weight:500;letter-spacing:.04em}
.actions{display:flex;gap:8px;align-items:center}
.pill{min-height:44px;display:inline-flex;align-items:center;padding:0 16px;border-radius:12px;background:var(--panel2);color:var(--cyan);font-size:12px;font-weight:700;letter-spacing:.14em}
button.yel,a.card{cursor:pointer}
button.yel{min-height:44px;border:0;border-radius:12px;background:var(--yel);color:var(--void);padding:0 16px;font-size:12px;font-weight:700;letter-spacing:.14em}
.view{display:none}
.view.on{display:block}
.dash{display:grid;gap:12px}
@media(min-width:980px){.dash{grid-template-columns:1fr 1.15fr}}
.stats{display:grid;gap:12px;grid-template-columns:1fr 1fr}
.card{background:var(--panel);border:1px solid var(--yel);border-radius:14px;padding:16px;box-shadow:0 0 16px rgba(255,225,74,.12)}
.k{color:var(--mute);font-size:11px;letter-spacing:.16em;text-transform:uppercase}
.num{margin-top:8px;color:var(--cyan);font-size:30px;line-height:1}
.num i{margin-left:8px;color:var(--yel);font-style:normal;font-size:14px}
.sub{margin-top:8px;color:var(--mute);font-size:12px}
.trace{display:flex;align-items:flex-end;gap:4px;height:112px;margin-top:12px}
.trace i{flex:1;display:block;background:var(--cyan);border-radius:2px;min-height:8%}
.lines{margin-top:12px;display:grid;gap:0 16px}
@media(min-width:640px){.lines{grid-template-columns:1fr 1fr}}
.line{display:flex;justify-content:space-between;gap:12px;border-bottom:1px solid var(--line);padding:6px 0;font-size:13px}
.line b{font-weight:400;color:var(--mute)}
.line span{text-align:right;overflow-wrap:anywhere}
.line span.acc{color:var(--yel)}
.bezel{background:var(--void);border:4px solid var(--line);border-radius:20px;padding:8px;box-shadow:0 0 24px rgba(34,240,255,.15)}
.lcd{position:relative;aspect-ratio:4/3;border:1px solid rgba(255,225,74,.7);border-radius:16px;overflow:hidden;padding:12px;background:repeating-linear-gradient(to bottom,transparent 0,transparent 3px,rgba(0,0,0,.12) 4px),var(--void);display:flex;flex-direction:column}
.mark{position:absolute;top:8px;left:8px}
.tempdot{position:absolute;top:8px;right:10px;display:flex;align-items:center;gap:8px;color:var(--yel);font-size:14px}
.tempdot i{width:8px;height:8px;border-radius:99px;background:var(--mag);display:block;box-shadow:0 0 8px var(--mag)}
.hero{margin:auto;text-align:center;color:var(--cyan);font-size:clamp(40px,6vw,72px);line-height:1;max-width:100%;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.unit{margin:6px 0 0;color:var(--yel);letter-spacing:.18em;font-size:18px}
.minis{display:grid;gap:8px;font-size:11px}
.minis.n4{grid-template-columns:repeat(4,1fr)}
.minis.n3{grid-template-columns:repeat(3,1fr)}
.minis b{display:block;color:var(--mute);font-weight:400}
.screens{display:flex;justify-content:center;gap:8px;margin-top:12px}
.screens button{min-height:44px;border:0;border-radius:12px;background:var(--panel2);color:var(--mute);padding:0 12px;font-size:11px;font-weight:700;letter-spacing:.14em;text-transform:uppercase;cursor:pointer}
.screens button.on{background:var(--yel);color:var(--void)}
form{display:grid;gap:12px;margin-top:12px}
label{display:grid;gap:4px;font-size:12px}
input{min-height:44px;width:100%;border-radius:12px;border:1px solid var(--line);background:var(--panel2);color:var(--ink);padding:0 12px;font-size:14px}
.note{margin-top:16px;color:var(--mute);font-size:12px}
.dev{display:grid;gap:12px}
@media(min-width:720px){.dev{grid-template-columns:1fr 1fr}}
a.card{display:block;text-decoration:none;color:inherit}
a.card strong{display:block;margin-top:12px;color:var(--cyan);font-size:28px;font-weight:500}
@media(max-width:800px){
  .shell{flex-direction:column}
  aside{width:auto}
  nav{flex-direction:row;overflow:auto}
  nav button{white-space:nowrap}
  .foot{display:none}
}
</style></head><body>
<div class="shell">
<aside>
  <div class="brand">
    <svg width="36" height="36" viewBox="0 0 32 32" aria-hidden="true"><rect width="32" height="32" rx="7" fill="#07080d"/><rect x="1.25" y="1.25" width="29.5" height="29.5" rx="6" fill="none" stroke="#ffe14a" stroke-width="1.25"/><path d="M17.2 6.2 L26.4 8.4 C28.2 12.2 27.2 17.6 22.4 18.8 L17.2 14.6 Z" fill="#ff2ea6"/><rect x="8.2" y="9.2" width="6.2" height="4.2" fill="#22f0ff"/><rect x="14.4" y="11.6" width="3.2" height="14.6" fill="#22f0ff"/></svg>
    <div><b>SynMiner</b><span>CYD · 2.8</span></div>
  </div>
  <nav>
    <button type="button" data-view="dash" class="on">Dashboard</button>
    <button type="button" data-view="pool">Pool</button>
    <button type="button" data-view="net">Network</button>
    <button type="button" data-view="set">Settings</button>
    <button type="button" data-view="dev">Dev</button>
  </nav>
  <p class="foot">TDMC · SyntheticDivision</p>
</aside>
<main>
  <header>
    <div><p class="eye mono">ESP32-WROOM-32 · Solo</p><h1>SynMiner</h1></div>
    <div class="actions">
      <div class="pill mono" id="live">MINING</div>
      <form method="post" action="/api/restart"><button class="yel" type="submit">RESTART</button></form>
    </div>
  </header>

  <section id="dash" class="view on">
    <div class="dash">
      <div style="display:grid;gap:12px">
        <div class="stats">
          <div class="card"><p class="k">Hashrate</p><p class="num mono" id="hash">--<i>kH/s</i></p><p class="sub" id="hashsub">both cores</p></div>
          <div class="card"><p class="k">Board</p><p class="num mono" id="temp">--<i>°C</i></p><p class="sub">ESP32 die sensor</p></div>
          <div class="card"><p class="k">Best diff</p><p class="num mono" id="best">--</p><p class="sub">session peak</p></div>
          <div class="card"><p class="k">Shares</p><p class="num mono" id="shares">--</p><p class="sub">accepted</p></div>
          <div class="card"><p class="k">Uptime</p><p class="num mono" id="up" style="font-size:22px">--</p><p class="sub">since boot</p></div>
        </div>
        <section class="card">
          <p class="k">Trace</p>
          <div class="trace" id="trace"></div>
          <div class="lines">
            <div class="line mono"><b>Pool</b><span id="poolLine">--</span></div>
            <div class="line mono"><b>Height</b><span id="height">--</span></div>
            <div class="line mono"><b>Worker</b><span id="workerLine">--</span></div>
            <div class="line mono"><b>Status</b><span class="acc" id="statusLine">MINING</span></div>
          </div>
        </section>
      </div>
      <section class="card">
        <div class="line mono" style="border:0;padding-top:0"><b>CYD · landscape</b><span class="acc">ESP32</span></div>
        <div class="bezel"><div class="lcd">
          <svg class="mark" width="28" height="28" viewBox="0 0 32 32" aria-hidden="true"><rect width="32" height="32" rx="7" fill="#07080d"/><rect x="1.25" y="1.25" width="29.5" height="29.5" rx="6" fill="none" stroke="#ffe14a" stroke-width="1.25"/><path d="M17.2 6.2 L26.4 8.4 C28.2 12.2 27.2 17.6 22.4 18.8 L17.2 14.6 Z" fill="#ff2ea6"/><rect x="8.2" y="9.2" width="6.2" height="4.2" fill="#22f0ff"/><rect x="14.4" y="11.6" width="3.2" height="14.6" fill="#22f0ff"/></svg>
          <div class="tempdot mono"><span id="lcdTemp">--°</span><i></i></div>
          <p class="hero mono" id="hero">--</p>
          <p class="unit mono" id="heroUnit">kH/s</p>
          <div class="minis n4 mono" id="minis"></div>
        </div></div>
        <div class="screens">
          <button type="button" data-screen="mine" class="on">mine</button>
          <button type="button" data-screen="market">market</button>
          <button type="button" data-screen="clock">clock</button>
        </div>
      </section>
    </div>
  </section>

  <section id="pool" class="view">
    <div class="card">
      <p class="k">Pool</p>
      <form method="post" action="/api/pool">
        <label>HOST<input name="host" id="host" required spellcheck="false" autocomplete="off"></label>
        <label>PORT<input name="port" id="port" inputmode="numeric" required></label>
        <label>WORKER<input name="worker" id="worker" required spellcheck="false" autocomplete="off"></label>
        <button class="yel" type="submit">SAVE</button>
      </form>
      <p class="note mono">Default stratum is DirectPool on port 3338. Saving restarts the miner.</p>
    </div>
  </section>

  <section id="net" class="view">
    <div class="card">
      <p class="k">Network</p>
      <div class="lines" style="margin-top:12px">
        <div class="line mono"><b>SSID</b><span id="ssid">--</span></div>
        <div class="line mono"><b>IP</b><span id="ip">--</span></div>
        <div class="line mono"><b>RSSI</b><span id="rssi">--</span></div>
        <div class="line mono"><b>AP</b><span>SynMinerAP</span></div>
        <div class="line mono"><b>Live</b><span class="acc" id="liveRate">--</span></div>
        <div class="line mono"><b>Host</b><span>synminer.local</span></div>
      </div>
      <form method="post" action="/api/wifi">
        <label>WI-FI<input name="ssid" placeholder="2.4 GHz network name" required></label>
        <label>PASSWORD<input name="pass" type="password" placeholder="password"></label>
        <button class="yel" type="submit">SAVE WI-FI</button>
      </form>
    </div>
  </section>

  <section id="set" class="view">
    <div class="card">
      <p class="k">Board</p>
      <div class="lines" style="margin-top:12px">
        <div class="line mono"><b>Target</b><span>ESP32-2432S028 2USB</span></div>
        <div class="line mono"><b>Chip</b><span>ESP32-WROOM-32</span></div>
        <div class="line mono"><b>Display</b><span>ILI9341 320×240</span></div>
        <div class="line mono"><b>Theme</b><span>SynAxe</span></div>
        <div class="line mono"><b>Firmware</b><span id="ver">--</span></div>
        <div class="line mono"><b>Goal</b><span class="acc">~990 kH/s</span></div>
      </div>
    </div>
  </section>

  <section id="dev" class="view">
    <div class="dev">
      <a class="card" href="https://www.youtube.com/@SyntheticDee" target="_blank" rel="noopener"><p class="k">YouTube</p><strong>SyntheticDee</strong><p class="note mono">Teardowns, thermals, and solo mining runs.</p></a>
      <a class="card" href="https://x.com/Syn_Division" target="_blank" rel="noopener"><p class="k">X</p><strong>Syn_Division</strong><p class="note mono">SyntheticDee · here for the tech.</p></a>
    </div>
  </section>
</main>
</div>
<script>
const hist=[];
let screen="mine";
let last=null;
function bars(){
  const el=document.getElementById("trace");
  el.innerHTML="";
  for(let i=0;i<28;i++){
    const v=hist[i]||0;
    const h=Math.max(8,Math.min(100,Math.round(v/10.2)));
    const b=document.createElement("i");
    b.style.height=h+"%";
    b.style.opacity=(0.45+(i/28)*0.55).toFixed(2);
    el.appendChild(b);
  }
}
function paint(){
  if(!last) return;
  const d=last;
  const n=parseFloat(d.hash)||0;
  document.getElementById("hash").innerHTML=d.hash+'<i>kH/s</i>';
  document.getElementById("temp").innerHTML=d.temp+'<i>°C</i>';
  document.getElementById("best").textContent=d.best;
  document.getElementById("shares").textContent=d.shares;
  document.getElementById("up").textContent=d.uptime;
  document.getElementById("poolLine").textContent=d.pool+":"+d.port;
  document.getElementById("height").textContent=d.height;
  document.getElementById("workerLine").textContent=d.worker;
  document.getElementById("ssid").textContent=d.ssid||"--";
  document.getElementById("ip").textContent=d.ip;
  document.getElementById("rssi").textContent=(d.rssi?d.rssi+" dBm":"--");
  document.getElementById("liveRate").textContent=d.hash+" kH/s";
  document.getElementById("ver").textContent=d.version;
  document.getElementById("lcdTemp").textContent=d.temp+"°";
  const typing=document.activeElement&&document.activeElement.tagName==="INPUT";
  if(!typing){host.value=d.pool;port.value=d.port;worker.value=d.worker;}
  const hero=document.getElementById("hero");
  const unit=document.getElementById("heroUnit");
  const minis=document.getElementById("minis");
  if(screen==="mine"){
    hero.textContent=String(Math.round(n));
    unit.textContent="kH/s";
    minis.className="minis n4 mono";
    minis.innerHTML="<div><b>BEST</b>"+d.best+"</div><div><b>SHARES</b>"+d.shares+"</div><div><b>HEIGHT</b>"+d.height+"</div><div><b>POOL</b>OK</div>";
  }else if(screen==="market"){
    hero.textContent=d.price;
    unit.textContent="BTC";
    minis.className="minis n3 mono";
    minis.innerHTML="<div><b>HEIGHT</b>"+d.height+"</div><div><b>BOARD</b>"+d.temp+"c</div><div><b>SHARES</b>"+d.shares+"</div>";
  }else{
    hero.textContent=d.time;
    unit.textContent="TIME";
    minis.className="minis n3 mono";
    minis.innerHTML="<div><b>UP</b>"+d.uptime+"</div><div><b>IP</b>"+d.ip+"</div><div><b>TEMP</b>"+d.temp+"c</div>";
  }
}
document.querySelectorAll("nav button").forEach(b=>b.onclick=()=>{
  document.querySelectorAll("nav button").forEach(x=>x.classList.remove("on"));
  document.querySelectorAll(".view").forEach(x=>x.classList.remove("on"));
  b.classList.add("on");
  document.getElementById(b.dataset.view).classList.add("on");
});
document.querySelectorAll(".screens button").forEach(b=>b.onclick=()=>{
  screen=b.dataset.screen;
  document.querySelectorAll(".screens button").forEach(x=>x.classList.toggle("on",x===b));
  paint();
});
async function tick(){
  try{
    const r=await fetch("/api/status",{cache:"no-store"});
    last=await r.json();
    const n=parseFloat(last.hash)||0;
    hist.push(n); if(hist.length>28) hist.shift();
    while(hist.length<28) hist.unshift(n);
    bars(); paint();
  }catch(e){}
}
bars(); tick(); setInterval(tick,2000);
</script></body></html>
)HTML";;

static void handleRoot()
{
  synServer.send_P(200, "text/html", PAGE);
}

void synGuiStart(void)
{
  if (synStarted)
    return;
  synServer.on("/", HTTP_GET, handleRoot);
  synServer.on("/api/status", HTTP_GET, handleStatus);
  synServer.on("/api/pool", HTTP_POST, handlePool);
  synServer.on("/api/wifi", HTTP_POST, handleWifi);
  synServer.on("/api/restart", HTTP_POST, handleRestart);
  synServer.on("/generate_204", HTTP_GET, handleRoot);
  synServer.on("/gen_204", HTTP_GET, handleRoot);
  synServer.on("/hotspot-detect.html", HTTP_GET, handleRoot);
  synServer.on("/connecttest.txt", HTTP_GET, handleRoot);
  synServer.on("/ncsi.txt", HTTP_GET, handleRoot);
  synServer.on("/fwlink", HTTP_GET, handleRoot);
  synServer.onNotFound(handleRoot);
  synServer.begin();
  synStarted = true;
  Serial.println("SynMiner GUI on port 80");
}

void synGuiOnStation(void)
{
  WiFi.setSleep(WIFI_PS_NONE);
  if (!synMdnsOn && MDNS.begin("synminer"))
  {
    MDNS.addService("http", "tcp", 80);
    synMdnsOn = true;
    Serial.println("SynMiner GUI http://synminer.local");
  }
  if (synDnsOn)
  {
    synDns.stop();
    synDnsOn = false;
  }
  WiFi.softAPdisconnect(true);
}

void synGuiLoop(void)
{
  if (!synStarted)
    return;
  if ((WiFi.getMode() & WIFI_AP) && WiFi.status() != WL_CONNECTED)
  {
    if (!synDnsOn)
      synDnsOn = synDns.start(53, "*", WiFi.softAPIP());
    synDns.processNextRequest();
  }
  synServer.handleClient();
  if (WiFi.status() == WL_CONNECTED && (synMarketMs == 0 || millis() - synMarketMs > 60000))
  {
    synMarketMs = millis();
    clock_data market = getClockData(millis());
    synPrice = market.btcPrice;
    synHeight = market.blockHeight;
  }
}
