'use strict';
/**
 * The view of a piece (groove-spec-v2 M003/S02): where it starts, its passages in order, and
 * the lanes of the one shown. It stands in place of the lanes while a piece plays. Nothing
 * here edits a passage, so its steps are pictures and not buttons; a copy in a scene can be.
 *
 * It draws what the host says (state.piece, state.pieceStart and frame.piece; see
 * bridge.schema.json) and works out no positions in the song itself. Names come from a
 * person's file, and are only ever set as text.
 */
(function () {
  const { accentLevel } = window.PolyGrooveMath;
  const REDUCED = matchMedia('(prefers-reduced-motion: reduce)').matches;
  const ENTRY_MIN_PX = 48; // the shortest entry can still be read and clicked
  const ENTRIES_MAX_PX = 4000; // past this, short entries are drawn wider than they are long
  const CELLS_MAX = 128; // steps drawn for a lane; a longer loop than this is drawn once
  // A step that starts on a third of a beat is a hair past it, or before.
  const EDGE = 1e-6;

  const round = (n) => String(Math.round(n * 100) / 100);
  const count = (n, unit) => `${round(n)} ${unit}${round(n) === '1' ? '' : 's'}`;
  // In bars of the passage's own meter, or in beats if it has none.
  const lengthOf = (ppq, barPpq) => (barPpq > 0 ? count(ppq / barPpq, 'bar') : count(ppq, 'beat'));
  function lengthOfPiece(piece) {
    const bars = piece.entries.map((entry) => entry.lengthPpq / piece.passages[entry.passage].barPpq);
    return bars.every(Number.isFinite) ? count(bars.reduce((a, b) => a + b, 0), 'bar') : count(piece.lengthPpq, 'beat');
  }

  function make(tag, className, text) {
    const node = document.createElement(tag);
    if (className) node.className = className;
    if (text !== undefined) node.textContent = text;
    return node;
  }

  function create(host, section) {
    const find = (selector) => section.querySelector(selector);
    const startBox = find('.pc-start');
    const repeatBtn = find('.pc-repeat');
    const strip = find('.pc-entries');
    const row = find('.pc-row');
    const lanesBox = find('.pc-lanes');

    let piece = null;
    let start = { bar: 1, ppq: 0, repeat: false };
    let drawn = ''; // the piece on screen, as text, so that the same one is not built again
    let shown = 0; // the entry whose passage is shown
    let heard = ''; // the entry the song was last in, with its pass
    let at = null; // the last frame
    let entryBtns = [];
    let rows = []; // the lanes shown: their data, their steps, and the step lit

    const passageOf = (entry) => piece.passages[piece.entries[entry].passage];

    /* ---------- where it starts ---------- */
    function takeStart() {
      const bar = Math.trunc(Number(startBox.value));
      if (startBox.value.trim() === '' || !Number.isFinite(bar)) startBox.value = start.bar;
      else host.action('setPieceStart', { bar: Math.min(9999, Math.max(1, bar)) });
    }
    startBox.addEventListener('change', takeStart);
    startBox.addEventListener('keydown', (e) => {
      // Enter chooses the bar again too: its place follows the song's time signature now.
      if (e.key === 'Enter') takeStart();
      if (e.key === 'Escape') startBox.value = start.bar;
    });
    repeatBtn.addEventListener('click', () => host.action('setPieceRepeat', { on: !start.repeat }));
    for (const button of section.querySelectorAll('[data-copy]'))
      button.addEventListener('click', () =>
        host.action('copyPassage', { passage: piece.entries[shown].passage, scene: button.dataset.copy }));
    // The page plays and stops on Space. Here Space belongs to the button that has the focus.
    section.addEventListener('keydown', (e) => { if (e.code === 'Space') e.stopPropagation(); });

    /* ---------- the entries ---------- */
    function buildEntries() {
      const shortest = Math.min(...piece.entries.map((entry) => entry.lengthPpq));
      row.style.minWidth = `${Math.min(ENTRIES_MAX_PX, Math.ceil((ENTRY_MIN_PX * piece.lengthPpq) / shortest))}px`;
      entryBtns = piece.entries.map((entry, i) => {
        const passage = passageOf(i);
        const length = lengthOf(entry.lengthPpq, passage.barPpq);
        const button = make('button', 'pc-entry');
        button.type = 'button';
        button.style.flexGrow = entry.lengthPpq / shortest;
        button.title = `${passage.name}, ${length}`;
        button.setAttribute('aria-label', `Entry ${i + 1} of ${piece.entries.length}: ${passage.name}, ${length}`);
        button.append(make('b', '', passage.name), make('span', '', length), make('i', 'pc-head'));
        button.addEventListener('click', () => show(i));
        return button;
      });
      row.replaceChildren(...entryBtns);
    }

    // Moves the strip alone; scrollIntoView() would move the window too.
    function bringIntoView(button) {
      const left = button.offsetLeft;
      const right = left + button.offsetWidth;
      if (left < strip.scrollLeft || right > strip.scrollLeft + strip.clientWidth)
        strip.scrollLeft = Math.max(0, left - 24);
    }

    /* ---------- the passage ---------- */
    function describeLane(name, lane) {
      const hits = [];
      lane.pattern.forEach((hit, i) => {
        if (!hit) return;
        const level = accentLevel(lane.accents[i]);
        hits.push(level ? `${i + 1} (accent ${level})` : String(i + 1));
      });
      return `${name}: ${hits.length ? `hits on ${hits.join(', ')}` : 'no hits'}, of ${lane.pattern.length} steps`;
    }

    // How much of the passage is drawn: its longest lane once, or a bar if that holds the
    // lane a whole number of times. Without a meter a bar is four beats.
    function spanOf({ lanes, barPpq }) {
      const longest = Math.max(...lanes.map(loopOf));
      return wholeTimes(barPpq || 4, longest) ? barPpq || 4 : longest;
    }
    const loopOf = (lane) => (lane.pattern.length * 4) / lane.subdivision;
    const wholeTimes = (long, short) => {
      const times = Math.round(long / short);
      return times >= 1 && Math.abs(long / short - times) < EDGE ? times : 0;
    };

    // A lane whose loop fits the span a whole number of times is drawn that often, so its
    // steps stand under those of the others. Any other is drawn once, and turns on its own.
    function buildLane(lane, barPpq, span) {
      const name = piece.laneNames[lane.lane];
      const line = make('div', 'pc-lane');
      const label = make('div', 'pc-name', name);
      label.title = name;
      const steps = make('div', 'pc-steps');
      steps.setAttribute('role', 'img');
      steps.setAttribute('aria-label', describeLane(name, lane));
      const stepPpq = 4 / lane.subdivision;
      const times = wholeTimes(span, loopOf(lane));
      const length = lane.pattern.length;
      const drawn = times * length <= CELLS_MAX ? Math.max(1, times) * length : length;
      steps.style.width = `${(100 * drawn * stepPpq) / span}%`;
      const cells = Array.from({ length: drawn }, (_, i) => {
        const hit = lane.pattern[i % length];
        const cell = make('span', hit ? 'pc-step hit' : 'pc-step');
        if (hit) cell.dataset.level = accentLevel(lane.accents[i % length]);
        const bars = (i * stepPpq) / barPpq;
        if (i > 0 && barPpq > 0 && wholeTimes(drawn * stepPpq, barPpq) && Math.abs(bars - Math.round(bars)) < EDGE) cell.classList.add('bar');
        steps.append(cell);
        return cell;
      });
      const track = make('div', 'pc-track');
      track.append(steps);
      line.append(label, track);
      return { lane, line, cells, lit: -1 };
    }

    function show(entry) {
      shown = entry;
      const { lengthPpq } = piece.entries[entry];
      const passage = passageOf(entry);
      find('.pc-passage').textContent = passage.name;
      find('.pc-about').textContent =
        `entry ${entry + 1} of ${piece.entries.length} · ${lengthOf(lengthPpq, passage.barPpq)}`;
      const span = passage.lanes.length ? spanOf(passage) : 0;
      rows = passage.lanes.map((lane) => buildLane(lane, passage.barPpq, span));
      if (rows.length) lanesBox.replaceChildren(...rows.map((r) => r.line));
      else lanesBox.replaceChildren(make('p', 'pc-silent', 'No lane plays in this passage.'));
      entryBtns.forEach((button, i) => button.setAttribute('aria-pressed', String(i === entry)));
      if (at) mark(at);
    }

    /* ---------- where it is ---------- */
    function whereItIs({ where, entry, pass, ppq }, playing) {
      if (where === 'before') return `Starts at bar ${start.bar}`;
      if (where === 'ended') return 'The piece has ended';
      const { barPpq, name } = passageOf(entry);
      const [unit, one] = barPpq > 0 ? ['bar', barPpq] : ['beat', 1];
      const place = `${unit} ${Math.floor(ppq / one + EDGE) + 1} of ${round(piece.entries[entry].lengthPpq / one)}`;
      return `${playing ? 'Playing' : 'Stopped at'} ${name}, ${place}${pass > 0 ? `, time ${pass + 1} through` : ''}`;
    }

    function mark({ position, playing }) {
      const inside = position.where === 'playing';
      const ppq = REDUCED ? Math.floor(position.ppq) : position.ppq;
      const status = whereItIs(position, playing);
      const line = find('.pc-status');
      if (line.textContent !== status) line.textContent = status;
      entryBtns.forEach((button, i) => {
        const here = inside && i === position.entry;
        if (button.classList.contains('now') !== here) {
          button.classList.toggle('now', here);
          if (here) button.setAttribute('aria-current', 'true');
          else button.removeAttribute('aria-current');
        }
        if (here) button.lastChild.style.left = `${Math.min(100, (100 * ppq) / piece.entries[i].lengthPpq)}%`;
      });
      // Only the entry that is playing has a place in its passage.
      for (const r of rows) {
        const step = inside && position.entry === shown
          ? Math.floor((ppq * r.lane.subdivision) / 4 + EDGE) % r.cells.length : -1;
        if (step === r.lit) continue;
        if (r.cells[r.lit]) r.cells[r.lit].classList.remove('now');
        if (r.cells[step]) r.cells[step].classList.add('now');
        r.lit = step;
      }
    }

    function frame({ piece: position, playing }) {
      if (!piece || !position || position.entry >= piece.entries.length) return;
      at = { position, playing };
      const entered = `${position.where} ${position.pass} ${position.entry}`;
      if (entered !== heard) {
        heard = entered;
        show(position.entry);
        bringIntoView(entryBtns[position.entry]);
      } else {
        mark(at);
      }
    }

    function render(state) {
      if (!state.piece) return;
      start = state.pieceStart;
      // A bar that is being typed is left alone, unless it is chosen elsewhere.
      if (startBox.dataset.bar !== String(start.bar) || document.activeElement !== startBox) startBox.value = start.bar;
      startBox.dataset.bar = start.bar;
      repeatBtn.classList.toggle('on', start.repeat);
      repeatBtn.setAttribute('aria-pressed', String(start.repeat));
      const text = JSON.stringify(state.piece);
      if (text !== drawn) {
        drawn = text;
        piece = state.piece;
        at = null;
        heard = '';
        find('.pc-label').textContent = piece.label;
        find('.pc-length').textContent = lengthOfPiece(piece);
        buildEntries();
        show(0);
        find('.pc-status').textContent = '';
        strip.scrollLeft = 0;
      }
    }

    return { render, frame };
  }

  window.PolyPieceView = { create };
})();
