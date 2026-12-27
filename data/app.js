(() => {
  'use strict';
  const $ = (s, root = document) => root.querySelector(s);
  const $$ = (s, root = document) => [...root.querySelectorAll(s)];
  let selectedFile = null;
  let lastApiError = '';

  function toast(msg, kind = 'info') {
    const el = document.createElement('div');
    el.className = 'toast' + (kind === 'error' ? ' toast-error' : '');
    el.textContent = msg;
    $('#toasts').append(el);
    setTimeout(() => el.remove(), 4200);
  }
  function showApiError(message, notify = true) {
    const box = $('#apiError');
    if (box) { box.textContent = 'Ошибка связи с устройством: ' + message; box.classList.remove('hidden'); }
    if (notify && lastApiError !== message) toast('Ошибка: ' + message, 'error');
    lastApiError = message;
  }
  function clearApiError() {
    const box = $('#apiError');
    if (box) { box.textContent = ''; box.classList.add('hidden'); }
    lastApiError = '';
  }
  async function api(path, options = {}) {
    let response;
    try { response = await fetch(path, { cache: 'no-store', ...options }); }
    catch (e) { throw new Error('нет ответа (' + (e && e.message ? e.message : 'network') + ')'); }
    const raw = await response.text();
    let data = null;
    if (raw) { try { data = JSON.parse(raw); } catch { data = raw; } }
    if (!response.ok) {
      const detail = data && typeof data === 'object' && data.error ? data.error : 'HTTP ' + response.status;
      throw new Error(detail);
    }
    return { status: response.status, data };
  }
  const delay = ms => new Promise(resolve => setTimeout(resolve, ms));
  const escapeHtml = value => String(value ?? '').replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));

  function fmtUptime(ms) {
    const s = Math.floor((ms || 0) / 1000);
    return [Math.floor(s / 3600), Math.floor((s % 3600) / 60), s % 60]
      .map(v => String(v).padStart(2, '0')).join(':');
  }
  function go(page) {
    $$('.page').forEach(p => p.classList.toggle('active', p.id === 'page-' + page));
    $$('.nav-item').forEach(b => b.classList.toggle('active', b.dataset.page === page));
    $('#crumbName').textContent = ({ overview: 'Обзор', network: 'Сеть', modules: 'Модули', system: 'Система' })[page] || page;
    $('#sidebar').classList.remove('open');
    $('#scrim').classList.remove('show');
  }
  function applyStatus(d) {
    if (!d || typeof d !== 'object') throw new Error('неверный формат /api/status');
    $('#sideDevice').textContent = d.device || 'START';
    $('#deviceName').textContent = d.device || '—';
    $('#boardProfile').textContent = d.board || '—';
    $('#boardName').textContent = d.board || '—';
    $('#fwVersion').textContent = d.version ? 'v' + d.version : '—';
    $('#fwName').textContent = d.version ? 'START ' + d.version : '—';
    $('#rssiValue').textContent = d.wifi_connected ? d.rssi : '—';
    $('#wifiModeValue').textContent = d.wifi_mode || '—';
    $('#internetStatus').textContent = !d.wifi_connected ? 'Нет Wi-Fi' : (!d.internet_checked ? 'Проверка…' : (d.internet_connected ? 'Доступен' : 'Нет доступа'));
    $('#heapValue').textContent = Number.isFinite(Number(d.heap_free)) ? Math.round(Number(d.heap_free) / 1024) : '—';
    $('#uptimeValue').textContent = fmtUptime(d.uptime_ms);
    $('#ipValue').textContent = d.ip || '—';
    $('#ssidValue').textContent = d.ssid || '—';
    $('#displayFlag').textContent = d.display_enabled ? 'Включён' : 'Выключен';
    $('#arduinoOtaStatus').textContent = d.arduino_ota_ready ? 'Активен' : 'Ожидание Wi-Fi';
    $('#connectionLabel').textContent = d.recovery_mode ? 'RECOVERY' : (d.wifi_connected ? 'ONLINE' : (String(d.wifi_mode || '').includes('AP') ? 'AP MODE' : 'OFFLINE'));
    $('#sideStatus').textContent = d.ip || d.wifi_mode || '—';
  }
  async function refreshStatus(notify = false) {
    try {
      const {data} = await api('/api/status');
      applyStatus(data);
      clearApiError();
    } catch (e) {
      $('#connectionLabel').textContent = 'API ERROR';
      $('#sideStatus').textContent = 'Нет связи';
      showApiError(e.message, notify);
    }
  }
  async function loadSavedWifi() {
    const root = $('#savedWifiList');
    try {
      const {data} = await api('/api/wifi/saved');
      if (!Array.isArray(data)) throw new Error('неверный формат списка Wi-Fi');
      if (!data.length) {
        root.innerHTML = '<div class="event"><span class="event-text">Нет сохранённых сетей</span></div>';
        return;
      }
      root.innerHTML = data.map(n =>
        '<div class="event"><span class="event-mark ' + (n.active ? '' : 'info') + '"></span><span class="event-text">' +
        escapeHtml(n.ssid) + (n.active ? ' (активная)' : '') +
        '</span><button class="text-btn" data-del-wifi="' + escapeHtml(n.ssid) + '" aria-label="Удалить сеть">×</button></div>'
      ).join('');
      $$('[data-del-wifi]', root).forEach(btn => btn.addEventListener('click', async () => {
        const ssid = btn.dataset.delWifi;
        if (!confirm('Удалить сохранённую сеть «' + ssid + '»?')) return;
        btn.disabled = true;
        try {
          await api('/api/wifi/delete', {method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({ssid})});
          toast('Сеть удалена: ' + ssid);
          await loadSavedWifi();
        } catch (e) { btn.disabled = false; showApiError(e.message); }
      }));
    } catch (e) {
      root.innerHTML = '<div class="event"><span class="event-mark warn"></span><span class="event-text">Не удалось загрузить сети: ' + escapeHtml(e.message) + '</span></div>';
      showApiError(e.message, false);
    }
  }

  $('#scanWifiBtn').onclick = async () => {
    const btn = $('#scanWifiBtn'), sel = $('#wifiScanList');
    btn.disabled = true; btn.textContent = 'Сканирование…';
    sel.innerHTML = '<option value="">Выполняется поиск…</option>';
    try {
      let list = null;
      for (let i = 0; i < 45; i++) {
        const result = await api('/api/wifi/scan');
        if (result.status === 202) { await delay(650); continue; }
        if (!Array.isArray(result.data)) throw new Error('неверный формат результатов сканирования');
        list = result.data; break;
      }
      if (list === null) throw new Error('тайм-аут сканирования (ожидали завершение до 30 секунд)');
      sel.innerHTML = '<option value="">— Выберите сеть (' + list.length + ') —</option>' +
        list.map(n => '<option value="' + escapeHtml(n.ssid) + '">' + escapeHtml(n.ssid) +
          ' (' + escapeHtml(n.rssi) + ' dBm' + (n.secure ? ' 🔒' : '') + ')</option>').join('');
      toast('Найдено сетей: ' + list.length);
      clearApiError();
    } catch (e) {
      sel.innerHTML = '<option value="">Ошибка сканирования</option>';
      showApiError(e.message);
    } finally { btn.disabled = false; btn.textContent = '↻ Сканировать сети'; }
  };
  $('#wifiScanList').onchange = e => { if (e.target.value) $('#wifiSsidInput').value = e.target.value; };

  $('#saveWifiBtn').onclick = async () => {
    const ssid = $('#wifiSsidInput').value.trim(), password = $('#wifiPassInput').value;
    if (!ssid) return toast('Введите SSID', 'error');
    const btn = $('#saveWifiBtn'); btn.disabled = true;
    try {
      const accepted = await api('/api/wifi', {method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({ssid,password})});
      if (accepted.status !== 202) throw new Error('неожиданный ответ API: HTTP ' + accepted.status);
      toast('Запрос принят. Проверяю подключение…');
      let state = 'pending';
      for (let i = 0; i < 35; i++) {
        await delay(1000);
        const {data} = await api('/api/status');
        state = data.wifi_candidate_state || 'idle';
        if (state === 'connected' || state === 'failed') break;
      }
      if (state === 'connected') { toast('Wi-Fi подключён, настройки сохранены'); clearApiError(); await loadSavedWifi(); }
      else if (state === 'failed') { showApiError('не удалось подключиться к ' + ssid + '; прежние настройки сохранены'); }
      else toast('Проверка подключения ещё продолжается');
      await refreshStatus(false);
    } catch (e) { showApiError(e.message); }
    finally { btn.disabled = false; }
  };

  $('#rebootBtn').onclick = async () => {
    if (!confirm('Перезагрузить устройство?')) return;
    const btn = $('#rebootBtn'); btn.disabled = true;
    try {
      const result = await api('/api/reboot', {method:'POST'});
      if (result.status !== 202) throw new Error('неожиданный ответ API: HTTP ' + result.status);
      toast('Перезагрузка принята устройством');
    } catch (e) { showApiError(e.message); btn.disabled = false; }
  };

  $('#firmwareFile').onchange = e => {
    selectedFile = e.target.files[0] || null;
    $('#fileName').textContent = selectedFile ? selectedFile.name : 'Выбрать файл .bin';
    $('#startOta').disabled = !selectedFile;
  };
  $('#startOta').onclick = () => {
    if (!selectedFile) return;
    const btn = $('#startOta'), xhr = new XMLHttpRequest(), fd = new FormData();
    fd.append('firmware', selectedFile);
    $('#otaProgress').classList.remove('hidden');
    $('#otaBar').style.width = '0%';
    $('#otaStatus').textContent = 'Подготовка загрузки…';
    btn.disabled = true;
    xhr.open('POST', '/api/ota');
    xhr.upload.onprogress = e => {
      if (e.lengthComputable) {
        const pct = Math.round(e.loaded / e.total * 100);
        $('#otaBar').style.width = pct + '%';
        $('#otaStatus').textContent = 'Загрузка: ' + pct + '%';
      }
    };
    xhr.onload = () => {
      let data = {}; try { data = JSON.parse(xhr.responseText || '{}'); } catch {}
      if (xhr.status === 200 && data.ok === true) {
        $('#otaBar').style.width = '100%';
        $('#otaStatus').textContent = 'Обновление принято. Устройство перезагружается…';
        toast('Прошивка загружена, устройство перезагружается');
      } else {
        const msg = data.message || data.error || ('HTTP ' + xhr.status);
        $('#otaStatus').textContent = 'Ошибка OTA: ' + msg;
        showApiError(msg);
        btn.disabled = false;
      }
    };
    xhr.onerror = () => { $('#otaStatus').textContent = 'Ошибка соединения при OTA'; showApiError('ошибка соединения при OTA'); btn.disabled = false; };
    xhr.send(fd);
  };

  $$('.nav-item').forEach(b => b.addEventListener('click', () => go(b.dataset.page)));
  $('#menuBtn').onclick = () => { $('#sidebar').classList.add('open'); $('#scrim').classList.add('show'); };
  $('#closeDrawer').onclick = () => { $('#sidebar').classList.remove('open'); $('#scrim').classList.remove('show'); };
  $('#scrim').onclick = () => { $('#sidebar').classList.remove('open'); $('#scrim').classList.remove('show'); };
  $('#themeBtn').onclick = () => $('#appShell').classList.toggle('light');
  $('#refreshBtn').onclick = () => refreshStatus(true);

  refreshStatus(true);
  loadSavedWifi();
  setInterval(() => refreshStatus(false), 5000);
})();
