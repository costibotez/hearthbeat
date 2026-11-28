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
    body { margin: 0 }
    main { max-width: 65rem; margin: auto; padding: 0 clamp(1rem, 6vw, 3.9rem) 3rem }
    header {
      display: flex; align-items: center; justify-content: space-between; flex-wrap: wrap;
      gap: .8rem; min-height: 4.7rem; margin-bottom: clamp(1.5rem, 5vw, 3.3rem);
      border-bottom: 1px solid var(--line);
    }
    .brand { display: flex; align-items: center; gap: .65rem; font-size: 1.14rem; font-weight: 650 }
    .brand img { display: block; width: 2.15rem; height: 2.15rem }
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
      <div class="section-heading"><h1 id="rooms-title" tabindex="-1">All rooms</h1></div>
      <div id="rooms"></div>
    </section>
    <section id="detail" aria-labelledby="room-title" hidden>
      <a id="all-rooms" href="#">All rooms</a>
      <div class="room-heading">
        <h1 id="room-title" tabindex="-1"></h1><span id="room-state" class="state"></span>
      </div>
      <dl id="detail-readings"></dl>
      <dl class="room-info">
        <div><dt>Sensor status</dt><dd id="room-summary"></dd></div>
        <div><dt>Last seen</dt><dd id="room-last-seen"></dd></div>
        <div><dt>Last check-in</dt><dd id="room-check-in"></dd></div>
      </dl>
      <p class="estimate">Pulse, breathing, and distance are radar estimates.</p>
    </section>
    <noscript>Enable JavaScript to view live room status.</noscript>
  </main>
  <script>
    const byId = id => document.getElementById(id);
    const cards = [];
    const metrics = [
      {key: 'pulse', label: 'Pulse', unit: 'bpm', decimals: 0},
      {key: 'breathing', label: 'Breathing', unit: 'breaths/min', decimals: 0},
      {key: 'distance', label: 'Distance', unit: 'm', decimals: 1}
    ];
    let rooms = [];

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
        const unit = element('span', 'unit', metric.unit);
        const value = element('dd');
        value.append(amount, ' ', unit);
        group.append(element('dt', '', metric.label), value);
        container.append(group);
        return {metric, amount, unit, group};
      });
    }

    const detailMetrics = metricFields(byId('detail-readings'), 'reading');

    function updateMetrics(fields, room) {
      for (const {metric, amount, unit, group} of fields) {
        group.hidden = room.sleepReadings === false && metric.key !== "distance";
        const value = room[metric.key];
        const valid = Number.isFinite(value) && value > 0;
        amount.textContent = valid ? value.toFixed(metric.decimals) : '—';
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
      state.textContent = room.status;
      state.dataset.state = room.online ? (room.occupied ? 'occupied' : 'empty') : 'offline';
    }

    function renderRoute(focus = false) {
      const match = location.hash.match(/^#room-([1-4])$/);
      const room = match ? rooms[Number(match[1]) - 1] : null;
      byId('overview').hidden = Boolean(room);
      byId('detail').hidden = !room;
      if (room) {
        byId('room-title').textContent = room.name;
        updateState(byId('room-state'), room);
        updateMetrics(detailMetrics, room);
        byId('room-summary').textContent = room.help || room.summary || room.status;
        byId('room-last-seen').textContent = room.lastSeen || '—';
        byId('room-check-in').textContent = room.checkIn;
      }
      if (focus) byId(room ? 'room-title' : 'rooms-title').focus();
    }

    async function refresh() {
      const connection = byId('connection');
      try {
        const response = await fetch('/rooms/data', {cache: 'no-store', signal: AbortSignal.timeout(4500)});
        if (!response.ok) throw new Error('Room status unavailable');
        ({rooms} = await response.json());
        const online = rooms.filter(room => room.online).length;
        const message = online + ' of ' + rooms.length + ' online';
        if (connection.textContent !== message) connection.textContent = message;
        connection.dataset.signal = online === rooms.length ? 'online' : 'partial';
        rooms.forEach((room, index) => {
          const fields = cards[index] || (cards[index] = createRoom(index));
          fields.name.textContent = room.name;
          updateState(fields.state, room);
          updateMetrics(fields.readings, room);
          fields.age.textContent = room.help || (room.checkIn === 'No check-in yet' ? room.checkIn : 'Checked in ' + room.checkIn.toLowerCase());
        });
        renderRoute();
      } catch {
        connection.dataset.signal = 'waiting';
        const message = cards.length ? 'Reconnecting · showing last update' : 'Waiting for monitor';
        if (connection.textContent !== message) connection.textContent = message;
      } finally {
        setTimeout(refresh, 5000);
      }
    }
    addEventListener('hashchange', () => renderRoute(true));
    refresh();
  </script>
</body>
</html>)html";

}  // namespace esphome::hearthbeat_room_monitor
