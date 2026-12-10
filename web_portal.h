#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Update.h>
#include "config.h"
#include "weather.h"

struct WebPortalHooks
{
  ClockConfig *cfg = nullptr;
  WeatherState *weather = nullptr;
  bool *apMode = nullptr;
  bool *timeSynced = nullptr;
  const char *(*getModeLabel)() = nullptr;
  void (*getTimeStrings)(char *timeBuf, size_t timeSize, char *dateBuf, size_t dateSize) = nullptr;
  void (*getTimersJson)(char *buf, size_t bufSize) = nullptr;
  void (*applyConfigChanges)(bool tzChanged, bool weatherCoordsChanged) = nullptr;
  void (*handleAction)(const String &action, int arg1, int arg2) = nullptr;
  void (*showCustomMessage)(const String &text, int repeats) = nullptr;
  void (*onOtaStart)() = nullptr;
  void (*onOtaEnd)(bool success) = nullptr;
};

namespace detail_web
{
  inline WebServer server(80);
  inline DNSServer dnsServer;
  inline WebPortalHooks hooks;
  inline bool otaSucceeded = false;

  inline String jsonEscape(const String &src)
  {
    String out;
    out.reserve(src.length() + 8);
    for (size_t i = 0; i < src.length(); ++i)
    {
      char c = src[i];
      if (c == '"' || c == '\\')
      {
        out += '\\';
        out += c;
      }
      else if (c == '\n')
      {
        out += "\\n";
      }
      else if (c == '\r')
      {
        out += "\\r";
      }
      else if (static_cast<uint8_t>(c) >= 32)
      {
        out += c;
      }
    }
    return out;
  }

  inline const char INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="es">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESP32 Matrix Clock</title>
<style>
:root{--bg:#0d1117;--card:#161b22;--bd:#30363d;--tx:#e6edf3;--mut:#8b949e;--acc:#2f81f7;--ok:#3fb950;--warn:#d29922}
*{box-sizing:border-box}
body{margin:0;font-family:system-ui,-apple-system,sans-serif;background:var(--bg);color:var(--tx);padding:16px;line-height:1.4}
.wrap{max-width:860px;margin:0 auto;display:grid;gap:14px}
.card{background:var(--card);border:1px solid var(--bd);border-radius:12px;padding:16px}
.hero{display:flex;flex-wrap:wrap;justify-content:space-between;align-items:center;gap:12px}
.clock{font-size:2.4rem;font-weight:700;letter-spacing:2px;font-variant-numeric:tabular-nums}
.meta{color:var(--mut);font-size:.9rem}
.badges{display:flex;flex-wrap:wrap;gap:6px;margin-top:6px}
.badge{background:#21262d;border:1px solid var(--bd);border-radius:999px;padding:2px 10px;font-size:.8rem}
h2{margin:0 0 12px;font-size:1.05rem;color:#f0f6fc}
.row{display:flex;flex-wrap:wrap;gap:8px;align-items:center;margin-bottom:10px}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(160px,1fr));gap:10px;margin-bottom:10px}
label{display:flex;flex-direction:column;gap:4px;font-size:.85rem;color:var(--mut)}
label.chk{flex-direction:row;align-items:center;gap:8px;color:var(--tx);cursor:pointer}
input,select,button{font:inherit;border-radius:8px;border:1px solid var(--bd);background:#0d1117;color:var(--tx);padding:8px 10px}
button{cursor:pointer;background:#21262d;transition:background .15s}
button:hover{background:#30363d}
button.pri{background:var(--acc);border-color:var(--acc);color:#fff;font-weight:600}
button.pri:hover{opacity:.9}
.prog{width:100%;height:10px;background:#0d1117;border:1px solid var(--bd);border-radius:999px;overflow:hidden;display:none}
.prog>div{height:100%;width:0;background:var(--ok);transition:width .15s}
.msg{font-size:.85rem;color:var(--ok);min-height:1.2em}
.wx-res{display:flex;flex-direction:column;gap:6px;margin-bottom:10px}
.wx-item{width:100%;text-align:left;background:#0d1117;padding:8px 10px}
.wx-item:hover{background:#21262d}
.wx-sub{display:block;font-size:.8rem;color:var(--mut)}
</style>
</head>
<body>
<div class="wrap">
  <div class="card hero">
    <div>
      <div class="clock" id="clk">--:--:--</div>
      <div class="meta" id="dt">Fecha -- | Clima --</div>
      <div class="badges">
        <span class="badge" id="bMode">Modo: --</span>
        <span class="badge" id="bNet">Red: --</span>
        <span class="badge" id="bTimer">Crono/Timer: --</span>
      </div>
    </div>
    <div class="row">
      <button onclick="act('mode',0)">Reloj</button>
      <button onclick="act('mode',1)">Fecha</button>
      <button onclick="act('mode',2)">Clima</button>
      <button onclick="act('mode',9)">IP</button>
    </div>
  </div>

  <div class="card">
    <h2>Cronómetro, Cuenta Atrás, Pomodoro y Mensaje</h2>
    <div class="row">
      <button onclick="act('chrono_toggle')">Crono Play/Pausa</button>
      <button onclick="act('chrono_reset')">Crono Reset</button>
      <button onclick="act('pomo_start')">Pomodoro Iniciar</button>
      <button onclick="act('pomo_toggle')">Pomodoro Play/Pausa</button>
    </div>
    <div class="row">
      <input id="cdMin" type="number" min="0" max="99" value="5" style="width:78px"> min
      <input id="cdSec" type="number" min="0" max="59" value="0" style="width:78px"> s
      <button class="pri" onclick="startCd()">Iniciar Cuenta Atrás</button>
      <button onclick="act('countdown_toggle')">Pausa/Reanudar</button>
    </div>
    <div class="row">
      <input id="scrollTxt" type="text" maxlength="100" placeholder="Mensaje en matriz..." style="flex:1;min-width:180px">
      <input id="scrollRep" type="number" min="1" max="10" value="2" style="width:70px"> rep
      <button class="pri" onclick="sendMsg()">Enviar Mensaje</button>
    </div>
    <div class="msg" id="actionMsg"></div>
  </div>

  <div class="card">
    <h2>Ajustes de Reloj, Modo Noche y Clima</h2>
    <div class="grid">
      <label class="chk"><input id="tzAuto" type="checkbox"> Zona horaria AUTO (CET/CEST)</label>
      <label>Offset manual (h) <input id="tzVal" type="number" step="0.5" min="-12" max="14"></label>
      <label>Brillo (<span id="brLbl">2</span>) <input id="br" type="range" min="0" max="15" oninput="brLbl.textContent=this.value"></label>
    </div>
    <div class="grid">
      <label class="chk"><input id="nightEn" type="checkbox"> Modo Noche automático</label>
      <label>Inicio noche (h) <input id="nightS" type="number" min="0" max="23"></label>
      <label>Fin noche (h) <input id="nightE" type="number" min="0" max="23"></label>
      <label>Brillo noche <input id="nightBr" type="number" min="0" max="15"></label>
      <label class="chk"><input id="nightOff" type="checkbox"> Apagar LEDs de noche</label>
    </div>
    <div class="grid">
      <label class="chk"><input id="rotDate" type="checkbox"> Alternar fecha en :30</label>
      <label class="chk"><input id="rotWx" type="checkbox"> Alternar clima en :45</label>
      <label class="chk"><input id="wxEn" type="checkbox"> Clima Open-Meteo</label>
    </div>
    <div class="row">
      <input id="wxSearch" type="text" placeholder="Buscar ciudad o CP (ej. 28001, Bilbao)..." style="flex:1;min-width:200px" onkeydown="if(event.key==='Enter'){event.preventDefault();searchCity();}">
      <select id="wxCountry" title="País">
        <option value="ES" selected>España (ES)</option>
        <option value="">Todo el mundo</option>
      </select>
      <button type="button" onclick="searchCity()">Buscar ciudad/CP</button>
    </div>
    <div id="wxResults" class="wx-res"></div>
    <div class="grid">
      <label>Ciudad <input id="wxCity" type="text" maxlength="48" placeholder="Madrid"></label>
      <label>Latitud <input id="wxLat" type="number" step="0.0001"></label>
      <label>Longitud <input id="wxLon" type="number" step="0.0001"></label>
    </div>
    <div class="row">
      <button class="pri" onclick="saveCfg()">Guardar Ajustes</button>
      <button onclick="act('weather_refresh')">Actualizar Clima</button>
    </div>
    <div class="msg" id="cfgMsg"></div>
  </div>

  <div class="card">
    <h2>WiFi y Actualización Firmware (Web OTA)</h2>
    <div class="grid">
      <label>SSID WiFi <input id="wifiSsid" type="text" maxlength="64"></label>
      <label>Contraseña WiFi <input id="wifiPass" type="password" maxlength="64" placeholder="Nueva contraseña"></label>
    </div>
    <div class="row">
      <button onclick="saveWifi()">Guardar WiFi y Reiniciar</button>
      <button onclick="act('reboot')">Reiniciar ESP32</button>
    </div>
    <hr style="border:0;border-top:1px solid var(--bd);margin:12px 0">
    <div class="row">
      <input id="otaFile" type="file" accept=".bin">
      <button class="pri" onclick="uploadOta()">Subir Firmware (.bin)</button>
    </div>
    <div class="prog" id="otaProg"><div id="otaBar"></div></div>
    <div class="msg" id="sysMsg"></div>
  </div>
</div>
<script>
const $=id=>document.getElementById(id);
let loadedCfg=false;
async function postForm(url,data){
  const r=await fetch(url,{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:new URLSearchParams(data)});
  return r.json();
}
async function refresh(){
  try{
    const s=await (await fetch('/api/status')).json();
    $('clk').textContent=s.time;
    const city=s.weatherCity?` (${s.weatherCity})`:'';
    const wx=s.weatherValid?`${s.tempC.toFixed(1)} °C${city}`:`N/D${city}`;
    $('dt').textContent=`Fecha: ${s.date} | Clima: ${wx}`;
    $('bMode').textContent=`Modo: ${s.mode}`;
    $('bNet').textContent=s.apMode?`AP ${s.ip}`:`${s.ip} (${s.rssi} dBm)`;
    let tm='Inactivo';
    if(s.chronoRunning) tm=`Crono ${Math.floor(s.chronoMs/1000)}s`;
    else if(s.cdState===1) tm=`Cuenta atrás ${Math.ceil(s.cdRemainingMs/1000)}s`;
    else if(s.pomoActive) tm=`Pomodoro ${s.pomoPhase} ${Math.ceil(s.pomoRemainingMs/1000)}s`;
    $('bTimer').textContent=tm;
    if(!loadedCfg){
      $('tzAuto').checked=s.tzAuto;
      $('tzVal').value=s.tzHours;
      $('br').value=s.brightness;
      $('brLbl').textContent=s.brightness;
      $('nightEn').checked=s.nightModeEnabled;
      $('nightS').value=s.nightStartHour;
      $('nightE').value=s.nightEndHour;
      $('nightBr').value=s.nightBrightness;
      $('nightOff').checked=s.nightShutdown;
      $('rotDate').checked=s.showDatePeriodic;
      $('rotWx').checked=s.showWeatherPeriodic;
      $('wxEn').checked=s.weatherEnabled;
      $('wxCity').value=s.weatherCity||'';
      $('wxLat').value=s.weatherLat;
      $('wxLon').value=s.weatherLon;
      $('wifiSsid').value=s.wifiSsid;
      loadedCfg=true;
    }
  }catch(e){}
}
async function act(action,arg1=0,arg2=0){
  await postForm('/api/action',{action,arg1,arg2});
  $('actionMsg').textContent=`Acción enviada: ${action}`;
  refresh();
}
function startCd(){
  const secs=(parseInt($('cdMin').value||0,10)*60)+parseInt($('cdSec').value||0,10);
  act('countdown_start',Math.max(5,secs),0);
}
async function sendMsg(){
  const text=$('scrollTxt').value.trim();
  if(!text) return;
  await postForm('/api/message',{text,repeats:$('scrollRep').value||1});
  $('actionMsg').textContent='Mensaje enviado a la matriz';
}
async function searchCity(){
  const q=$('wxSearch').value.trim();
  if(!q){$('cfgMsg').textContent='Escribe una ciudad o código postal';return;}
  const cc=$('wxCountry').value;
  const resEl=$('wxResults');
  resEl.textContent='';
  $('cfgMsg').textContent='Buscando...';
  try{
    let url=`https://geocoding-api.open-meteo.com/v1/search?name=${encodeURIComponent(q)}&count=6&language=es`;
    if(cc) url+=`&countryCode=${encodeURIComponent(cc)}`;
    const r=await fetch(url);
    if(!r.ok) throw new Error('HTTP '+r.status);
    const d=await r.json();
    if(!d.results||!d.results.length){
      $('cfgMsg').textContent=`No se encontraron ciudades para "${q}"`;
      return;
    }
    d.results.forEach(item=>{
      const btn=document.createElement('button');
      btn.type='button';
      btn.className='wx-item';
      const label=`${item.name}${item.country_code?', '+item.country_code:''}`.slice(0,48);
      const title=document.createElement('strong');
      title.textContent=item.name+(item.country_code?` (${item.country_code})`:'');
      const parts=[item.admin2,item.admin1,item.country].filter((v,i,a)=>v&&a.indexOf(v)===i);
      const sub=document.createElement('span');
      sub.className='wx-sub';
      sub.textContent=`${parts.join(', ')} · ${Number(item.latitude).toFixed(4)}, ${Number(item.longitude).toFixed(4)}`;
      btn.appendChild(title);
      btn.appendChild(sub);
      btn.onclick=()=>selectCity(label,item.latitude,item.longitude);
      resEl.appendChild(btn);
    });
    $('cfgMsg').textContent='Selecciona una ubicación de la lista';
  }catch(e){
    $('cfgMsg').textContent='Error al buscar ciudad (¿sin conexión a Internet?)';
  }
}
function selectCity(label,lat,lon){
  $('wxCity').value=label;
  $('wxLat').value=Number(lat).toFixed(4);
  $('wxLon').value=Number(lon).toFixed(4);
  $('wxResults').textContent='';
  $('wxEn').checked=true;
  saveCfg('Ubicación guardada: '+label);
}
async function saveCfg(customMsg){
  await postForm('/api/config',{
    tzAuto:$('tzAuto').checked?1:0,
    tzHours:$('tzVal').value,
    brightness:$('br').value,
    nightModeEnabled:$('nightEn').checked?1:0,
    nightStartHour:$('nightS').value,
    nightEndHour:$('nightE').value,
    nightBrightness:$('nightBr').value,
    nightShutdown:$('nightOff').checked?1:0,
    showDatePeriodic:$('rotDate').checked?1:0,
    showWeatherPeriodic:$('rotWx').checked?1:0,
    weatherEnabled:$('wxEn').checked?1:0,
    weatherCity:$('wxCity').value.trim(),
    weatherLat:$('wxLat').value,
    weatherLon:$('wxLon').value
  });
  $('cfgMsg').textContent=customMsg||'Ajustes guardados';
  loadedCfg=false;
  refresh();
}
async function saveWifi(){
  const ssid=$('wifiSsid').value.trim();
  if(!ssid) return;
  await postForm('/api/wifi',{ssid,password:$('wifiPass').value});
  $('sysMsg').textContent='WiFi guardado. Reiniciando...';
}
function uploadOta(){
  const f=$('otaFile').files[0];
  if(!f){$('sysMsg').textContent='Selecciona un archivo .bin';return;}
  const fd=new FormData();
  fd.append('update',f,f.name);
  const xhr=new XMLHttpRequest();
  $('otaProg').style.display='block';
  xhr.upload.onprogress=e=>{
    if(e.lengthComputable) $('otaBar').style.width=Math.round((e.loaded/e.total)*100)+'%';
  };
  xhr.onload=()=>{
    $('sysMsg').textContent=xhr.status===200?'OTA completado. Reiniciando...':'Error OTA: '+xhr.responseText;
  };
  xhr.onerror=()=>{$('sysMsg').textContent='Error de conexión durante OTA';};
  xhr.open('POST','/update');
  xhr.send(fd);
}
refresh();
setInterval(refresh,3000);
</script>
</body>
</html>)rawliteral";

  inline void handleRoot()
  {
    server.send_P(200, "text/html; charset=utf-8", INDEX_HTML);
  }

  inline void handleStatus()
  {
    char timeBuf[16] = "--:--:--";
    char dateBuf[16] = "--.--.----";
    if (hooks.getTimeStrings != nullptr)
    {
      hooks.getTimeStrings(timeBuf, sizeof(timeBuf), dateBuf, sizeof(dateBuf));
    }

    char timersJson[220] = "\"chronoRunning\":false,\"chronoMs\":0,\"cdState\":0,\"cdRemainingMs\":0,\"pomoActive\":false,\"pomoPhase\":\"\",\"pomoRemainingMs\":0";
    if (hooks.getTimersJson != nullptr)
    {
      hooks.getTimersJson(timersJson, sizeof(timersJson));
    }

    const ClockConfig &cfg = *hooks.cfg;
    const WeatherState &wx = *hooks.weather;
    bool isAp = *hooks.apMode;
    String ip = isAp ? WiFi.softAPIP().toString() : WiFi.localIP().toString();
    const char *modeLabel = (hooks.getModeLabel != nullptr) ? hooks.getModeLabel() : "CLCK";

    String json;
    json.reserve(768);
    json += "{";
    json += "\"time\":\"" + String(timeBuf) + "\",";
    json += "\"date\":\"" + String(dateBuf) + "\",";
    json += "\"timeSynced\":" + String(*hooks.timeSynced ? "true" : "false") + ",";
    json += "\"mode\":\"" + jsonEscape(String(modeLabel)) + "\",";
    json += "\"apMode\":" + String(isAp ? "true" : "false") + ",";
    json += "\"ip\":\"" + ip + "\",";
    json += "\"rssi\":" + String(isAp ? 0 : WiFi.RSSI()) + ",";
    json += "\"weatherValid\":" + String(wx.valid ? "true" : "false") + ",";
    json += "\"tempC\":" + String(wx.tempC, 1) + ",";
    json += "\"tzAuto\":" + String(cfg.tzAuto ? "true" : "false") + ",";
    json += "\"tzHours\":" + String(cfg.tzHalfHours * 0.5f, 1) + ",";
    json += "\"brightness\":" + String(cfg.brightness) + ",";
    json += "\"nightModeEnabled\":" + String(cfg.nightModeEnabled ? "true" : "false") + ",";
    json += "\"nightStartHour\":" + String(cfg.nightStartHour) + ",";
    json += "\"nightEndHour\":" + String(cfg.nightEndHour) + ",";
    json += "\"nightBrightness\":" + String(cfg.nightBrightness) + ",";
    json += "\"nightShutdown\":" + String(cfg.nightShutdown ? "true" : "false") + ",";
    json += "\"showDatePeriodic\":" + String(cfg.showDatePeriodic ? "true" : "false") + ",";
    json += "\"showWeatherPeriodic\":" + String(cfg.showWeatherPeriodic ? "true" : "false") + ",";
    json += "\"weatherEnabled\":" + String(cfg.weatherEnabled ? "true" : "false") + ",";
    json += "\"weatherCity\":\"" + jsonEscape(cfg.weatherCity) + "\",";
    json += "\"weatherLat\":" + String(cfg.weatherLat, 4) + ",";
    json += "\"weatherLon\":" + String(cfg.weatherLon, 4) + ",";
    json += "\"wifiSsid\":\"" + jsonEscape(cfg.wifiSsid) + "\",";
    json += timersJson;
    json += "}";

    server.send(200, "application/json", json);
  }

  inline void handleConfigPost()
  {
    ClockConfig &cfg = *hooks.cfg;
    bool prevTzAuto = cfg.tzAuto;
    int8_t prevTzHalf = cfg.tzHalfHours;
    float prevLat = cfg.weatherLat;
    float prevLon = cfg.weatherLon;
    bool prevWxEn = cfg.weatherEnabled;

    if (server.hasArg("tzAuto"))
    {
      cfg.tzAuto = (server.arg("tzAuto") == "1" || server.arg("tzAuto") == "true");
    }
    if (server.hasArg("tzHours"))
    {
      cfg.tzHalfHours = static_cast<int8_t>(lroundf(server.arg("tzHours").toFloat() * 2.0f));
    }
    if (server.hasArg("brightness"))
    {
      cfg.brightness = static_cast<uint8_t>(server.arg("brightness").toInt());
    }
    if (server.hasArg("nightModeEnabled"))
    {
      cfg.nightModeEnabled = (server.arg("nightModeEnabled") == "1" || server.arg("nightModeEnabled") == "true");
    }
    if (server.hasArg("nightStartHour"))
    {
      cfg.nightStartHour = static_cast<uint8_t>(server.arg("nightStartHour").toInt());
    }
    if (server.hasArg("nightEndHour"))
    {
      cfg.nightEndHour = static_cast<uint8_t>(server.arg("nightEndHour").toInt());
    }
    if (server.hasArg("nightBrightness"))
    {
      cfg.nightBrightness = static_cast<uint8_t>(server.arg("nightBrightness").toInt());
    }
    if (server.hasArg("nightShutdown"))
    {
      cfg.nightShutdown = (server.arg("nightShutdown") == "1" || server.arg("nightShutdown") == "true");
    }
    if (server.hasArg("showDatePeriodic"))
    {
      cfg.showDatePeriodic = (server.arg("showDatePeriodic") == "1" || server.arg("showDatePeriodic") == "true");
    }
    if (server.hasArg("showWeatherPeriodic"))
    {
      cfg.showWeatherPeriodic = (server.arg("showWeatherPeriodic") == "1" || server.arg("showWeatherPeriodic") == "true");
    }
    if (server.hasArg("weatherEnabled"))
    {
      cfg.weatherEnabled = (server.arg("weatherEnabled") == "1" || server.arg("weatherEnabled") == "true");
    }
    if (server.hasArg("weatherCity"))
    {
      cfg.weatherCity = server.arg("weatherCity");
    }
    if (server.hasArg("weatherLat"))
    {
      cfg.weatherLat = server.arg("weatherLat").toFloat();
    }
    if (server.hasArg("weatherLon"))
    {
      cfg.weatherLon = server.arg("weatherLon").toFloat();
    }

    sanitizeConfig(cfg);
    saveConfig(cfg);

    bool tzChanged = (cfg.tzAuto != prevTzAuto) || (cfg.tzHalfHours != prevTzHalf);
    bool wxChanged = (cfg.weatherEnabled != prevWxEn) ||
                     (fabsf(cfg.weatherLat - prevLat) > 0.0001f) ||
                     (fabsf(cfg.weatherLon - prevLon) > 0.0001f);

    if (hooks.applyConfigChanges != nullptr)
    {
      hooks.applyConfigChanges(tzChanged, wxChanged);
    }

    server.send(200, "application/json", "{\"ok\":true}");
  }

  inline void handleActionPost()
  {
    String action = server.arg("action");
    int arg1 = server.hasArg("arg1") ? server.arg("arg1").toInt() : 0;
    int arg2 = server.hasArg("arg2") ? server.arg("arg2").toInt() : 0;
    if (hooks.handleAction != nullptr)
    {
      hooks.handleAction(action, arg1, arg2);
    }
    server.send(200, "application/json", "{\"ok\":true}");
  }

  inline void handleMessagePost()
  {
    String text = server.arg("text");
    int repeats = server.hasArg("repeats") ? server.arg("repeats").toInt() : 1;
    if (hooks.showCustomMessage != nullptr && text.length() > 0)
    {
      hooks.showCustomMessage(text, repeats);
    }
    server.send(200, "application/json", "{\"ok\":true}");
  }

  inline void handleWifiPost()
  {
    String ssid = server.arg("ssid");
    String password = server.arg("password");
    ssid.trim();
    if (ssid.length() == 0)
    {
      server.send(400, "application/json", "{\"ok\":false,\"error\":\"SSID requerido\"}");
      return;
    }

    saveWifiCredentials(ssid, password);
    server.send(200, "application/json", "{\"ok\":true,\"rebooting\":true}");
    delay(400);
    ESP.restart();
  }

  inline void handleOtaUpload()
  {
    HTTPUpload &upload = server.upload();
    if (upload.status == UPLOAD_FILE_START)
    {
      otaSucceeded = false;
      Serial.printf("[-] OTA start: %s\n", upload.filename.c_str());
      if (hooks.onOtaStart != nullptr)
      {
        hooks.onOtaStart();
      }
      if (!Update.begin(UPDATE_SIZE_UNKNOWN))
      {
        Update.printError(Serial);
      }
    }
    else if (upload.status == UPLOAD_FILE_WRITE)
    {
      if (Update.write(upload.buf, upload.currentSize) != upload.currentSize)
      {
        Update.printError(Serial);
      }
    }
    else if (upload.status == UPLOAD_FILE_END)
    {
      if (Update.end(true))
      {
        otaSucceeded = !Update.hasError();
        Serial.printf("[v] OTA complete: %u bytes\n", static_cast<unsigned>(upload.totalSize));
      }
      else
      {
        Update.printError(Serial);
      }
      if (hooks.onOtaEnd != nullptr)
      {
        hooks.onOtaEnd(otaSucceeded);
      }
    }
    else if (upload.status == UPLOAD_FILE_ABORTED)
    {
      Update.abort();
      otaSucceeded = false;
      if (hooks.onOtaEnd != nullptr)
      {
        hooks.onOtaEnd(false);
      }
    }
  }

  inline void handleOtaDone()
  {
    if (otaSucceeded)
    {
      server.send(200, "text/plain", "OK");
      delay(500);
      ESP.restart();
    }
    else
    {
      server.send(500, "text/plain", "FAIL");
    }
  }

  inline void handleNotFound()
  {
    if (*hooks.apMode)
    {
      server.sendHeader("Location", "http://192.168.4.1/", true);
      server.send(302, "text/plain", "");
    }
    else
    {
      server.send(404, "text/plain", "Not found");
    }
  }
}

inline void initWebPortal(const WebPortalHooks &hooks)
{
  detail_web::hooks = hooks;

  if (*hooks.apMode)
  {
    detail_web::dnsServer.start(53, "*", WiFi.softAPIP());
    Serial.print("[i] Captive portal DNS started on ");
    Serial.println(WiFi.softAPIP());
  }
  else
  {
    if (MDNS.begin("reloj"))
    {
      MDNS.addService("http", "tcp", 80);
      Serial.println("[v] mDNS started: http://reloj.local");
    }
  }

  detail_web::server.on("/", HTTP_GET, detail_web::handleRoot);
  detail_web::server.on("/api/status", HTTP_GET, detail_web::handleStatus);
  detail_web::server.on("/api/config", HTTP_POST, detail_web::handleConfigPost);
  detail_web::server.on("/api/action", HTTP_POST, detail_web::handleActionPost);
  detail_web::server.on("/api/message", HTTP_POST, detail_web::handleMessagePost);
  detail_web::server.on("/api/wifi", HTTP_POST, detail_web::handleWifiPost);
  detail_web::server.on("/update", HTTP_POST, detail_web::handleOtaDone, detail_web::handleOtaUpload);
  detail_web::server.onNotFound(detail_web::handleNotFound);

  detail_web::server.begin();
  Serial.println("[v] WebServer started on port 80");
}

inline void handleWebPortal()
{
  if (*detail_web::hooks.apMode)
  {
    detail_web::dnsServer.processNextRequest();
  }
  detail_web::server.handleClient();
}
