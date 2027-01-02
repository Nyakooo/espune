#include "wifi_file_server.h"
#include "cover_art.h"

#include <ESPmDNS.h>
#include <Preferences.h>
#include <SD.h>
#include <lwip/sockets.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

constexpr const char* kApSsid = "Espune-WiFi";
constexpr const char* kMdnsName = "espune";

uint8_t* allocTransferBuf(size_t bytes) {
  uint8_t* p = nullptr;
  if (psramFound()) {
    p = static_cast<uint8_t*>(ps_malloc(bytes));
  }
  if (p == nullptr) {
    p = static_cast<uint8_t*>(malloc(bytes));
  }
  return p;
}

int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// Compact sky-blue built-in File Manager served directly at http://<ESP32-IP>/
// Uses raw binary streaming upload (?dir=...&name=...&size=...) for maximum speed and CJK safety.
const char kBuiltInFileManagerHtml[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="UTF-8"/>
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1"/>
<title>Espune Wi-Fi 文件管理</title>
<style>
:root{--bg:#071220;--card:#10233b;--b:#23466d;--sky:#38bdf8;--ice:#bae6fd;--sun:#fbbf24;--mint:#34d399;--red:#fb7185;--t:#f0f9ff;--m:#7a9ec2}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--t);font-family:-apple-system,BlinkMacSystemFont,"PingFang SC","Microsoft YaHei",sans-serif;padding:16px}
.wrap{max-width:860px;margin:0 auto;display:flex;flex-direction:column;gap:14px}
.top{display:flex;flex-wrap:wrap;align-items:center;justify-content:space-between;gap:10px}
.brand{display:flex;align-items:center;gap:10px}.mark{width:36px;height:36px;border-radius:11px;background:linear-gradient(145deg,#7dd3fc,#0284c7);display:grid;place-items:center;color:#061424;font-weight:800}
.card{background:var(--card);border:1px solid var(--b);border-radius:18px;padding:16px}
.row{display:flex;flex-wrap:wrap;align-items:center;gap:8px}
.btn{border:1px solid var(--b);background:#153052;color:var(--t);padding:8px 14px;border-radius:11px;font-size:13px;font-weight:600;cursor:pointer}
.btn.pri{background:linear-gradient(145deg,#38bdf8,#0284c7);color:#061424;border:none}
.btn.del{border-color:rgba(251,113,133,.5);color:#fecdd3;background:rgba(251,113,133,.12)}
.btn:active{transform:scale(.97)}
.crumbs{display:flex;flex-wrap:wrap;gap:6px;flex:1}
.drop{border:1.5px dashed var(--sky);border-radius:14px;padding:18px;text-align:center;color:var(--ice);background:rgba(56,189,248,.07);cursor:pointer}
.drop.over{background:rgba(56,189,248,.18)}
.prog{height:7px;border-radius:999px;background:#071220;overflow:hidden;margin-top:10px;display:none}
.prog>div{height:100%;width:0;background:linear-gradient(90deg,#38bdf8,#34d399);transition:width .1s}
.list{display:flex;flex-direction:column;gap:8px}
.item{display:flex;flex-wrap:wrap;align-items:center;gap:10px;padding:10px 12px;border-radius:13px;background:#0b1a2e;border:1px solid rgba(56,140,210,.2)}
.iname{flex:1;min-width:160px;cursor:pointer}.ititle{font-size:14px;font-weight:600;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.isub{font-size:11.5px;color:var(--m);margin-top:2px}
input[type=text],input[type=password]{background:#071220;border:1px solid var(--b);color:var(--t);padding:8px 11px;border-radius:10px;font-size:13px;outline:none}
.muted{font-size:12px;color:var(--m)}
</style>
</head>
<body>
<div class="wrap">
  <div class="top">
    <div class="brand"><div class="mark">E</div><div><div style="font-size:18px;font-weight:800">Espune Wi-Fi 文件管理</div><div id="info" class="muted">正在读取 TF 卡信息…</div></div></div>
    <div class="row">
      <button class="btn" onclick="toggleWifiBox()">配置家用 Wi-Fi</button>
      <button class="btn" onclick="loadDir(curDir)">刷新</button>
    </div>
  </div>
  <div id="wifiBox" class="card" style="display:none">
    <div style="font-weight:700;margin-bottom:10px">连接家里局域网 Wi-Fi（仅支持 2.4GHz，保存在设备 NVS）</div>
    <div class="row">
      <input id="wSsid" type="text" placeholder="Wi-Fi 名称 (2.4GHz)" style="flex:1;min-width:150px"/>
      <input id="wPass" type="password" placeholder="Wi-Fi 密码" style="flex:1;min-width:150px"/>
      <button class="btn pri" onclick="saveWifi()">保存并连接</button>
    </div>
  </div>
  <div class="card">
    <div id="dropZone" class="drop" onclick="document.getElementById('fileIn').click()">
      点击选择或拖拽多个文件到这里上传到当前目录（支持 FLAC / MP3 / WAV / LRC / JPG 等）
      <input id="fileIn" type="file" multiple style="display:none"/>
    </div>
    <div id="progWrap" class="prog"><div id="progBar"></div></div>
    <div id="upText" class="muted" style="margin-top:8px"></div>
  </div>
  <div class="card">
    <div class="row" style="margin-bottom:12px">
      <div id="crumbs" class="crumbs"></div>
      <button class="btn" onclick="makeDir()">+ 新建文件夹</button>
    </div>
    <div id="list" class="list"></div>
  </div>
</div>
<script>
let curDir='/';
const $=id=>document.getElementById(id);
function fmtSize(b){if(b<1024)return b+' B';if(b<1048576)return (b/1024).toFixed(1)+' KB';return (b/1048576).toFixed(2)+' MB';}
function toggleWifiBox(){const el=$('wifiBox');el.style.display=el.style.display==='none'?'block':'none';}
async function loadInfo(){
  try{
    const r=await fetch('/api/info');const d=await r.json();
    const gb=d.totalMB>=1024?(d.totalMB/1024).toFixed(1)+' GB':d.totalMB+' MB';
    const used=d.usedMB>=1024?(d.usedMB/1024).toFixed(1)+' GB':(d.usedMB||0)+' MB';
    $('info').textContent=`${d.mode} · ${d.ssid} (${d.ip}) · TF ${used} / ${gb}`;
  }catch(e){$('info').textContent='无法读取设备信息';}
}
function renderCrumbs(){
  const c=$('crumbs');c.innerHTML='';
  const segs=curDir.split('/').filter(Boolean);let acc='';
  [{n:'根目录 /',p:'/'}].concat(segs.map(s=>({n:s,p:(acc+='/'+s)}))).forEach(x=>{
    const b=document.createElement('button');b.className='btn';b.textContent=x.n;
    b.onclick=()=>loadDir(x.p);c.appendChild(b);
  });
}
async function loadDir(dir){
  curDir=dir||'/';renderCrumbs();$('list').innerHTML='<div class="muted">正在读取…</div>';
  try{
    const r=await fetch('/api/list?dir='+encodeURIComponent(curDir));const d=await r.json();
    const items=(d.items||[]).sort((a,b)=>a.dir!==b.dir?(a.dir?-1:1):a.name.localeCompare(b.name,'zh-CN'));
    const w=$('list');w.innerHTML='';
    if(!items.length){w.innerHTML='<div class="muted" style="padding:18px;text-align:center">空文件夹</div>';return;}
    items.forEach(it=>{
      const row=document.createElement('div');row.className='item';
      const full=(curDir==='/'?'':curDir.replace(/\/$/,''))+'/'+it.name;
      row.innerHTML=`<div style="font-size:18px">${it.dir?'📁':'🎵'}</div>
        <div class="iname"><div class="ititle"></div><div class="isub">${it.dir?'文件夹':fmtSize(it.size)}</div></div>
        <div class="row"></div>`;
      row.querySelector('.ititle').textContent=it.name;
      row.querySelector('.iname').onclick=()=>it.dir?loadDir(full):window.open('/api/download?path='+encodeURIComponent(full));
      const ops=row.querySelector('.row');
      if(!it.dir){const dl=document.createElement('button');dl.className='btn';dl.textContent='下载';dl.onclick=()=>location.href='/api/download?path='+encodeURIComponent(full);ops.appendChild(dl);}
      const mv=document.createElement('button');mv.className='btn';mv.textContent='移动';mv.onclick=async()=>{
        const dst=prompt('移动到哪个目录（如 / 或 /歌单）:',curDir);if(!dst)return;
        const dClean=dst.trim().replace(/\/+$/,'')||'/';
        const to=(dClean==='/'?'':dClean)+'/'+it.name;
        const r2=await fetch('/api/rename?from='+encodeURIComponent(full)+'&to='+encodeURIComponent(to),{method:'POST'});
        if(!r2.ok)alert('移动失败');loadDir(curDir);
      };ops.appendChild(mv);
      const rn=document.createElement('button');rn.className='btn';rn.textContent='重命名';rn.onclick=async()=>{
        const nn=prompt('新名称:',it.name);if(!nn||nn===it.name)return;
        const to=(curDir==='/'?'':curDir.replace(/\/$/,''))+'/'+nn;
        const r2=await fetch('/api/rename?from='+encodeURIComponent(full)+'&to='+encodeURIComponent(to),{method:'POST'});
        if(!r2.ok)alert('重命名失败');loadDir(curDir);
      };ops.appendChild(rn);
      const del=document.createElement('button');del.className='btn del';del.textContent='删除';del.onclick=async()=>{
        if(!confirm('确认删除「'+it.name+'」？'))return;
        const r2=await fetch('/api/delete?path='+encodeURIComponent(full),{method:'POST'});
        if(!r2.ok)alert('删除失败');loadDir(curDir);loadInfo();
      };ops.appendChild(del);
      w.appendChild(row);
    });
  }catch(e){$('list').innerHTML='<div class="muted">读取目录失败，请点击刷新</div>';}
}
async function makeDir(){
  const n=prompt('新建文件夹名称:');if(!n)return;
  const p=(curDir==='/'?'':curDir.replace(/\/$/,''))+'/'+n;
  await fetch('/api/mkdir?path='+encodeURIComponent(p),{method:'POST'});loadDir(curDir);
}
async function uploadFiles(files){
  if(!files||!files.length)return;
  $('progWrap').style.display='block';
  let okCount=0;
  for(let i=0;i<files.length;i++){
    const f=files[i];
    const ok=await new Promise(resolve=>{
      const xhr=new XMLHttpRequest();
      xhr.open('POST','/api/upload?dir='+encodeURIComponent(curDir)+'&name='+encodeURIComponent(f.name)+'&size='+encodeURIComponent(String(f.size||0)));
      xhr.setRequestHeader('Content-Type','application/octet-stream');
      const t0=Date.now();
      xhr.upload.onprogress=e=>{
        if(e.lengthComputable){
          const pct=Math.round(e.loaded*100/e.total);
          const kbps=Math.round((e.loaded/1024)/Math.max(0.1,(Date.now()-t0)/1000));
          $('progBar').style.width=pct+'%';
          $('upText').textContent=`(${i+1}/${files.length}) 上传 ${f.name}: ${pct}% · ${kbps>=1024?(kbps/1024).toFixed(1)+' MB/s':kbps+' KB/s'}`;
        }
      };
      xhr.onload=()=>resolve(xhr.status>=200&&xhr.status<300);
      xhr.onerror=()=>resolve(false);
      xhr.send(f);
    });
    if(ok)okCount++;
  }
  $('upText').textContent=`上传完成 (${okCount}/${files.length} 个文件)`;$('progBar').style.width='100%';
  loadDir(curDir);loadInfo();
}
async function saveWifi(){
  const s=$('wSsid').value.trim(),p=$('wPass').value;
  if(!s){alert('请输入 Wi-Fi 名称');return;}
  await fetch('/api/wifi?ssid='+encodeURIComponent(s)+'&pass='+encodeURIComponent(p),{method:'POST'});
  alert('已保存！Espune 将在 1 秒后尝试连接该 Wi-Fi，请在 ESP32 屏幕上查看新 IP。');
}
$('fileIn').onchange=e=>{uploadFiles(e.target.files);e.target.value='';};
const dz=$('dropZone');
dz.ondragover=e=>{e.preventDefault();dz.classList.add('over');};
dz.ondragleave=()=>dz.classList.remove('over');
dz.ondrop=e=>{e.preventDefault();dz.classList.remove('over');uploadFiles(e.dataTransfer.files);};
loadInfo();loadDir('/');
</script>
</body>
</html>)HTML";

}  // namespace

WifiFileServer::WifiFileServer(SdMusicLibrary& library) : library_(library) {}

void WifiFileServer::loadSavedWifis() {
  savedCount_ = 0;
  Preferences prefs;
  if (!prefs.begin("espune_wifi", true)) return;

  const uint8_t cnt = prefs.getUChar("cnt", 0);
  if (cnt > 0) {
    const uint8_t n = (cnt > kMaxSavedWifis) ? kMaxSavedWifis : cnt;
    for (uint8_t i = 0; i < n; ++i) {
      char ks[8], kp[8];
      snprintf(ks, sizeof(ks), "s%u", static_cast<unsigned>(i));
      snprintf(kp, sizeof(kp), "p%u", static_cast<unsigned>(i));
      const String s = prefs.getString(ks, "");
      const String p = prefs.getString(kp, "");
      if (s.length() > 0) {
        snprintf(savedWifis_[savedCount_].ssid, sizeof(savedWifis_[0].ssid), "%s", s.c_str());
        snprintf(savedWifis_[savedCount_].pass, sizeof(savedWifis_[0].pass), "%s", p.c_str());
        ++savedCount_;
      }
    }
  } else {
    const String legacySsid = prefs.getString("ssid", "");
    const String legacyPass = prefs.getString("pass", "");
    if (legacySsid.length() > 0) {
      snprintf(savedWifis_[0].ssid, sizeof(savedWifis_[0].ssid), "%s", legacySsid.c_str());
      snprintf(savedWifis_[0].pass, sizeof(savedWifis_[0].pass), "%s", legacyPass.c_str());
      savedCount_ = 1;
    }
  }
  prefs.end();
  Serial.printf("[WIFI] Loaded %u saved Wi-Fi network(s) from NVS\n",
                static_cast<unsigned>(savedCount_));
}

void WifiFileServer::saveWifisToNvs() const {
  Preferences prefs;
  if (!prefs.begin("espune_wifi", false)) return;
  prefs.putUChar("cnt", savedCount_);
  for (uint8_t i = 0; i < savedCount_; ++i) {
    char ks[8], kp[8];
    snprintf(ks, sizeof(ks), "s%u", static_cast<unsigned>(i));
    snprintf(kp, sizeof(kp), "p%u", static_cast<unsigned>(i));
    prefs.putString(ks, savedWifis_[i].ssid);
    prefs.putString(kp, savedWifis_[i].pass);
  }
  prefs.end();
}

void WifiFileServer::addOrUpdateWifi(const String& ssid, const String& pass) {
  if (ssid.isEmpty()) return;
  for (uint8_t i = 0; i < savedCount_; ++i) {
    if (strcmp(savedWifis_[i].ssid, ssid.c_str()) == 0) {
      for (uint8_t j = i + 1; j < savedCount_; ++j) {
        savedWifis_[j - 1] = savedWifis_[j];
      }
      --savedCount_;
      break;
    }
  }
  const uint8_t shiftMax = (savedCount_ < kMaxSavedWifis) ? savedCount_ : (kMaxSavedWifis - 1U);
  for (int i = static_cast<int>(shiftMax); i > 0; --i) {
    savedWifis_[i] = savedWifis_[i - 1];
  }
  snprintf(savedWifis_[0].ssid, sizeof(savedWifis_[0].ssid), "%s", ssid.c_str());
  snprintf(savedWifis_[0].pass, sizeof(savedWifis_[0].pass), "%s", pass.c_str());
  if (savedCount_ < kMaxSavedWifis) ++savedCount_;
  saveWifisToNvs();
}

uint8_t WifiFileServer::listSavedWifis(WifiSavedView* outList, uint8_t maxCount) const {
  if (outList == nullptr || maxCount == 0) return 0;
  const uint8_t n = (savedCount_ < maxCount) ? savedCount_ : maxCount;
  for (uint8_t i = 0; i < n; ++i) {
    snprintf(outList[i].ssid, sizeof(outList[i].ssid), "%s", savedWifis_[i].ssid);
  }
  return n;
}

bool WifiFileServer::forgetWifiBySsid(const char* ssid) {
  if (ssid == nullptr || ssid[0] == '\0') return false;
  for (uint8_t i = 0; i < savedCount_; ++i) {
    if (strcmp(savedWifis_[i].ssid, ssid) == 0) {
      for (uint8_t j = i + 1; j < savedCount_; ++j) {
        savedWifis_[j - 1] = savedWifis_[j];
      }
      --savedCount_;
      memset(&savedWifis_[savedCount_], 0, sizeof(SavedWifiCred));
      saveWifisToNvs();
      Serial.printf("[WIFI] Forgot Wi-Fi \"%s\" (remaining=%u)\n",
                    ssid, static_cast<unsigned>(savedCount_));
      return true;
    }
  }
  return false;
}

void WifiFileServer::setActivity(const char* text, bool busy, uint8_t pct) {
  const bool wasBusy = busy_;
  portENTER_CRITICAL(&stateMux_);
  snprintf(activityBuf_, sizeof(activityBuf_), "%s", (text != nullptr) ? text : "");
  busy_ = busy;
  uploadPct_ = pct;
  portEXIT_CRITICAL(&stateMux_);
  if (uiTickCb_ && (busy != wasBusy)) {
    lastUiTickMs_ = millis();
    uiTickCb_();
  }
}

void WifiFileServer::recordRxBytes(size_t n) {
  if (n == 0) return;
  rxWindowBytes_ += static_cast<uint32_t>(n);
  const uint32_t now = millis();
  lastTrafficMs_ = now;
  updateRates(now);
  if (uiTickCb_ && (now - lastUiTickMs_) >= 350UL) {
    lastUiTickMs_ = now;
    uiTickCb_();
  }
}

void WifiFileServer::recordTxBytes(size_t n) {
  if (n == 0) return;
  txWindowBytes_ += static_cast<uint32_t>(n);
  const uint32_t now = millis();
  lastTrafficMs_ = now;
  updateRates(now);
  if (uiTickCb_ && (now - lastUiTickMs_) >= 350UL) {
    lastUiTickMs_ = now;
    uiTickCb_();
  }
}

void WifiFileServer::updateRates(uint32_t nowMs) {
  if (rateWindowStartMs_ == 0) {
    rateWindowStartMs_ = nowMs;
    return;
  }
  const uint32_t elapsed = nowMs - rateWindowStartMs_;
  if (elapsed >= 450UL) {
    uint16_t rx = static_cast<uint16_t>((rxWindowBytes_ * 1000ULL) / (elapsed * 1024ULL));
    uint16_t tx = static_cast<uint16_t>((txWindowBytes_ * 1000ULL) / (elapsed * 1024ULL));
    if (rxWindowBytes_ > 0 && rx == 0) rx = 1;
    if (txWindowBytes_ > 0 && tx == 0) tx = 1;
    rxKBps_ = rx;
    txKBps_ = tx;
    rxWindowBytes_ = 0;
    txWindowBytes_ = 0;
    rateWindowStartMs_ = nowMs;
  } else if (lastTrafficMs_ > 0 && (nowMs - lastTrafficMs_) >= 1200UL) {
    rxKBps_ = 0;
    txKBps_ = 0;
  }
}

String WifiFileServer::urlDecode(const char* src, size_t len) {
  String out;
  out.reserve(len);
  for (size_t i = 0; i < len; ++i) {
    if (src[i] == '%' && (i + 2) < len) {
      const int hi = hexVal(src[i + 1]);
      const int lo = hexVal(src[i + 2]);
      if (hi >= 0 && lo >= 0) {
        out += static_cast<char>((hi << 4) | lo);
        i += 2;
        continue;
      }
    }
    out += src[i];
  }
  return out;
}

String WifiFileServer::queryParam(httpd_req_t* req, const char* key) {
  if (req == nullptr || key == nullptr) return "";
  const size_t qLen = httpd_req_get_url_query_len(req);
  if (qLen == 0 || qLen > 1024U) return "";
  char* qBuf = static_cast<char*>(malloc(qLen + 1U));
  if (qBuf == nullptr) return "";
  String result;
  if (httpd_req_get_url_query_str(req, qBuf, qLen + 1U) == ESP_OK) {
    const size_t keyLen = strlen(key);
    const char* p = qBuf;
    while (*p != '\0') {
      const char* amp = strchr(p, '&');
      const size_t pairLen = (amp != nullptr) ? static_cast<size_t>(amp - p) : strlen(p);
      if (pairLen > keyLen && strncmp(p, key, keyLen) == 0 && p[keyLen] == '=') {
        result = urlDecode(p + keyLen + 1U, pairLen - keyLen - 1U);
        break;
      }
      if (amp == nullptr) break;
      p = amp + 1;
    }
  }
  free(qBuf);
  return result;
}

String WifiFileServer::normalizePath(const String& raw) {
  String p = raw;
  p.trim();
  if (p.isEmpty()) return "/";
  if (!p.startsWith("/")) p = "/" + p;
  while (p.length() > 1 && p.endsWith("/")) {
    p.remove(p.length() - 1);
  }
  p.replace("..", "");
  return p;
}

String WifiFileServer::jsonEscape(const char* src) {
  if (src == nullptr) return "";
  String out;
  for (const char* p = src; *p != '\0'; ++p) {
    if (*p == '"' || *p == '\\') {
      out += '\\';
      out += *p;
    } else if (*p == '\n') {
      out += "\\n";
    } else if (*p == '\r') {
      out += "\\r";
    } else if (*p == '\t') {
      out += "\\t";
    } else {
      out += *p;
    }
  }
  return out;
}

String WifiFileServer::urlEncode(const char* src) {
  if (src == nullptr) return "";
  static const char kHex[] = "0123456789ABCDEF";
  String out;
  for (const uint8_t* p = reinterpret_cast<const uint8_t*>(src); *p != 0; ++p) {
    const uint8_t c = *p;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
        c == '-' || c == '_' || c == '.' || c == '~') {
      out += static_cast<char>(c);
    } else {
      out += '%';
      out += kHex[(c >> 4) & 0x0FU];
      out += kHex[c & 0x0FU];
    }
  }
  return out;
}

void WifiFileServer::sendCorsHeaders(httpd_req_t* req) {
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Headers", "Content-Type");
  httpd_resp_set_hdr(req, "Access-Control-Expose-Headers", "Content-Disposition, Content-Length");
}

esp_err_t WifiFileServer::sendJson(httpd_req_t* req, const char* status, const char* body) {
  sendCorsHeaders(req);
  httpd_resp_set_status(req, status);
  httpd_resp_set_type(req, "application/json; charset=utf-8");
  return httpd_resp_send(req, body, HTTPD_RESP_USE_STRLEN);
}

esp_err_t WifiFileServer::onOptions(httpd_req_t* req) {
  sendCorsHeaders(req);
  httpd_resp_set_status(req, "204 No Content");
  httpd_resp_set_type(req, "text/plain");
  return httpd_resp_send(req, "", 0);
}

esp_err_t WifiFileServer::onRootPage(httpd_req_t* req) {
  httpd_resp_set_type(req, "text/html; charset=utf-8");
  return httpd_resp_send(req, kBuiltInFileManagerHtml, HTTPD_RESP_USE_STRLEN);
}

esp_err_t WifiFileServer::onApiInfo(httpd_req_t* req) {
  return static_cast<WifiFileServer*>(req->user_ctx)->handleApiInfo(req);
}
esp_err_t WifiFileServer::onApiList(httpd_req_t* req) {
  return static_cast<WifiFileServer*>(req->user_ctx)->handleApiList(req);
}
esp_err_t WifiFileServer::onApiCover(httpd_req_t* req) {
  return static_cast<WifiFileServer*>(req->user_ctx)->handleApiCover(req);
}
esp_err_t WifiFileServer::onApiDownload(httpd_req_t* req) {
  return static_cast<WifiFileServer*>(req->user_ctx)->handleApiDownload(req);
}
esp_err_t WifiFileServer::onApiUpload(httpd_req_t* req) {
  return static_cast<WifiFileServer*>(req->user_ctx)->handleApiUpload(req);
}
esp_err_t WifiFileServer::onApiMkdir(httpd_req_t* req) {
  return static_cast<WifiFileServer*>(req->user_ctx)->handleApiMkdir(req);
}
esp_err_t WifiFileServer::onApiRename(httpd_req_t* req) {
  return static_cast<WifiFileServer*>(req->user_ctx)->handleApiRename(req);
}
esp_err_t WifiFileServer::onApiCopy(httpd_req_t* req) {
  return static_cast<WifiFileServer*>(req->user_ctx)->handleApiCopy(req);
}
esp_err_t WifiFileServer::onApiDelete(httpd_req_t* req) {
  return static_cast<WifiFileServer*>(req->user_ctx)->handleApiDelete(req);
}
esp_err_t WifiFileServer::onApiWifiConfig(httpd_req_t* req) {
  return static_cast<WifiFileServer*>(req->user_ctx)->handleApiWifiConfig(req);
}

esp_err_t WifiFileServer::handleApiInfo(httpd_req_t* req) {
  const uint64_t totalMB = library_.isMounted() ? library_.cardSizeMB() : 0ULL;
  const uint64_t usedMB = (library_.isMounted() && library_.hasUsedSize()) ? library_.usedSizeMB() : 0ULL;
  const WifiTransferView v = view();
  const char* modeName = (v.mode == WifiTransferMode::StaReady) ? "局域网 STA" : "热点 AP";
  char buf[340];
  snprintf(buf, sizeof(buf),
           "{\"mode\":\"%s\",\"ssid\":\"%s\",\"ip\":\"%s\",\"mdns\":\"%s.local\","
           "\"totalMB\":%llu,\"usedMB\":%llu,\"freeMB\":%llu}",
           modeName,
           jsonEscape(v.ssid).c_str(),
           v.ip,
           kMdnsName,
           static_cast<unsigned long long>(totalMB),
           static_cast<unsigned long long>(usedMB),
           static_cast<unsigned long long>(totalMB > usedMB ? (totalMB - usedMB) : 0ULL));
  return sendJson(req, "200 OK", buf);
}

esp_err_t WifiFileServer::handleApiList(httpd_req_t* req) {
  if (!library_.isMounted()) {
    return sendJson(req, "503 Service Unavailable", "{\"error\":\"SD not mounted\"}");
  }

  const String rawDir = queryParam(req, "dir");
  const String dirPath = normalizePath(rawDir.isEmpty() ? String("/") : rawDir);

  library_.lock();
  File dir = SD.open(dirPath.c_str());
  if (!dir || !dir.isDirectory()) {
    if (dir) dir.close();
    library_.unlock();
    return sendJson(req, "404 Not Found", "{\"error\":\"Directory not found\"}");
  }
  library_.unlock();

  sendCorsHeaders(req);
  httpd_resp_set_type(req, "application/json; charset=utf-8");

  String chunk;
  chunk.reserve(1024);
  chunk += "{\"dir\":\"";
  chunk += jsonEscape(dirPath.c_str());
  chunk += "\",\"items\":[";

  bool first = true;
  uint16_t count = 0;
  esp_err_t err = ESP_OK;

  while (count < 500U) {
    library_.lock();
    File entry = dir.openNextFile();
    if (!entry) {
      library_.unlock();
      break;
    }
    const char* rawName = entry.name();
    const char* slash = strrchr(rawName, '/');
    const String leaf((slash != nullptr) ? (slash + 1) : rawName);
    const bool isDir = entry.isDirectory();
    const size_t sz = isDir ? 0U : entry.size();
    entry.close();
    library_.unlock();

    if (leaf.isEmpty() || leaf[0] == '.' ||
        strcasecmp(leaf.c_str(), "System Volume Information") == 0) {
      continue;
    }

    if (!first) chunk += ',';
    first = false;
    chunk += "{\"name\":\"";
    chunk += jsonEscape(leaf.c_str());
    chunk += "\",\"dir\":";
    chunk += isDir ? "true" : "false";
    chunk += ",\"size\":";
    chunk += String(static_cast<unsigned long>(sz));
    chunk += '}';
    ++count;

    if (chunk.length() >= 768U) {
      err = httpd_resp_send_chunk(req, chunk.c_str(), chunk.length());
      chunk = "";
      if (err != ESP_OK) break;
      vTaskDelay(1);
    }
  }

  library_.lock();
  dir.close();
  library_.unlock();

  if (err != ESP_OK) return err;

  chunk += "]}";
  err = httpd_resp_send_chunk(req, chunk.c_str(), chunk.length());
  if (err != ESP_OK) return err;
  return httpd_resp_send_chunk(req, nullptr, 0);
}

esp_err_t WifiFileServer::handleApiCover(httpd_req_t* req) {
  const String rawPath = queryParam(req, "path");
  if (!library_.isMounted() || rawPath.isEmpty()) {
    sendCorsHeaders(req);
    httpd_resp_set_status(req, "400 Bad Request");
    return httpd_resp_send(req, "Missing path", HTTPD_RESP_USE_STRLEN);
  }

  const String path = normalizePath(rawPath);
  CoverRawData raw{};
  library_.lock();
  const bool ok = CoverArt::extractRawCover(path.c_str(), raw, 4096U * 1024U);
  library_.unlock();

  if (!ok || raw.data == nullptr || raw.length == 0) {
    if (raw.data != nullptr) free(raw.data);
    sendCorsHeaders(req);
    httpd_resp_set_status(req, "404 Not Found");
    return httpd_resp_send(req, "No cover", HTTPD_RESP_USE_STRLEN);
  }

  sendCorsHeaders(req);
  httpd_resp_set_hdr(req, "Cache-Control", "public, max-age=86400");
  httpd_resp_set_type(req, static_cast<const char*>(raw.mime));

  esp_err_t err = ESP_OK;
  size_t off = 0;
  while (off < raw.length) {
    const size_t chunk = ((raw.length - off) > 4096U) ? 4096U : (raw.length - off);
    err = httpd_resp_send_chunk(req, reinterpret_cast<const char*>(raw.data + off), chunk);
    if (err != ESP_OK) break;
    off += chunk;
    recordTxBytes(chunk);
  }
  free(raw.data);
  if (err != ESP_OK) return err;
  return httpd_resp_send_chunk(req, nullptr, 0);
}

esp_err_t WifiFileServer::handleApiDownload(httpd_req_t* req) {
  const String rawPath = queryParam(req, "path");
  if (!library_.isMounted() || rawPath.isEmpty()) {
    sendCorsHeaders(req);
    httpd_resp_set_status(req, "400 Bad Request");
    return httpd_resp_send(req, "Missing path", HTTPD_RESP_USE_STRLEN);
  }

  const String path = normalizePath(rawPath);
  library_.lock();
  File f = SD.open(path.c_str(), FILE_READ);
  if (!f || f.isDirectory()) {
    if (f) f.close();
    library_.unlock();
    sendCorsHeaders(req);
    httpd_resp_set_status(req, "404 Not Found");
    return httpd_resp_send(req, "File not found", HTTPD_RESP_USE_STRLEN);
  }

  const char* slash = strrchr(path.c_str(), '/');
  const char* leaf = (slash != nullptr) ? (slash + 1) : path.c_str();
  const size_t totalSize = f.size();
  library_.unlock();

  setActivity((String("读取: ") + leaf).c_str(), true, 0);
  if (transferStateCb_) transferStateCb_(true);

  const int fd = httpd_req_to_sockfd(req);
  if (fd >= 0) {
    int nodelay = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
  }

  // RFC 5987 ASCII-safe Content-Disposition (local String stays alive until final chunk!)
  const char* dot = strrchr(leaf, '.');
  String fallbackName = "espune_file";
  if (dot != nullptr && strlen(dot) <= 8U) {
    bool asciiExt = true;
    for (const char* q = dot; *q != '\0'; ++q) {
      if (static_cast<uint8_t>(*q) < 0x20 || static_cast<uint8_t>(*q) > 0x7E || *q == '"') {
        asciiExt = false;
        break;
      }
    }
    if (asciiExt) fallbackName += dot;
  }
  const String disp = String("attachment; filename=\"") + fallbackName +
                      "\"; filename*=UTF-8''" + urlEncode(leaf);

  sendCorsHeaders(req);
  httpd_resp_set_hdr(req, "Content-Disposition", disp.c_str());
  httpd_resp_set_type(req, "application/octet-stream");

  constexpr size_t kXferBufBytes = 16384U;
  uint8_t* txBuf = allocTransferBuf(kXferBufBytes);
  if (txBuf == nullptr) {
    library_.lock();
    f.close();
    library_.unlock();
    setActivity("内存不足", false, 0);
    if (transferStateCb_) transferStateCb_(false);
    return sendJson(req, "500 Internal Server Error", "{\"ok\":false}");
  }

  esp_err_t err = ESP_OK;
  size_t sentTotal = 0;
  uint32_t chunks = 0;
  while (sentTotal < totalSize) {
    library_.lock();
    const size_t got = f.read(txBuf, kXferBufBytes);
    library_.unlock();
    if (got == 0) break;

    err = httpd_resp_send_chunk(req, reinterpret_cast<const char*>(txBuf), got);
    if (err != ESP_OK) break;
    sentTotal += got;
    if (totalSize > 0) {
      uploadPct_ = static_cast<uint8_t>((sentTotal * 100ULL) / totalSize);
    }
    recordTxBytes(got);
    if ((++chunks & 0x0FU) == 0U) {
      vTaskDelay(1);
    }
  }

  free(txBuf);
  library_.lock();
  f.close();
  library_.unlock();
  setActivity("等待传输", false, 0);
  if (transferStateCb_) transferStateCb_(false);

  if (err != ESP_OK) return err;
  return httpd_resp_send_chunk(req, nullptr, 0);
}

esp_err_t WifiFileServer::handleApiUpload(httpd_req_t* req) {
  if (!library_.isMounted()) {
    return sendJson(req, "503 Service Unavailable", "{\"ok\":false,\"error\":\"SD not mounted\"}");
  }

  const String rawDir = queryParam(req, "dir");
  const String targetDir = normalizePath(rawDir.isEmpty() ? String("/") : rawDir);
  String fileName = queryParam(req, "name");
  const int slash = fileName.lastIndexOf('/');
  if (slash >= 0) fileName = fileName.substring(slash + 1);
  const int bslash = fileName.lastIndexOf('\\');
  if (bslash >= 0) fileName = fileName.substring(bslash + 1);
  fileName.trim();

  if (fileName.isEmpty()) {
    return sendJson(req, "400 Bad Request", "{\"ok\":false,\"error\":\"Missing name parameter\"}");
  }

  const String sizeParam = queryParam(req, "size");
  const size_t expected = !sizeParam.isEmpty()
                              ? static_cast<size_t>(strtoul(sizeParam.c_str(), nullptr, 10))
                              : req->content_len;
  const size_t remainingTotal = req->content_len;

  const String fullPath = (targetDir == "/") ? (String("/") + fileName)
                                             : (targetDir + "/" + fileName);

  // Mark busy FIRST, then pause playback so audio_engine releases SD SPI bus immediately
  setActivity((String("上传: ") + fileName).c_str(), true, 0);
  if (transferStateCb_) transferStateCb_(true);

  if (beforeFileMutateCb_) {
    beforeFileMutateCb_(fullPath.c_str());
  }

  library_.lock();
  if (SD.exists(fullPath.c_str())) {
    SD.remove(fullPath.c_str());
  }
  File out = SD.open(fullPath.c_str(), FILE_WRITE);
  library_.unlock();

  if (!out) {
    setActivity("打开文件失败", false, 0);
    if (transferStateCb_) transferStateCb_(false);
    return sendJson(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"Cannot open file\"}");
  }

  constexpr size_t kXferBufBytes = 16384U;
  uint8_t* rxBuf = allocTransferBuf(kXferBufBytes);
  if (rxBuf == nullptr) {
    library_.lock();
    out.close();
    SD.remove(fullPath.c_str());
    library_.unlock();
    setActivity("内存不足", false, 0);
    if (transferStateCb_) transferStateCb_(false);
    return sendJson(req, "500 Internal Server Error", "{\"ok\":false,\"error\":\"OOM\"}");
  }

  Serial.printf("[WIFI:UP] Start -> %s (%lu bytes)\n",
                fullPath.c_str(), static_cast<unsigned long>(remainingTotal));

  size_t remaining = remainingTotal;
  size_t written = 0;
  size_t bufFill = 0;
  bool ok = true;
  uint8_t timeouts = 0;
  uint32_t flushes = 0;

  // Coalesce ~1.4 KB TCP MSS packets into full 16 KB (32-sector aligned) SD writes
  while (remaining > 0) {
    const size_t space = kXferBufBytes - bufFill;
    const size_t toRead = (remaining < space) ? remaining : space;
    const int r = httpd_req_recv(req, reinterpret_cast<char*>(rxBuf + bufFill), toRead);
    if (r == HTTPD_SOCK_ERR_TIMEOUT) {
      if (++timeouts > 3U) {
        ok = false;
        break;
      }
      continue;
    }
    if (r <= 0) {
      ok = false;
      break;
    }
    timeouts = 0;
    bufFill += static_cast<size_t>(r);
    remaining -= static_cast<size_t>(r);

    if (bufFill >= kXferBufBytes || remaining == 0) {
      library_.lock();
      const size_t w = out.write(rxBuf, bufFill);
      library_.unlock();
      if (w != bufFill) {
        ok = false;
        break;
      }
      written += w;
      recordRxBytes(w);
      if (expected > 0) {
        uploadPct_ = static_cast<uint8_t>((written * 100ULL) / expected);
      }
      bufFill = 0;
      if ((++flushes & 0x07U) == 0U) {
        vTaskDelay(1);
      }
    }
  }

  free(rxBuf);
  library_.lock();
  out.flush();
  out.close();
  if (!ok) {
    SD.remove(fullPath.c_str());
  }
  library_.unlock();

  Serial.printf("[WIFI:UP] %s (%lu/%lu bytes)\n",
                ok ? "Done" : "Aborted",
                static_cast<unsigned long>(written),
                static_cast<unsigned long>(remainingTotal));
  setActivity(ok ? "上传完成" : "上传中断", false, ok ? 100 : 0);
  if (transferStateCb_) transferStateCb_(false);
  if (ok && sdChangedCb_) sdChangedCb_();

  if (!ok) {
    return sendJson(req, "500 Internal Server Error", "{\"ok\":false}");
  }
  char resp[96];
  snprintf(resp, sizeof(resp), "{\"ok\":true,\"written\":%lu}",
           static_cast<unsigned long>(written));
  return sendJson(req, "200 OK", resp);
}

esp_err_t WifiFileServer::handleApiMkdir(httpd_req_t* req) {
  const String rawPath = queryParam(req, "path");
  if (!library_.isMounted() || rawPath.isEmpty()) {
    return sendJson(req, "400 Bad Request", "{\"ok\":false}");
  }
  const String path = normalizePath(rawPath);
  library_.lock();
  const bool ok = SD.mkdir(path.c_str());
  library_.unlock();
  if (ok && sdChangedCb_) sdChangedCb_();
  return sendJson(req, ok ? "200 OK" : "500 Internal Server Error",
                  ok ? "{\"ok\":true}" : "{\"ok\":false}");
}

esp_err_t WifiFileServer::handleApiRename(httpd_req_t* req) {
  const String rawFrom = queryParam(req, "from");
  const String rawTo = queryParam(req, "to");
  if (!library_.isMounted() || rawFrom.isEmpty() || rawTo.isEmpty()) {
    return sendJson(req, "400 Bad Request", "{\"ok\":false}");
  }
  const String from = normalizePath(rawFrom);
  const String to = normalizePath(rawTo);
  if (beforeFileMutateCb_) beforeFileMutateCb_(from.c_str());
  const bool ok = library_.renamePath(from.c_str(), to.c_str());
  if (ok && sdChangedCb_) sdChangedCb_();
  return sendJson(req, ok ? "200 OK" : "500 Internal Server Error",
                  ok ? "{\"ok\":true}" : "{\"ok\":false}");
}

esp_err_t WifiFileServer::handleApiCopy(httpd_req_t* req) {
  const String rawFrom = queryParam(req, "from");
  const String rawTo = queryParam(req, "to");
  if (!library_.isMounted() || rawFrom.isEmpty() || rawTo.isEmpty()) {
    return sendJson(req, "400 Bad Request", "{\"ok\":false}");
  }
  const String from = normalizePath(rawFrom);
  const String to = normalizePath(rawTo);
  const bool ok = library_.copyPath(from.c_str(), to.c_str());
  if (ok && sdChangedCb_) sdChangedCb_();
  return sendJson(req, ok ? "200 OK" : "500 Internal Server Error",
                  ok ? "{\"ok\":true}" : "{\"ok\":false}");
}

esp_err_t WifiFileServer::handleApiDelete(httpd_req_t* req) {
  const String rawPath = queryParam(req, "path");
  if (!library_.isMounted() || rawPath.isEmpty()) {
    return sendJson(req, "400 Bad Request", "{\"ok\":false}");
  }
  const String path = normalizePath(rawPath);
  if (path == "/") {
    return sendJson(req, "403 Forbidden", "{\"ok\":false,\"error\":\"Cannot delete root\"}");
  }
  if (beforeFileMutateCb_) beforeFileMutateCb_(path.c_str());
  const bool ok = library_.deletePath(path.c_str());
  if (ok && sdChangedCb_) sdChangedCb_();
  setActivity(ok ? "已删除文件" : "删除失败", false, 0);
  return sendJson(req, ok ? "200 OK" : "500 Internal Server Error",
                  ok ? "{\"ok\":true}" : "{\"ok\":false}");
}

esp_err_t WifiFileServer::handleApiWifiConfig(httpd_req_t* req) {
  const String ssid = queryParam(req, "ssid");
  const String pass = queryParam(req, "pass");
  if (ssid.isEmpty()) {
    return sendJson(req, "400 Bad Request", "{\"ok\":false}");
  }
  addOrUpdateWifi(ssid, pass);
  pendingReconnect_ = true;
  reconnectAtMs_ = millis() + 900UL;
  return sendJson(req, "200 OK", "{\"ok\":true}");
}

bool WifiFileServer::startHttpServer() {
  stopHttpServer();

  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.server_port = 80;
  cfg.stack_size = 6144;
  cfg.task_priority = 3;
  cfg.core_id = 0;
  cfg.max_open_sockets = 7;
  cfg.lru_purge_enable = true;
  cfg.max_uri_handlers = 20;
  cfg.max_resp_headers = 10;
  cfg.max_uri_len = 1024;
  cfg.max_req_hdr_len = 2048;
  cfg.recv_wait_timeout = 8;
  cfg.send_wait_timeout = 8;
  cfg.keep_alive_enable = true;
  cfg.keep_alive_idle = 5;
  cfg.keep_alive_interval = 3;
  cfg.keep_alive_count = 2;
  cfg.uri_match_fn = httpd_uri_match_wildcard;

  const esp_err_t err = httpd_start(&httpd_, &cfg);
  if (err != ESP_OK || httpd_ == nullptr) {
    httpd_ = nullptr;
    Serial.printf("[WIFI] esp_http_server start FAILED (err=0x%x, freeHeap=%lu)\n",
                  static_cast<unsigned>(err),
                  static_cast<unsigned long>(ESP.getFreeHeap()));
    return false;
  }

  const httpd_uri_t routes[] = {
      {"/", HTTP_GET, onRootPage, this},
      {"/api/info", HTTP_GET, onApiInfo, this},
      {"/api/list", HTTP_GET, onApiList, this},
      {"/api/cover", HTTP_GET, onApiCover, this},
      {"/api/download", HTTP_GET, onApiDownload, this},
      {"/api/upload", HTTP_POST, onApiUpload, this},
      {"/api/mkdir", HTTP_POST, onApiMkdir, this},
      {"/api/rename", HTTP_POST, onApiRename, this},
      {"/api/copy", HTTP_POST, onApiCopy, this},
      {"/api/delete", HTTP_POST, onApiDelete, this},
      {"/api/wifi", HTTP_POST, onApiWifiConfig, this},
      {"/api/*", HTTP_OPTIONS, onOptions, this},
  };
  for (const auto& r : routes) {
    httpd_register_uri_handler(httpd_, &r);
  }

  Serial.printf("[WIFI] esp_http_server started on :80 (sockets=7, LRU=1, freeHeap=%lu)\n",
                static_cast<unsigned long>(ESP.getFreeHeap()));
  return true;
}

void WifiFileServer::stopHttpServer() {
  if (httpd_ != nullptr) {
    httpd_stop(httpd_);
    httpd_ = nullptr;
  }
}

bool WifiFileServer::startSta(int savedIndex) {
  if (savedCount_ == 0) {
    loadSavedWifis();
  }
  if (savedCount_ == 0) {
    snprintf(lastFailReason_, sizeof(lastFailReason_), "暂无已保存 Wi-Fi");
    setActivity(lastFailReason_, false, 0);
    return false;
  }

  int tryIdx = savedIndex;
  if (tryIdx < 0 || tryIdx >= static_cast<int>(savedCount_)) {
    tryIdx = 0;
  }

  // Already connected to the exact requested router & HTTP server healthy -> no teardown needed
  if (active_ && mode_ == WifiTransferMode::StaReady && httpd_ != nullptr &&
      WiFi.status() == WL_CONNECTED &&
      strcmp(ssidBuf_, savedWifis_[tryIdx].ssid) == 0 &&
      (savedIndex >= 0 || savedCount_ == 1)) {
    const String curIp = WiFi.localIP().toString();
    if (curIp.length() > 0 && curIp != "0.0.0.0") {
      portENTER_CRITICAL(&stateMux_);
      snprintf(ipBuf_, sizeof(ipBuf_), "%s", curIp.c_str());
      portEXIT_CRITICAL(&stateMux_);
    }
    return true;
  }

  if (active_) {
    stop();
    delay(80);
  }

  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname("Espune");
  WiFi.setAutoReconnect(true);
  // Required by ESP-IDF BLE + Wi-Fi software coexistence on shared 2.4GHz radio
  WiFi.setSleep(true);

  // Only scan if user didn't pick a specific SSID AND there are multiple saved routers
  if (savedIndex < 0 && savedCount_ > 1) {
    const int nScan = WiFi.scanNetworks(false, false, false, 150);
    if (nScan > 0) {
      for (uint8_t s = 0; s < savedCount_; ++s) {
        bool matched = false;
        for (int k = 0; k < nScan; ++k) {
          if (WiFi.SSID(k) == savedWifis_[s].ssid) {
            tryIdx = static_cast<int>(s);
            matched = true;
            break;
          }
        }
        if (matched) break;
      }
      WiFi.scanDelete();
    }
  }

  portENTER_CRITICAL(&stateMux_);
  mode_ = WifiTransferMode::ConnectingSta;
  snprintf(ssidBuf_, sizeof(ssidBuf_), "%s", savedWifis_[tryIdx].ssid);
  ipBuf_[0] = '\0';
  lastFailReason_[0] = '\0';
  portEXIT_CRITICAL(&stateMux_);
  setActivity("正在连接路由器...", false, 0);

  WiFi.begin(savedWifis_[tryIdx].ssid, savedWifis_[tryIdx].pass);
  const uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - t0) < 10000UL) {
    const wl_status_t st = WiFi.status();
    if (st == WL_NO_SSID_AVAIL && (millis() - t0) > 4000UL) break;
    if (st == WL_CONNECT_FAILED && (millis() - t0) > 4000UL) break;
    delay(60);
  }

  const wl_status_t finalSt = WiFi.status();
  if (finalSt != WL_CONNECTED) {
    if (finalSt == WL_NO_SSID_AVAIL) {
      snprintf(lastFailReason_, sizeof(lastFailReason_), "未找到2.4G信号");
    } else if (finalSt == WL_CONNECT_FAILED) {
      snprintf(lastFailReason_, sizeof(lastFailReason_), "密码错误或被拒");
    } else {
      snprintf(lastFailReason_, sizeof(lastFailReason_), "连接超时(需2.4G)");
    }
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    portENTER_CRITICAL(&stateMux_);
    mode_ = WifiTransferMode::Off;
    ssidBuf_[0] = '\0';
    ipBuf_[0] = '\0';
    portEXIT_CRITICAL(&stateMux_);
    active_ = false;
    setActivity(lastFailReason_, false, 0);
    Serial.printf("[WIFI] STA connect failed for \"%s\" (status=%d: %s)\n",
                  savedWifis_[tryIdx].ssid, static_cast<int>(finalSt), lastFailReason_);
    return false;
  }

  const String ipStr = WiFi.localIP().toString();
  portENTER_CRITICAL(&stateMux_);
  mode_ = WifiTransferMode::StaReady;
  snprintf(ipBuf_, sizeof(ipBuf_), "%s", ipStr.c_str());
  portEXIT_CRITICAL(&stateMux_);
  staLinkWasUp_ = true;

  Serial.printf("[WIFI] Connected STA \"%s\" -> http://%s (RSSI=%d dBm)\n",
                savedWifis_[tryIdx].ssid, ipStr.c_str(), WiFi.RSSI());

  mdnsStarted_ = MDNS.begin(kMdnsName);
  if (mdnsStarted_) {
    MDNS.addService("http", "tcp", 80);
  }

  if (!startHttpServer()) {
    snprintf(lastFailReason_, sizeof(lastFailReason_), "HTTP启动失败");
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    portENTER_CRITICAL(&stateMux_);
    mode_ = WifiTransferMode::Off;
    ssidBuf_[0] = '\0';
    ipBuf_[0] = '\0';
    portEXIT_CRITICAL(&stateMux_);
    active_ = false;
    return false;
  }

  active_ = true;
  pendingReconnect_ = false;
  setActivity("已连接局域网", false, 0);
  return true;
}

bool WifiFileServer::startAp() {
  if (active_) {
    stop();
    delay(80);
  }

  WiFi.mode(WIFI_AP);
  const IPAddress apIp(192, 168, 4, 1);
  const IPAddress apMask(255, 255, 255, 0);
  WiFi.softAPConfig(apIp, apIp, apMask);
  WiFi.softAP(kApSsid);
  delay(120);

  IPAddress actualIp = WiFi.softAPIP();
  if (actualIp == IPAddress(0, 0, 0, 0)) {
    actualIp = apIp;
  }

  const String ipStr = actualIp.toString();
  portENTER_CRITICAL(&stateMux_);
  mode_ = WifiTransferMode::ApReady;
  snprintf(ssidBuf_, sizeof(ssidBuf_), "%s", kApSsid);
  snprintf(ipBuf_, sizeof(ipBuf_), "%s", ipStr.c_str());
  lastFailReason_[0] = '\0';
  portEXIT_CRITICAL(&stateMux_);

  dnsStarted_ = dnsServer_.start(53, "*", actualIp);
  Serial.printf("[WIFI] Started AP \"%s\" -> http://%s (DNS=%d)\n",
                kApSsid, ipStr.c_str(), dnsStarted_ ? 1 : 0);

  mdnsStarted_ = MDNS.begin(kMdnsName);
  if (mdnsStarted_) {
    MDNS.addService("http", "tcp", 80);
  }

  if (!startHttpServer()) {
    stop();
    return false;
  }

  active_ = true;
  pendingReconnect_ = false;
  setActivity("热点已就绪", false, 0);
  return true;
}

bool WifiFileServer::start() {
  if (active_) return true;
  if (savedCount_ == 0) {
    loadSavedWifis();
  }
  if (savedCount_ > 0 && startSta(-1)) {
    return true;
  }
  return startAp();
}

void WifiFileServer::stop() {
  if (!active_ && httpd_ == nullptr) return;
  stopHttpServer();
  if (dnsStarted_) {
    dnsServer_.stop();
    dnsStarted_ = false;
  }
  if (mdnsStarted_) {
    MDNS.end();
    mdnsStarted_ = false;
  }
  WiFi.softAPdisconnect(true);
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  active_ = false;
  staLinkWasUp_ = false;
  portENTER_CRITICAL(&stateMux_);
  mode_ = WifiTransferMode::Off;
  ssidBuf_[0] = '\0';
  ipBuf_[0] = '\0';
  portEXIT_CRITICAL(&stateMux_);
  pendingReconnect_ = false;
  rxKBps_ = 0;
  txKBps_ = 0;
  setActivity("已关闭", false, 0);
  Serial.println("[WIFI] Stopped & radio powered off");
}

void WifiFileServer::poll() {
  if (!active_) return;
  const uint32_t now = millis();

  if (dnsStarted_) {
    dnsServer_.processNextRequest();
  }
  updateRates(now);

  // Auto-heal STA link if router temporarily drops connection under BLE+Wi-Fi coexistence
  if (mode_ == WifiTransferMode::StaReady && (now - lastLinkCheckMs_) >= 3500UL) {
    lastLinkCheckMs_ = now;
    const bool linked = (WiFi.status() == WL_CONNECTED);
    if (!linked) {
      if (staLinkWasUp_) {
        Serial.println("[WIFI] STA link dropped -> auto-reconnecting...");
        staLinkWasUp_ = false;
      }
      WiFi.reconnect();
    } else {
      const String curIp = WiFi.localIP().toString();
      bool ipChanged = false;
      if (curIp.length() > 0 && curIp != "0.0.0.0") {
        portENTER_CRITICAL(&stateMux_);
        if (strcmp(ipBuf_, curIp.c_str()) != 0) {
          snprintf(ipBuf_, sizeof(ipBuf_), "%s", curIp.c_str());
          ipChanged = true;
        }
        portEXIT_CRITICAL(&stateMux_);
      }
      if (!staLinkWasUp_ || ipChanged) {
        staLinkWasUp_ = true;
        Serial.printf("[WIFI] STA link recovered -> http://%s\n", curIp.c_str());
        if (linkChangedCb_) linkChangedCb_();
      }
    }
  }

  if (pendingReconnect_ && now >= reconnectAtMs_) {
    pendingReconnect_ = false;
    stop();
    delay(100);
    start();
    if (linkChangedCb_) linkChangedCb_();
  }
}

WifiTransferView WifiFileServer::view() const {
  WifiTransferView v{};
  portENTER_CRITICAL(&stateMux_);
  v.mode = mode_;
  snprintf(v.ssid, sizeof(v.ssid), "%s", ssidBuf_);
  snprintf(v.ip, sizeof(v.ip), "%s", ipBuf_);
  snprintf(v.activity, sizeof(v.activity), "%s", activityBuf_);
  v.uploadPct = uploadPct_;
  v.busy = busy_;
  portEXIT_CRITICAL(&stateMux_);
  snprintf(v.mdnsHost, sizeof(v.mdnsHost), "%s.local", kMdnsName);
  v.rxKBps = rxKBps_;
  v.txKBps = txKBps_;
  return v;
}
