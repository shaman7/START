/* START v1.0.0 — веб-панель.
 * Только фактические данные с /api/* платы: без демо-режима и без заглушек.
 * Если страница открыта с диска (file://), сетевые запросы не выполняются.
 *
 * Как дополнять (window.App):
 *   App.registerPage('pid', { title, tab, icon, tileLabel, render, bind, onState })
 *   App.registerTab('id', { title, icon, render, bind, onState })
 *   App.api(path, { method, body })  -> { ok, status, data, off }
 *   App.onState(fn)                  -> fn(state, online) при каждом опросе платы
 *   App.go('#/more/pid'), App.toast(msg, err), App.confirm({...})
 */
'use strict';

(function () {
  const $ = (sel, root) => (root || document).querySelector(sel);
  const $$ = (sel, root) => Array.prototype.slice.call((root || document).querySelectorAll(sel));

  const LOCAL_FILE = location.protocol === 'file:';
  const POLL_MS = 2000;
  const THEME_KEY = 'esp-theme';

  const CAND = { idle: 'нет попытки подключения', connecting: 'подключение…', connected: 'подключено', failed: 'не удалось подключиться' };
  const INET = { offline: 'нет Wi-Fi', checking: 'проверка…', online: 'есть', no_internet: 'нет доступа' };
  const WIFI_MODE = { STA: 'STA — клиент', SETUP_AP: 'SETUP_AP — точка доступа настройки', AP: 'AP — точка доступа', AP_STA: 'AP_STA — точка доступа + клиент' };
  const RESET = {
    poweron: 'включение питания', ext: 'внешний сброс', sw: 'программный сброс', panic: 'паника',
    int_wdt: 'сторожевой таймер (int)', task_wdt: 'сторожевой таймер (task)', wdt: 'сторожевой таймер',
    deepsleep: 'выход из deep sleep', brownout: 'просадка питания', sdio: 'SDIO', unknown: 'неизвестно'
  };
  const MOD_STATE = {
    ready: 'готов', not_detected: 'не обнаружен', connected: 'подключён',
    disconnected: 'не подключён', disabled: 'выключен', not_implemented: 'не реализовано'
  };

  // ---------------------------------------------------------------- helpers

  function esc(v) {
    return String(v === null || v === undefined ? '' : v).replace(/[&<>"']/g, (c) => (
      { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]
    ));
  }

  function fmtBytes(n) {
    if (typeof n !== 'number' || !isFinite(n)) return '—';
    if (n >= 1048576) return (n / 1048576).toFixed(2) + ' МБ';
    if (n >= 1024) return (n / 1024).toFixed(1) + ' КБ';
    return n + ' Б';
  }

  function fmtUptime(ms) {
    let s = Math.floor((ms || 0) / 1000);
    const h = Math.floor(s / 3600); s -= h * 3600;
    const m = Math.floor(s / 60); s -= m * 60;
    if (h) return h + ' ч ' + m + ' мин ' + s + ' с';
    if (m) return m + ' мин ' + s + ' с';
    return s + ' с';
  }

  function fmtUptimeShort(ms) {
    let s = Math.floor((ms || 0) / 1000);
    const h = Math.floor(s / 3600); s -= h * 3600;
    const m = Math.floor(s / 60); s -= m * 60;
    if (h) return h + 'ч ' + (m < 10 ? '0' : '') + m + 'м';
    if (m) return m + 'м ' + (s < 10 ? '0' : '') + s + 'с';
    return s + 'с';
  }

  function setText(el, text, cls) {
    if (!el) return;
    el.textContent = text;
    if (cls !== undefined) el.className = cls;
  }

  // ---------------------------------------------------------------- API

  // Относительный путь: панель работает и в корне платы, и по /index.html.
  async function api(path, opt) {
    if (LOCAL_FILE) return { ok: false, status: 0, data: null, off: true };
    opt = opt || {};
    const method = opt.method || 'GET';
    const init = { method: method, cache: 'no-store', credentials: 'same-origin', headers: {} };
    if (opt.body !== undefined) {
      init.headers['Content-Type'] = 'application/json';
      init.body = JSON.stringify(opt.body);
    }
    const ctrl = typeof AbortController !== 'undefined' ? new AbortController() : null;
    const timer = ctrl ? setTimeout(() => ctrl.abort(), opt.timeoutMs || 6000) : null;
    if (ctrl) init.signal = ctrl.signal;
    let res;
    try {
      res = await fetch('api/' + path, init);
    } catch (e) {
      // сеть пропала или плата не отвечает — это «нет связи», а не ошибка JS
      if (timer) clearTimeout(timer);
      return { ok: false, status: 0, data: null, off: true };
    }
    if (timer) clearTimeout(timer);
    const text = await res.text();
    let data = null;
    if (text) {
      try { data = JSON.parse(text); } catch (e) { data = { raw: text }; }
    }
    return { ok: res.ok, status: res.status, data: data };
  }

  function errText(r) {
    if (LOCAL_FILE) return 'страница открыта с диска — откройте её по адресу платы';
    if (!r) return 'нет связи';
    if (r.off) return 'нет связи с устройством';
    if (r.status === 401) return 'нужна авторизация устройства (войдите в окне браузера)';
    if (r.data && r.data.error) return r.data.error;
    return 'HTTP ' + r.status;
  }

  // ---------------------------------------------------------------- sheets / toast

  function sheet(html) {
    const bg = $('#sheetBg');
    $('#sheet').innerHTML = html;
    bg.hidden = false;
    return $('#sheet');
  }

  function closeSheet() {
    $('#sheetBg').hidden = true;
    $('#sheet').innerHTML = '';
    if (sheet._resolve) { const r = sheet._resolve; sheet._resolve = null; r(false); }
  }

  function confirmBox(o) {
    return new Promise((resolve) => {
      const s = sheet(
        '<h2 class="sheet-title" id="sheetTitle">' + esc(o.title) + '</h2>' +
        '<p class="sub">' + esc(o.text || '') + '</p>' +
        '<div class="sheet-actions">' +
        '<button class="btn sec" type="button" data-act="no">' + esc(o.cancel || 'Отмена') + '</button>' +
        '<button class="btn' + (o.danger ? ' danger' : '') + '" type="button" data-act="yes">' + esc(o.ok || 'Да') + '</button>' +
        '</div>'
      );
      sheet._resolve = resolve;
      const done = (v) => {
        sheet._resolve = null;
        closeSheet();
        resolve(v);
      };
      $('[data-act="no"]', s).addEventListener('click', () => done(false));
      $('[data-act="yes"]', s).addEventListener('click', () => done(true));
      $('[data-act="no"]', s).focus();
    });
  }

  function toast(msg, isErr) {
    const el = $('#toast');
    el.textContent = msg;
    el.classList.toggle('err', !!isErr);
    el.hidden = false;
    clearTimeout(toast.t);
    toast.t = setTimeout(() => { el.hidden = true; }, isErr ? 4500 : 3000);
  }

  // ---------------------------------------------------------------- тема / полный экран

  function applyTheme(t) {
    document.documentElement.setAttribute('data-theme', t === 'light' ? 'light' : 'dark');
    const meta = $('meta[name="theme-color"]');
    if (meta) meta.setAttribute('content', t === 'light' ? '#ffffff' : '#161a21');
    $$('[data-theme-btn]').forEach((b) => b.classList.toggle('act', b.getAttribute('data-theme-btn') === t));
  }

  function setTheme(t) {
    try { localStorage.setItem(THEME_KEY, t); } catch (e) { /* приватный режим */ }
    applyTheme(t);
  }

  function initTheme() {
    let t = null;
    try { t = localStorage.getItem(THEME_KEY); } catch (e) { t = null; }
    if (t !== 'light' && t !== 'dark') {
      t = (window.matchMedia && window.matchMedia('(prefers-color-scheme: light)').matches) ? 'light' : 'dark';
    }
    applyTheme(t);
  }

  function initFullscreen() {
    const btn = $('#btnFull');
    if (!document.fullscreenEnabled || !document.documentElement.requestFullscreen) {
      btn.hidden = true;
      return;
    }
    const sync = () => {
      const on = !!document.fullscreenElement;
      btn.setAttribute('aria-label', on ? 'Выйти из полноэкранного режима' : 'На весь экран');
      btn.title = btn.getAttribute('aria-label');
    };
    btn.addEventListener('click', () => {
      if (document.fullscreenElement) document.exitFullscreen();
      else document.documentElement.requestFullscreen().catch(() => toast('Браузер не разрешил полный экран', true));
    });
    document.addEventListener('fullscreenchange', sync);
    sync();
  }

  // ---------------------------------------------------------------- App core

  const App = {
    state: null,
    online: false,
    tick: 0,
    tab: 'home',
    page: null,
    _tabs: {},
    _pages: {},
    _pageOrder: [],
    _hooks: [],
    _pollT: null,
    _pauseUntil: 0,
    api: api,
    errText: errText,
    toast: toast,
    confirm: confirmBox,
    setTheme: setTheme,
    go: go,
    registerTab: registerTab,
    registerPage: registerPage,
    registerTile: registerTile,
    onState: onState,
    poll: pollNow
  };

  function registerTab(id, def) {
    App._tabs[id] = {
      title: def.title || id, label: def.label || def.title || id, icon: def.icon || 'i-chip',
      render: def.render, bind: def.bind, onState: def.onState, _tiles: []
    };
  }

  function registerPage(id, def) {
    if (!App._pages[id]) App._pageOrder.push(id);
    App._pages[id] = {
      title: def.title || id, tab: def.tab || 'more', icon: def.icon || 'i-chip',
      tile: !!def.tileLabel, tileLabel: def.tileLabel || def.title || id,
      render: def.render, bind: def.bind, onState: def.onState
    };
  }

  // Плитка на вкладке «Ещё» без отдельной страницы: action(v) вызывается по нажатию.
  function registerTile(id, def) {
    App._tabs.more._tiles = App._tabs.more._tiles || [];
    App._tabs.more._tiles.push({ id: id, label: def.label || id, icon: def.icon || 'i-chip', action: def.action });
  }

  function onState(fn) {
    if (typeof fn === 'function') App._hooks.push(fn);
  }

  function emit() {
    App._hooks.forEach((fn) => { try { fn(App.state, App.online); } catch (e) { /* ошибка виджета не ломает опрос */ } });
  }

  function updateStatusbar() {
    const s = App.state;
    const dot = $('#stDot');
    if (!App.online || !s) {
      dot.className = 'dot bad';
      setText($('#stMode'), 'нет связи');
      setText($('#stUp'), '—');
      setText($('#stRam'), '—');
      setText($('#stRssi'), '—');
      return;
    }
    dot.className = 'dot ' + (s.wifi_connected ? 'ok' : 'bad');
    setText($('#stMode'), s.wifi_connected ? 'в сети' : (s.setup_mode ? 'точка доступа' : 'нет Wi-Fi'));
    setText($('#stUp'), fmtUptimeShort(s.uptime_ms));
    setText($('#stRam'), fmtBytes(s.heap_free));
    setText($('#stRssi'), s.wifi_connected ? s.rssi + ' dBm' : '—');
    if (s.version) setText($('#tbVer'), 'v' + s.version);
  }

  function applyStatus(s) {
    App.state = s;
    App.online = true;
    updateStatusbar();
    emit();
  }

  function setOffline() {
    App.online = false;
    updateStatusbar();
    emit();
  }

  function pausePolling(ms, until) {
    App._pauseUntil = Date.now() + ms;
    clearTimeout(App._pollT);
    App._pollT = setTimeout(pollNow, ms);
  }

  // Один опрос /api/status; страницы-действия (Wi-Fi, MQTT) могут вызвать его вне цикла.
  async function pollNow() {
    clearTimeout(App._pollT);
    if (LOCAL_FILE) return null;
    if (Date.now() < App._pauseUntil) {
      App._pollT = setTimeout(pollNow, Math.min(1000, Math.max(200, App._pauseUntil - Date.now())));
      return null;
    }
    let r = null;
    if (document.visibilityState === 'visible') {
      r = await api('status');
      App.tick++;
      if (r.ok && r.data && typeof r.data === 'object' && !Array.isArray(r.data)) applyStatus(r.data);
      else setOffline();
    }
    App._pollT = setTimeout(pollNow, POLL_MS);
    return r;
  }

  // ---------------------------------------------------------------- routing

  function parseHash() {
    const m = /^#\/([a-z0-9_-]+)(?:\/([a-z0-9_-]+))?/i.exec(location.hash || '');
    const tab = m && App._tabs[m[1]] ? m[1] : null;
    const page = m && m[2] && App._pages[m[2]] ? m[2] : null;
    return { tab: tab || 'home', page: page };
  }

  function go(hash) {
    if (location.hash === hash) { onHash(); return; }
    location.hash = hash;
  }

  function back() {
    go('#/' + (App.tab || 'home'));
  }

  function onHash() {
    const r = parseHash();
    const pg = r.page ? App._pages[r.page] : null;
    App.page = r.page;
    App.tab = pg ? pg.tab : r.tab;
    // Закрываем лист подтверждения при переходе: действие относится к прежнему экрану.
    if (!$('#sheetBg').hidden) closeSheet();
    render();
  }

  function pageUrl(tab, page) {
    return '#/' + tab + (page ? '/' + page : '');
  }

  function tilesHtml() {
    const tiles = [];
    App._pageOrder.forEach((id) => {
      const p = App._pages[id];
      if (p.tile && p.tab === 'more') tiles.push('<button class="tile" type="button" data-go="' + pageUrl(p.tab, id) + '"><svg><use href="#' + esc(p.icon) + '"/></svg><span>' + esc(p.tileLabel) + '</span></button>');
    });
    (App._tabs.more._tiles || []).forEach((t, i) => {
      tiles.push('<button class="tile" type="button" data-tile-act="' + i + '"><svg><use href="#' + esc(t.icon) + '"/></svg><span>' + esc(t.label) + '</span></button>');
    });
    return '<div class="tiles">' + tiles.join('') + '</div>';
  }

  function renderTabbar() {
    const r = parseHash();
    const active = r.page ? (App._pages[r.page] ? App._pages[r.page].tab : r.tab) : r.tab;
    const order = ['home', 'wifi', 'more'];
    $('#tabbar').innerHTML = order.filter((id) => App._tabs[id]).map((id) => {
      const t = App._tabs[id];
      const on = id === active;
      return '<button class="tab' + (on ? ' act' : '') + '" type="button" role="tab" aria-selected="' + on + '" data-go="' + pageUrl(id, null) + '">' +
        '<svg><use href="#' + esc(t.icon) + '"/></svg><span>' + esc(t.label) + '</span></button>';
    }).join('');
  }

  // Шаблоны страниц экранируют каждое значение через esc(); render() возвращает готовый HTML.
  function render() {
    const main = $('#view');
    App._hooks = [];
    const pg = App.page ? App._pages[App.page] : null;
    const tabId = pg ? pg.tab : App.tab;
    const tab = App._tabs[tabId] || App._tabs.home;
    const def = pg || tab;
    const isMore = !pg && tabId === 'more';
    $('#btnBack').hidden = !pg;
    const title = pg ? pg.title : (typeof tab.title === 'function' ? tab.title(App.state, App.online) : tab.title);
    setText($('#tbTitle'), title || 'START');
    main.innerHTML = isMore ? ('<div class="stack">' + tilesHtml() + '</div>') : (def.render ? def.render(App.state, App.online) : '');
    main.scrollTop = 0;
    if (isMore) bindMoreTiles(main);
    else if (def.bind) def.bind(main);
    if (def.onState) App.onState(def.onState);
    updateStatusbar();
    emit();
    renderTabbar();
  }

  function bindMoreTiles(root) {
    $$('[data-tile-act]', root).forEach((b) => {
      const t = (App._tabs.more._tiles || [])[+b.getAttribute('data-tile-act')];
      if (t && t.action) b.addEventListener('click', () => t.action(root));
    });
  }

  window.App = App;

  /* ---------------------------------------------------------------- Обзор */

  function row(k, id, v, cls) {
    return '<div class="row"><span class="row-k">' + esc(k) + '</span><span class="row-v' + (cls ? ' ' + cls : '') + '" id="' + id + '">' + esc(v) + '</span></div>';
  }

  const HOME_IDS = ['ovWifi', 'ovMode', 'ovInet', 'ovCand', 'ovRssi', 'ovUptime', 'ovHeap', 'ovOta', 'ovGuard', 'ovReset', 'ovAota', 'ovAuth'];

  function homeHtml() {
    return '<div class="stack">' +
      '<div class="banner warn" id="fileBanner" hidden>Страница открыта с диска — данные платы недоступны. Откройте адрес платы в браузере (например, http://192.168.4.1 в режиме настройки).</div>' +
      '<div class="banner bad" id="offlineBanner" hidden>Нет связи с платой. Проверьте Wi-Fi и адрес; данные ниже не получены.</div>' +
      '<div class="banner warn" id="recoveryBanner" hidden>Режим восстановления: три неудачных запуска подряд. Плата подняла точку доступа для настройки — исправьте Wi-Fi, MQTT или прошейте прошивку.</div>' +
      '<section class="card"><div class="card-head"><h2 class="card-title">Сеть</h2><span class="badge" id="ovWifiBadge">—</span></div>' +
        row('Wi-Fi', 'ovWifi', '—') + row('Режим', 'ovMode', '—') + row('Интернет', 'ovInet', '—') +
        row('Подключение', 'ovCand', '—') + row('Сигнал', 'ovRssi', '—') +
      '</section>' +
      '<section class="card"><div class="card-head"><h2 class="card-title">Система</h2></div>' +
        row('Время работы', 'ovUptime', '—') + row('Свободная RAM', 'ovHeap', '—') + row('Свободно под OTA', 'ovOta', '—') +
        row('Boot Guard', 'ovGuard', '—') + row('Причина сброса', 'ovReset', '—') +
        row('ArduinoOTA', 'ovAota', '—') + row('Авторизация', 'ovAuth', '—') +
      '</section>' +
      '<div class="slot" id="homeSlot">Место для виджетов проекта</div>' +
    '</div>';
  }

  function homeUpdate(v, s, online) {
    const el = (id) => document.getElementById(id);
    el('fileBanner').hidden = !LOCAL_FILE;
    if (LOCAL_FILE) { el('offlineBanner').hidden = true; el('recoveryBanner').hidden = true; return; }
    if (!online || !s) {
      el('offlineBanner').hidden = false;
      el('recoveryBanner').hidden = true;
      HOME_IDS.forEach((id) => setText(el(id), '—', 'row-v'));
      setText(el('ovWifiBadge'), 'нет связи', 'badge warn');
      return;
    }
    el('offlineBanner').hidden = true;
    el('recoveryBanner').hidden = !s.recovery_mode;

    setText(el('ovWifi'), s.wifi_connected ? (s.ssid + ' · ' + s.ip) : 'не подключено');
    setText(el('ovWifiBadge'), s.wifi_connected ? 'в сети' : (s.setup_mode ? 'точка доступа' : 'нет Wi-Fi'),
      'badge ' + (s.wifi_connected ? 'ok' : 'warn'));
    setText(el('ovMode'), WIFI_MODE[s.wifi_mode] || s.wifi_mode || '—');
    setText(el('ovInet'), INET[s.internet_state] || s.internet_state || '—',
      'row-v' + (s.internet_connected ? ' ok-t' : (s.internet_state === 'no_internet' ? ' warn-t' : '')));
    setText(el('ovCand'), CAND[s.wifi_candidate_state] || s.wifi_candidate_state || '—',
      'row-v' + (s.wifi_candidate_state === 'failed' ? ' err-t' : (s.wifi_candidate_state === 'connected' ? ' ok-t' : '')));
    setText(el('ovRssi'), s.wifi_connected ? (s.rssi + ' dBm') : '—');
    setText(el('ovUptime'), fmtUptime(s.uptime_ms));
    setText(el('ovHeap'), fmtBytes(s.heap_free));
    setText(el('ovOta'), fmtBytes(s.ota_free_bytes));
    setText(el('ovGuard'), s.boot_failures + ' подряд' + (s.recovery_mode ? ' · режим восстановления' : ''),
      'row-v' + (s.recovery_mode ? ' warn-t' : ''));
    setText(el('ovReset'), RESET[s.reset_reason] || s.reset_reason || '—');
    setText(el('ovAota'), s.arduino_ota_ready ? 'готова' : 'не запущена');
    setText(el('ovAuth'), s.auth_required ? 'включена (HTTP Basic)' : 'выключена');
    if (!App.page) setText(document.getElementById('tbTitle'), s.device || 'START');
  }

  registerTab('home', {
    label: 'Обзор', title: (s) => (s && s.device) || 'START', icon: 'i-home',
    render: homeHtml,
    bind: function (v) {
      App.onState((s, online) => homeUpdate(v, s, online));
    }
  });

  /* ---------------------------------------------------------------- Wi-Fi */

  const WIFI_TAB = {
    label: 'Wi-Fi', title: 'Wi-Fi', icon: 'i-wifi',
    render: function () {
      return '<div class="stack">' +
        '<section class="card"><div class="card-head"><h2 class="card-title">Сохранённые сети</h2>' +
          '<button class="btn sm sec" type="button" id="btnWifiReload">Обновить</button></div>' +
          '<div class="net-list" id="wifiSaved"><p class="sub small">загрузка…</p></div></section>' +
        '<section class="card"><div class="card-head"><h2 class="card-title">Поиск сетей</h2>' +
          '<button class="btn sm" type="button" id="btnScan">Сканировать</button></div>' +
          '<p class="msg" id="scanState" role="status"></p>' +
          '<div class="net-list" id="scanList"></div></section>' +
        '<form class="card" id="wifiForm" novalidate><div class="card-head"><h2 class="card-title">Новая сеть</h2></div>' +
          '<div class="field"><label for="wSsid">Имя сети (SSID)</label>' +
            '<input type="text" id="wSsid" maxlength="32" autocomplete="off" autocapitalize="none" spellcheck="false" placeholder="Например, Home_2.4G"></div>' +
          '<div class="field"><label for="wPass">Пароль</label>' +
            '<input type="password" id="wPass" maxlength="63" autocomplete="new-password" placeholder="8–63 символа; пусто — открытая сеть"></div>' +
          '<p class="msg" id="wifiCand" role="status"></p>' +
          '<button class="btn" type="submit" id="btnWifiSave">Подключить и сохранить</button>' +
        '</form>' +
      '</div>';
    },
    bind: function (v) {
      const btnReload = $('#btnWifiReload', v);
      btnReload.addEventListener('click', () => loadWifi(v));
      $('#btnScan', v).addEventListener('click', () => startScan(v));
      $('#wifiForm', v).addEventListener('submit', (e) => { e.preventDefault(); submitWifi(v); });
      loadWifi(v);
    }
  };
  registerTab('wifi', WIFI_TAB);

  async function loadWifi(v) {
    const out = $('#wifiSaved', v);
    if (!out) return;
    const r = await api('wifi/saved');
    if (!out.isConnected) return;
    if (!r.ok || !Array.isArray(r.data)) {
      out.innerHTML = '<p class="sub small">' + esc('не удалось загрузить: ' + errText(r)) + '</p>';
      return;
    }
    if (!r.data.length) {
      out.innerHTML = '<p class="sub small">нет сохранённых сетей</p>';
      return;
    }
    out.innerHTML = r.data.map((n) => (
      '<div class="net-row"><span class="name">' + esc(n.ssid) + '</span>' +
      (n.active ? '<span class="badge ok">активна</span>' : '') +
      '<button class="btn sm sec" type="button" data-del="' + esc(n.ssid) + '" aria-label="Удалить сеть ' + esc(n.ssid) + '">Удалить</button></div>'
    )).join('');
    $$('[data-del]', out).forEach((b) => {
      b.addEventListener('click', () => deleteWifi(v, b.getAttribute('data-del'), b));
    });
  }

  async function deleteWifi(v, ssid, btn) {
    const yes = await confirmBox({
      title: 'Удалить сеть?', text: '«' + ssid + '» будет удалена из памяти платы.',
      ok: 'Удалить', danger: true
    });
    if (!yes) return;
    btn.disabled = true;
    const r = await api('wifi/delete', { method: 'POST', body: { ssid: ssid } });
    if (r.ok) {
      toast('Сеть удалена: ' + ssid);
      loadWifi(v);
    } else {
      toast('Не удалось удалить: ' + errText(r), true);
      btn.disabled = false;
    }
  }

  async function startScan(v) {
    const btn = $('#btnScan', v);
    if (!btn || btn.disabled) return;
    btn.disabled = true;
    $('#scanList', v).innerHTML = '';
    setText($('#scanState', v), 'Сканирование…', 'msg');
    for (let tries = 1; tries <= 30; tries++) {
      const r = await api('wifi/scan');
      if (!v.isConnected) return;
      if (r.status === 202) {
        setText($('#scanState', v), 'Сканирование… (' + tries + ' с)', 'msg');
        await new Promise((res) => setTimeout(res, 1000));
        continue;
      }
      btn.disabled = false;
      if (r.status === 200 && Array.isArray(r.data)) {
        setText($('#scanState', v), r.data.length
          ? 'Найдено сетей: ' + r.data.length + '. Нажмите на сеть, чтобы подставить имя.'
          : 'Сети не найдены', 'msg');
        renderScan(v, r.data);
      } else if (r.status === 409) {
        setText($('#scanState', v), 'Сейчас идёт подключение к сети — дождитесь результата.', 'msg warn-t');
      } else {
        setText($('#scanState', v), 'Ошибка сканирования: ' + errText(r), 'msg err-t');
      }
      return;
    }
    btn.disabled = false;
    setText($('#scanState', v), 'Сканирование не завершилось за 30 секунд', 'msg err-t');
  }

  function renderScan(v, items) {
    const out = $('#scanList', v);
    out.innerHTML = items.map((it, i) => (
      '<button class="net" type="button" data-scan="' + i + '"><b>' + esc(it.ssid || '(скрытая сеть)') + '</b>' +
      '<span class="sub small">' + esc(it.rssi + ' dBm' + (it.secure ? ' · пароль' : '')) + '</span></button>'
    )).join('');
    $$('[data-scan]', out).forEach((b) => {
      b.addEventListener('click', () => {
        const it = items[+b.getAttribute('data-scan')];
        if (!it) return;
        $('#wSsid', v).value = it.ssid || '';
        const pass = $('#wPass', v);
        pass.value = '';
        if (it.secure) pass.focus(); else pass.blur();
      });
    });
  }

  async function submitWifi(v) {
    const ssidEl = $('#wSsid', v);
    const passEl = $('#wPass', v);
    const msg = $('#wifiCand', v);
    const btn = $('#btnWifiSave', v);
    const ssid = ssidEl.value.trim();
    const password = passEl.value;
    if (!ssid || ssid.length > 32) { toast('Укажите имя сети (1–32 символа)', true); ssidEl.focus(); return; }
    if (password.length > 0 && (password.length < 8 || password.length > 63)) {
      toast('Пароль должен быть 8–63 символа или пустой', true); passEl.focus(); return;
    }
    btn.disabled = true;
    setText(msg, 'Отправка…', 'msg');
    const r = await api('wifi', { method: 'POST', body: { ssid: ssid, password: password } });
    if (r.status === 202 || r.status === 409) {
      if (r.status === 409) setText(msg, 'Подключение уже идёт — ждём результат…', 'msg warn-t');
      else setText(msg, 'Подключение к «' + ssid + '»…', 'msg');
      await waitCandidate(v, ssid);
    } else {
      setText(msg, 'Ошибка: ' + errText(r), 'msg err-t');
      toast('Не удалось начать подключение', true);
    }
    if (btn.isConnected) btn.disabled = false;
  }

  // Опрашивает /api/status, пока кандидат не станет connected или failed. Сеть сохраняется платой только при connected.
  async function waitCandidate(v, ssid) {
    for (let i = 0; i < 40; i++) {
      const r = await api('status');
      if (!v.isConnected) return;
      if (!r.ok || !r.data) {
        setText($('#wifiCand', v), 'нет связи с устройством', 'msg err-t');
        return;
      }
      applyStatus(r.data);
      const st = r.data.wifi_candidate_state;
      if (st === 'connecting') {
        setText($('#wifiCand', v), 'Подключение к «' + ssid + '»…', 'msg');
        await new Promise((res) => setTimeout(res, 1000));
        continue;
      }
      if (st === 'connected') {
        setText($('#wifiCand', v), 'Подключено и сохранено: ' + r.data.ssid, 'msg ok-t');
        toast('Wi-Fi подключён: ' + r.data.ssid);
        $('#wPass', v).value = '';
        loadWifi(v);
      } else if (st === 'failed') {
        setText($('#wifiCand', v), 'Не удалось подключиться. Проверьте имя сети и пароль; сеть не сохранена.', 'msg err-t');
        toast('Не удалось подключиться', true);
      } else {
        setText($('#wifiCand', v), CAND[st] || '', 'msg');
      }
      return;
    }
    setText($('#wifiCand', v), 'Плата не ответила за 40 секунд — проверьте «Обзор».', 'msg warn-t');
  }

  /* ---------------------------------------------------------------- Ещё */

  registerTab('more', { label: 'Ещё', title: 'Ещё', icon: 'i-more' });

  /* ---------------------------------------------------------------- Модули */

  registerPage('modules', {
    title: 'Модули', tileLabel: 'Модули', tab: 'more', icon: 'i-chip',
    render: function () {
      return '<div class="stack"><section class="card">' +
        '<div class="card-head"><h2 class="card-title">Модули прошивки</h2>' +
          '<button class="btn sm sec" type="button" id="btnModReload">Обновить</button></div>' +
        '<div class="net-list" id="modList"><p class="sub small">загрузка…</p></div>' +
      '</section></div>';
    },
    bind: function (v) {
      $('#btnModReload', v).addEventListener('click', () => loadModules(v));
      loadModules(v);
    }
  });

  async function loadModules(v) {
    const out = $('#modList', v);
    if (!out) return;
    const r = await api('modules');
    if (!out.isConnected) return;
    if (!r.ok || !Array.isArray(r.data)) {
      out.innerHTML = '<p class="sub small">' + esc('не удалось загрузить: ' + errText(r)) + '</p>';
      return;
    }
    if (!r.data.length) {
      out.innerHTML = '<p class="sub small">модулей нет</p>';
      return;
    }
    out.innerHTML = r.data.map((m) => {
      const good = m.state === 'ready' || m.state === 'connected';
      const cls = good ? 'badge ok' : (m.state === 'not_detected' || m.state === 'disabled' ? 'badge warn' : 'badge');
      return '<div class="net-row"><span class="name">' + esc(m.name) + '</span>' +
        '<span class="' + cls + '">' + esc(MOD_STATE[m.state] || m.state || '—') + '</span></div>';
    }).join('');
  }

  /* ---------------------------------------------------------------- Экран (TFT) */

  registerPage('display', {
    title: 'Экран и подсветка', tileLabel: 'Экран', tab: 'more', icon: 'i-tft',
    render: function () {
      return '<div class="stack">' +
        '<div class="banner warn" id="dispOff" hidden>Дисплей не обнаружен или модуль TFT выключен — настройки экрана недоступны.</div>' +
        '<form class="card" id="dispForm">' +
          '<div class="card-head"><h2 class="card-title">Экран ST7789 + тач</h2></div>' +
          '<div class="field"><label for="dBr">Яркость подсветки: <span id="dBrVal" class="num">—</span>%</label>' +
            '<input type="range" id="dBr" min="0" max="100" step="5" value="70"></div>' +
          '<div class="field"><label for="dRot">Поворот</label>' +
            '<select id="dRot"><option value="0">0° — портрет</option><option value="1">90° — альбомная</option>' +
            '<option value="2">180° — портрет перевёрнут</option><option value="3">270° — альбомная перевёрнута</option></select></div>' +
          '<label class="check"><input type="checkbox" id="dMx"><span>Зеркало по X</span></label>' +
          '<label class="check"><input type="checkbox" id="dMy"><span>Зеркало по Y</span></label>' +
          '<p class="msg mt" id="dispState" role="status"></p>' +
          '<div class="grid-2 mt">' +
            '<button class="btn" type="submit" id="btnDispSave">Сохранить</button>' +
            '<button class="btn sec" type="button" id="btnTestPattern">Тестовый кадр</button>' +
          '</div>' +
        '</form>' +
      '</div>';
    },
    bind: function (v) {
      const form = $('#dispForm', v);
      form.addEventListener('submit', (e) => { e.preventDefault(); submitDisplay(v); });
      $('#dBr', v).addEventListener('input', () => { $('#dBrVal', v).textContent = $('#dBr', v).value; });
      $('#btnTestPattern', v).addEventListener('click', () => testPattern(v));
      loadDisplay(v);
    }
  });

  function applyDisplay(v, d) {
    $('#dBr', v).value = d.brightness;
    $('#dBrVal', v).textContent = d.brightness;
    $('#dRot', v).value = String(d.rotation);
    $('#dMx', v).checked = !!d.mirror_x;
    $('#dMy', v).checked = !!d.mirror_y;
  }

  async function loadDisplay(v) {
    const r = await api('display');
    if (!v.isConnected) return;
    if (r.status === 404) {
      $('#dispForm', v).hidden = true;
      $('#dispOff', v).hidden = false;
      return;
    }
    if (!r.ok) {
      setText($('#dispState', v), 'Не удалось прочитать настройки: ' + errText(r), 'msg mt err-t');
      return;
    }
    applyDisplay(v, r.data);
  }

  async function submitDisplay(v) {
    const btn = $('#btnDispSave', v);
    btn.disabled = true;
    const r = await api('display', {
      method: 'POST',
      body: {
        brightness: parseInt($('#dBr', v).value, 10),
        rotation: parseInt($('#dRot', v).value, 10),
        mirror_x: $('#dMx', v).checked,
        mirror_y: $('#dMy', v).checked
      }
    });
    btn.disabled = false;
    if (r.ok) {
      applyDisplay(v, r.data);
      setText($('#dispState', v), 'Сохранено', 'msg mt ok-t');
      toast('Настройки экрана сохранены');
    } else {
      setText($('#dispState', v), errText(r), 'msg mt err-t');
      toast('Ошибка: ' + errText(r), true);
    }
  }

  async function testPattern(v) {
    const r = await api('display', { method: 'POST', body: { test_pattern: true } });
    if (r.ok) setText($('#dispState', v), 'Тестовый кадр нарисован (в настройках не сохраняется)', 'msg mt');
    else {
      setText($('#dispState', v), errText(r), 'msg mt err-t');
      toast('Ошибка: ' + errText(r), true);
    }
  }

  /* ---------------------------------------------------------------- MQTT */

  registerPage('mqtt', {
    title: 'MQTT', tileLabel: 'MQTT', tab: 'more', icon: 'i-broker',
    render: function () {
      return '<div class="stack">' +
        '<form class="card" id="mqttForm" novalidate>' +
          '<div class="card-head"><h2 class="card-title">Брокер MQTT</h2></div>' +
          '<label class="check"><input type="checkbox" id="mEn"><span>MQTT включён</span></label>' +
          '<div class="field mt"><label for="mHost">Адрес брокера</label>' +
            '<input type="text" id="mHost" autocomplete="off" autocapitalize="none" spellcheck="false" placeholder="192.168.1.10 или broker.local"></div>' +
          '<div class="field"><label for="mPort">Порт</label>' +
            '<input type="number" id="mPort" inputmode="numeric" min="1" max="65535" placeholder="1883"></div>' +
          '<div class="field"><label for="mUser">Пользователь</label>' +
            '<input type="text" id="mUser" autocomplete="off" autocapitalize="none" spellcheck="false"></div>' +
          '<div class="field"><label for="mPass">Пароль</label>' +
            '<input type="password" id="mPass" maxlength="128" autocomplete="new-password">' +
            '<span class="sub small" id="mPassHint"></span></div>' +
          '<label class="check"><input type="checkbox" id="mClearPass"><span>Удалить сохранённый пароль</span></label>' +
          '<div class="field mt"><label for="mPrefix">Префикс топиков</label>' +
            '<input type="text" id="mPrefix" maxlength="64" autocomplete="off" autocapitalize="none" spellcheck="false" placeholder="start/cyd"></div>' +
          '<p class="msg mt" id="mqttState" role="status"></p>' +
          '<div class="grid-2 mt">' +
            '<button class="btn" type="submit" id="btnMqttSave">Сохранить</button>' +
            '<button class="btn sec" type="button" id="btnMqttTest">Проверить связь</button>' +
          '</div>' +
        '</form>' +
      '</div>';
    },
    bind: function (v) {
      $('#mqttForm', v).addEventListener('submit', (e) => { e.preventDefault(); submitMqtt(v); });
      $('#btnMqttTest', v).addEventListener('click', () => startMqttTest(v));
      loadMqtt(v, true);
    }
  });

  function renderMqtt(v, m, fillInputs) {
    if (fillInputs) {
      $('#mEn', v).checked = !!m.enabled;
      $('#mHost', v).value = m.host || '';
      $('#mPort', v).value = m.port || 1883;
      $('#mUser', v).value = m.user || '';
      $('#mPrefix', v).value = m.topic_prefix || '';
      $('#mPass', v).value = '';
      $('#mClearPass', v).checked = false;
    }
    setText($('#mPassHint', v), m.has_password ? 'Пароль сохранён; пустое поле оставит его без изменений.' : 'Пароль не задан.');
    let line;
    let cls = 'msg mt';
    if (m.test_state === 'testing') {
      line = 'Проверка подключения…';
    } else if (m.test_state === 'ok') {
      line = 'Проверка: подключение успешно'; cls += ' ok-t';
    } else if (m.test_state === 'failed') {
      line = 'Проверка: ошибка — ' + (m.last_error || 'без описания'); cls += ' err-t';
    } else if (!m.enabled) {
      line = 'MQTT выключен';
    } else if (m.connected) {
      line = 'Подключено к брокеру'; cls += ' ok-t';
    } else {
      line = 'Нет подключения к брокеру' + (m.last_error ? ' — ' + m.last_error : '');
    }
    const btn = $('#btnMqttTest', v);
    if (btn) btn.disabled = m.test_state === 'testing';
    setText($('#mqttState', v), line, cls);
  }

  async function loadMqtt(v, fillInputs) {
    const r = await api('mqtt');
    if (!v.isConnected) return;
    if (!r.ok) {
      setText($('#mqttState', v), 'Не удалось прочитать настройки: ' + errText(r), 'msg mt err-t');
      return;
    }
    renderMqtt(v, r.data, fillInputs);
    if (r.data.test_state === 'testing') pollMqttTest(v, 0);
  }

  async function submitMqtt(v) {
    const btn = $('#btnMqttSave', v);
    const port = parseInt($('#mPort', v).value, 10);
    if (!Number.isFinite(port) || port < 1 || port > 65535) { toast('Порт должен быть от 1 до 65535', true); $('#mPort', v).focus(); return; }
    const body = {
      enabled: $('#mEn', v).checked,
      host: $('#mHost', v).value.trim(),
      port: port,
      user: $('#mUser', v).value,
      topic_prefix: $('#mPrefix', v).value.trim()
    };
    if ($('#mClearPass', v).checked) body.password = '';
    else if ($('#mPass', v).value !== '') body.password = $('#mPass', v).value;
    btn.disabled = true;
    const r = await api('mqtt', { method: 'POST', body: body });
    if (!v.isConnected) return;
    btn.disabled = false;
    if (r.ok) {
      renderMqtt(v, r.data, true);
      toast('Настройки MQTT сохранены');
    } else {
      setText($('#mqttState', v), 'Ошибка: ' + errText(r), 'msg mt err-t');
      toast('Ошибка: ' + errText(r), true);
    }
  }

  async function startMqttTest(v) {
    const btn = $('#btnMqttTest', v);
    btn.disabled = true;
    const r = await api('mqtt/test', { method: 'POST' });
    if (!v.isConnected) return;
    if (r.status === 202) {
      if (r.data && r.data.test_state !== undefined) renderMqtt(v, r.data, false);
      pollMqttTest(v, 0);
      return;
    }
    btn.disabled = false;
    if (r.status === 409) toast('Проверка уже идёт', true);
    else {
      setText($('#mqttState', v), 'Не удалось запустить проверку: ' + errText(r), 'msg mt err-t');
      toast('Не удалось запустить проверку', true);
    }
  }

  async function pollMqttTest(v, tries) {
    if (tries > 25) {
      $('#btnMqttTest', v).disabled = false;
      setText($('#mqttState', v), 'Проверка не завершилась за 25 с', 'msg mt err-t');
      return;
    }
    const r = await api('mqtt');
    if (!v.isConnected) return;
    if (!r.ok) {
      $('#btnMqttTest', v).disabled = false;
      setText($('#mqttState', v), errText(r), 'msg mt err-t');
      return;
    }
    renderMqtt(v, r.data, false);
    if (r.data.test_state === 'testing') {
      setTimeout(() => pollMqttTest(v, tries + 1), 1000);
      return;
    }
    if (r.data.test_state === 'ok') toast('MQTT: подключение успешно');
    else if (r.data.test_state === 'failed') toast('MQTT: ошибка — ' + (r.data.last_error || 'без описания'), true);
  }

  /* ---------------------------------------------------------------- OTA */

  registerPage('ota', {
    title: 'Обновление прошивки', tileLabel: 'Прошивка', tab: 'more', icon: 'i-ota',
    render: function () {
      return '<div class="stack"><form class="card" id="otaForm" novalidate>' +
        '<div class="card-head"><h2 class="card-title">Прошивка по воздуху (OTA)</h2></div>' +
        '<p class="sub small">Файл <b>.bin</b> из сборки (.pio/build/esp32dev/firmware.bin). Свободно под OTA: <span id="otaFree" class="num ok-t">—</span>.</p>' +
        '<div class="field mt"><label for="otaFile">Файл прошивки</label>' +
          '<input type="file" id="otaFile" accept=".bin,application/octet-stream"></div>' +
        '<div class="bar" id="otaBarWrap" hidden><i id="otaBar"></i></div>' +
        '<p class="msg mt" id="otaMsg" role="status"></p>' +
        '<button class="btn mt" type="submit" id="btnOta">Прошить</button>' +
        '<button class="btn mt" type="button" id="btnOtaReboot" hidden>Перезагрузить плату</button>' +
      '</form></div>';
    },
    bind: function (v) {
      $('#otaForm', v).addEventListener('submit', (e) => { e.preventDefault(); otaSubmit(v); });
      $('#btnOtaReboot', v).addEventListener('click', () => otaReboot(v));
      const apply = (s) => { if (s) setText($('#otaFree', v), fmtBytes(s.ota_free_bytes)); };
      apply(App.state);
      App.onState((s) => apply(s));
    }
  });

  function otaSubmit(v) {
    const f = $('#otaFile', v).files[0];
    if (!f) { toast('Выберите файл прошивки', true); return; }
    if (!/\.bin$/i.test(f.name)) { toast('Нужен файл прошивки .bin', true); return; }
    if (LOCAL_FILE) { toast(errText(null), true); return; }
    const btn = $('#btnOta', v);
    const bar = $('#otaBar', v);
    const wrap = $('#otaBarWrap', v);
    const msg = $('#otaMsg', v);
    btn.disabled = true;
    wrap.hidden = false;
    bar.style.width = '0';
    setText(msg, 'Отправка: 0%', 'msg mt');

    const xhr = new XMLHttpRequest();
    xhr.open('POST', 'api/ota');
    xhr.timeout = 120000;
    xhr.upload.onprogress = (ev) => {
      if (!ev.lengthComputable) return;
      const pct = Math.round((ev.loaded / ev.total) * 100);
      bar.style.width = pct + '%';
      setText(msg, 'Отправка: ' + pct + '%', 'msg mt');
    };
    const finish = (ok, text) => {
      btn.disabled = false;
      if (!v.isConnected) return;
      if (ok) {
        // Прошивка пишется в неактивный OTA-слот; плата перезагрузится только по команде.
        bar.style.width = '100%';
        setText(msg, 'Прошивка записана. Перезагрузите плату, чтобы она запустилась.', 'msg mt ok-t');
        toast('Прошивка записана');
        $('#btnOtaReboot', v).hidden = false;
        $('#btnOtaReboot', v).focus();
      } else {
        setText(msg, 'Ошибка: ' + text, 'msg mt err-t');
        toast('Ошибка прошивки', true);
      }
    };
    xhr.onload = () => {
      let data = null;
      try { data = JSON.parse(xhr.responseText); } catch (e) { data = null; }
      if (xhr.status === 200) finish(true);
      else if (xhr.status === 401) finish(false, 'нужна авторизация устройства (войдите в окне браузера)');
      else finish(false, (data && data.error) || ('HTTP ' + xhr.status));
    };
    xhr.onerror = () => finish(false, 'нет связи — отправка прервана');
    xhr.ontimeout = () => finish(false, 'истекло время ожидания');
    const fd = new FormData();
    fd.append('firmware', f, f.name);
    xhr.send(fd);
  }

  async function otaReboot(v) {
    const btn = $('#btnOtaReboot', v);
    btn.disabled = true;
    const r = await api('reboot', { method: 'POST' });
    if (!v.isConnected) return;
    if (r.ok || r.status === 202) {
      setText($('#otaMsg', v), 'Плата перезагружается, ждём ответа…', 'msg mt');
      pausePolling(7000, 0);
      waitOnline(v, 0);
    } else {
      btn.disabled = false;
      setText($('#otaMsg', v), 'Не удалось перезагрузить: ' + errText(r), 'msg mt err-t');
    }
  }

  async function waitOnline(v, tries) {
    if (tries > 40) {
      setText($('#otaMsg', v), 'Плата не ответила за 60 с — проверьте «Обзор».', 'msg mt warn-t');
      return;
    }
    const r = await api('status');
    if (!v.isConnected) return;
    if (r.ok && r.data) {
      applyStatus(r.data);
      $('#btnOtaReboot', v).hidden = true;
      $('#btnOtaReboot', v).disabled = false;
      setText($('#otaMsg', v), 'Плата снова на связи. Версия: ' + (r.data.version || '—'), 'msg mt ok-t');
      toast('Плата снова на связи');
      return;
    }
    setTimeout(() => waitOnline(v, tries + 1), 1500);
  }

  /* ---------------------------------------------------------------- Логи */

  registerPage('logs', {
    title: 'Журнал событий', tileLabel: 'Логи', tab: 'more', icon: 'i-logs',
    render: function () {
      return '<div class="stack"><section class="card">' +
        '<div class="card-head"><h2 class="card-title">Журнал (RAM, 80 строк)</h2>' +
          '<button class="btn sm sec" type="button" id="btnLogs">Обновить</button></div>' +
        '<pre class="logbox" id="logBox" tabindex="0" aria-label="Журнал событий">загрузка…</pre>' +
      '</section></div>';
    },
    bind: function (v) {
      $('#btnLogs', v).addEventListener('click', () => loadLogs(v));
      loadLogs(v);
      App.onState((s, online) => {
        if (online && App.tick % 2 === 0) loadLogs(v);
      });
    }
  });

  async function loadLogs(v) {
    const box = $('#logBox', v);
    if (!box) return;
    const r = await api('logs');
    if (!box.isConnected) return;
    if (!r.ok || !r.data || !Array.isArray(r.data.lines)) {
      box.textContent = 'не удалось загрузить: ' + errText(r);
      return;
    }
    box.textContent = r.data.lines.length ? r.data.lines.join('\n') : '(журнал пуст)';
    box.scrollTop = box.scrollHeight;
  }

  /* ---------------------------------------------------------------- Устройство */

  registerPage('device', {
    title: 'Устройство', tileLabel: 'Устройство', tab: 'more', icon: 'i-dev',
    render: function () {
      return '<div class="stack">' +
        '<form class="card" id="cfgForm" novalidate>' +
          '<div class="card-head"><h2 class="card-title">Параметры устройства</h2></div>' +
          '<div class="field"><label for="cName">Имя устройства</label>' +
            '<input type="text" id="cName" maxlength="32" autocomplete="off"></div>' +
          '<div class="field"><label for="cNtp">Сервер NTP</label>' +
            '<input type="text" id="cNtp" maxlength="64" autocomplete="off" autocapitalize="none" spellcheck="false" placeholder="pool.ntp.org"></div>' +
          '<div class="field"><label for="cTz">Часовой пояс, минут от UTC</label>' +
            '<input type="number" id="cTz" inputmode="numeric" min="-720" max="840" step="15">' +
            '<span class="sub small">Например, −120 для UTC+2, 0 для UTC</span></div>' +
          '<p class="msg mt" id="cfgState" role="status"></p>' +
          '<button class="btn" type="submit" id="btnCfgSave">Сохранить</button>' +
        '</form>' +
        '<section class="card"><div class="card-head"><h2 class="card-title">Резервная копия</h2></div>' +
          '<p class="sub small">config.json содержит настройки без паролей Wi-Fi и MQTT.</p>' +
          '<div class="grid-2 mt">' +
            '<a class="btn sec" id="btnExport" href="api/export" download="config.json" role="button">Скачать</a>' +
            '<button class="btn sec" type="button" id="btnImport">Загрузить</button>' +
          '</div>' +
          '<input type="file" id="impFile" accept="application/json,.json" hidden>' +
          '<p class="msg mt" id="cfgImp" role="status"></p>' +
        '</section>' +
      '</div>';
    },
    bind: function (v) {
      $('#cfgForm', v).addEventListener('submit', (e) => { e.preventDefault(); submitConfig(v); });
      $('#btnExport', v).addEventListener('click', (e) => {
        if (!LOCAL_FILE) return;
        e.preventDefault();
        toast(errText(null), true);
      });
      $('#btnImport', v).addEventListener('click', () => $('#impFile', v).click());
      $('#impFile', v).addEventListener('change', () => importConfig(v));
      loadConfig(v);
    }
  });

  function applyConfig(v, c) {
    $('#cName', v).value = c.device_name || '';
    $('#cNtp', v).value = c.ntp_server || '';
    $('#cTz', v).value = c.tz_offset_min == null ? '' : c.tz_offset_min;
  }

  async function loadConfig(v) {
    const r = await api('config');
    if (!v.isConnected) return;
    if (!r.ok) {
      setText($('#cfgState', v), 'Не удалось прочитать параметры: ' + errText(r), 'msg mt err-t');
      return;
    }
    applyConfig(v, r.data);
  }

  async function submitConfig(v) {
    const tz = parseInt($('#cTz', v).value, 10);
    if (!Number.isFinite(tz) || tz < -720 || tz > 840) {
      toast('Часовой пояс: число от −720 до 840 минут', true);
      $('#cTz', v).focus();
      return;
    }
    const btn = $('#btnCfgSave', v);
    btn.disabled = true;
    const r = await api('config', {
      method: 'POST',
      body: {
        device_name: $('#cName', v).value.trim(),
        ntp_server: $('#cNtp', v).value.trim(),
        tz_offset_min: tz
      }
    });
    btn.disabled = false;
    if (!v.isConnected) return;
    if (r.ok) {
      applyConfig(v, r.data);
      setText($('#cfgState', v), 'Сохранено', 'msg mt ok-t');
      toast('Параметры устройства сохранены');
      pollNow();
    } else {
      setText($('#cfgState', v), 'Ошибка: ' + errText(r), 'msg mt err-t');
      toast('Ошибка: ' + errText(r), true);
    }
  }

  async function importConfig(v) {
    const input = $('#impFile', v);
    const f = input.files[0];
    const msg = $('#cfgImp', v);
    if (!f) return;
    let obj;
    try {
      obj = JSON.parse(await f.text());
    } catch (e) {
      input.value = '';
      setText(msg, 'Файл не является корректным JSON', 'msg mt err-t');
      toast('Файл не является корректным JSON', true);
      return;
    }
    if (!obj || typeof obj !== 'object' || Array.isArray(obj)) {
      input.value = '';
      setText(msg, 'Ожидался объект настроек config.json', 'msg mt err-t');
      toast('Ожидался объект настроек config.json', true);
      return;
    }
    setText(msg, 'Импорт…', 'msg mt');
    const r = await api('import', { method: 'POST', body: obj });
    input.value = '';
    if (!v.isConnected) return;
    if (r.ok) {
      setText(msg, 'Настройки импортированы', 'msg mt ok-t');
      toast('Настройки импортированы');
      loadConfig(v);
    } else {
      setText(msg, 'Импорт отклонён: ' + errText(r), 'msg mt err-t');
      toast('Импорт отклонён: ' + errText(r), true);
    }
  }

  /* ---------------------------------------------------------------- Система */

  registerPage('system', {
    title: 'Система', tileLabel: 'Система', tab: 'more', icon: 'i-power',
    render: function () {
      return '<div class="stack">' +
        '<section class="card"><div class="card-head"><h2 class="card-title">Системные действия</h2></div>' +
          '<p class="sub small">Перезагрузка сохраняет настройки. Полный сброс удаляет Wi-Fi, MQTT, экран и параметры устройства.</p>' +
          '<p class="msg mt" id="sysState" role="status"></p>' +
          '<div class="grid-2 mt">' +
            '<button class="btn" type="button" id="btnReboot">Перезагрузить</button>' +
            '<button class="btn danger" type="button" id="btnFactory">Полный сброс</button>' +
          '</div>' +
        '</section>' +
      '</div>';
    },
    bind: function (v) {
      $('#btnReboot', v).addEventListener('click', () => doReboot(v));
      $('#btnFactory', v).addEventListener('click', () => doFactoryReset(v));
    }
  });

  async function doReboot(v) {
    const yes = await confirmBox({
      title: 'Перезагрузить плату?', text: 'Веб-панель будет недоступна несколько секунд.',
      ok: 'Перезагрузить'
    });
    if (!yes) return;
    const r = await api('reboot', { method: 'POST' });
    if (r.status === 202) {
      setText($('#sysState', v), 'Плата перезагружается, опрос возобновится через 7 секунд.', 'msg mt');
      toast('Команда перезагрузки отправлена');
      pausePolling(7000, 0);
    } else {
      setText($('#sysState', v), 'Ошибка: ' + errText(r), 'msg mt err-t');
      toast('Ошибка: ' + errText(r), true);
    }
  }

  async function doFactoryReset(v) {
    const yes = await confirmBox({
      title: 'Сбросить плату к заводским настройкам?',
      text: 'Все сохранённые сети Wi-Fi, настройки MQTT, экрана и устройства будут удалены. Отменить нельзя.',
      ok: 'Сбросить', danger: true
    });
    if (!yes) return;
    const r = await api('factory-reset', { method: 'POST' });
    if (r.status === 202) {
      setText($('#sysState', v), 'Настройки удаляются, плата перезагружается.', 'msg mt');
      toast('Сброс выполнен, плата перезагружается');
      pausePolling(10000, 0);
    } else {
      setText($('#sysState', v), 'Ошибка: ' + errText(r), 'msg mt err-t');
      toast('Ошибка: ' + errText(r), true);
    }
  }

  /* ---------------------------------------------------------------- init */

  function init() {
    initTheme();
    const tb = $('#btnTheme');
    if (tb) {
      tb.addEventListener('click', () => {
        setTheme(document.documentElement.getAttribute('data-theme') === 'light' ? 'dark' : 'light');
      });
    }
    initFullscreen();
    $('#btnBack').addEventListener('click', back);
    $('#sheetBg').addEventListener('click', (e) => { if (e.target === $('#sheetBg')) closeSheet(); });
    document.addEventListener('keydown', (e) => {
      if (e.key === 'Escape' && !$('#sheetBg').hidden) closeSheet();
    });
    // Переходы по data-go (вкладки, плитки «Ещё») — один обработчик на документ.
    document.addEventListener('click', (e) => {
      const el = e.target && e.target.closest ? e.target.closest('[data-go]') : null;
      if (!el) return;
      e.preventDefault();
      go(el.getAttribute('data-go'));
    });
    window.addEventListener('hashchange', onHash);
    document.addEventListener('visibilitychange', () => {
      if (document.visibilityState === 'visible' && !LOCAL_FILE) pollNow();
    });
    onHash();
    if (!LOCAL_FILE) pollNow();
  }

  init();
})();
