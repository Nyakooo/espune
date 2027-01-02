(function () {
  'use strict';

  const NUS_SERVICE = '6e400001-b5a3-f393-e0a9-e50e24dcca9e';
  const NUS_RX_CHAR = '6e400002-b5a3-f393-e0a9-e50e24dcca9e'; // Write to ESP32
  const NUS_TX_CHAR = '6e400003-b5a3-f393-e0a9-e50e24dcca9e'; // Notify from ESP32

  const FX_NAMES = ['原声', '醇厚低音', 'Livehouse', '空间 3D'];
  const MODE_NAMES = ['列表循环', '单曲循环', '随机播放'];
  const CACHE_KEY = 'espune_global_index_v1';

  const $ = (id) => document.getElementById(id);

  const state = {
    device: null,
    rxChar: null,
    txChar: null,
    connected: false,
    authorized: false,
    rxBuffer: '',
    writeQueue: Promise.resolve(),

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

    currentDir: '/',
    dirItems: [],
    loadingDir: false,

    allTracks: [],
    indexing: false,
  };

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

  // Detect browser compatibility on load (Android Chrome/Edge + iOS Bluefy)
  function checkBluetoothSupport() {
    if (!navigator.bluetooth) {
      const isIOS = /iPhone|iPad|iPod/i.test(navigator.userAgent);
      if (isIOS) {
        setBanner(
          '当前是 iOS Safari（苹果未开放网页蓝牙）。请在 App Store 安装免费的 Bluefy 浏览器打开本页面即可直连 Espune。',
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

  // Load cached global index for instant search even before re-syncing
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
        renderSearchResults();
      }
    } catch (_) {
      // ignore corrupt cache
    }
  }

  function saveCachedIndex() {
    try {
      const slim = state.allTracks.map(({ path, title, codec }) => ({ path, title, codec }));
      localStorage.setItem(CACHE_KEY, JSON.stringify(slim));
    } catch (_) {
      // quota exceeded, ignore
    }
  }

  // Serialized BLE write queue (splits UTF-8 payloads safely into <= 160-byte chunks)
  function sendCmd(cmd) {
    if (!state.rxChar || !state.connected) return Promise.resolve();
    const bytes = new TextEncoder().encode(cmd + '\n');
    state.writeQueue = state.writeQueue
      .then(async () => {
        for (let off = 0; off < bytes.length; off += 160) {
          const slice = bytes.slice(off, off + 160);
          if (state.rxChar.writeValueWithoutResponse) {
            await state.rxChar.writeValueWithoutResponse(slice);
          } else {
            await state.rxChar.writeValue(slice);
          }
        }
      })
      .catch((err) => {
        console.warn('[BLE write]', err);
      });
    return state.writeQueue;
  }

  function updateConnectButton() {
    const btn = $('connectBtn');
    const lbl = $('connectLabel');
    const sub = $('subStatus');
    btn.classList.remove('connected', 'pending');

    if (!state.connected) {
      lbl.textContent = '连接蓝牙';
      sub.textContent = 'HiFi 蓝牙遥控器';
    } else if (!state.authorized) {
      btn.classList.add('pending');
      lbl.textContent = '等待确认';
      sub.textContent = '请在 Espune 屏幕上点允许';
    } else {
      btn.classList.add('connected');
      lbl.textContent = '已连接';
      sub.textContent = 'Espune 已授权遥控';
    }
  }

  async function connectBle() {
    if (!checkBluetoothSupport()) return;

    if (state.connected && state.device && state.device.gatt.connected) {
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

      device.addEventListener('gattserverdisconnected', onDisconnected);
      state.device = device;

      setBanner('正在建立 BLE 连接…');
      const server = await device.gatt.connect();
      const service = await server.getPrimaryService(NUS_SERVICE);
      state.rxChar = await service.getCharacteristic(NUS_RX_CHAR);
      state.txChar = await service.getCharacteristic(NUS_TX_CHAR);

      await state.txChar.startNotifications();
      state.txChar.addEventListener('characteristicvaluechanged', onBleNotify);

      state.connected = true;
      state.authorized = false;
      state.rxBuffer = '';
      updateConnectButton();
      setBanner('已连上 Espune！请在播放器屏幕上选择「允许」并短按确认。', 'warn');

      // Ping SYNC so ESP32 immediately replies AUTH|OK (if already approved) or AUTH|WAIT
      setTimeout(() => sendCmd('SYNC'), 80);
      setTimeout(() => {
        if (state.connected && !state.authorized) sendCmd('SYNC');
      }, 700);
    } catch (err) {
      if (err && err.name === 'NotFoundError') {
        setBanner('');
      } else {
        setBanner('连接失败：' + (err.message || err), 'error');
      }
    }
  }

  function onDisconnected() {
    state.connected = false;
    state.authorized = false;
    state.rxChar = null;
    state.txChar = null;
    state.indexing = false;
    updateConnectButton();
    setBanner('蓝牙已断开，点击右上角可重新连接。');
  }

  const textDecoder = new TextDecoder('utf-8');
  function onBleNotify(event) {
    const chunk = textDecoder.decode(event.target.value, { stream: true });
    state.rxBuffer += chunk;

    let nl;
    while ((nl = state.rxBuffer.indexOf('\n')) >= 0) {
      const line = state.rxBuffer.slice(0, nl).replace(/\r$/, '');
      state.rxBuffer = state.rxBuffer.slice(nl + 1);
      if (line.length > 0) {
        handleBleLine(line);
      }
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
        if (!state.authorized) {
          state.authorized = true;
          updateConnectButton();
          setBanner('');
          showToast('Espune 已授权连接');
          requestDir('/');
          if (state.allTracks.length === 0) {
            requestGlobalIndex();
          }
        }
      } else if (status === 'DENY') {
        state.authorized = false;
        updateConnectButton();
        setBanner('播放器端已拒绝此次蓝牙连接请求。', 'error');
      }
      return;
    }

    if (tag === 'S' && parts.length >= 15) {
      if (!state.authorized) {
        state.authorized = true;
        updateConnectButton();
        setBanner('');
        showToast('Espune 已连接');
        requestDir('/');
        if (state.allTracks.length === 0) {
          requestGlobalIndex();
        }
      }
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
      return;
    }

    if (tag === 'L') {
      const sub = parts[1];
      if (sub === 'START') {
        state.currentDir = parts[2] || '/';
        state.dirItems = [];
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
        }
      } else if (sub === 'END') {
        state.indexing = false;
        saveCachedIndex();
        $('indexStats').textContent = `共收录 ${state.allTracks.length} 首歌曲 · 支持拼音首字母与模糊搜索`;
        renderSearchResults();
        showToast(`曲库索引同步完成 (${state.allTracks.length} 首)`);
      }
    }
  }

  function renderPlayerState() {
    $('trackTitle').textContent = state.trackTitle || '未选择歌曲';
    const folder = state.trackPath ? parentDirOf(state.trackPath) : '';
    $('trackFolder').textContent = folder ? `目录: ${folder}` : '从曲库或搜索中点选歌曲';

    const srK = (state.sampleRate / 1000).toFixed(1).replace(/\.0$/, '');
    const ext = state.trackPath ? state.trackPath.split('.').pop().toUpperCase() : 'HIFI';
    $('codecPill').textContent = `${ext} · ${srK}kHz`;
    $('fxPill').textContent = FX_NAMES[state.fx] || '原声';
    $('idxPill').textContent = state.trackCount > 0 ? `${state.trackIdx + 1} / ${state.trackCount}` : '0 / 0';

    $('orbBadge').classList.toggle('playing', state.playing);
    $('playIcon').innerHTML = state.playing
      ? '<rect x="6" y="5" width="4" height="14" rx="1"></rect><rect x="14" y="5" width="4" height="14" rx="1"></rect>'
      : '<path d="M8 5v14l11-7z"></path>';

    $('modeBtn').classList.toggle('active', state.mode !== 0);
    $('modeBtn').title = MODE_NAMES[state.mode] || '列表循环';

    if (!state.draggingSeek) {
      const durSec = Math.max(1, Math.floor(state.durMs / 1000));
      const posSec = Math.min(durSec, Math.floor(state.posMs / 1000));
      $('seekSlider').max = String(durSec);
      $('seekSlider').value = String(posSec);
      $('curTime').textContent = fmtTime(state.posMs);
      $('totTime').textContent = fmtTime(state.durMs);
    }

    if (!state.draggingVol) {
      $('volSlider').value = String(state.volume);
      $('volVal').textContent = `${state.volume}%`;
    }

    if (!state.draggingBri) {
      $('briSlider').value = String(state.brightness);
      $('briVal').textContent = `${state.brightness}%`;
    }

    if (!state.draggingMask) {
      $('maskSlider').value = String(state.mask);
      $('maskVal').textContent = `${state.mask}%`;
    }

    document.querySelectorAll('.fx-card').forEach((card) => {
      const idx = parseInt(card.dataset.fx, 10);
      card.classList.toggle('active', idx === state.fx);
    });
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
    icon.innerHTML = item.isDir
      ? '<svg width="18" height="18" viewBox="0 0 24 24" fill="currentColor"><path d="M10 4H4a2 2 0 0 0-2 2v12a2 2 0 0 0 2 2h16a2 2 0 0 0 2-2V8a2 2 0 0 0-2-2h-8l-2-2z"/></svg>'
      : '<svg width="17" height="17" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"><path d="M9 18V5l12-2v13"/><circle cx="6" cy="18" r="3"/><circle cx="18" cy="16" r="3"/></svg>';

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
      tag.className = 'codec-tag';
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
        switchTab('player');
      }
    });

    return btn;
  }

  function renderDirList() {
    const wrap = $('dirList');
    wrap.innerHTML = '';
    if (state.dirItems.length === 0) {
      wrap.innerHTML = '<div class="empty-state">此文件夹暂无可播放歌曲</div>';
      return;
    }
    for (const item of state.dirItems) {
      wrap.appendChild(createTrackRow(item, item.isDir ? '文件夹' : ''));
    }
  }

  function renderSearchResults() {
    const wrap = $('searchResults');
    const q = $('searchInput').value.trim();
    $('searchClear').classList.toggle('show', q.length > 0);

    if (state.allTracks.length === 0) {
      wrap.innerHTML = '<div class="empty-state">暂无曲库索引，连接后点击上方「同步全卡曲库」即可全局搜索</div>';
      return;
    }

    let matches;
    if (!q) {
      matches = state.allTracks.slice(0, 60);
    } else {
      matches = [];
      for (const t of state.allTracks) {
        const s = window.EspunePinyin.scoreTrack(t.searchIdx, q);
        if (s > 0) matches.push({ track: t, score: s });
      }
      matches.sort((a, b) => b.score - a.score);
      matches = matches.slice(0, 80).map((m) => m.track);
    }

    wrap.innerHTML = '';
    if (matches.length === 0) {
      wrap.innerHTML = `<div class="empty-state">未找到与「${q}」匹配的歌曲</div>`;
      return;
    }

    for (const t of matches) {
      const folder = parentDirOf(t.path);
      wrap.appendChild(createTrackRow({ isDir: false, path: t.path, title: t.title, codec: t.codec }, folder));
    }
  }

  function switchTab(name) {
    document.querySelectorAll('.panel').forEach((p) => p.classList.remove('active'));
    document.querySelectorAll('.nav-item').forEach((n) => n.classList.remove('active'));
    const panel = $('panel-' + name);
    const nav = document.querySelector(`.nav-item[data-tab="${name}"]`);
    if (panel) panel.classList.add('active');
    if (nav) nav.classList.add('active');
    if (name === 'library' && state.authorized && state.dirItems.length === 0 && !state.loadingDir) {
      requestDir(state.currentDir);
    }
  }

  // Bind UI events
  function bindEvents() {
    $('connectBtn').addEventListener('click', connectBle);

    document.querySelectorAll('.nav-item').forEach((btn) => {
      btn.addEventListener('click', () => switchTab(btn.dataset.tab));
    });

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
      switchTab('search');
      setTimeout(() => $('searchInput').focus(), 80);
    });

    // Progress seek slider
    const seekSlider = $('seekSlider');
    seekSlider.addEventListener('pointerdown', () => (state.draggingSeek = true));
    seekSlider.addEventListener('input', () => {
      state.draggingSeek = true;
      $('curTime').textContent = fmtTime(parseInt(seekSlider.value, 10) * 1000);
    });
    const commitSeek = () => {
      if (!state.draggingSeek) return;
      state.draggingSeek = false;
      sendCmd('SEEK:' + parseInt(seekSlider.value, 10));
    };
    seekSlider.addEventListener('change', commitSeek);
    seekSlider.addEventListener('pointerup', commitSeek);

    // Volume slider (throttled live updates)
    let lastVolSend = 0;
    const volSlider = $('volSlider');
    volSlider.addEventListener('pointerdown', () => (state.draggingVol = true));
    volSlider.addEventListener('input', () => {
      state.draggingVol = true;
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
      $('maskVal').textContent = `${maskSlider.value}%`;
    });
    const commitMask = () => {
      if (!state.draggingMask) return;
      state.draggingMask = false;
      sendCmd('MASK:' + parseInt(maskSlider.value, 10));
    };
    maskSlider.addEventListener('change', commitMask);
    maskSlider.addEventListener('pointerup', commitMask);

    // Search
    $('searchInput').addEventListener('input', renderSearchResults);
    $('searchClear').addEventListener('click', () => {
      $('searchInput').value = '';
      renderSearchResults();
      $('searchInput').focus();
    });
    $('syncIndexBtn').addEventListener('click', requestGlobalIndex);
  }

  checkBluetoothSupport();
  loadCachedIndex();
  bindEvents();
  updateConnectButton();
})();
