#pragma once

namespace esphome::hearthbeat_room_monitor {

inline constexpr char ROOM_MONITOR_PAGE[] = R"html(<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>Hearthbeat rooms</title>
  <link rel="icon" type="image/svg+xml" href="/rooms/logo.svg">
  <style>
    :root {
      color-scheme: light;
      font: 16px/1.45 -apple-system, BlinkMacSystemFont, "Helvetica Neue", Arial, sans-serif;
      color: #1d1d21;
      background: #f3f4f8;
      --muted: #555863;
      --line: #dbe2eb;
      --teal: #03685b;
      --mint: #dff4ed;
      --blue: #235997;
      --mist: #e7f1f7;
      --amber: #904f1c;
      --sand: #fff0dd;
    }
    * { box-sizing: border-box }
    [hidden] { display: none !important }
    .ops-panel { margin: 20px 0; padding: 16px; border-radius: 12px; background: #fff; }
    .ops-scroll { overflow-x: auto; }
    .ops-panel table { width: 100%; border-collapse: collapse; text-align: left; }
    .ops-panel th, .ops-panel td { padding: 7px 10px 7px 0; border-bottom: 1px solid var(--line); }
    .ops-panel td:first-child { font-weight: 600; }
    .ops-history { display: grid; grid-template-columns: repeat(24, minmax(5px, 1fr)); gap: 3px; margin: 12px 0; }
    .ops-history span { height: 24px; border-radius: 3px; background: #e6eaef; }
    .ops-history span[data-state="outage"] { background: #d98e2a; }
    .ops-history span[data-state="occupied"] { background: #287e6c; }
    .ops-history span[data-state="empty"] { background: #82a2c2; }
    .ops-select { display: inline-flex; gap: 10px; align-items: center; }
    body { margin: 0 }
    main { max-width: 65rem; margin: auto; padding: 0 clamp(1rem, 6vw, 3.9rem) 3rem }
    header {
      display: flex; align-items: center; justify-content: space-between; flex-wrap: wrap;
      gap: .8rem; min-height: 4.7rem; margin-bottom: clamp(1.5rem, 5vw, 3.3rem);
      border-bottom: 1px solid var(--line);
    }
    .brand { display: flex; align-items: center; gap: .65rem; font-size: 1.14rem; font-weight: 650 }
    .brand img { display: block; width: 2.15rem; height: 2.15rem }
    footer { display: flex; align-items: center; flex-wrap: wrap; gap: .65rem; margin-top: 1.5rem }
    #language {
      min-height: 2.5rem; padding: .25rem .5rem; border: 1px solid var(--line);
      border-radius: .5rem; background: white; color: inherit; font: inherit; font-size: .9rem;
    }
    #language-error { margin: 0; color: var(--amber); font-size: .9rem }
    h1 { margin: 0; font-size: clamp(2.5rem, 8vw, 4rem); line-height: 1; letter-spacing: -.06em }
    h1:focus { outline: none }
    .section-heading, .room-heading {
      display: flex; align-items: center; justify-content: space-between; gap: .85rem; flex-wrap: wrap;
      margin-bottom: 1.35rem;
    }
    #connection, .state {
      display: inline-flex; align-items: center; gap: .45rem; width: fit-content;
      padding: .38rem .72rem; margin: 0; border-radius: 999px;
      color: var(--accent); background: var(--tint); font-size: .8rem; font-weight: 650;
    }
    #connection::before, .state::before {
      content: ""; inline-size: .44rem; block-size: .44rem;
      flex: 0 0 auto; border-radius: 50%; background: currentColor;
    }
    #connection, .state { --accent: var(--amber); --tint: var(--sand) }
    #connection[data-signal="online"], .state[data-state="occupied"] {
      --accent: var(--teal); --tint: var(--mint);
    }
    .state[data-state="empty"] { --accent: #2f546a; --tint: var(--mist) }
    a { color: inherit }
    a:focus-visible { outline: 3px solid var(--teal); outline-offset: 4px }
    #rooms { display: grid; grid-template-columns: repeat(2, minmax(0, 1fr)); gap: 1rem }
    .room, .reading, .room-info {
      min-width: 0; border: 1px solid var(--line); border-radius: 1.3rem; background: #fff;
      box-shadow: 0 .25rem .9rem #232b4108;
    }
    .room { display: block; padding: clamp(1rem, 3vw, 1.5rem); text-decoration: none }
    .room:hover { border-color: #a7b9c8; box-shadow: 0 .35rem 1rem #232b4110 }
    .card-heading { display: flex; align-items: center; gap: .65rem; justify-content: space-between }
    .name { font-size: 1.25rem; font-weight: 700; letter-spacing: -.025em; overflow-wrap: anywhere }
    .chevron {
      flex: 0 0 auto; width: .5rem; height: .5rem; margin-right: .25rem;
      border: solid #697582; border-width: 0 2px 2px 0; transform: rotate(-45deg);
    }
    .room .state { margin-top: .6rem }
    .age { margin: .75rem 0 0; color: var(--muted); font-size: .84rem }
    dl { margin: 0 }
    dt { color: var(--muted); font-weight: 600; font-size: .82rem }
    dd { margin: .2rem 0 0; font-weight: 650; overflow-wrap: anywhere }
    .card-readings, #detail-readings { display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); gap: .65rem }
    .card-readings { margin-top: 1.05rem; padding-top: .85rem; border-top: 1px solid var(--line) }
    [data-metric="pulse"] dt { color: #a32a3f }
    [data-metric="breathing"] dt { color: var(--blue) }
    [data-metric="distance"] dt { color: #673e9a }
    .value { font-variant-numeric: tabular-nums; letter-spacing: -.035em }
    .unit { font-size: .73rem; font-weight: 500; color: var(--muted); white-space: nowrap }
    #all-rooms {
      display: inline-flex; align-items: center; gap: .55rem; min-height: 2.75rem;
      padding: .35rem .65rem; margin: -.45rem 0 1.15rem -.65rem; border-radius: .6rem;
      color: var(--teal); text-decoration: none; font-weight: 650;
    }
    #all-rooms:hover { background: var(--mint) }
    #all-rooms::before {
      content: ""; width: .5rem; height: .5rem; border: solid currentColor;
      border-width: 0 0 2px 2px; transform: rotate(45deg);
    }
    #detail-readings { gap: .85rem }
    .reading { padding: clamp(.75rem, 3vw, 1.45rem) }
    .reading .value { font-size: clamp(1.92rem, 6vw, 3.7rem); line-height: 1.1 }
    .reading .unit { display: block; margin-top: .25rem }
    .room-info {
      display: grid; grid-template-columns: 1.35fr 1fr 1fr; gap: .9rem;
      margin-top: 1rem; padding: clamp(1rem, 3vw, 1.45rem);
    }
    .estimate { margin: 1rem 0 0; color: var(--muted); font-size: .8rem }
    @media (max-width: 39rem) {
      #rooms { grid-template-columns: minmax(0, 1fr) }
      .room-info { grid-template-columns: repeat(2, minmax(0, 1fr)) }
      .room-info > :first-child { grid-column: 1 / -1 }
    }
  </style>
</head>
<body>
  <main>
    <header>
      <div class="brand"><img src="/rooms/logo.svg" alt="">Hearthbeat</div>
      <p id="connection" role="status">Connecting to rooms</p>
    </header>
    <section id="overview" aria-labelledby="rooms-title">
      <div class="section-heading"><h1 id="rooms-title" tabindex="-1" data-text="rooms">All rooms</h1></div>
      <div id="rooms"></div>
    </section>
    <section id="detail" aria-labelledby="room-title" hidden>
      <a id="all-rooms" href="#" data-text="rooms">All rooms</a>
      <div class="room-heading">
        <h1 id="room-title" tabindex="-1"></h1><span id="room-state" class="state"></span>
      </div>
      <dl id="detail-readings"></dl>
      <dl class="room-info">
        <div><dt data-text="status">Sensor status</dt><dd id="room-summary"></dd></div>
        <div id="room-transport-row" hidden><dt data-text="transport">Connection</dt><dd id="room-transport"></dd></div>
        <div><dt data-text="lastSeen">Last seen</dt><dd id="room-last-seen"></dd></div>
        <div><dt data-text="checkIn">Last check-in</dt><dd id="room-check-in"></dd></div>
      </dl>
      <p class="estimate" data-text="estimate">Pulse, breathing, and distance are radar estimates.</p>
      <a id="room-ops-link" href="#operations" data-text="operations" hidden>Diagnostics</a>
    </section>
    <section id="operations" hidden aria-labelledby="ops-title">
      <a href="#" data-text="rooms">All rooms</a>
      <h1 id="ops-title" tabindex="-1" data-text="operations">Diagnostics</h1>
      <p id="ops-status" role="status"></p>
      <section class="ops-panel"><h2 data-text="paths">Room connections</h2><div class="ops-scroll" id="ops-rooms"></div></section>
      <section class="ops-panel"><h2 data-text="relayHealth">Relay health</h2><div class="ops-scroll" id="ops-relays"></div></section>
      <section class="ops-panel"><h2 data-text="history">24-hour history</h2>
        <label class="ops-select"><span data-text="room">Room</span><select id="ops-history-room"></select></label>
        <p id="ops-history-status" role="status"></p>
        <button type="button" id="ops-clock-sync" data-text="useClock" hidden>Use this device’s clock</button>
        <div id="ops-history-chart" class="ops-history" aria-hidden="true"></div>
        <details><summary data-text="hourly">Hourly data</summary><div class="ops-scroll" id="ops-history-table"></div></details>
      </section>
      <section class="ops-panel"><h2 data-text="firmware">Firmware and recovery</h2><div class="ops-scroll" id="ops-firmware"></div></section>
      <section class="ops-panel"><h2 data-text="changes">Recent connection changes</h2><div class="ops-scroll" id="ops-changes"></div></section>
    </section>
    <footer>
      <a id="ops-link" href="#operations" data-text="operations" hidden>Diagnostics</a>
      <select id="language" aria-label="Language" disabled>
        <option value="en" lang="en">English</option>
        <option value="ro" lang="ro">Română</option>
      </select>
      <p id="language-error" role="status" hidden></p>
    </footer>
    <noscript>Enable JavaScript to view live room status.</noscript>
  </main>
  <script>
    const byId = id => document.getElementById(id);
    const cards = [];
    const strings = {
      en: {
        language: 'Language', rooms: 'All rooms', status: 'Sensor status', lastSeen: 'Last seen',
        checkIn: 'Last check-in', estimate: 'Pulse, breathing, and distance are radar estimates.',
        pulse: 'Pulse', breathing: 'Breathing', distance: 'Distance', bpm: 'bpm', breaths: 'breaths/min',
        transport: 'Connection', viaRelay: name => 'ESP-NOW via ' + name,
        checked: 'Checked in', reconnecting: 'Reconnecting · showing last update', waiting: 'Waiting for monitor',
        languageError: 'Could not change the language. Try again.',
        operations: 'Diagnostics', paths: 'Room connections', relayHealth: 'Relay health', room: 'Room',
        history: '24-hour history', hourly: 'Hourly data', firmware: 'Firmware and recovery', changes: 'Recent connection changes',
        heartbeat: 'Last heartbeat', radar: 'Last radar reading', sample: 'Last sample', signal: 'Wi-Fi signal', reason: 'Reason',
        relay: 'Relay', build: 'Installed build', changed: 'Last confirmed change', recovery: 'Recovery',
        offline: 'Offline', occupied: 'Occupied', outage: 'Outage', observed: 'Observed', hour: 'Hour starting',
        clockWaiting: 'Waiting for the monitor clock to sync.', useClock: 'Use this device’s clock', dashboardClock: 'History uses the dashboard device’s clock.', unavailable: 'Diagnostics are temporarily unavailable.',
        noHistory: 'No history recorded yet.', time: 'Time', alertsOn: 'Telegram outage alerts enabled', alertsOff: 'Telegram outage alerts inactive', alertFailed: 'Telegram did not confirm the last alert.',
        radarRecovery: 'Wi-Fi OTA · setup hotspot · USB', panelRecovery: 'Tailscale OTA · USB',
        noChange: 'No later build observed', dns: 'Sensor address unavailable', http: 'Sensor dashboard unreachable',
        login: 'Dashboard login required', wifi: 'Touchscreen Wi-Fi disconnected', radarReason: 'Radar reading unavailable',
        'relay-expired': 'Bedroom relay sample expired', 'relay-switch': 'Fresh sample selected from another relay',
        online: (count, total) => count + ' of ' + total + ' online'
      },
      ro: {
        language: 'Limbă', rooms: 'Toate camerele', status: 'Stare senzor', lastSeen: 'Ultima prezență',
        checkIn: 'Ultimul răspuns', estimate: 'Pulsul, respirația și distanța sunt estimate de radar.',
        pulse: 'Puls', breathing: 'Respirație', distance: 'Distanță', bpm: 'bătăi/min', breaths: 'resp./min',
        transport: 'Conexiune', viaRelay: name => 'ESP-NOW prin ' + name,
        checked: 'Ultimul răspuns', reconnecting: 'Reconectare · ultima actualizare', waiting: 'Se așteaptă monitorul',
        languageError: 'Limba nu a putut fi schimbată. Încearcă din nou.',
        operations: 'Diagnostic', paths: 'Conexiunile camerelor', relayHealth: 'Starea releelor', room: 'Cameră',
        history: 'Istoric pe 24 de ore', hourly: 'Date orare', firmware: 'Firmware și recuperare', changes: 'Schimbări recente ale conexiunii',
        heartbeat: 'Ultimul răspuns', radar: 'Ultima citire radar', sample: 'Ultimul eșantion', signal: 'Semnal Wi-Fi', reason: 'Motiv',
        relay: 'Releu', build: 'Versiune instalată', changed: 'Ultima schimbare confirmată', recovery: 'Recuperare',
        offline: 'Deconectat', occupied: 'Ocupată', outage: 'Deconectare', observed: 'Monitorizat', hour: 'Ora de început',
        clockWaiting: 'Se așteaptă sincronizarea ceasului.', useClock: 'Folosește ceasul acestui dispozitiv', dashboardClock: 'Istoricul folosește ceasul dispozitivului cu tabloul de bord.', unavailable: 'Diagnosticul este temporar indisponibil.',
        noHistory: 'Nu există încă date de istoric.', time: 'Oră', alertsOn: 'Alerte Telegram active', alertsOff: 'Alerte Telegram inactive', alertFailed: 'Telegram nu a confirmat ultima alertă.',
        radarRecovery: 'OTA Wi-Fi · punct de acces · USB', panelRecovery: 'OTA Tailscale · USB',
        noChange: 'Nicio versiune ulterioară observată', dns: 'Adresa senzorului indisponibilă', http: 'Panoul senzorului inaccesibil',
        login: 'Autentificare necesară', wifi: 'Ecranul s-a deconectat de la Wi-Fi', radarReason: 'Citire radar indisponibilă',
        'relay-expired': 'Ultimul eșantion prin releu a expirat', 'relay-switch': 'Eșantion nou selectat de la alt releu',
        online: (count, total) => count + ' din ' + total + ' active'
      }
    };
    const metrics = [
      {key: 'pulse', unit: 'bpm', decimals: 0},
      {key: 'breathing', unit: 'breaths', decimals: 0},
      {key: 'distance', unit: 'm', decimals: 1}
    ];
    let rooms = [];
    let opsEnabled = false;
    let operationsPending = false;
    let lastHistoryAt = 0;
    let language = 'en';
    let savingLanguage = false;
    let refreshTimer;
    const t = key => strings[language][key];

    function applyLanguage(value) {
      language = value === 'ro' ? 'ro' : 'en';
      document.documentElement.lang = language;
      document.title = language === 'ro' ? 'Camere Hearthbeat' : 'Hearthbeat rooms';
      byId('language').value = language;
      byId('language').setAttribute('aria-label', t('language'));
      for (const node of document.querySelectorAll('[data-text]')) node.textContent = t(node.dataset.text);
    }

    function element(tag, className, text) {
      const node = document.createElement(tag);
      if (className) node.className = className;
      if (text) node.textContent = text;
      return node;
    }

    function metricFields(container, cardClass) {
      return metrics.map(metric => {
        const group = element('div', cardClass);
        group.dataset.metric = metric.key;
        const amount = element('span', 'value');
        const unit = element('span', 'unit');
        const label = element('dt');
        const value = element('dd');
        value.append(amount, ' ', unit);
        group.append(label, value);
        container.append(group);
        return {metric, amount, unit, label, group};
      });
    }

    const detailMetrics = metricFields(byId('detail-readings'), 'reading');

    function updateMetrics(fields, room) {
      for (const {metric, amount, unit, label, group} of fields) {
        group.hidden = room.sleepReadings === false && metric.key !== "distance";
        const value = room[metric.key];
        const valid = Number.isFinite(value) && value > 0;
        label.textContent = t(metric.key);
        amount.textContent = valid ? value.toLocaleString(language, {
          minimumFractionDigits: metric.decimals, maximumFractionDigits: metric.decimals
        }) : '—';
        unit.textContent = t(metric.unit) || metric.unit;
        unit.hidden = !valid;
      }
    }

    function createRoom(index) {
      const card = element('a', 'room');
      card.href = '#room-' + (index + 1);
      const heading = element('div', 'card-heading');
      const name = element('span', 'name');
      const arrow = element('span', 'chevron');
      arrow.setAttribute('aria-hidden', 'true');
      heading.append(name, arrow);
      const state = element('span', 'state');
      const readings = element('dl', 'card-readings');
      const age = element('p', 'age');
      card.append(heading, state, readings, age);
      byId('rooms').append(card);
      return {name, state, age, readings: metricFields(readings, '')};
    }

    function updateState(state, room) {
      state.textContent = (room.display || room).status;
      state.dataset.state = room.online ? (room.occupied ? 'occupied' : 'empty') : 'offline';
    }

    function renderRoute(focus = false) {
      const match = location.hash.match(/^#room-([1-4])$/);
      const room = match ? rooms[Number(match[1]) - 1] : null;
      const operations = opsEnabled && location.hash === '#operations';
      byId('overview').hidden = Boolean(room) || operations;
      byId('detail').hidden = !room;
      byId('operations').hidden = !operations;
      byId('ops-link').hidden = !opsEnabled || operations;
      byId('room-ops-link').hidden = !opsEnabled;
      if (operations) refreshOperations();
      if (room) {
        const display = room.display || room;
        byId('room-title').textContent = display.name || room.name;
        updateState(byId('room-state'), room);
        updateMetrics(detailMetrics, room);
        byId('room-summary').textContent = display.help || display.summary || display.status;
        byId('room-transport-row').hidden = !room.transport || room.transport === 'unavailable';
        byId('room-transport').textContent = room.relay ? t('viaRelay')(room.relay) : 'Wi-Fi';
        byId('room-last-seen').textContent = display.lastSeen || '—';
        byId('room-check-in').textContent = display.checkIn;
      }
      if (focus) byId(operations ? 'ops-title' : room ? 'room-title' : 'rooms-title').focus();
    }

    function table(id, labels, rows) {
      const result = element('table');
      const heading = result.createTHead().insertRow();
      for (const label of labels) {
        const cell = element('th', '', t(label));
        cell.scope = 'col';
        heading.append(cell);
      }
      const body = result.createTBody();
      for (const row of rows) {
        const tr = body.insertRow();
        for (const value of row) tr.insertCell().textContent = value ?? '—';
      }
      byId(id).replaceChildren(result);
    }

    const asAge = value => value == null ? '—' :
      value < 60 ? value + ' s' : Math.floor(value / 60) + ' min';
    const asSignal = value => value == null ? '—' : value + ' dBm';
    const asTime = value => value ? new Date(value * 1000).toLocaleString(language === 'ro' ? 'ro-RO' : 'en-GB') : '—';
    const asReason = reason => (reason === 'radar' ? t('radarReason') : t(reason)) || '—';
    const asPath = path => path === 'Offline' ? t('offline') : path === 'Waiting' ? t('waiting') : path === 'Wi-Fi' ? path : t('viaRelay')(path);

    async function jsonFrom(path) {
      const response = await fetch(path, {cache: 'no-store', signal: AbortSignal.timeout(4500)});
      if (!response.ok) throw new Error('Unreachable');
      return response.json();
    }

    async function refreshHistory() {
      const control = byId('ops-history-room');
      const selected = control.value;
      if (!selected || location.hash !== '#operations') return;
      lastHistoryAt = Date.now();
      try {
        const data = await jsonFrom('/rooms/history?room=' + encodeURIComponent(selected));
        if (selected !== control.value) return;
        byId('ops-history-status').textContent = data.clockSynced ?
          data.hours.some(hour => hour[1]) ? '' : t('noHistory') : t('clockWaiting');
        byId('ops-history-chart').replaceChildren(...data.hours.map(([epoch, known, occupied, outage]) => {
          const block = element('span');
          block.dataset.state = !known ? 'unknown' : outage ? 'outage' : occupied ? 'occupied' : 'empty';
          block.title = asTime(epoch) + ' · ' + t('occupied') + ' ' + occupied * 5 + ' min · ' + t('outage') + ' ' + outage * 5 + ' min';
          return block;
        }));
        const labels = ['hour', 'observed', 'occupied', 'outage'];
        if (data.vitals) labels.push('pulse', 'breathing');
        table('ops-history-table', labels, data.hours.map(([epoch, known, occupied, outage, pulse, breathing]) => {
          const row = [asTime(epoch), known * 5 + ' min', occupied * 5 + ' min', outage * 5 + ' min'];
          if (data.vitals) row.push(pulse == null ? null : pulse + ' ' + t('bpm'), breathing == null ? null : breathing + ' ' + t('breaths'));
          return row;
        }));
      } catch {
        byId('ops-history-status').textContent = t('unavailable');
      }
    }

    async function refreshOperations() {
      if (operationsPending) return;
      operationsPending = true;
      try {
        const data = await jsonFrom('/rooms/operations');
        byId('ops-status').textContent = data.alertsEnabled
          ? t('alertsOn') + (data.alertResult && data.alertResult !== 200 ? ' · ' + t('alertFailed') : '')
          : t('alertsOff');
        byId('ops-clock-sync').hidden = data.clockSynced;
        if (data.clockSource === 'dashboard') byId('ops-status').textContent += ' · ' + t('dashboardClock');
        table('ops-rooms', ['room', 'transport', 'heartbeat', 'radar', 'sample', 'signal', 'reason'],
          data.rooms.map(row => [row.name, asPath(row.path), asAge(row.heartbeatAge), asAge(row.radarAge),
            asAge(row.sampleAge), asSignal(row.rssi), asReason(row.reason)]));
        table('ops-relays', ['relay', 'heartbeat', 'sample', 'signal'], data.relays.map(row =>
          [row.name, asAge(row.heartbeatAge), asAge(row.sampleAge), asSignal(row.rssi)]));
        table('ops-firmware', ['room', 'build', 'changed', 'recovery'], data.firmware.map(row =>
          [row.name, row.build || '—', row.changeSeen ? asTime(row.changeSeen) : t('noChange'),
            t(row.recovery === 'panel' ? 'panelRecovery' : 'radarRecovery')]));
        table('ops-changes', ['time', 'room', 'transport', 'reason'], data.changes.map(([time, name, path, reason]) =>
          [asTime(time), name, asPath(path), asReason(reason)]));
        const control = byId('ops-history-room');
        const selected = control.value;
        control.replaceChildren(...data.rooms.map((room, index) => {
          const option = element('option', '', room.name);
          option.value = index + 1;
          return option;
        }));
        if (selected) control.value = selected;
        if (Date.now() - lastHistoryAt >= 60000) await refreshHistory();
      } catch {
        byId('ops-status').textContent = t('unavailable');
      } finally {
        operationsPending = false;
      }
    }

    byId('ops-history-room').addEventListener('change', refreshHistory);
    byId('ops-clock-sync').addEventListener('click', async () => {
      const button = byId('ops-clock-sync');
      button.disabled = true;
      try {
        const response = await fetch('/rooms/clock?epoch=' + Math.floor(Date.now() / 1000), {
          method: 'POST', headers: {'X-Hearthbeat-Setup': '1'}, signal: AbortSignal.timeout(4500)
        });
        if (!response.ok) throw new Error('Clock update failed');
        lastHistoryAt = 0;
        await refreshOperations();
      } catch {
        byId('ops-history-status').textContent = t('unavailable');
      } finally {
        button.disabled = false;
      }
    });

    async function refresh() {
      clearTimeout(refreshTimer);
      const connection = byId('connection');
      try {
        const response = await fetch('/rooms/data', {cache: 'no-store', signal: AbortSignal.timeout(4500)});
        if (!response.ok) throw new Error('Room status unavailable');
        const data = await response.json();
        if (savingLanguage) return;
        rooms = data.rooms;
        opsEnabled = Boolean(data.operations);
        applyLanguage(data.language);
        byId('language').disabled = false;
        const online = rooms.filter(room => room.online).length;
        const message = t('online')(online, rooms.length);
        if (connection.textContent !== message) connection.textContent = message;
        connection.dataset.signal = online === rooms.length ? 'online' : 'partial';
        rooms.forEach((room, index) => {
          const fields = cards[index] || (cards[index] = createRoom(index));
          const display = room.display || room;
          fields.name.textContent = display.name || room.name;
          updateState(fields.state, room);
          updateMetrics(fields.readings, room);
          fields.age.textContent = display.help || (room.checkIn === 'No check-in yet' ? display.checkIn :
            t('checked') + (language === 'ro' ? ': ' : ' ') + display.checkIn.toLocaleLowerCase(language));
        });
        renderRoute();
      } catch {
        connection.dataset.signal = 'waiting';
        const message = cards.length ? t('reconnecting') : t('waiting');
        if (connection.textContent !== message) connection.textContent = message;
      } finally {
        clearTimeout(refreshTimer);
        refreshTimer = setTimeout(refresh, 5000);
      }
    }
    byId('language').addEventListener('change', async (event) => {
      const control = event.currentTarget;
      const error = byId('language-error');
      control.disabled = true;
      error.hidden = true;
      savingLanguage = true;
      try {
        const response = await fetch('/rooms/language', {
          method: 'POST', body: new URLSearchParams({language: control.value}),
          headers: {'X-Hearthbeat-Setup': '1'}, signal: AbortSignal.timeout(4500)
        });
        if (!response.ok) throw new Error('Could not change language');
      } catch {
        control.value = language;
        error.textContent = t('languageError');
        error.hidden = false;
      } finally {
        savingLanguage = false;
        control.disabled = false;
        refresh();
      }
    });
    addEventListener('hashchange', () => renderRoute(true));
    refresh();
  </script>
</body>
</html>)html";

}  // namespace esphome::hearthbeat_room_monitor
