(function () {
  'use strict';

  const NUS_SERVICE = '6e400001-b5a3-f393-e0a9-e50e24dcca9e';
  const NUS_RX_CHAR = '6e400002-b5a3-f393-e0a9-e50e24dcca9e';
  const NUS_TX_CHAR = '6e400003-b5a3-f393-e0a9-e50e24dcca9e';

  const FX_NAMES = ['原声', '醇厚低音', 'Livehouse', '空间 3D'];
  const FX_CURVES = [
    { label: '原声 · 平直直出', line: 'M0,44 C100,44 300,44 400,44' },
    { label: '醇厚低音 · 55Hz深潜 + 280Hz去闷', line: 'M0,18 C45,14 85,20 125,58 C170,66 235,44 295,34 C340,28 375,26 400,24' },
    { label: 'Livehouse · 近场混响 + 人声通透', line: 'M0,38 C60,36 120,40 190,34 C250,28 320,32 400,36' },
    { label: '空间 3D · 声场拓宽 + 空气感', line: 'M0,26 C60,22 115,48 185,36 C245,26 320,22 400,20' },
  ];
  const MODE_NAMES = ['列表循环', '单曲循环', '随机播放'];
  const CACHE_KEY = 'espune_global_index_v1';
  const WIFI_BASE_KEY = 'espune_wifi_base_v1';
  const ACTIVE_TAB_KEY = 'espune_active_tab_v1';
  const CLIENT_NAME_KEY = 'espune_client_name_v1';

  const $ = (id) => document.getElementById(id);

  const state = {
    device: null,
    rxChar: null,
    txChar: null,
    connected: false,
    authorized: false,
    manualDisconnect: false,
    reconnectAttempts: 0,
    rxBuffer: '',
    writeQueue: Promise.resolve(),
    wifiQueue: Promise.resolve(),
    bleFileOpQueue: Promise.resolve(),

    playing: false,
    volume: 65,
    fx: 3,
    mode: 0,
    brightness: 100,
    mask: 63,
    posMs: 0,
    durMs: 0,
    trackIdx: 0,
    trackCount: 0,
    sampleRate: 44100,
    bitrate: 0,
    trackPath: '',
    trackTitle: '',

    draggingSeek: false,
    draggingVol: false,
    draggingBri: false,
    draggingMask: false,

    activeMobileTab: 'player',
    activeWorkTab: 'search',
    codecFilter: 'ALL',

    currentDir: '/',
    dirItems: [],
    dirSelected: new Set(),
    loadingDir: false,

    allTracks: [],
    indexing: false,

    wifiBase: '',
    wifiDir: '/',
    wifiItems: [],
    wifiSelected: new Set(),
    wifiOnline: false,
    lastWifiCoverFailMs: 0,
    clientName: '',

    coverCache: new Map(),
    coverRx: null,
  };

  function wifiFetch(url, options = {}, timeoutMs = 8000) {
    const task = async () => {
      const ac = new AbortController();
      const timer = setTimeout(() => ac.abort(), timeoutMs);
      const userSig = options && options.signal;
      if (userSig) {
        if (userSig.aborted) ac.abort();
        else userSig.addEventListener('abort', () => ac.abort(), { once: true });
      }
      try {
        return await fetch(url, { ...options, signal: ac.signal });
      } finally {
        clearTimeout(timer);
      }
    };
    const p = state.wifiQueue.then(task, task);
    state.wifiQueue = p.catch(() => {});
    return p;
  }

  let netResetTimer = null;
  function fmtNetRate(kbps) {
    const val = Math.max(0, kbps || 0);
    if (val >= 1024) return `${(val / 1024).toFixed(1)} MB/s`;
    return `${Math.round(val)} KB/s`;
  }

  function updateNetBadgeVisibility() {
    const show = Boolean(state.authorized || state.wifiOnline);
    [$('deskNetBadge'), $('mobNetBadge')].forEach((b) => {
      if (b) b.classList.toggle('visible', show);
    });
    const remoteBtn = $('wifiRemoteToggleBtn');
    if (remoteBtn) {
      remoteBtn.style.display = state.authorized ? 'inline-flex' : 'none';
      remoteBtn.textContent = state.wifiOnline ? '关闭设备 Wi-Fi' : '蓝牙开启 Wi-Fi';
      remoteBtn.classList.toggle('danger', state.wifiOnline);
    }
  }

  // dir: 'down' (uploading into ESP32 -> ↓ lights up) | 'up' (reading from ESP32 -> ↑ lights up) | 'idle'
  function setNetRateUi(dir, kbps) {
    const badges = [$('deskNetBadge'), $('mobNetBadge')];
    const labels = [$('deskNetRate'), $('mobNetRate')];
    const val = Math.max(0, kbps || 0);

    updateNetBadgeVisibility();
    badges.forEach((b) => {
      if (!b) return;
      b.classList.remove('rx-active', 'tx-active');
      if (dir === 'down' && val > 0) b.classList.add('rx-active');
      else if (dir === 'up' && val > 0) b.classList.add('tx-active');
    });
    labels.forEach((l) => {
      if (l) l.textContent = fmtNetRate(val);
    });

    clearTimeout(netResetTimer);
    if (dir !== 'idle' && val > 0) {
      netResetTimer = setTimeout(() => setNetRateUi('idle', 0), 1400);
    }
  }

  let toastTimer = null;
  function showToast(msg) {
    const el = $('toast');
    el.textContent = msg;
    el.classList.add('show');
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => el.classList.remove('show'), 2100);
  }

  function setBanner(msg, type = '') {
    const el = $('infoBanner');
    if (!msg) {
      el.className = 'banner';
      el.textContent = '';
      return;
    }
    el.textContent = msg;
    el.className = 'banner show' + (type ? ' ' + type : '');
  }

  function setWifiHint(msg, type = '') {
    const el = $('wifiHint');
    if (!el) return;
    if (!msg) {
      el.className = 'banner';
      el.textContent = '';
      return;
    }
    el.textContent = msg;
    el.className = 'banner show' + (type ? ' ' + type : '');
  }

  function setSliderFill(input) {
    const min = parseFloat(input.min || '0');
    const max = parseFloat(input.max || '100');
    const val = parseFloat(input.value || '0');
    const pct = max > min ? ((val - min) / (max - min)) * 100 : 0;
    input.style.setProperty('--fill', `${Math.max(0, Math.min(100, pct))}%`);
  }

  function fmtTime(ms) {
    const totalSec = Math.max(0, Math.floor(ms / 1000));
    const m = Math.floor(totalSec / 60);
    const s = totalSec % 60;
    return `${String(m).padStart(2, '0')}:${String(s).padStart(2, '0')}`;
  }

  function parentDirOf(path) {
    if (!path || path === '/') return '/';
    const clean = path.endsWith('/') && path.length > 1 ? path.slice(0, -1) : path;
    const idx = clean.lastIndexOf('/');
    return idx <= 0 ? '/' : clean.slice(0, idx);
  }

  function isWideViewport() {
    return window.matchMedia('(min-width: 760px)').matches;
  }

  function checkBluetoothSupport() {
    if (!navigator.bluetooth) {
      const isIOS = /iPhone|iPad|iPod/i.test(navigator.userAgent);
      if (isIOS) {
        setBanner(
          '当前是 iOS Safari（未开放网页蓝牙）。请在 App Store 安装免费 Bluefy 浏览器打开本页即可直连 Espune。',
          'warn'
        );
      } else if (location.protocol !== 'https:' && location.hostname !== 'localhost' && location.hostname !== '127.0.0.1') {
        setBanner('网页蓝牙需要在 HTTPS 或 localhost 环境下打开，请通过 GitHub Pages HTTPS 访问。', 'warn');
      } else {
        setBanner('当前浏览器不支持 Web Bluetooth，请使用 Android Chrome / Edge 或 iOS Bluefy。', 'warn');
      }
      return false;
    }
    return true;
  }

  function loadCachedIndex() {
    try {
      const raw = localStorage.getItem(CACHE_KEY);
      if (!raw) return;
      const parsed = JSON.parse(raw);
      if (Array.isArray(parsed) && parsed.length > 0) {
        state.allTracks = parsed.map((t) => ({
          ...t,
          searchIdx: window.EspunePinyin.buildSearchIndex(t.title),
        }));
        $('indexStats').textContent = `已缓存 ${state.allTracks.length} 首歌曲（点击可重新同步）`;
        $('sideTrackCount').textContent = `${state.allTracks.length} 首`;
        renderSearchResults();
      }
    } catch (_) {
      // ignore
    }
  }

  function saveCachedIndex() {
    try {
      const slim = state.allTracks.map(({ path, title, codec }) => ({ path, title, codec }));
      localStorage.setItem(CACHE_KEY, JSON.stringify(slim));
    } catch (_) {
      // ignore
    }
  }

  function detectDefaultClientName() {
    const ua = navigator.userAgent || '';
    let os = '设备';
    if (/iPhone/i.test(ua)) os = 'iPhone';
    else if (/iPad/i.test(ua)) os = 'iPad';
    else if (/Android/i.test(ua)) os = 'Android';
    else if (/Windows/i.test(ua)) os = 'Windows';
    else if (/Macintosh|Mac OS/i.test(ua)) os = 'Mac';
    else if (/Linux/i.test(ua)) os = 'Linux';

    let browser = '';
    if (/Bluefy/i.test(ua)) browser = 'Bluefy';
    else if (/Edg\//i.test(ua)) browser = 'Edge';
    else if (/Chrome\//i.test(ua)) browser = 'Chrome';
    return browser ? `${os} ${browser}` : os;
  }

  function getClientName() {
    const saved = (localStorage.getItem(CLIENT_NAME_KEY) || '').trim();
    if (saved) return saved;
    return state.clientName || detectDefaultClientName();
  }

  function sendHelloName(forceCustom = false) {
    if (!state.connected || !state.rxChar) return;
    const custom = (localStorage.getItem(CLIENT_NAME_KEY) || '').trim();
    if (forceCustom || custom) {
      const val = (custom || getClientName()).replace(/[\r\n|]/g, ' ').trim();
      if (val) sendCmd('SETNAME:' + val);
      return;
    }
    // Fallback only if ESP32 cannot read peer's real OS Bluetooth GAP name (0x2A00)
    const fallback = getClientName().replace(/[\r\n|]/g, ' ').trim();
    if (fallback) sendCmd('HELLO:' + fallback);
  }

  async function initClientName() {
    const saved = (localStorage.getItem(CLIENT_NAME_KEY) || '').trim();
    state.clientName = saved || detectDefaultClientName();
    const inp = $('clientNameInput');
    if (inp) inp.value = state.clientName;

    if (!saved && navigator.userAgentData && typeof navigator.userAgentData.getHighEntropyValues === 'function') {
      try {
        const info = await navigator.userAgentData.getHighEntropyValues(['model', 'platform']);
        const model = (info && info.model ? String(info.model).trim() : '');
        if (model) {
          state.clientName = model;
          if (inp && !localStorage.getItem(CLIENT_NAME_KEY)) inp.value = state.clientName;
          sendHelloName();
        }
      } catch (_) {
        // ignore unsupported browser hint
      }
    }
  }

  function sendCmd(cmd) {
    if (!state.rxChar || !state.connected) return Promise.resolve();
    const bytes = new TextEncoder().encode(cmd + '\n');
    // Chunk at 20 bytes (guaranteed safe for default BLE ATT_MTU=23 on all OSes/browsers!)
    state.writeQueue = state.writeQueue
      .then(async () => {
        for (let off = 0; off < bytes.length; off += 20) {
          const slice = bytes.slice(off, off + 20);
          if (state.rxChar.writeValueWithoutResponse) {
            await state.rxChar.writeValueWithoutResponse(slice);
          } else {
            await state.rxChar.writeValue(slice);
          }
          if (off + 20 < bytes.length) {
            await new Promise((r) => setTimeout(r, 12));
          }
        }
      })
      .catch((err) => console.warn('[BLE write]', err));
    return state.writeQueue;
  }

  function updateConnectButton() {
    const btns = [$('connectBtn'), $('deskConnectBtn')];
    const lbls = [$('connectLabel'), $('deskConnectLabel')];
    const subs = [$('subStatus'), $('deskSubStatus')];

    btns.forEach((b) => b && b.classList.remove('connected', 'pending'));

    if (!state.connected) {
      lbls.forEach((l) => l && (l.textContent = '连接蓝牙'));
      subs.forEach((s) => s && (s.textContent = 'HiFi 蓝牙控制台'));
    } else if (!state.authorized) {
      btns.forEach((b) => b && b.classList.add('pending'));
      lbls.forEach((l) => l && (l.textContent = '等待确认'));
      subs.forEach((s) => s && (s.textContent = '请在 Espune 屏幕上点允许'));
    } else {
      btns.forEach((b) => b && b.classList.add('connected'));
      lbls.forEach((l) => l && (l.textContent = '已连接'));
      subs.forEach((s) => s && (s.textContent = 'Espune 已授权遥控'));
    }
    updateNetBadgeVisibility();
  }

  async function attachDevice(device, silent = false) {
    if (state.device && state.device !== device) {
      state.device.removeEventListener('gattserverdisconnected', onDisconnected);
    }
    device.removeEventListener('gattserverdisconnected', onDisconnected);
    device.addEventListener('gattserverdisconnected', onDisconnected);
    state.device = device;
    state.manualDisconnect = false;

    if (!silent) setBanner('正在建立 BLE 连接…');
    const server = await device.gatt.connect();
    const service = await server.getPrimaryService(NUS_SERVICE);
    state.rxChar = await service.getCharacteristic(NUS_RX_CHAR);
    state.txChar = await service.getCharacteristic(NUS_TX_CHAR);

    await state.txChar.startNotifications();
    state.txChar.removeEventListener('characteristicvaluechanged', onBleNotify);
    state.txChar.addEventListener('characteristicvaluechanged', onBleNotify);

    state.connected = true;
    state.authorized = false;
    state.reconnectAttempts = 0;
    state.rxBuffer = '';
    updateConnectButton();
    if (!silent) {
      setBanner('已连上 Espune！请在播放器屏幕上选择「允许」并短按确认。', 'warn');
    }

    setTimeout(() => {
      sendCmd('SYNC');
    }, 60);
    setTimeout(() => {
      if (state.connected && !state.authorized) {
        sendCmd('SYNC');
      }
      // Send fallback name after ESP32 finishes reading real BLE GAP 0x2A00 name
      sendHelloName(false);
    }, 900);
  }

  let autoReconnectAc = null;

  async function tryAutoReconnect() {
    if (!navigator.bluetooth || typeof navigator.bluetooth.getDevices !== 'function') return;
    try {
      const devices = await navigator.bluetooth.getDevices();
      const target = devices.find((d) => d.name && d.name.startsWith('Espune')) || devices[0];
      if (!target) return;

      setBanner('正在自动重连上次的 Espune…');
      try {
        await attachDevice(target, true);
        return;
      } catch (_) {
        if (typeof target.watchAdvertisements === 'function') {
          autoReconnectAc = new AbortController();
          const ac = autoReconnectAc;
          const timer = setTimeout(() => ac.abort(), 3500);
          target.addEventListener(
            'advertisementreceived',
            async () => {
              clearTimeout(timer);
              ac.abort();
              try {
                await attachDevice(target, true);
              } catch (__) {
                setBanner('');
              }
            },
            { once: true }
          );
          await target.watchAdvertisements({ signal: ac.signal });
        } else {
          setBanner('');
        }
      }
    } catch (_) {
      setBanner('');
    } finally {
      autoReconnectAc = null;
    }
  }

  async function connectBle() {
    if (!checkBluetoothSupport()) return;

    // Cancel any in-flight auto-reconnect scan so Chrome's BLE picker gets exclusive adapter access
    if (autoReconnectAc) {
      autoReconnectAc.abort();
      autoReconnectAc = null;
    }

    if (state.connected && state.device && state.device.gatt.connected) {
      state.manualDisconnect = true;
      state.device.gatt.disconnect();
      showToast('已断开蓝牙连接');
      return;
    }

    try {
      setBanner('正在搜索 Espune 蓝牙设备…');
      const device = await navigator.bluetooth.requestDevice({
        filters: [{ namePrefix: 'Espune' }, { services: [NUS_SERVICE] }],
        optionalServices: [NUS_SERVICE],
      });
      await attachDevice(device, false);
    } catch (err) {
      if (err && err.name === 'NotFoundError') {
        setBanner('');
      } else {
        setBanner('连接失败：' + (err.message || err), 'error');
      }
    }
  }

  let reconnectTimer = null;
  function onDisconnected() {
    state.connected = false;
    state.authorized = false;
    state.rxChar = null;
    state.txChar = null;
    state.indexing = false;
    state.coverRx = null;
    setNetRateUi('idle', 0);
    updateConnectButton();

    if (state.manualDisconnect || !state.device) {
      setBanner('蓝牙已断开，点击「连接蓝牙」可重新连接。');
      return;
    }
    if (state.reconnectAttempts < 5) {
      state.reconnectAttempts++;
      const waitMs = Math.min(6000, 1500 * state.reconnectAttempts);
      setBanner(`蓝牙连接波动，${(waitMs / 1000).toFixed(1)} 秒后自动静默重连 (${state.reconnectAttempts}/5)…`, 'warn');
      clearTimeout(reconnectTimer);
      reconnectTimer = setTimeout(async () => {
        if (state.connected || state.manualDisconnect || !state.device) return;
        try {
          await attachDevice(state.device, true);
        } catch (_) {
          onDisconnected();
        }
      }, waitMs);
    } else {
      setBanner('蓝牙已断开，点击「连接蓝牙」可重新连接。');
    }
  }

  const textDecoder = new TextDecoder('utf-8');
  function onBleNotify(event) {
    const chunk = textDecoder.decode(event.target.value, { stream: true });
    state.rxBuffer += chunk;

    let nl;
    while ((nl = state.rxBuffer.indexOf('\n')) >= 0) {
      const line = state.rxBuffer.slice(0, nl).replace(/\r$/, '');
      state.rxBuffer = state.rxBuffer.slice(nl + 1);
      if (line.length > 0) handleBleLine(line);
    }
  }

  function onAuthorizedReady() {
    if (state.authorized) return;
    state.authorized = true;
    updateConnectButton();
    setBanner('');
    showToast('Espune 已连接');
    setTimeout(() => sendHelloName(false), 1100);
    requestDir('/');
    if (state.allTracks.length === 0) {
      requestGlobalIndex();
    }
  }

  function handleBleLine(line) {
    const parts = line.split('|');
    const tag = parts[0];

    if (tag === 'AUTH') {
      const status = parts[1];
      if (status === 'WAIT') {
        state.authorized = false;
        updateConnectButton();
        setBanner('请在 Espune 播放器屏幕上选择「允许」并短按旋钮确认连接。', 'warn');
      } else if (status === 'OK') {
        onAuthorizedReady();
      } else if (status === 'DENY') {
        state.authorized = false;
        updateConnectButton();
        setBanner('播放器端已拒绝此次蓝牙连接请求。', 'error');
      }
      return;
    }

    if (tag === 'S' && parts.length >= 15) {
      onAuthorizedReady();
      const prevPath = state.trackPath;
      state.playing = parts[1] === '1';
      state.volume = parseInt(parts[2], 10) || 0;
      state.fx = parseInt(parts[3], 10) || 0;
      state.mode = parseInt(parts[4], 10) || 0;
      state.brightness = parseInt(parts[5], 10) || 100;
      state.mask = parseInt(parts[6], 10) || 63;
      state.posMs = parseInt(parts[7], 10) || 0;
      state.durMs = parseInt(parts[8], 10) || 0;
      state.trackIdx = parseInt(parts[9], 10) || 0;
      state.trackCount = parseInt(parts[10], 10) || 0;
      state.sampleRate = parseInt(parts[11], 10) || 44100;
      state.bitrate = parseInt(parts[12], 10) || 0;
      state.trackPath = parts[13] || '';
      state.trackTitle = parts.slice(14).join('|') || '未选择歌曲';
      renderPlayerState();
      if (prevPath !== state.trackPath) {
        loadCoverForTrack(state.trackPath);
        renderSearchResults();
        renderDirList();
      }
      return;
    }

    if (tag === 'COV') {
      handleBleCoverLine(parts);
      return;
    }

    if (tag === 'L') {
      const sub = parts[1];
      if (sub === 'START') {
        state.currentDir = parts[2] || '/';
        state.dirItems = [];
        state.dirSelected.clear();
        updateDirBatchUi();
        state.loadingDir = true;
        renderBreadcrumb();
        $('dirList').innerHTML = '<div class="empty-state">正在读取目录…</div>';
      } else if (sub === 'D') {
        state.dirItems.push({ isDir: true, path: parts[2], name: parts[3] || '' });
      } else if (sub === 'F') {
        state.dirItems.push({
          isDir: false,
          path: parts[2],
          name: parts[3] || '',
          codec: parts[4] || 'AUDIO',
        });
      } else if (sub === 'END') {
        state.loadingDir = false;
        state.dirItems.sort((a, b) => {
          if (a.isDir !== b.isDir) return a.isDir ? -1 : 1;
          return a.name.localeCompare(b.name, 'zh-CN');
        });
        renderDirList();
      }
      return;
    }

    if (tag === 'I') {
      const sub = parts[1];
      if (sub === 'START') {
        state.allTracks = [];
        state.indexing = true;
        $('indexStats').textContent = '正在扫描 TF 卡全库…';
      } else if (sub === 'T') {
        const path = parts[2] || '';
        const title = parts[3] || '';
        const codec = parts[4] || 'AUDIO';
        state.allTracks.push({
          path,
          title,
          codec,
          searchIdx: window.EspunePinyin.buildSearchIndex(title),
        });
        if (state.allTracks.length % 12 === 0) {
          $('indexStats').textContent = `正在同步全卡曲库… 已收录 ${state.allTracks.length} 首`;
          $('sideTrackCount').textContent = `${state.allTracks.length} 首`;
        }
      } else if (sub === 'END') {
        state.indexing = false;
        saveCachedIndex();
        $('indexStats').textContent = `共收录 ${state.allTracks.length} 首歌曲 · 支持拼音首字母与模糊搜索`;
        $('sideTrackCount').textContent = `${state.allTracks.length} 首`;
        renderSearchResults();
        showToast(`曲库索引同步完成 (${state.allTracks.length} 首)`);
      }
      return;
    }

    if (tag === 'HELLO' && parts[1] === 'OK') {
      const ackName = parts.slice(2).join('|');
      if (ackName) state.bleNameAcked = ackName;
      return;
    }

    if (tag === 'DEL' || tag === 'REN' || tag === 'CP') {
      const ok = parts[1] === 'OK';
      const targetPath = parts.slice(2).join('|');
      if (bleFileOpResolver) {
        const resolve = bleFileOpResolver;
        bleFileOpResolver = null;
        resolve(ok);
      }
      if (tag === 'DEL' && ok && targetPath) {
        state.allTracks = state.allTracks.filter(
          (t) => t.path !== targetPath && !t.path.startsWith(targetPath + '/')
        );
        saveCachedIndex();
        $('sideTrackCount').textContent = `${state.allTracks.length} 首`;
      }
      return;
    }

    if (tag === 'WIFI') {
      const sub = parts[1];
      if (sub === 'SAVED') {
        const savedName = parts[2] || '';
        showToast(`已通过蓝牙保存 Wi-Fi: ${savedName}`);
        setWifiHint(
          `已通过蓝牙保存「${savedName}」！现在点击「开启传歌」或在 ESP32「Wi-Fi 管理」中点选该路由器即可连接。`
        );
      } else if (sub === 'STARTING') {
        showToast('ESP32 正在连接 Wi-Fi…');
        setWifiHint('ESP32 正在连接已保存路由器，连接成功后将自动回传局域网 IP…');
      } else if (sub === 'IP') {
        const ip = (parts[2] || '').trim();
        if (ip && ip !== '0.0.0.0') {
          const url = 'http://' + ip;
          state.wifiBase = url;
          state.wifiOnline = true;
          const inp = $('wifiBaseInput');
          if (inp) inp.value = url;
          localStorage.setItem(WIFI_BASE_KEY, url);
          updateNetBadgeVisibility();
          setWifiHint(`已同步 ESP32 Wi-Fi 地址：${url}（封面与传歌已自动优先走 Wi-Fi）`);
          showToast(`Wi-Fi 已就绪: ${ip}`);
          if (typeof window.__espuneLoadWifi === 'function') {
            window.__espuneLoadWifi('/');
          }
          if (state.trackPath && !state.coverCache.has(state.trackPath)) {
            loadCoverForTrack(state.trackPath);
          }
        }
      } else if (sub === 'OFF') {
        state.wifiOnline = false;
        $('wifiStoragePill').textContent = '已关闭';
        setWifiHint('ESP32 Wi-Fi 已关闭（省电模式）。可随时点击「蓝牙开启 Wi-Fi」重新开启。');
        updateNetBadgeVisibility();
      }
    }
  }

  function applyCoverImage(url) {
    const img = $('coverImg');
    const stage = $('orbBadge');
    if (!img) return;
    if (url) {
      img.src = url;
      img.classList.add('loaded');
      if (stage) stage.classList.add('has-cover');
    } else {
      img.classList.remove('loaded');
      img.removeAttribute('src');
      if (stage) stage.classList.remove('has-cover');
    }
  }

  function base64ToBytes(b64) {
    const bin = atob(b64);
    const out = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) {
      out[i] = bin.charCodeAt(i);
    }
    return out;
  }

  function rgb565ToDataUrl(bytes, size = 80) {
    const canvas = document.createElement('canvas');
    canvas.width = size;
    canvas.height = size;
    const ctx = canvas.getContext('2d');
    const imgData = ctx.createImageData(size, size);
    const dst = imgData.data;
    const pixels = Math.min(size * size, Math.floor(bytes.length / 2));
    for (let i = 0; i < pixels; i++) {
      const c = bytes[i * 2] | (bytes[i * 2 + 1] << 8);
      dst[i * 4] = Math.round(((c >> 11) & 0x1f) * 255 / 31);
      dst[i * 4 + 1] = Math.round(((c >> 5) & 0x3f) * 255 / 63);
      dst[i * 4 + 2] = Math.round((c & 0x1f) * 255 / 31);
      dst[i * 4 + 3] = 255;
    }
    ctx.putImageData(imgData, 0, 0);
    return canvas.toDataURL('image/jpeg', 0.92);
  }

  function handleBleCoverLine(parts) {
    const sub = parts[1];
    if (sub === 'NONE') {
      const path = parts.slice(2).join('|');
      state.coverRx = null;
      setNetRateUi('idle', 0);
      if (path) state.coverCache.set(path, { status: 'none', url: '' });
      if (!path || path === state.trackPath) applyCoverImage('');
      return;
    }
    if (sub === 'START') {
      const mime = parts[2] || 'image/jpeg';
      const totalBytes = parseInt(parts[3], 10) || 0;
      const path = parts.slice(4).join('|');
      state.coverRx = {
        path,
        mime,
        totalBytes,
        chunks: [],
        receivedBytes: 0,
        lastTick: Date.now(),
        lastBytes: 0,
      };
      return;
    }
    if (sub === 'D' && state.coverRx) {
      const b64 = parts[2] || '';
      if (!b64) return;
      state.coverRx.chunks.push(b64);
      state.coverRx.receivedBytes += Math.floor((b64.length * 3) / 4);
      const now = Date.now();
      if (now - state.coverRx.lastTick >= 220) {
        const kbps =
          ((state.coverRx.receivedBytes - state.coverRx.lastBytes) / 1024) /
          ((now - state.coverRx.lastTick) / 1000);
        setNetRateUi('up', Math.max(1, kbps));
        state.coverRx.lastTick = now;
        state.coverRx.lastBytes = state.coverRx.receivedBytes;
      }
      return;
    }
    if (sub === 'END' && state.coverRx) {
      const rx = state.coverRx;
      state.coverRx = null;
      setNetRateUi('idle', 0);
      try {
        const bytes = base64ToBytes(rx.chunks.join(''));
        let url = '';
        if (rx.mime === 'image/x-rgb565-80') {
          url = rgb565ToDataUrl(bytes, 80);
        } else {
          url = URL.createObjectURL(new Blob([bytes], { type: rx.mime || 'image/jpeg' }));
        }
        if (rx.path) state.coverCache.set(rx.path, { status: 'ok', url });
        if (rx.path === state.trackPath) {
          applyCoverImage(url);
        }
      } catch (err) {
        console.warn('[BLE cover decode]', err);
      }
    }
  }

  async function fetchCoverViaWifi(path) {
    if (!state.wifiBase) return { status: 'unavailable' };
    if (location.protocol === 'https:' && /^http:\/\//i.test(state.wifiBase)) {
      return { status: 'unavailable' };
    }
    try {
      const res = await wifiFetch(
        `${state.wifiBase}/api/cover?path=${encodeURIComponent(path)}`,
        {},
        15000
      );
      if (res.status === 404) return { status: 'none' };
      if (!res.ok) return { status: 'unavailable' };

      const mime = res.headers.get('content-type') || 'image/jpeg';
      if (res.body && typeof res.body.getReader === 'function') {
        const reader = res.body.getReader();
        const chunks = [];
        let received = 0;
        let lastTick = Date.now();
        let lastBytes = 0;
        while (true) {
          const { done, value } = await reader.read();
          if (done) break;
          chunks.push(value);
          received += value.byteLength;
          const now = Date.now();
          if (now - lastTick >= 180) {
            const kbps = ((received - lastBytes) / 1024) / ((now - lastTick) / 1000);
            setNetRateUi('up', Math.max(1, kbps));
            lastTick = now;
            lastBytes = received;
          }
        }
        setNetRateUi('idle', 0);
        const url = URL.createObjectURL(new Blob(chunks, { type: mime }));
        return { status: 'ok', url };
      }
      const blob = await res.blob();
      return { status: 'ok', url: URL.createObjectURL(blob) };
    } catch (_) {
      setNetRateUi('idle', 0);
      return { status: 'unavailable' };
    }
  }

  async function loadCoverForTrack(path) {
    if (!path) {
      applyCoverImage('');
      return;
    }
    const cached = state.coverCache.get(path);
    if (cached) {
      applyCoverImage(cached.status === 'ok' ? cached.url : '');
      return;
    }

    // Clear stale cover while fetching the new track's cover
    applyCoverImage('');

    // 1. Dynamic Priority: Prefer Wi-Fi if Wi-Fi is online or recently reachable
    const canTryWifi =
      Boolean(state.wifiBase) &&
      !(location.protocol === 'https:' && /^http:\/\//i.test(state.wifiBase)) &&
      (state.wifiOnline || (Date.now() - state.lastWifiCoverFailMs) > 15000);

    if (canTryWifi) {
      const wifiRes = await fetchCoverViaWifi(path);
      if (wifiRes.status === 'ok') {
        state.wifiOnline = true;
        state.coverCache.set(path, { status: 'ok', url: wifiRes.url });
        if (state.trackPath === path) applyCoverImage(wifiRes.url);
        return;
      }
      if (wifiRes.status === 'none') {
        state.wifiOnline = true;
        state.coverCache.set(path, { status: 'none', url: '' });
        return;
      }
      // Wi-Fi unreachable -> mark offline and fall back to BLE
      state.wifiOnline = false;
      state.lastWifiCoverFailMs = Date.now();
    }

    // 2. Fallback: Fetch over Bluetooth (BLE) when Wi-Fi is unavailable
    if (state.authorized && state.trackPath === path) {
      sendCmd('COVER:' + path);
    }
  }

  function renderPlayerState() {
    $('trackTitle').textContent = state.trackTitle || '未选择歌曲';
    const folder = state.trackPath ? parentDirOf(state.trackPath) : '';
    $('trackFolder').textContent = folder ? `目录: ${folder}` : '从曲库或搜索中点选歌曲';

    const srK = (state.sampleRate / 1000).toFixed(1).replace(/\.0$/, '');
    const ext = state.trackPath ? state.trackPath.split('.').pop().toUpperCase() : 'HIFI';
    $('codecPill').textContent = `${ext} · ${srK}kHz`;
    const fxName = FX_NAMES[state.fx] || '原声';
    const modeName = MODE_NAMES[state.mode] || '列表循环';
    $('fxPill').textContent = fxName;
    $('sideFxName').textContent = fxName;
    $('sideModeName').textContent = modeName;
    $('idxPill').textContent = state.trackCount > 0 ? `${state.trackIdx + 1} / ${state.trackCount}` : '0 / 0';

    $('orbBadge').classList.toggle('playing', state.playing);
    $('playIcon').innerHTML = state.playing
      ? '<rect x="6" y="5" width="4" height="14" rx="1"></rect><rect x="14" y="5" width="4" height="14" rx="1"></rect>'
      : '<path d="M8 5v14l11-7z"></path>';

    $('modeBtn').classList.toggle('active', state.mode !== 0);
    $('modeBtn').title = modeName;

    if (!state.draggingSeek) {
      const durSec = Math.max(1, Math.floor(state.durMs / 1000));
      const posSec = Math.min(durSec, Math.floor(state.posMs / 1000));
      const sl = $('seekSlider');
      sl.max = String(durSec);
      sl.value = String(posSec);
      setSliderFill(sl);
      $('curTime').textContent = fmtTime(state.posMs);
      $('totTime').textContent = fmtTime(state.durMs);
    }

    if (!state.draggingVol) {
      const sl = $('volSlider');
      sl.value = String(state.volume);
      setSliderFill(sl);
      $('volVal').textContent = `${state.volume}%`;
    }

    if (!state.draggingBri) {
      const sl = $('briSlider');
      sl.value = String(state.brightness);
      setSliderFill(sl);
      $('briVal').textContent = `${state.brightness}%`;
    }

    if (!state.draggingMask) {
      const sl = $('maskSlider');
      sl.value = String(state.mask);
      setSliderFill(sl);
      $('maskVal').textContent = `${state.mask}%`;
    }

    document.querySelectorAll('.fx-card').forEach((card) => {
      card.classList.toggle('active', parseInt(card.dataset.fx, 10) === state.fx);
    });

    const curve = FX_CURVES[state.fx] || FX_CURVES[0];
    $('eqCurveLabel').textContent = curve.label;
    $('eqLine').setAttribute('d', curve.line);
    $('eqArea').setAttribute('d', `${curve.line} L400,84 L0,84 Z`);
  }

  function requestDir(dirPath) {
    if (!state.authorized) return;
    sendCmd('LS:' + (dirPath || '/'));
  }

  function requestGlobalIndex() {
    if (!state.authorized) {
      showToast('请先连接并在播放器上确认蓝牙');
      return;
    }
    if (state.indexing) return;
    sendCmd('IDX');
  }

  function renderBreadcrumb() {
    const wrap = $('breadcrumb');
    wrap.innerHTML = '';
    const segs = state.currentDir.split('/').filter(Boolean);
    const crumbs = [{ label: '根目录', path: '/' }];
    let acc = '';
    for (const s of segs) {
      acc += '/' + s;
      crumbs.push({ label: s, path: acc });
    }
    crumbs.forEach((c, i) => {
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = 'crumb-btn' + (i === crumbs.length - 1 ? ' current' : '');
      btn.textContent = c.label;
      btn.addEventListener('click', () => requestDir(c.path));
      wrap.appendChild(btn);
    });
  }

  function createTrackRow(item, subtitle) {
    const btn = document.createElement('button');
    btn.type = 'button';
    const isPlaying = !item.isDir && state.trackPath && item.path === state.trackPath;
    btn.className = 'list-item' + (isPlaying ? ' playing' : '');

    const icon = document.createElement('div');
    icon.className = 'item-icon' + (item.isDir ? ' folder' : '');
    if (isPlaying && state.playing) {
      icon.innerHTML = '<div class="mini-eq"><span></span><span></span><span></span></div>';
    } else if (item.isDir) {
      icon.innerHTML =
        '<svg width="18" height="18" viewBox="0 0 24 24" fill="currentColor"><path d="M10 4H4a2 2 0 0 0-2 2v12a2 2 0 0 0 2 2h16a2 2 0 0 0 2-2V8a2 2 0 0 0-2-2h-8l-2-2z"/></svg>';
    } else {
      icon.innerHTML =
        '<svg width="17" height="17" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"><path d="M9 18V5l12-2v13"/><circle cx="6" cy="18" r="3"/><circle cx="18" cy="16" r="3"/></svg>';
    }

    const body = document.createElement('div');
    body.className = 'item-body';
    const title = document.createElement('div');
    title.className = 'item-title';
    title.textContent = item.title || item.name;
    body.appendChild(title);

    if (subtitle) {
      const sub = document.createElement('div');
      sub.className = 'item-sub';
      sub.textContent = subtitle;
      body.appendChild(sub);
    }

    btn.appendChild(icon);
    btn.appendChild(body);

    if (!item.isDir && item.codec) {
      const tag = document.createElement('span');
      tag.className = 'codec-tag' + (item.codec === 'FLAC' ? ' flac' : '');
      tag.textContent = item.codec;
      btn.appendChild(tag);
    }

    btn.addEventListener('click', () => {
      if (item.isDir) {
        requestDir(item.path);
      } else {
        if (!state.authorized) {
          showToast('请先连接蓝牙');
          return;
        }
        sendCmd('PLAY:' + item.path);
        showToast('正在播放: ' + (item.title || item.name));
        if (!isWideViewport()) switchMobileTab('player');
      }
    });

    return btn;
  }

  let bleFileOpResolver = null;
  function runBleFileOp(cmd, timeoutMs = 8000) {
    const task = () =>
      new Promise((resolve) => {
        const timer = setTimeout(() => {
          if (bleFileOpResolver === done) {
            bleFileOpResolver = null;
            resolve(false);
          }
        }, timeoutMs);
        const done = (ok) => {
          clearTimeout(timer);
          resolve(ok);
        };
        bleFileOpResolver = done;
        sendCmd(cmd);
      });
    const p = state.bleFileOpQueue.then(task, task);
    state.bleFileOpQueue = p.catch(() => {});
    return p;
  }

  function deletePathViaBle(path) {
    return runBleFileOp('DEL:' + path, 8000);
  }

  async function execFileOp(kind, fromPath, toPath = '') {
    const canWifi =
      state.wifiOnline &&
      state.wifiBase &&
      !(location.protocol === 'https:' && /^http:\/\//i.test(state.wifiBase));
    if (canWifi) {
      try {
        let url = '';
        if (kind === 'del') {
          url = `${state.wifiBase}/api/delete?path=${encodeURIComponent(fromPath)}`;
        } else if (kind === 'ren') {
          url = `${state.wifiBase}/api/rename?from=${encodeURIComponent(fromPath)}&to=${encodeURIComponent(toPath)}`;
        } else if (kind === 'cp') {
          url = `${state.wifiBase}/api/copy?from=${encodeURIComponent(fromPath)}&to=${encodeURIComponent(toPath)}`;
        }
        const timeoutMs = kind === 'cp' ? 30000 : 10000;
        const res = await wifiFetch(url, { method: 'POST' }, timeoutMs);
        if (res.ok) return true;
      } catch (_) {
        // fallback to BLE
      }
    }
    if (state.authorized) {
      if (kind === 'del') return runBleFileOp('DEL:' + fromPath, 8000);
      if (kind === 'ren') return runBleFileOp(`REN:${fromPath}|${toPath}`, 8000);
      if (kind === 'cp') return runBleFileOp(`CP:${fromPath}|${toPath}`, 25000);
    }
    return false;
  }

  function updateDirBatchUi() {
    const cnt = state.dirSelected.size;
    const delBtn = $('dirBatchDelBtn');
    const allBtn = $('dirSelectAllBtn');
    if (delBtn) {
      delBtn.style.display = cnt > 0 ? 'inline-flex' : 'none';
      delBtn.textContent = `批量删除 (${cnt})`;
    }
    if (allBtn) {
      const allChecked = state.dirItems.length > 0 && cnt === state.dirItems.length;
      allBtn.textContent = allChecked ? '取消全选' : '全选';
    }
  }

  function renderDirList() {
    const wrap = $('dirList');
    wrap.innerHTML = '';
    if (state.dirItems.length === 0) {
      wrap.innerHTML = '<div class="empty-state">此文件夹暂无可播放歌曲</div>';
      updateDirBatchUi();
      return;
    }
    for (const item of state.dirItems) {
      const row = document.createElement('div');
      const isPlaying = !item.isDir && state.trackPath && item.path === state.trackPath;
      row.className =
        'list-item' +
        (isPlaying ? ' playing' : '') +
        (state.dirSelected.has(item.path) ? ' selected' : '');

      const chk = document.createElement('input');
      chk.type = 'checkbox';
      chk.className = 'wifi-chk';
      chk.checked = state.dirSelected.has(item.path);
      chk.addEventListener('click', (e) => e.stopPropagation());
      chk.addEventListener('change', () => {
        if (chk.checked) state.dirSelected.add(item.path);
        else state.dirSelected.delete(item.path);
        row.classList.toggle('selected', chk.checked);
        updateDirBatchUi();
      });

      const icon = document.createElement('div');
      icon.className = 'item-icon' + (item.isDir ? ' folder' : '');
      if (isPlaying && state.playing) {
        icon.innerHTML = '<div class="mini-eq"><span></span><span></span><span></span></div>';
      } else if (item.isDir) {
        icon.innerHTML =
          '<svg width="18" height="18" viewBox="0 0 24 24" fill="currentColor"><path d="M10 4H4a2 2 0 0 0-2 2v12a2 2 0 0 0 2 2h16a2 2 0 0 0 2-2V8a2 2 0 0 0-2-2h-8l-2-2z"/></svg>';
      } else {
        icon.innerHTML =
          '<svg width="17" height="17" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"><path d="M9 18V5l12-2v13"/><circle cx="6" cy="18" r="3"/><circle cx="18" cy="16" r="3"/></svg>';
      }

      const body = document.createElement('div');
      body.className = 'item-body';
      body.style.cursor = 'pointer';
      const title = document.createElement('div');
      title.className = 'item-title';
      title.textContent = item.title || item.name;
      body.appendChild(title);
      const sub = document.createElement('div');
      sub.className = 'item-sub';
      sub.textContent = item.isDir ? '文件夹' : (item.codec || 'AUDIO');
      body.appendChild(sub);

      const openOrPlay = () => {
        if (item.isDir) {
          requestDir(item.path);
        } else {
          if (!state.authorized) {
            showToast('请先连接蓝牙');
            return;
          }
          sendCmd('PLAY:' + item.path);
          showToast('正在播放: ' + (item.title || item.name));
          if (!isWideViewport()) switchMobileTab('player');
        }
      };
      icon.style.cursor = 'pointer';
      icon.addEventListener('click', openOrPlay);
      body.addEventListener('click', openOrPlay);

      const ops = document.createElement('div');
      ops.className = 'file-ops';

      const mv = document.createElement('button');
      mv.type = 'button';
      mv.className = 'op-btn';
      mv.textContent = '移动';
      mv.addEventListener('click', async () => {
        const dest = prompt(`将「${item.name}」移动到哪个目录？（如 / 或 /歌单）`, parentDirOf(state.currentDir));
        if (!dest || !dest.trim()) return;
        let d = dest.trim();
        if (!d.startsWith('/')) d = '/' + d;
        if (d.length > 1 && d.endsWith('/')) d = d.slice(0, -1);
        const to = (d === '/' ? '' : d) + '/' + item.name;
        showToast('正在移动…');
        const ok = await execFileOp('ren', item.path, to);
        showToast(ok ? `已移动到 ${d}` : '移动失败，请确认目标目录存在');
        if (ok) requestDir(state.currentDir);
      });
      ops.appendChild(mv);

      const cp = document.createElement('button');
      cp.type = 'button';
      cp.className = 'op-btn';
      cp.textContent = '复制';
      cp.addEventListener('click', async () => {
        const defaultTo =
          (state.currentDir === '/' ? '' : state.currentDir) + '/副本_' + item.name;
        const to = prompt(`将「${item.name}」复制到目标路径（含文件名或目标目录）：`, defaultTo);
        if (!to || !to.trim()) return;
        let dst = to.trim();
        if (!dst.startsWith('/')) dst = '/' + dst;
        if (dst.endsWith('/')) dst += item.name;
        showToast('正在复制（大文件请稍候）…');
        const ok = await execFileOp('cp', item.path, dst);
        showToast(ok ? '复制完成' : '复制失败');
        if (ok) requestDir(state.currentDir);
      });
      ops.appendChild(cp);

      const rn = document.createElement('button');
      rn.type = 'button';
      rn.className = 'op-btn';
      rn.textContent = '重命名';
      rn.addEventListener('click', async () => {
        const nn = prompt('请输入新名称:', item.name);
        if (!nn || !nn.trim() || nn.trim() === item.name) return;
        const to = (state.currentDir === '/' ? '' : state.currentDir) + '/' + nn.trim();
        showToast('正在重命名…');
        const ok = await execFileOp('ren', item.path, to);
        showToast(ok ? '重命名完成' : '重命名失败');
        if (ok) requestDir(state.currentDir);
      });
      ops.appendChild(rn);

      const del = document.createElement('button');
      del.type = 'button';
      del.className = 'op-btn del';
      del.textContent = '删除';
      del.addEventListener('click', async () => {
        if (!confirm(`确定删除「${item.name}」吗？`)) return;
        showToast('正在删除…');
        const ok = await execFileOp('del', item.path);
        showToast(ok ? '已删除' : '删除失败');
        if (ok) requestDir(state.currentDir);
      });
      ops.appendChild(del);

      row.appendChild(chk);
      row.appendChild(icon);
      row.appendChild(body);
      row.appendChild(ops);
      wrap.appendChild(row);
    }
    updateDirBatchUi();
  }

  function matchesCodecFilter(codec) {
    if (state.codecFilter === 'ALL') return true;
    if (state.codecFilter === 'M4A') return codec === 'M4A' || codec === 'AAC';
    return codec === state.codecFilter;
  }

  function renderSearchResults() {
    const wrap = $('searchResults');
    const q = $('searchInput').value.trim();
    $('searchClear').classList.toggle('show', q.length > 0);

    if (state.allTracks.length === 0) {
      wrap.innerHTML = '<div class="empty-state">暂无曲库索引，连接后点击「同步全卡曲库」即可全局搜索</div>';
      return;
    }

    const pool = state.allTracks.filter((t) => matchesCodecFilter(t.codec));
    let matches;
    if (!q) {
      matches = pool.slice(0, 80);
    } else {
      matches = [];
      for (const t of pool) {
        const s = window.EspunePinyin.scoreTrack(t.searchIdx, q);
        if (s > 0) matches.push({ track: t, score: s });
      }
      matches.sort((a, b) => b.score - a.score);
      matches = matches.slice(0, 100).map((m) => m.track);
    }

    wrap.innerHTML = '';
    if (matches.length === 0) {
      wrap.innerHTML = `<div class="empty-state">未找到与「${q || state.codecFilter}」匹配的歌曲</div>`;
      return;
    }

    for (const t of matches) {
      wrap.appendChild(
        createTrackRow({ isDir: false, path: t.path, title: t.title, codec: t.codec }, parentDirOf(t.path))
      );
    }
  }

  function applyLayoutPanels() {
    const wide = isWideViewport();
    const panels = ['player', 'search', 'library', 'dsp', 'wifi'];
    panels.forEach((p) => {
      const el = $('panel-' + p);
      if (!el) return;
      if (wide) {
        el.classList.toggle('active', p === 'player' || p === state.activeWorkTab);
      } else {
        el.classList.toggle('active', p === state.activeMobileTab);
      }
    });

    document.querySelectorAll('.nav-item').forEach((n) => {
      n.classList.toggle('active', n.dataset.tab === state.activeMobileTab);
    });
    document.querySelectorAll('.tablet-tab, .side-nav-btn').forEach((n) => {
      n.classList.toggle('active', n.dataset.work === state.activeWorkTab);
    });
  }

  function saveActiveTabs() {
    try {
      localStorage.setItem(
        ACTIVE_TAB_KEY,
        JSON.stringify({ mobile: state.activeMobileTab, work: state.activeWorkTab })
      );
    } catch (_) {
      // ignore
    }
  }

  function loadActiveTabs() {
    const validMobile = ['player', 'search', 'library', 'dsp', 'wifi'];
    const validWork = ['search', 'library', 'dsp', 'wifi'];
    try {
      const raw = localStorage.getItem(ACTIVE_TAB_KEY);
      if (!raw) return;
      const saved = JSON.parse(raw);
      if (saved && validMobile.includes(saved.mobile)) {
        state.activeMobileTab = saved.mobile;
      }
      if (saved && validWork.includes(saved.work)) {
        state.activeWorkTab = saved.work;
      }
    } catch (_) {
      // ignore
    }
  }

  function switchMobileTab(name) {
    state.activeMobileTab = name;
    if (name !== 'player') state.activeWorkTab = name;
    saveActiveTabs();
    applyLayoutPanels();
    if (name === 'library' && state.authorized && state.dirItems.length === 0 && !state.loadingDir) {
      requestDir(state.currentDir);
    }
  }

  function switchWorkTab(name) {
    state.activeWorkTab = name;
    state.activeMobileTab = name;
    saveActiveTabs();
    applyLayoutPanels();
    if (name === 'library' && state.authorized && state.dirItems.length === 0 && !state.loadingDir) {
      requestDir(state.currentDir);
    }
  }

  function bindEvents() {
    $('connectBtn').addEventListener('click', connectBle);
    $('deskConnectBtn').addEventListener('click', connectBle);

    document.querySelectorAll('.nav-item').forEach((btn) => {
      btn.addEventListener('click', () => switchMobileTab(btn.dataset.tab));
    });
    document.querySelectorAll('.tablet-tab, .side-nav-btn').forEach((btn) => {
      btn.addEventListener('click', () => switchWorkTab(btn.dataset.work));
    });
    window.addEventListener('resize', applyLayoutPanels);

    $('playBtn').addEventListener('click', () => sendCmd('TOGGLE'));
    $('prevBtn').addEventListener('click', () => sendCmd('PREV'));
    $('nextBtn').addEventListener('click', () => sendCmd('NEXT'));
    $('modeBtn').addEventListener('click', () => {
      const next = (state.mode + 1) % 3;
      state.mode = next;
      sendCmd('MODE:' + next);
      showToast('模式: ' + MODE_NAMES[next]);
      renderPlayerState();
    });
    $('quickSearchBtn').addEventListener('click', () => {
      switchWorkTab('search');
      setTimeout(() => $('searchInput').focus(), 60);
    });

    // Seek slider
    const seekSlider = $('seekSlider');
    seekSlider.addEventListener('pointerdown', () => (state.draggingSeek = true));
    seekSlider.addEventListener('input', () => {
      state.draggingSeek = true;
      setSliderFill(seekSlider);
      $('curTime').textContent = fmtTime(parseInt(seekSlider.value, 10) * 1000);
    });
    const commitSeek = () => {
      if (!state.draggingSeek) return;
      state.draggingSeek = false;
      sendCmd('SEEK:' + parseInt(seekSlider.value, 10));
    };
    seekSlider.addEventListener('change', commitSeek);
    seekSlider.addEventListener('pointerup', commitSeek);

    // Volume slider
    let lastVolSend = 0;
    const volSlider = $('volSlider');
    volSlider.addEventListener('pointerdown', () => (state.draggingVol = true));
    volSlider.addEventListener('input', () => {
      state.draggingVol = true;
      setSliderFill(volSlider);
      const v = parseInt(volSlider.value, 10);
      $('volVal').textContent = `${v}%`;
      const now = Date.now();
      if (now - lastVolSend >= 110) {
        lastVolSend = now;
        sendCmd('VOL:' + v);
      }
    });
    const commitVol = () => {
      if (!state.draggingVol) return;
      state.draggingVol = false;
      sendCmd('VOL:' + parseInt(volSlider.value, 10));
    };
    volSlider.addEventListener('change', commitVol);
    volSlider.addEventListener('pointerup', commitVol);

    // DSP cards
    document.querySelectorAll('.fx-card').forEach((card) => {
      card.addEventListener('click', () => {
        const fx = parseInt(card.dataset.fx, 10);
        state.fx = fx;
        sendCmd('FX:' + fx);
        showToast('音效: ' + FX_NAMES[fx]);
        renderPlayerState();
      });
    });

    // Brightness slider
    const briSlider = $('briSlider');
    briSlider.addEventListener('pointerdown', () => (state.draggingBri = true));
    briSlider.addEventListener('input', () => {
      state.draggingBri = true;
      setSliderFill(briSlider);
      $('briVal').textContent = `${briSlider.value}%`;
    });
    const commitBri = () => {
      if (!state.draggingBri) return;
      state.draggingBri = false;
      sendCmd('BRI:' + parseInt(briSlider.value, 10));
    };
    briSlider.addEventListener('change', commitBri);
    briSlider.addEventListener('pointerup', commitBri);

    // Mask slider
    const maskSlider = $('maskSlider');
    maskSlider.addEventListener('pointerdown', () => (state.draggingMask = true));
    maskSlider.addEventListener('input', () => {
      state.draggingMask = true;
      setSliderFill(maskSlider);
      $('maskVal').textContent = `${maskSlider.value}%`;
    });
    const commitMask = () => {
      if (!state.draggingMask) return;
      state.draggingMask = false;
      sendCmd('MASK:' + parseInt(maskSlider.value, 10));
    };
    maskSlider.addEventListener('change', commitMask);
    maskSlider.addEventListener('pointerup', commitMask);

    // Client Bluetooth nickname (shown in ESP32 Bluetooth device list)
    const saveNameBtn = $('saveClientNameBtn');
    const nameInput = $('clientNameInput');
    if (saveNameBtn && nameInput) {
      const applyName = () => {
        const val = nameInput.value.replace(/[\r\n|]/g, ' ').trim();
        if (!val) {
          localStorage.removeItem(CLIENT_NAME_KEY);
          state.clientName = detectDefaultClientName();
          nameInput.value = state.clientName;
          showToast('已清除自定义备注（下次重连将读取系统蓝牙名）');
        } else {
          state.clientName = val;
          localStorage.setItem(CLIENT_NAME_KEY, val);
          sendHelloName(true);
          showToast(state.connected ? `已同步备注名: ${state.clientName}` : `已保存备注名: ${state.clientName}`);
        }
      };
      saveNameBtn.addEventListener('click', applyName);
      nameInput.addEventListener('keydown', (e) => {
        if (e.key === 'Enter') applyName();
      });
    }

    // Search & codec filter chips
    $('searchInput').addEventListener('input', renderSearchResults);
    $('searchClear').addEventListener('click', () => {
      $('searchInput').value = '';
      renderSearchResults();
      $('searchInput').focus();
    });
    document.querySelectorAll('#codecChips .chip').forEach((chip) => {
      chip.addEventListener('click', () => {
        state.codecFilter = chip.dataset.codec;
        document.querySelectorAll('#codecChips .chip').forEach((c) => c.classList.toggle('active', c === chip));
        renderSearchResults();
      });
    });
    $('syncIndexBtn').addEventListener('click', requestGlobalIndex);
    $('refreshDirBtn').addEventListener('click', () => requestDir(state.currentDir));
    $('dirSelectAllBtn').addEventListener('click', () => {
      if (!state.dirItems.length) return;
      const allSel = state.dirSelected.size === state.dirItems.length;
      state.dirSelected.clear();
      if (!allSel) {
        for (const it of state.dirItems) {
          state.dirSelected.add(it.path);
        }
      }
      renderDirList();
    });
    $('dirBatchDelBtn').addEventListener('click', async () => {
      const paths = Array.from(state.dirSelected);
      if (!paths.length) return;
      if (!state.authorized && !state.wifiOnline) {
        showToast('请先连接蓝牙或 Wi-Fi');
        return;
      }
      if (!confirm(`确定批量删除选中的 ${paths.length} 个文件/文件夹吗？此操作不可恢复。`)) return;
      let okCount = 0;
      for (let i = 0; i < paths.length; i++) {
        showToast(`正在删除 (${i + 1}/${paths.length})…`);
        const ok = await execFileOp('del', paths[i]);
        if (ok) {
          okCount++;
          state.allTracks = state.allTracks.filter(
            (t) => t.path !== paths[i] && !t.path.startsWith(paths[i] + '/')
          );
        }
      }
      saveCachedIndex();
      $('sideTrackCount').textContent = `${state.allTracks.length} 首`;
      state.dirSelected.clear();
      updateDirBatchUi();
      showToast(`批量删除完成 (${okCount}/${paths.length})`);
      renderSearchResults();
      if (state.authorized) requestDir(state.currentDir);
    });

    // ---- Wi-Fi File Manager (Dual-Mode Extension) ----
    function normalizeWifiBase(raw) {
      let s = String(raw || '').trim();
      if (!s) return '';
      if (!/^https?:\/\//i.test(s)) s = 'http://' + s;
      return s.replace(/\/+$/, '');
    }

    function fmtBytes(b) {
      if (b < 1024) return `${b} B`;
      if (b < 1048576) return `${(b / 1024).toFixed(1)} KB`;
      return `${(b / 1048576).toFixed(2)} MB`;
    }

    function renderWifiCrumbs() {
      const wrap = $('wifiCrumbs');
      wrap.innerHTML = '';
      const segs = state.wifiDir.split('/').filter(Boolean);
      const crumbs = [{ label: '根目录', path: '/' }];
      let acc = '';
      for (const s of segs) {
        acc += '/' + s;
        crumbs.push({ label: s, path: acc });
      }
      crumbs.forEach((c, i) => {
        const b = document.createElement('button');
        b.type = 'button';
        b.className = 'crumb-btn' + (i === crumbs.length - 1 ? ' current' : '');
        b.textContent = c.label;
        b.addEventListener('click', () => loadWifiDir(c.path));
        b.addEventListener('dragover', (e) => {
          e.preventDefault();
          b.style.borderColor = '#38bdf8';
        });
        b.addEventListener('dragleave', () => {
          b.style.borderColor = '';
        });
        b.addEventListener('drop', async (e) => {
          e.preventDefault();
          b.style.borderColor = '';
          const srcPath = e.dataTransfer.getData('text/espune-path');
          const srcName = e.dataTransfer.getData('text/espune-name');
          if (srcPath && srcName) {
            await moveWifiItem(srcPath, srcName, c.path);
          }
        });
        wrap.appendChild(b);
      });
    }

    async function moveWifiItem(fromPath, itemName, targetDirRaw) {
      if (!state.wifiBase || !fromPath || !itemName) return;
      let targetDir = String(targetDirRaw || '/').trim();
      if (!targetDir.startsWith('/')) targetDir = '/' + targetDir;
      if (targetDir.length > 1 && targetDir.endsWith('/')) targetDir = targetDir.slice(0, -1);
      const toPath = (targetDir === '/' ? '' : targetDir) + '/' + itemName;
      if (toPath === fromPath) return;
      try {
        const res = await wifiFetch(
          `${state.wifiBase}/api/rename?from=${encodeURIComponent(fromPath)}&to=${encodeURIComponent(toPath)}`,
          { method: 'POST' }
        );
        const d = await res.json().catch(() => ({ ok: res.ok }));
        if (res.ok && d.ok !== false) {
          showToast(`已移动到 ${targetDir}`);
          loadWifiDir(state.wifiDir);
        } else {
          showToast('移动失败，请确认目标目录存在');
        }
      } catch (_) {
        showToast('移动失败，请检查 Wi-Fi 连接');
      }
    }

    async function loadWifiInfo() {
      if (!state.wifiBase) return false;
      try {
        const res = await wifiFetch(`${state.wifiBase}/api/info`, {}, 4000);
        if (!res.ok) throw new Error('HTTP ' + res.status);
        const d = await res.json();
        state.wifiOnline = true;
        updateNetBadgeVisibility();
        const totalGb = d.totalMB >= 1024 ? `${(d.totalMB / 1024).toFixed(0)}G` : `${d.totalMB}M`;
        const usedTxt =
          d.usedMB >= 1024 ? `${(d.usedMB / 1024).toFixed(1)}G` : `${d.usedMB || 0}M`;
        $('wifiStoragePill').textContent = d.usedMB > 0 ? `TF ${usedTxt} / ${totalGb}` : `TF ${totalGb}`;
        setWifiHint(`已连接 ${d.mode} (${d.ssid} · ${d.ip})`);
        if (state.trackPath && !state.coverCache.has(state.trackPath)) {
          loadCoverForTrack(state.trackPath);
        }
        return true;
      } catch (err) {
        state.wifiOnline = false;
        updateNetBadgeVisibility();
        $('wifiStoragePill').textContent = '连接失败';
        if (location.protocol === 'https:') {
          setWifiHint(
            '当前页面是 HTTPS，浏览器会拦截访问局域网 HTTP。请直接点击右侧「设备直连页」打开内置文件管理器！',
            'warn'
          );
        } else {
          setWifiHint('无法连接到 Espune Wi-Fi，请确认已在设备「设置 → Wi-Fi 管理」中开启并核对 IP。', 'error');
        }
        return false;
      }
    }

    window.__espuneLoadWifi = async (dir = '/') => {
      if (await loadWifiInfo()) {
        await loadWifiDir(dir);
      }
    };

    function updateWifiBatchUi() {
      const cnt = state.wifiSelected.size;
      const delBtn = $('wifiBatchDelBtn');
      const allBtn = $('wifiSelectAllBtn');
      if (delBtn) {
        delBtn.style.display = cnt > 0 ? 'inline-flex' : 'none';
        delBtn.textContent = `批量删除 (${cnt})`;
      }
      if (allBtn) {
        const allChecked = state.wifiItems.length > 0 && cnt === state.wifiItems.length;
        allBtn.textContent = allChecked ? '取消全选' : '全选';
      }
    }

    async function loadWifiDir(dirPath) {
      if (!state.wifiBase) return;
      state.wifiDir = dirPath || '/';
      state.wifiSelected.clear();
      updateWifiBatchUi();
      renderWifiCrumbs();
      $('wifiFileList').innerHTML = '<div class="empty-state">正在读取目录…</div>';
      try {
        const res = await wifiFetch(
          `${state.wifiBase}/api/list?dir=${encodeURIComponent(state.wifiDir)}`,
          {},
          10000
        );
        if (!res.ok) throw new Error('HTTP ' + res.status);
        const d = await res.json();
        state.wifiOnline = true;
        updateNetBadgeVisibility();
        state.wifiItems = (d.items || []).sort((a, b) =>
          a.dir !== b.dir ? (a.dir ? -1 : 1) : a.name.localeCompare(b.name, 'zh-CN')
        );
        renderWifiList();
      } catch (_) {
        $('wifiFileList').innerHTML = '<div class="empty-state">读取目录失败，请确认 Wi-Fi 连接正常后点刷新</div>';
      }
    }

    async function downloadWifiFile(fullPath, fileName) {
      if (!state.wifiBase) return;
      const dlUrl = `${state.wifiBase}/api/download?path=${encodeURIComponent(fullPath)}`;
      showToast(`正在下载: ${fileName}`);
      try {
        const res = await fetch(dlUrl);
        if (!res.ok) throw new Error('download failed');
        if (!res.body || typeof res.body.getReader !== 'function') {
          window.open(dlUrl, '_blank');
          return;
        }
        const reader = res.body.getReader();
        const chunks = [];
        let received = 0;
        let lastTick = Date.now();
        let lastBytes = 0;
        while (true) {
          const { done, value } = await reader.read();
          if (done) break;
          chunks.push(value);
          received += value.byteLength;
          const now = Date.now();
          if (now - lastTick >= 200) {
            const kbps = ((received - lastBytes) / 1024) / ((now - lastTick) / 1000);
            setNetRateUi('up', Math.max(1, kbps));
            lastTick = now;
            lastBytes = received;
          }
        }
        setNetRateUi('idle', 0);
        const blob = new Blob(chunks);
        const url = URL.createObjectURL(blob);
        const a = document.createElement('a');
        a.href = url;
        a.download = fileName;
        document.body.appendChild(a);
        a.click();
        a.remove();
        setTimeout(() => URL.revokeObjectURL(url), 1500);
        showToast(`下载完成: ${fileName}`);
      } catch (_) {
        setNetRateUi('idle', 0);
        // Direct browser download fallback (avoids CORS / stream restrictions)
        const a = document.createElement('a');
        a.href = dlUrl;
        a.download = fileName;
        a.target = '_blank';
        document.body.appendChild(a);
        a.click();
        a.remove();
      }
    }

    function renderWifiList() {
      const wrap = $('wifiFileList');
      wrap.innerHTML = '';
      if (!state.wifiItems.length) {
        wrap.innerHTML = '<div class="empty-state">此文件夹为空，拖拽文件到上方即可上传</div>';
        return;
      }
      for (const it of state.wifiItems) {
        const full = (state.wifiDir === '/' ? '' : state.wifiDir) + '/' + it.name;
        const row = document.createElement('div');
        row.className = 'list-item' + (state.wifiSelected.has(full) ? ' selected' : '');
        row.draggable = true;

        const chk = document.createElement('input');
        chk.type = 'checkbox';
        chk.className = 'wifi-chk';
        chk.checked = state.wifiSelected.has(full);
        chk.addEventListener('click', (e) => e.stopPropagation());
        chk.addEventListener('change', () => {
          if (chk.checked) state.wifiSelected.add(full);
          else state.wifiSelected.delete(full);
          row.classList.toggle('selected', chk.checked);
          updateWifiBatchUi();
        });
        row.addEventListener('dragstart', (e) => {
          e.dataTransfer.setData('text/espune-path', full);
          e.dataTransfer.setData('text/espune-name', it.name);
        });
        if (it.dir) {
          row.addEventListener('dragover', (e) => {
            e.preventDefault();
            row.style.borderColor = '#38bdf8';
          });
          row.addEventListener('dragleave', () => {
            row.style.borderColor = '';
          });
          row.addEventListener('drop', async (e) => {
            e.preventDefault();
            row.style.borderColor = '';
            const srcPath = e.dataTransfer.getData('text/espune-path');
            const srcName = e.dataTransfer.getData('text/espune-name');
            if (srcPath && srcName && srcPath !== full) {
              await moveWifiItem(srcPath, srcName, full);
            }
          });
        }

        const icon = document.createElement('div');
        icon.className = 'item-icon' + (it.dir ? ' folder' : '');
        icon.innerHTML = it.dir
          ? '<svg width="18" height="18" viewBox="0 0 24 24" fill="currentColor"><path d="M10 4H4a2 2 0 0 0-2 2v12a2 2 0 0 0 2 2h16a2 2 0 0 0 2-2V8a2 2 0 0 0-2-2h-8l-2-2z"/></svg>'
          : '<svg width="17" height="17" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.1"><path d="M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8z"/><polyline points="14 2 14 8 20 8"/></svg>';

        const body = document.createElement('div');
        body.className = 'item-body';
        body.style.cursor = 'pointer';
        const title = document.createElement('div');
        title.className = 'item-title';
        title.textContent = it.name;
        const sub = document.createElement('div');
        sub.className = 'item-sub';
        sub.textContent = it.dir ? '文件夹 · 点击进入' : fmtBytes(it.size || 0);
        body.appendChild(title);
        body.appendChild(sub);
        body.addEventListener('click', () => {
          if (it.dir) loadWifiDir(full);
          else downloadWifiFile(full, it.name);
        });

        const ops = document.createElement('div');
        ops.className = 'file-ops';

        if (!it.dir) {
          const dl = document.createElement('button');
          dl.type = 'button';
          dl.className = 'op-btn';
          dl.textContent = '下载';
          dl.addEventListener('click', () => downloadWifiFile(full, it.name));
          ops.appendChild(dl);
        }

        const mv = document.createElement('button');
        mv.type = 'button';
        mv.className = 'op-btn';
        mv.textContent = '移动';
        mv.addEventListener('click', async () => {
          const folderHint = state.wifiItems
            .filter((x) => x.dir && x.name !== it.name)
            .map((x) => (state.wifiDir === '/' ? '' : state.wifiDir) + '/' + x.name)
            .slice(0, 5)
            .join('、');
          const hint = folderHint ? `\n当前可选子目录：${folderHint}` : '';
          const dest = prompt(`将「${it.name}」移动到哪个目录？（如 / 或 /歌单）${hint}`, parentDirOf(state.wifiDir));
          if (dest === null || !dest.trim()) return;
          await moveWifiItem(full, it.name, dest.trim());
        });
        ops.appendChild(mv);

        const cp = document.createElement('button');
        cp.type = 'button';
        cp.className = 'op-btn';
        cp.textContent = '复制';
        cp.addEventListener('click', async () => {
          const defaultTo = (state.wifiDir === '/' ? '' : state.wifiDir) + '/副本_' + it.name;
          const to = prompt(`将「${it.name}」复制到目标路径:`, defaultTo);
          if (!to || !to.trim()) return;
          let dst = to.trim();
          if (!dst.startsWith('/')) dst = '/' + dst;
          if (dst.endsWith('/')) dst += it.name;
          showToast('正在复制…');
          try {
            const res = await wifiFetch(
              `${state.wifiBase}/api/copy?from=${encodeURIComponent(full)}&to=${encodeURIComponent(dst)}`,
              { method: 'POST' },
              30000
            );
            showToast(res.ok ? '复制完成' : '复制失败');
            if (res.ok) loadWifiDir(state.wifiDir);
          } catch (_) {
            showToast('复制超时或网络断开');
          }
        });
        ops.appendChild(cp);

        const rn = document.createElement('button');
        rn.type = 'button';
        rn.className = 'op-btn';
        rn.textContent = '重命名';
        rn.addEventListener('click', async () => {
          const nn = prompt('请输入新名称:', it.name);
          if (!nn || !nn.trim() || nn.trim() === it.name) return;
          const to = (state.wifiDir === '/' ? '' : state.wifiDir) + '/' + nn.trim();
          try {
            const res = await wifiFetch(
              `${state.wifiBase}/api/rename?from=${encodeURIComponent(full)}&to=${encodeURIComponent(to)}`,
              { method: 'POST' },
              10000
            );
            showToast(res.ok ? '重命名完成' : '重命名失败');
            if (res.ok) loadWifiDir(state.wifiDir);
          } catch (_) {
            showToast('重命名失败，请检查 Wi-Fi 连接');
          }
        });
        ops.appendChild(rn);

        const del = document.createElement('button');
        del.type = 'button';
        del.className = 'op-btn del';
        del.textContent = '删除';
        del.addEventListener('click', async () => {
          if (!confirm(`确定删除「${it.name}」吗？`)) return;
          try {
            const res = await wifiFetch(
              `${state.wifiBase}/api/delete?path=${encodeURIComponent(full)}`,
              { method: 'POST' },
              10000
            );
            if (res.ok) {
              state.allTracks = state.allTracks.filter(
                (t) => t.path !== full && !t.path.startsWith(full + '/')
              );
              saveCachedIndex();
              $('sideTrackCount').textContent = `${state.allTracks.length} 首`;
              renderSearchResults();
              showToast('已删除');
              loadWifiDir(state.wifiDir);
              loadWifiInfo();
            } else {
              showToast('删除失败');
            }
          } catch (_) {
            showToast('删除失败，请检查 Wi-Fi 连接');
          }
        });
        ops.appendChild(del);

        row.appendChild(chk);
        row.appendChild(icon);
        row.appendChild(body);
        row.appendChild(ops);
        wrap.appendChild(row);
      }
      updateWifiBatchUi();
    }

    async function uploadWifiFiles(files) {
      if (!files || !files.length) return;
      if (!state.wifiBase) {
        showToast('请先填写并连接 Espune Wi-Fi 地址');
        return;
      }
      $('wifiProgWrap').classList.add('show');
      let okCount = 0;
      for (let i = 0; i < files.length; i++) {
        const f = files[i];
        const ok = await new Promise((resolve) => {
          const xhr = new XMLHttpRequest();
          xhr.open(
            'POST',
            `${state.wifiBase}/api/upload?dir=${encodeURIComponent(state.wifiDir)}&name=${encodeURIComponent(f.name)}&size=${encodeURIComponent(String(f.size || 0))}`
          );
          xhr.setRequestHeader('Content-Type', 'application/octet-stream');
          const t0 = Date.now();
          let lastTick = t0;
          let lastLoaded = 0;
          xhr.upload.onprogress = (e) => {
            if (e.lengthComputable) {
              const pct = Math.round((e.loaded * 100) / e.total);
              const now = Date.now();
              const instKbps =
                now > lastTick
                  ? Math.round(((e.loaded - lastLoaded) / 1024) / ((now - lastTick) / 1000))
                  : Math.round((e.loaded / 1024) / Math.max(0.1, (now - t0) / 1000));
              if (now - lastTick >= 200) {
                lastTick = now;
                lastLoaded = e.loaded;
              }
              setNetRateUi('down', Math.max(1, instKbps));
              $('wifiProgBar').style.width = `${pct}%`;
              $('wifiUpText').textContent = `(${i + 1}/${files.length}) 上传 ${f.name} · ${pct}% · ${fmtNetRate(instKbps)}`;
            }
          };
          xhr.onload = () => {
            setNetRateUi('idle', 0);
            resolve(xhr.status >= 200 && xhr.status < 300);
          };
          xhr.onerror = () => {
            setNetRateUi('idle', 0);
            resolve(false);
          };
          xhr.send(f);
        });
        if (ok) okCount++;
        else showToast(`上传失败: ${f.name}`);
      }
      $('wifiUpText').textContent = `上传完成（成功 ${okCount}/${files.length} 个文件）`;
      $('wifiProgBar').style.width = okCount === files.length ? '100%' : '0%';
      loadWifiDir(state.wifiDir);
      loadWifiInfo();
    }

    // Restore last Wi-Fi base URL (default to AP IP 192.168.4.1 which works on all OSes without mDNS)
    const savedBase = localStorage.getItem(WIFI_BASE_KEY) || 'http://192.168.4.1';
    $('wifiBaseInput').value = savedBase;
    state.wifiBase = normalizeWifiBase(savedBase);

    async function probeWifiBase(baseUrl) {
      const ac = new AbortController();
      const t = setTimeout(() => ac.abort(), 1800);
      try {
        const res = await fetch(`${baseUrl}/api/info`, { signal: ac.signal });
        clearTimeout(t);
        return res.ok;
      } catch (_) {
        clearTimeout(t);
        return false;
      }
    }

    $('wifiConnectBtn').addEventListener('click', async () => {
      state.wifiBase = normalizeWifiBase($('wifiBaseInput').value);
      if (!state.wifiBase) return;
      localStorage.setItem(WIFI_BASE_KEY, state.wifiBase);
      if (await loadWifiInfo()) {
        loadWifiDir('/');
        return;
      }
      // Auto-fallback to Espune-WiFi AP IP (192.168.4.1) if user entered espune.local or stale IP
      if (state.wifiBase !== 'http://192.168.4.1' && (await probeWifiBase('http://192.168.4.1'))) {
        state.wifiBase = 'http://192.168.4.1';
        $('wifiBaseInput').value = state.wifiBase;
        localStorage.setItem(WIFI_BASE_KEY, state.wifiBase);
        if (await loadWifiInfo()) {
          loadWifiDir('/');
        }
      }
    });

    const remoteWifiBtn = $('wifiRemoteToggleBtn');
    if (remoteWifiBtn) {
      remoteWifiBtn.addEventListener('click', () => {
        if (!state.authorized) {
          showToast('请先连接蓝牙');
          return;
        }
        if (state.wifiOnline) {
          sendCmd('WIFIOFF');
          showToast('已发送关闭 Wi-Fi 指令');
        } else {
          sendCmd('WIFION');
          showToast('正在通过蓝牙开启设备 Wi-Fi…');
          setWifiHint('ESP32 正在连接已保存路由器，连接成功后将自动回传 IP 并刷新目录…');
        }
      });
    }

    $('wifiOpenNativeBtn').addEventListener('click', async () => {
      let target = normalizeWifiBase($('wifiBaseInput').value) || 'http://192.168.4.1';
      if (!state.wifiOnline && target !== 'http://192.168.4.1' && (await probeWifiBase('http://192.168.4.1'))) {
        target = 'http://192.168.4.1';
        $('wifiBaseInput').value = target;
        state.wifiBase = target;
      }
      localStorage.setItem(WIFI_BASE_KEY, target);
      window.open(target, '_blank');
    });

    $('wifiSetupToggleBtn').addEventListener('click', () => {
      const box = $('wifiSetupBox');
      box.style.display = box.style.display === 'none' ? 'flex' : 'none';
    });

    $('wifiSaveCredsBtn').addEventListener('click', async () => {
      const ssid = $('wifiSsidIn').value.trim();
      const pass = $('wifiPassIn').value;
      if (!ssid) {
        showToast('请输入 Wi-Fi 名称');
        return;
      }
      if (/[-_\s]5g$/i.test(ssid)) {
        setWifiHint('注意：ESP32-S3 仅支持 2.4 GHz Wi-Fi，不支持 5G 频段！请改为家里 2.4G Wi-Fi 名称。', 'warn');
      }
      // Prefer BLE provisioning when Bluetooth is connected (no need to join Espune-WiFi AP first!)
      if (state.authorized) {
        await sendCmd(`WIFICFG:${ssid.replace(/\|/g, '')}|${pass.replace(/\|/g, '')}`);
        setTimeout(() => {
          if (state.authorized && confirm('已通过蓝牙保存 Wi-Fi！是否立即让 ESP32 开启 Wi-Fi 传歌并连上路由器？')) {
            sendCmd('WIFION');
          }
        }, 350);
        return;
      }
      // Fallback: HTTP provisioning when connected directly to Espune Wi-Fi / AP
      if (!state.wifiBase) {
        showToast('请先连接蓝牙，或连上 Espune-WiFi 热点');
        return;
      }
      try {
        const res = await wifiFetch(
          `${state.wifiBase}/api/wifi?ssid=${encodeURIComponent(ssid)}&pass=${encodeURIComponent(pass)}`,
          { method: 'POST' },
          6000
        );
        showToast(res.ok ? '已保存家用 Wi-Fi，设备正在重连…' : '保存失败');
      } catch (_) {
        showToast('保存失败，请先连接蓝牙或设备 Wi-Fi');
      }
    });

    $('wifiSelectAllBtn').addEventListener('click', () => {
      if (!state.wifiItems.length) return;
      const allSelected = state.wifiSelected.size === state.wifiItems.length;
      state.wifiSelected.clear();
      if (!allSelected) {
        for (const it of state.wifiItems) {
          const full = (state.wifiDir === '/' ? '' : state.wifiDir) + '/' + it.name;
          state.wifiSelected.add(full);
        }
      }
      renderWifiList();
    });

    $('wifiBatchDelBtn').addEventListener('click', async () => {
      const paths = Array.from(state.wifiSelected);
      if (!paths.length || !state.wifiBase) return;
      if (!confirm(`确定批量删除选中的 ${paths.length} 个文件/文件夹吗？此操作不可恢复。`)) return;
      let okCount = 0;
      for (let i = 0; i < paths.length; i++) {
        showToast(`正在删除 (${i + 1}/${paths.length})…`);
        try {
          const res = await wifiFetch(
            `${state.wifiBase}/api/delete?path=${encodeURIComponent(paths[i])}`,
            { method: 'POST' },
            10000
          );
          if (res.ok) {
            okCount++;
            state.allTracks = state.allTracks.filter(
              (t) => t.path !== paths[i] && !t.path.startsWith(paths[i] + '/')
            );
          }
        } catch (_) {
          // continue deleting remaining items
        }
      }
      saveCachedIndex();
      $('sideTrackCount').textContent = `${state.allTracks.length} 首`;
      renderSearchResults();
      state.wifiSelected.clear();
      updateWifiBatchUi();
      showToast(`批量删除完成 (${okCount}/${paths.length})`);
      loadWifiDir(state.wifiDir);
      loadWifiInfo();
    });

    $('wifiMkdirBtn').addEventListener('click', async () => {
      if (!state.wifiBase) return;
      const name = prompt('新建文件夹名称:');
      if (!name || !name.trim()) return;
      const p = (state.wifiDir === '/' ? '' : state.wifiDir) + '/' + name.trim();
      try {
        const res = await wifiFetch(
          `${state.wifiBase}/api/mkdir?path=${encodeURIComponent(p)}`,
          { method: 'POST' },
          8000
        );
        showToast(res.ok ? '已新建目录' : '新建目录失败');
        if (res.ok) loadWifiDir(state.wifiDir);
      } catch (_) {
        showToast('新建目录失败，请检查 Wi-Fi 连接');
      }
    });

    $('wifiRefreshBtn').addEventListener('click', async () => {
      if (!state.wifiOnline) {
        if (await loadWifiInfo()) {
          loadWifiDir(state.wifiDir);
        }
      } else {
        loadWifiDir(state.wifiDir);
      }
    });

    // If user refreshed while on Wi-Fi tab and has a saved address, auto-load directory immediately
    if ((state.activeWorkTab === 'wifi' || state.activeMobileTab === 'wifi') && state.wifiBase) {
      window.__espuneLoadWifi('/');
    }

    const wdz = $('wifiDropZone');
    wdz.addEventListener('click', () => $('wifiFileInput').click());
    $('wifiFileInput').addEventListener('change', (e) => {
      uploadWifiFiles(e.target.files);
      e.target.value = '';
    });
    wdz.addEventListener('dragover', (e) => {
      e.preventDefault();
      wdz.classList.add('over');
    });
    wdz.addEventListener('dragleave', () => wdz.classList.remove('over'));
    wdz.addEventListener('drop', (e) => {
      e.preventDefault();
      wdz.classList.remove('over');
      uploadWifiFiles(e.dataTransfer.files);
    });

    // PC keyboard shortcuts
    window.addEventListener('keydown', (e) => {
      const tag = document.activeElement && document.activeElement.tagName;
      const inInput = tag === 'INPUT' || tag === 'TEXTAREA';
      if (e.key === '/' && !inInput) {
        e.preventDefault();
        switchWorkTab('search');
        $('searchInput').focus();
        return;
      }
      if (inInput || !state.authorized) return;
      if (e.code === 'Space') {
        e.preventDefault();
        sendCmd('TOGGLE');
      } else if (e.key === 'ArrowRight') {
        sendCmd('NEXT');
      } else if (e.key === 'ArrowLeft') {
        sendCmd('PREV');
      }
    });
  }

  if (checkBluetoothSupport()) {
    tryAutoReconnect();
  }
  initClientName();
  loadActiveTabs();
  loadCachedIndex();
  bindEvents();
  applyLayoutPanels();
  renderPlayerState();
  updateConnectButton();
})();
