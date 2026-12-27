(() => {
  'use strict';
  const $ = (s, root = document) => root.querySelector(s);
  const $$ = (s, root = document) => [...root.querySelectorAll(s)];
  const isDevice = location.protocol.startsWith('http');
  let selectedFile = null;

  function toast(msg) {
    const el = document.createElement('div');
    el.className = 'toast';
    el.textContent = msg;
    $('#toasts').append(el);
    setTimeout(() => el.remove(), 3200);
  }

  function fmtUptime(ms) {
    const s = Math.floor((ms || 0) / 1000);
    const h = String(Math.floor(s / 3600)).padStart(2, '0');
    const m = String(Math.floor((s % 3600) / 60)).padStart(2, '0');
    const sec = String(s % 60).padStart(2, '0');
    return `${h}:${m}:${sec}`;
  }

  function go(page) {
    $$('.page').forEach(p => p.classList.toggle('active', p.id === 'page-' + page));
    $$('.nav-item').forEach(b => b.classList.toggle('active', b.dataset.page === page));
    $('#crumbName').textContent = ({ overview: 'Обзор', network: 'Сеть', display: 'Дисплей', system: 'Система' })[page] || page;
    $('#sidebar').classList.remove('open');
    $('#scrim').classList.remove('show');
  }

  function applyStatus(d) {
    if (!d) return;
    if (d.device) {
      $('#sideDevice').textContent = d.device;
      if (document.activeElement !== $('#deviceName')) $('#deviceName').value = d.device;
    }
    if (d.board) {
      $('#boardProfile').textContent = d.board;
      $('#boardName').textContent = d.board;
    }
    if (d.version) {
      $('#fwVersion').textContent = 'v' + d.version;
      $('#fwName').textContent = 'START ' + d.version;
    }
    $('#rssiValue').textContent = d.wifi_connected ? d.rssi : '—';
    $('#wifiModeValue').textContent = d.wifi_mode || '—';
    const internet = $('#internetStatus');
    if (internet) internet.textContent = !d.wifi_connected ? 'Нет Wi-Fi' : (!d.internet_checked ? 'Проверка…' : (d.internet_connected ? 'Доступен' : 'Нет доступа'));
    $('#heapValue').textContent = Math.round((d.heap_free || 0) / 1024);
    $('#uptimeValue').textContent = fmtUptime(d.uptime_ms);
    $('#ipValue').textContent = d.ip || '—';
    $('#ssidValue').textContent = d.ssid || '—';
    $('#displayFlag').textContent = d.display_enabled ? 'Включён' : 'Выключен';
    const brightness = Number(d.display_brightness ?? 255);
    const rotation = Number(d.display_rotation ?? 1);
    $('#displayBrightnessState').textContent = brightness;
    $('#displayRotationState').textContent = ['0°','90°','180°','270°'][rotation] || '—';
    $('#displayModuleState').textContent = d.display_enabled ? 'Подключён' : 'Не установлен';
    $('#moduleDisplay').textContent = d.display_enabled ? 'Активен' : 'Не установлен';
    $('#chipModel').textContent = d.chip_model || '—';
    $('#chipRevision').textContent = d.chip_revision ?? '—';
    $('#flashSize').textContent = d.flash_size ? (Math.round(d.flash_size / 1048576 * 10) / 10) + ' MB' : '—';
    $('#heapMin').textContent = d.heap_min ? Math.round(d.heap_min / 1024) + ' KB' : '—';
    $('#bootFailures').textContent = d.boot_failures ?? 0;
    if (document.activeElement !== $('#displayBrightness')) {
      $('#displayBrightness').value = brightness;
      $('#brightnessValue').textContent = brightness;
    }
    if (document.activeElement !== $('#displayRotation')) $('#displayRotation').value = String(rotation);
    const otaLabel = $('#arduinoOtaStatus');
    if (otaLabel) otaLabel.textContent = d.arduino_ota_ready ? 'Активен' : 'Ожидание Wi-Fi';
    $('#connectionLabel').textContent = d.recovery_mode ? 'RECOVERY' : (d.wifi_connected ? 'ONLINE' : (String(d.wifi_mode || '').includes('AP') || d.wifi_mode === 'SETUP_AP' ? 'AP MODE' : 'OFFLINE'));
    $('#sideStatus').textContent = d.ip || (d.wifi_mode || '—');
  }

  async function refreshStatus() {
    if (!isDevice) {
      applyStatus({
        device: 'START-SEED',
        board: 'PREVIEW',
        version: '0.8.3',
        uptime_ms: 120000,
        heap_free: 234 * 1024,
        wifi_connected: false,
        wifi_mode: 'AP',
        ssid: 'START-SETUP',
        ip: '192.168.4.1',
        rssi: 0,
        display_enabled: true
      });
      return;
    }
    try {
      const r = await fetch('/api/status');
      if (r.ok) applyStatus(await r.json());
    } catch {}
  }

  async function loadConfig() {
    if (!isDevice) {
      $('#displayBrightness').value = 210;
      $('#brightnessValue').textContent = '210';
      $('#displayRotation').value = '1';
      return;
    }
    try {
      const r = await fetch('/api/config');
      if (!r.ok) return;
      const d = await r.json();
      if (d.display_brightness !== undefined) {
        $('#displayBrightness').value = d.display_brightness;
        $('#brightnessValue').textContent = d.display_brightness;
      }
      if (d.display_rotation !== undefined) $('#displayRotation').value = String(d.display_rotation);
      $('#displayModuleState').textContent = d.display_supported ? 'Подключён' : 'Не установлен';
    } catch {}
  }

  async function loadSavedWifi() {
    const root = $('#savedWifiList');
    let list = [];
    if (isDevice) {
      try {
        const r = await fetch('/api/wifi/saved');
        if (r.ok) list = await r.json();
      } catch {}
    } else {
      list = [{ ssid: 'HomeWiFi_2.4G', active: true }];
    }
    if (!list.length) {
      root.innerHTML = '<div class="event"><span class="event-text">Нет сохранённых сетей</span></div>';
      return;
    }
    root.innerHTML = list.map(n =>
      `<div class="event"><span class="event-mark ${n.active ? '' : 'info'}"></span><span class="event-text">${n.ssid}${n.active ? ' (активная)' : ''}</span><button class="text-btn" data-del-wifi="${String(n.ssid).replace(/"/g, '&quot;')}">×</button></div>`
    ).join('');
    $$('[data-del-wifi]', root).forEach(btn => {
      btn.onclick = async () => {
        const ssid = btn.dataset.delWifi;
        if (isDevice) {
          await fetch('/api/wifi/delete', {
            method: 'POST',
            headers: { 'Content-Type': 'application/json' },
            body: JSON.stringify({ ssid })
          });
        }
        toast('Удалена: ' + ssid);
        loadSavedWifi();
      };
    });
  }

  $('#scanWifiBtn').onclick = async () => {
    const btn = $('#scanWifiBtn'), sel = $('#wifiScanList');
    btn.disabled = true;
    btn.textContent = 'Сканирование…';
    try {
      let list = [];
      if (isDevice) {
        for (let i = 0; i < 15; i++) {
          const r = await fetch('/api/wifi/scan');
          if (r.status === 202) {
            await new Promise(res => setTimeout(res, 700));
            continue;
          }
          if (!r.ok) throw new Error('HTTP ' + r.status);
          list = await r.json();
          break;
        }
      } else {
        list = [{ ssid: 'HomeWiFi_2.4G', rssi: -55, secure: true }, { ssid: 'Office', rssi: -68, secure: true }];
      }
      sel.innerHTML = '<option value="">— Выберите сеть (' + list.length + ') —</option>' +
        list.map(n => `<option value="${String(n.ssid).replace(/"/g, '&quot;')}">${n.ssid} (${n.rssi} dBm${n.secure ? ' 🔒' : ''})</option>`).join('');
      toast('Найдено сетей: ' + list.length);
    } catch (e) {
      toast('Ошибка сканирования: ' + e.message);
    } finally {
      btn.disabled = false;
      btn.textContent = '↻ Сканировать сети';
    }
  };

  $('#wifiScanList').onchange = e => {
    if (e.target.value) $('#wifiSsidInput').value = e.target.value;
  };

  $('#saveWifiBtn').onclick = async () => {
    const ssid = $('#wifiSsidInput').value.trim();
    const password = $('#wifiPassInput').value;
    if (!ssid) return toast('Введите SSID');
    if (isDevice) {
      try {
        const r = await fetch('/api/wifi', {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ ssid, password })
        });
        const d = await r.json();
        if (!r.ok) throw new Error(d.error || 'HTTP ' + r.status);
        toast('Проверяю подключение к ' + ssid + '…');
        let result = 'pending';
        for (let i = 0; i < 30; i++) {
          await new Promise(resolve => setTimeout(resolve, 1000));
          const statusResponse = await fetch('/api/status');
          if (!statusResponse.ok) continue;
          const status = await statusResponse.json();
          if (status.wifi_candidate_state === 'connected') { result = 'connected'; break; }
          if (status.wifi_candidate_state === 'failed') { result = 'failed'; break; }
        }
        if (result === 'connected') toast('Wi-Fi подключён. Новые настройки сохранены.');
        else if (result === 'failed') toast('Не удалось подключиться. Старые настройки сохранены.');
        else toast('Проверка ещё продолжается. Посмотрите статус устройства.');
        loadSavedWifi();
      } catch (e) {
        toast('Ошибка: ' + e.message);
      }
    } else {
      toast('Превью: сохранено ' + ssid);
    }
  };

  $('#displayBrightness').oninput = e => {
    $('#brightnessValue').textContent = e.target.value;
  };

  $('#saveDisplaySettings').onclick = async () => {
    const display_brightness = Number($('#displayBrightness').value);
    const display_rotation = Number($('#displayRotation').value);
    if (!isDevice) return toast('Превью: настройки дисплея выбраны');
    try {
      const r = await fetch('/api/config', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ display_brightness, display_rotation })
      });
      const d = await r.json();
      if (!r.ok) throw new Error(d.error || 'HTTP ' + r.status);
      $('#displayBrightnessState').textContent = display_brightness;
      $('#displayRotationState').textContent = ['0°','90°','180°','270°'][display_rotation];
      toast(d.reboot_required ? 'Настройки сохранены. Перезагрузка для смены ориентации…' : 'Яркость сохранена и применена');
    } catch (e) {
      toast('Не удалось сохранить: ' + e.message);
    }
  };

  $('#saveSettings').onclick = async () => {
    const name = $('#deviceName').value.trim();
    if (!name) return toast('Введите имя');
    if (isDevice) {
      try {
        const r = await fetch('/api/config', {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ device_name: name })
        });
        if (r.ok) {
          toast('Имя сохранено');
          refreshStatus();
        }
      } catch {
        toast('Ошибка сохранения');
      }
    } else {
      toast('Превью: ' + name);
    }
  };

  $('#rebootBtn').onclick = async () => {
    if (!confirm('Перезагрузить устройство?')) return;
    if (isDevice) {
      await fetch('/api/reboot', { method: 'POST' }).catch(() => {});
    }
    toast('Перезагрузка…');
  };

  $('#firmwareFile').onchange = e => {
    selectedFile = e.target.files[0] || null;
    $('#fileName').textContent = selectedFile ? selectedFile.name : 'Выбрать файл .bin';
    $('#startOta').disabled = !selectedFile;
  };

  $('#startOta').onclick = async () => {
    if (!selectedFile) return;
    if (!isDevice) return toast('OTA доступно только на устройстве');
    const fd = new FormData();
    fd.append('firmware', selectedFile);
    $('#otaProgress').classList.remove('hidden');
    $('#otaBar').style.width = '50%';
    $('#otaStatus').textContent = 'Загрузка…';
    try {
      const r = await fetch('/api/ota', { method: 'POST', body: fd });
      $('#otaBar').style.width = '100%';
      $('#otaStatus').textContent = r.ok ? 'Готово! Перезагрузка…' : 'Ошибка обновления';
      toast(r.ok ? 'Прошивка загружена' : 'Ошибка OTA');
    } catch {
      $('#otaStatus').textContent = 'Ошибка соединения';
    }
  };

  $$('.nav-item').forEach(b => b.addEventListener('click', () => go(b.dataset.page)));
  $('#menuBtn').onclick = () => { $('#sidebar').classList.add('open'); $('#scrim').classList.add('show'); };
  $('#closeDrawer').onclick = () => { $('#sidebar').classList.remove('open'); $('#scrim').classList.remove('show'); };
  $('#scrim').onclick = () => { $('#sidebar').classList.remove('open'); $('#scrim').classList.remove('show'); };
  $('#themeBtn').onclick = () => $('#appShell').classList.toggle('light');
  $('#refreshBtn').onclick = () => { refreshStatus(); toast('Обновлено'); };

  refreshStatus();
  loadConfig();
  loadSavedWifi();
  setInterval(refreshStatus, 2500);
})();
