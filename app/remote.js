// RawCam on the iPad and the iPhone. The Mac does all the work and sends the picture and the values; this page shows them
// and sends back what is touched. No other file from the net is used.
'use strict';
const $ = s => document.querySelector(s), clamp = (v, a, b) => Math.min(b, Math.max(a, v)), now = () => performance.now();
const el = (tag, cls, inner, parent) => { const e = document.createElement(tag); if (cls) e.className = cls; if (inner) e.innerHTML = inner; if (parent) parent.append(e); return e; };
const icon = n => `<svg viewBox="0 0 24 24">${ICONS[n] || ''}</svg>`;
const put = (e, t) => { if (e.textContent !== t) e.textContent = t; }, cls = (e, c, on) => { if (e.classList.contains(c) !== !!on) e.classList.toggle(c, !!on); };
const box = (e, x, y, w, h) => { const s = e.style; s.left = x + 'px'; s.top = y + 'px'; if (w != null) s.width = w + 'px'; if (h != null) s.height = h + 'px'; };
const keep = (() => { try { localStorage.x = 1; return localStorage; } catch { return {}; } })();
const [ISO, SHUTTER, FSTOP, FOCUS, , , SPOT] = [0, 1, 2, 3, 4, 5, 6], BLUE = [102, 135, 198];
const mix = (a, b, t) => { t = clamp(t, 0, 1); return a.map((v, i) => v + (b[i] - v) * t); }, css = (c, a = 1) => `rgba(${c.map(Math.round)},${a})`;
const scale = t => t <= .4 ? mix([20, 70, 190], [45, 130, 255], t / .4) : t <= .6 ? mix([45, 130, 255], [255, 150, 45], (t - .4) / .2) : mix([255, 150, 45], [255, 45, 85], (t - .6) / .4);

let built = false, hello = null, options = null, state = null, luts = null, looks = null;
let page = clamp(+keep.page || 0, 0, 4), group = clamp(+keep.group || 0, 0, 4), param = keep.param || 'iso', turn = null, grid = keep.grid === '1', off = false, lay = {};

// a tiny knock in the finger, where the iPhone allows it
const knock = (() => { const l = el('label', '', '<input type="checkbox" switch tabindex="-1">'); l.style.cssText = 'position:fixed;left:-99px;opacity:0;pointer-events:none'; l.setAttribute('aria-hidden', 'true'); document.body.append(l); let t = 0; return () => { if (now() - t > 45) { t = now(); l.click(); } }; })();

// ---------------------------------------------------------------- the line to the Mac
let ws = null, wait = 300, lastWord = 0, key = '', gone = 0; const pending = {}, touched = {};
const send = o => { if (ws && ws.readyState === 1) ws.send(JSON.stringify(o)); };
function set(k, v) { touched[k] = now(); state.s[k] = v; if (!(k in pending)) setTimeout(() => { send({a: 'set', k, v: pending[k]}); delete pending[k]; }, 33); pending[k] = v; }      // at most 30 a second
function see() { if (built) send({a: 'see', on: !document.hidden, size: slow ? 0 : off || lay.side ? 2 : 1, page, group}); }
function takeKey(t) { const m = (t || '').trim().match(/([A-Za-z0-9_-]{16,64})$/); return m ? m[1] : ''; }
function connect() {
    if (!key) { if ($('#card').classList.contains('hide')) ask(); return; } clearTimeout(connect.t); if (ws) { ws.onclose = null; ws.close(); } const s = ws = new WebSocket(`ws://${location.host}/ws`); s.binaryType = 'arraybuffer'; lastWord = now();
    s.onopen = () => s.send(key);
    s.onmessage = e => {
        lastWord = now(); if (typeof e.data !== 'string') { s.send('+'); return picture(new Uint8Array(e.data)); } const m = JSON.parse(e.data);
        if (m.t === 'key') { key = ''; delete keep.key; s.onclose = null; s.close(); return ask('This code is not valid any more. Scan the new one on your Mac.'); }
        if (m.t === 'full') { s.onclose = null; s.close(); return card('devices', 'Too many devices', 'RawCam talks to 8 devices at a time. Close it on another one.', 'Try again', connect); }
        if (m.t === 'hello') { hello = m; built = false; wait = 300; gone = 0; keep.key = key; $('#card').classList.add('hide'); }
        else if (m.t === 'options') { options = m; if (built && page === 0) cam.load(); }
        else if (m.t === 'luts') { luts = m; if (built && page === 2) lutPage.fill(); }
        else if (m.t === 'looks') { looks = m; if (built && page === 3) lookPage.fill(); }
        else if (m.t === 'say') toast(m.m);
        else if (m.t === 's') { const old = state; state = m; for (const k in touched) if (now() - touched[k] < 700) { if (k === 'curve') state.curve = old.curve; else if (old) state.s[k] = old.s[k]; } else delete touched[k]; if (turn === null) turn = keep.turn ? +keep.turn : m.s.turn; if (built) fresh(); else { built = true; buildAll(); } }
    };
    s.onclose = () => { gone ||= now(); if (now() - gone > 1500) card('devices', 'No connection', 'Open RawCam on your Mac, and check that this device is in the same Wi-Fi, or that Tailscale is on.', 'Try again', connect); connect.t = setTimeout(connect, wait); wait = Math.min(4000, wait * 1.6); };
}
setInterval(() => { if (!ws || ws.readyState !== 1) return; send({a: 'still here'}); if (now() - lastWord > 7000 && !document.hidden) ws.close(); }, 1500);
let away; document.addEventListener('visibilitychange', () => {      // a page nobody looks at hangs up after 15 seconds and is back at once
    clearTimeout(away); see(); if (document.hidden) away = setTimeout(() => { if (ws && document.hidden) { clearTimeout(connect.t); ws.onclose = null; ws.close(); } }, 15000); else if (!ws || ws.readyState > 1) connect();
});
function card(ic, title, text, button, act, input) {
    const c = $('#card'); if (!c.classList.contains('hide') && c.dataset.t === title + text) return; c.dataset.t = title + text; c.classList.remove('hide'); c.innerHTML = ''; const b = el('div', '', icon(ic), c); el('h2', '', '', b).textContent = title; el('p', '', '', b).textContent = text; let i = null;
    if (input) { i = el('input', '', '', b); i.placeholder = input; i.autocapitalize = i.autocomplete = 'off'; i.spellcheck = false; i.setAttribute('aria-label', input); } const go = el('button', 'pill white', button, b); go.onclick = () => act(i && i.value, c); if (i) i.onkeydown = e => { if (e.key === 'Enter') go.click(); }; return c;
}
const ask = t => card('devices', 'Scan the code on your Mac', t || 'In RawCam on the Mac, press the round button with the iPad and iPhone. Point the camera of this device at the code.', 'Connect', v => { key = takeKey(v); if (key) connect(); }, 'or paste the link here');
let toastT; function toast(t) { const e = $('#toast'); put(e, t); e.style.opacity = 1; clearTimeout(toastT); toastT = setTimeout(() => e.style.opacity = 0, 1900); }

// ---------------------------------------------------------------- the live picture
const view = $('#view'), vc = view.getContext('2d', {alpha: false}), back = $('#back').getContext('2d', {alpha: false}); let slow = false, busy = false, nextPic = null, pics = 0, picT = now(), slowT = 0, shape0 = [1008, 567];
function picture(b) {
    if (turn === null) return; if (b[0] === 1) { pics++; if (busy) { nextPic = b; return; } show(b); } else if (b[0] === 2 && built) decode(b).then(modePage.tiles); else if (b[0] === 3 && built) decode(b).then(lightPage.small);
}
const decode = b => createImageBitmap(new Blob([b.subarray(1)], {type: 'image/jpeg'}));
async function show(b) {      // always the newest one; an older one that waits is thrown away
    busy = true; try { const m = await decode(b); draw(m); m.close(); } catch {} busy = false; if (nextPic) { const n = nextPic; nextPic = null; show(n); }
}
let drawn = 0;
function draw(m) {
    const w = m.width, h = m.height, side = turn % 180 !== 0, W = side ? h : w, H = side ? w : h; if (view.width !== W || view.height !== H) { view.width = W; view.height = H; }
    vc.setTransform(1, 0, 0, 1, W / 2, H / 2); vc.rotate(turn * Math.PI / 180); vc.drawImage(m, -w / 2, -h / 2); if (drawn++ % 12 === 0 && lay.gap) { back.setTransform(1, 0, 0, 1, 0, 0); back.drawImage(view, 0, 0, 36, 64); }
}
setInterval(() => {      // a slow line gets the small picture, and later another chance
    const f = pics / ((now() - picT) / 1000); pics = 0; picT = now(); if (document.hidden || !hello) return; const real = state && state.fps ? Math.min(30, state.fps[1]) : 0;
    if (!slow && real > 20 && f < 11) { slow = true; slowT = now(); see(); } else if (slow && f > 24 && now() - slowT > 40000) { slow = false; see(); }
}, 4000);

// ---------------------------------------------------------------- pulling and coasting, the friction of the wheel on the Mac
class Mover {
    constructor(count, place, moved) { this.pos = 0; this.count = count; this.place = place; this.moved = moved; this.mode = 0; this.vel = 0; this.fling = 1e9; this.tick = 0; }
    go(p, done) { p = clamp(p, 0, this.count); const n = Math.round(p); if (n !== this.tick) { this.tick = n; if (this.tell) knock(); } this.pos = p; this.place(); if (this.tell) this.moved(p, done); }
    run(m) { this.mode = m; this.last = now(); if (!this.on) { this.on = true; requestAnimationFrame(() => this.frame()); } }
    frame() {
        this.on = false; if (!this.mode) return; const t = now(), dt = Math.min(48, t - this.last); this.last = t;
        if (this.mode === 1) { const p = this.pos + this.vel * dt; this.vel *= Math.pow(.0000033, dt / 1000); this.go(p, false); if (p <= 0 || p >= this.count || Math.abs(this.vel) < .003) return this.glide(Math.round(this.pos), true); }
        else { const k = Math.min(1, (t - this.t0) / 280), e = 1 - (1 - k) ** 3; if (k >= 1) { this.mode = 0; this.go(this.target, true); this.tell = true; return; } this.go(this.from + (this.target - this.from) * e, false); }
        this.on = true; requestAnimationFrame(() => this.frame());
    }
    glide(p, tell) { this.mode = 0; this.tell = tell; p = clamp(p, 0, this.count); if (Math.abs(p - this.pos) < 1e-6) { this.go(p, true); this.tell = true; return; } this.from = this.pos; this.target = p; this.t0 = now(); this.run(2); }
    stop() { this.mode = 0; this.tell = true; }
    grab() { this.stop(); this.vel = 0; this.held = true; this.dragT = now(); }
    nudge(d) { const t = now(), dt = t - this.dragT; this.dragT = t; this.vel = dt > 0 && dt < 200 ? this.vel * .45 + d / dt * .55 : 0; this.go(this.pos + d, false); }
    drop(free) { this.held = false; if (now() - this.dragT > 90) this.vel = 0; const most = this.fling * 5.5 / 1000; this.vel = clamp(this.vel, -most, most); if (free) { this.go(this.pos, true); return; } if (Math.abs(this.vel) > .003) this.run(1); else this.glide(Math.round(this.pos), true); }
}
function pull(e, {down, move, up, tap}) {      // one finger. tap = it hardly moved
    e.addEventListener('pointerdown', p => {
        if (p.button || pull.id) return; pull.id = p.pointerId; try { e.setPointerCapture(p.pointerId); } catch {} const x0 = p.clientX, y0 = p.clientY; let x = x0, y = y0, far = false; if (down && down(p) === false) { pull.id = 0; return; }
        const mv = q => { if (q.pointerId !== p.pointerId) return; const dx = q.clientX - x, dy = q.clientY - y; x = q.clientX; y = q.clientY; far ||= Math.hypot(x - x0, y - y0) > 6; if (move) move(dx, dy, q, far); };
        const end = q => { if (q.pointerId !== p.pointerId) return; pull.id = 0; e.removeEventListener('pointermove', mv); e.removeEventListener('pointerup', end); e.removeEventListener('pointercancel', end); if (!far && tap && q.type === 'pointerup') tap(q); if (up) up(q, far); };
        e.addEventListener('pointermove', mv); e.addEventListener('pointerup', end); e.addEventListener('pointercancel', end);
    });
}

// ---------------------------------------------------------------- page 1: the camera. Rolling numbers, wheel, - and +
const camNames = {iso: 'ISO', shutter: 'Shutter', fstop: 'F-stop', kelvin: 'Warmth', focus: 'Focus'}, camOf = {iso: ISO, shutter: SHUTTER, fstop: FSTOP, focus: FOCUS};
const camText = (c, v) => v < 0 ? '–' : c === ISO ? v >= 0xFFFFFF ? 'Auto' : '' + v : c === SHUTTER ? (v >>> 16) === 1 ? '1/' + (v & 65535) : +((v >>> 16) / Math.max(1, v & 65535)).toFixed(1) + '"' : c === FSTOP ? (v / 100).toFixed(1) : v === 1 ? 'Manual' : 'Auto';
const knobOf = k => hello.knobs.find(x => x.k === k), isNormal = (k, v) => Math.abs(v - k.d) < k.s * .5, isOff = (k, v) => k.n && v < k.s * .5;
const knobText = (k, v) => { if (isOff(k, v)) return 'Off'; const n = Math.round((v - (k.o || 0)) * (k.m || 1)); return (k.f && k.f.includes('+') && n > 0 ? '+' : '') + (n || 0); };
const camValue = c => state.want[c] >= 0 ? state.want[c] : state.cam[c], manual = () => camValue(FOCUS) === 1;
setInterval(() => { if (built && !document.hidden && state && page === 0 && param === 'focus' && !manual()) send({a: 'frames'}); }, 2000);      // only then the Mac asks the camera where its frame is
const cam = {
    items: [], raw: [], pool: new Map(), wide: {}, deg: 9, focusAt: 2000, timer: 0, hot: 0,
    build(p) {
        this.p = p; this.wheel = el('div', '', '<div id="glow"></div><div id="ticks"></div><div id="rim"></div>', p); this.wheel.id = 'wheel'; this.reel = el('div', '', '', p); this.reel.id = 'reel'; this.above = el('div', 'note', '', p); this.below = el('div', 'note', '', p); this.above.style.letterSpacing = '1px';
        this.minus = el('button', 'step', icon('minus'), p); this.plus = el('button', 'step', icon('plus'), p); this.minus.ariaLabel = 'Less'; this.plus.ariaLabel = 'More'; this.rule = el('div', '', '', p); this.rule.id = 'rule'; this.strip = el('div', '', '', p); this.strip.id = 'strip'; this.areas = el('div', '', '<div class="col"></div><hr><b>Focus Area</b><em></em><span></span>', p); this.areas.id = 'areas';
        this.w = new Mover(0, () => this.place(), (v, done) => this.dialled(v, done)); this.minus.onclick = () => this.step(-1); this.plus.onclick = () => this.step(1);
        pull(this.wheel, {down: () => this.asleep && param !== 'focus' ? false : this.w.grab(), move: (dx, dy) => this.w.nudge(-dy / this.R * 180 / Math.PI / this.deg), up: () => this.w.drop(param === 'focus')});
        pull(this.reel, {down: () => this.asleep || param === 'focus' ? false : this.w.grab(), move: (dx, dy) => this.w.nudge(-dy / 52), up: (q, far) => { if (far) this.w.drop(); }, tap: q => { const r = this.reel.getBoundingClientRect(), d = q.clientY - r.top - this.mid, n = Math.abs(d) < this.near / 2 ? 0 : Math.sign(d) * (1 + Math.round(Math.max(0, Math.abs(d) - this.near) / 52)); this.w.glide(Math.round(this.w.pos) + n, true); }});
        p.addEventListener('wheel', e => { e.preventDefault(); if (this.asleep) return; if (param === 'focus') { send({a: 'near', v: Math.sign(e.deltaY)}); return; } this.w.stop(); this.w.go(this.w.pos + e.deltaY / 60, false); clearTimeout(this.wt); this.wt = setTimeout(() => this.w.glide(Math.round(this.w.pos), true), 140); }, {passive: false});
    },
    size(L) {      // numbers from the window on the Mac
        const {pw, bh, phone, short} = L, pad = 24, by = bh - (short ? 54 : phone ? 90 : 108), sy = short ? by + 1 : bh - (phone ? 40 : 56), top = short ? 0 : L.over ? 0 : -10, cy = short ? (by - 4) / 2 : (top + by - 8) / 2, half = short ? L.ph * .5 : L.ph * .364, show = Math.min(half * (pw > 520 ? .72 : .554), pw * (phone ? .33 : .385)), R = (half * half + show * show) / (2 * show), air = Math.ceil(R * .46), u = R / 152.1;
        this.R = R; const wy = short ? cy : L.wheelY - L.bt; box(this.wheel, pw - show - air, wy - R - air, show + air, 2 * (R + air)); const cut = Math.round(R + air - wy - L.bt), m0 = phone ? `linear-gradient(transparent ${cut}px,#000 ${cut + 80}px)` : 'none'; this.wheel.style.webkitMaskImage = this.wheel.style.maskImage = m0; const g = $('#glow'), t = $('#ticks'), rim = $('#rim'), sg = 40 / 2.113, hf = 17 / 2.113, reach = Math.ceil(hf + 3 * sg), G = (152.1 + reach) * u, phi = x => { const s = 1 / (1 + .3275911 * Math.abs(x) / Math.SQRT2), z = x / Math.SQRT2, e = 1 - (((((1.061405429 * s - 1.453152027) * s) + 1.421413741) * s - .284496736) * s + .254829592) * s * Math.exp(-z * z); return .5 * (1 + (x < 0 ? -e : e)); };
        const stops = []; for (let k = -8; k <= 8; k++) { const d = reach * k / 8; stops.push(`rgba(0,0,0,${k === -8 || k === 8 ? 0 : (.65 * (phi((d + hf) / sg) - phi((d - hf) / sg))).toFixed(3)}) ${((152.1 + d) / (152.1 + reach) * 100).toFixed(2)}%`); }
        const c = R + air, m = `radial-gradient(circle closest-side,${stops})`; box(g, c - G, c - G, 2 * G, 2 * G); g.style.webkitMask = g.style.mask = m; box(rim, air, air, 2 * R, 2 * R); rim.style.borderWidth = 1.9 * u * .9 + 'px'; box(t, air, air, 2 * R, 2 * R);
        let a = '', b = ''; for (let i = 0; i < 200; i++) { const w = i * Math.PI / 100 + Math.PI, big = i % 5 === 0, r = big ? 127 : 135, q = `M${(Math.cos(w) * r).toFixed(2)} ${(Math.sin(w) * r).toFixed(2)}L${(Math.cos(w) * 148).toFixed(2)} ${(Math.sin(w) * 148).toFixed(2)}`; if (big) b += q; else a += q; }
        t.innerHTML = `<svg viewBox="-152.1 -152.1 304.2 304.2" width="100%" height="100%" stroke="#EBC8D0"><path d="${a}" stroke-opacity=".5" stroke-width=".9"/><path d="${b}" stroke-opacity=".75" stroke-width="1.17"/></svg>`;
        this.big = clamp((L.ph - 108) * .134, phone || short ? 60 : 64, 106); this.free = pw - pad - show - 16; box(this.reel, 0, top, pw - show - 4, by - 8 - top); this.mid = cy - top; this.top = top; this.band = by - 8 - top; this.cap = this.big * .7; this.near = (this.cap + 80) / 2 + (phone || short ? 20 : 30); this.pool.forEach(e => e.remove()); this.pool.clear(); this.wide = {};
        box(this.minus, pad, by); box(this.plus, pad + 60, by); box(this.rule, pad + 2, bh - (phone ? 18 : 30)); const sx = pad, dy = Math.abs(sy + 23 - cy), into = dy < R + 12 ? Math.max(0, Math.sqrt((R + 12) ** 2 - dy * dy) - (R - show)) : 0; this.stripRoom = pw - sx - 10 - into; box(this.strip, sx, sy, this.stripRoom); this.areas.made = ''; if (this.items.length) { this.place(); this.words(); }
    },
    fit(s) { const w = s.replace(/[0-9]/g, '0'); if (!this.wide[w]) { const c = this.pen ||= document.createElement('canvas').getContext('2d'); c.font = '800 100px Sora'; this.wide[w] = c.measureText(w).width - 3 * w.length; } return Math.min(this.big, this.free / this.wide[w] * 100); },
    load() {
        if (!options || !state || !this.w) return; const c = camOf[param], w = this.w; w.stop(); this.focusAt = 2000;
        if (c === FOCUS) { this.items = Array.from({length: 101}, (_, i) => '' + i); this.raw = []; w.count = 4000; this.deg = 4; w.fling = 0; }
        else if (c != null) { this.raw = options[param]; this.items = this.raw.map(v => camText(c, v)); w.count = Math.max(0, this.raw.length - 1); this.deg = 9; }
        else { const k = knobOf('kelvin'); this.raw = []; for (let v = k.lo; v <= k.hi + 1; v += k.s) this.raw.push(v); this.items = this.raw.map(v => '' + v); w.count = this.raw.length - 1; this.deg = 4.5; }
        if (c !== FOCUS) w.fling = Math.max(6, w.count * .25); w.tell = false; w.pos = this.posNow(); w.tick = Math.round(w.pos); w.tell = true; this.pool.forEach(e => e.remove()); this.pool.clear(); this.place(); this.words();
    },
    posNow() { const c = camOf[param]; if (c === FOCUS) return 2000; if (c != null) return Math.max(0, this.raw.indexOf(camValue(c))); const k = knobOf('kelvin'); return (state.s.kelvin - k.lo) / k.s; },
    get asleep() { const c = camOf[param]; return !state || c != null && state.cam[c] < 0 || c === FOCUS && !manual(); },
    place() {      // the numbers and the ticks
        const w = this.w, focus = param === 'focus', pos = focus ? Math.max(0, state.cam[SPOT]) : w.pos; $('#ticks').style.transform = `rotate(${w.pos * this.deg}deg)`; const seen = new Set(), sleep = this.asleep, mid = !sleep ? null : state.cam[camOf[param]] < 0 ? 'Off' : focus ? state.fw[0] : 'Auto', soft = Math.min(150, this.band * .28);
        for (let i = Math.max(0, Math.floor(pos) - 7); i < this.items.length && i <= pos + 8; i++) {
            const d = i - pos, a = Math.abs(d), t = Math.max(0, 1 - a), y = this.mid + Math.sign(d) * (Math.min(1, a) * this.near + Math.max(0, a - 1) * 52), edge = Math.min(y, this.band - y); if (edge < 4 || sleep && a > .5) continue; const s = t > .5 && mid || this.items[i]; seen.add(i);
            let e = this.pool.get(i); if (!e) { e = el('div', '', '', this.reel); this.pool.set(i, e); } if (e.s !== s) { e.s = s; e.textContent = s; e.style.fontSize = this.big + 'px'; } const size = 30 + (this.fit(s) - 30) * t, k = size / this.big;
            e.style.transform = `translate(${26 - 2 * t}px,${y - this.big / 2}px) scale(${k})`; e.style.opacity = (sleep && !(focus && mid !== 'Off') ? .4 : t + (1 - t) * Math.max(.16, .62 - Math.max(0, a - 1) * .13)) * Math.min(1, edge / soft);
        }
        this.pool.forEach((e, i) => { if (!seen.has(i)) { e.remove(); this.pool.delete(i); } }); const rest = Math.abs(pos - Math.round(pos)) < .02; this.above.style.opacity = this.below.style.opacity = rest ? 1 : 0; const s = mid || this.items[Math.round(pos)] || '', cap = this.fit(s) * .7;
        this.above.style.transform = `translate(26px,${this.top + this.mid - cap / 2 - 32}px)`; this.below.style.transform = `translate(26px,${this.top + this.mid + cap / 2 + 8}px)`; this.paint();
    },
    paint() {
        const c = camOf[param], n = Math.max(1, this.w.count), t = this.w.pos / n; let col; if (c == null) { const v = (state.s.kelvin - 5200) / 3000; col = v < 0 ? mix([238, 232, 226], [45, 130, 255], -v * 1.35) : mix([238, 232, 226], [255, 140, 35], v * 1.1); } else col = c === FOCUS ? scale(.4) : c === ISO ? scale(t) : scale(.62 * (1 - t));
        col = mix(col, [150, 142, 136], .38); this.tone = col; const z = this.asleep; $('#glow').style.background = css(col); $('#glow').style.opacity = z ? 0 : 1; $('#rim').style.borderColor = z ? 'rgba(255,255,255,.25)' : css(col); accent(col);
    },
    area() {      // the camera's own Focus Area menu: its icons, the chosen one orange, the name beside it
        const A = this.areas, l = state.areas, key = l.join() + this.reel.style.width + this.mid; if (A.made !== key) {
            A.made = key; const col = A.children[0], n = l.length, row = Math.min(50, Math.floor((this.band - 6) / n)), y = Math.max(2, Math.round(this.mid - n * row / 2)); A.style.top = this.top + 'px'; A.style.setProperty('--row', row + 'px'); col.style.top = y + 'px'; col.innerHTML = l.map(a => `<button aria-label="${hello.areas[a][0]}"><svg viewBox="0 0 44 30">${hello.areas[a][1].replace('fill="C" ', '')}</svg></button>`).join('');
            [...col.children].forEach((b, i) => b.onclick = () => { knock(); this.hot = now(); this.took = [l[i], now()]; send({a: 'area', v: l[i]}); this.area(); }); box(A.children[1], 76, y + 4, 1, n * row - 8); const c = document.createElement('canvas').getContext('2d'); c.font = '700 100px Manrope'; const room = parseFloat(this.reel.style.width) - 88, most = Math.max(...['Focus Area', ...l.map(a => hello.areas[a][0])].map(x => c.measureText(x).width)), fs = Math.min(19, room / most * 100);
            A.style.setProperty('--fs', fs + 'px'); A.children[2].style.top = y + 8 + 'px'; A.children[3].style.top = y + 12 + fs * 1.2 + 'px'; A.children[4].style.top = y + 22 + fs * 2.5 + 'px'; A.children[4].style.width = room + 'px';
        }
        const at = this.took && now() - this.took[1] < 1200 ? this.took[0] : state.area; [...A.children[0].children].forEach((e, i) => cls(e, 'on', l[i] === at)); put(A.children[3], (hello.areas[at] || [''])[0]); put(A.children[4], state.fw[1]);
    },
    kinds() {      // Continuous AF, Manual Focus. Side by side, smaller when there is little room, never cut off
        const k = state.fk.join(), S = this.strip; if (S.kinds !== k) { S.kinds = k; S.innerHTML = state.fk.map(x => `<button>${x}</button>`).join(''); [...S.children].forEach((b, i) => b.onclick = () => { knock(); this.hot = now(); this.picked = [i, now()]; send({a: 'focus', v: i}); this.words(); }); S.room = 0; }
        const at = this.picked && now() - this.picked[1] < 1500 && this.picked[0] !== state.fi ? this.picked[0] : state.fi; [...S.children].forEach((e, i) => cls(e, 'on', i === at));
        const room = this.stripRoom | 0; if (room && S.room !== room + k) { S.room = room + k; const c = document.createElement('canvas').getContext('2d'); c.font = '700 14px Manrope'; const w = state.fk.map(x => c.measureText(x).width + 1.7 * x.length), all = w.reduce((a, b) => a + b, 0) + Math.max(...w) * 4 / 14; let z = 1; while (all * z + 24 * z ** 3 * (w.length - 1) > room - 2 && z > .55) z -= .02; S.style.setProperty('--z', z); S.style.gap = 24 * z ** 3 + 'px'; }
    },
    words() {
        const c = camOf[param]; put(this.above, camNames[param].toUpperCase()); let t = ''; const i = Math.round(this.w.pos), v = this.raw[i], b = v & 65535;
        if (c == null) { const k = knobOf('kelvin'), x = state.s.kelvin; t = isNormal(k, x) ? 'Normal' : x < k.d ? 'Cooler' : 'Warmer'; } else if (state.cam[c] < 0) t = 'Waiting for the camera'; else if (c === FOCUS) t = state.fw[1];
        else if (c === ISO) t = v >= 0xFFFFFF ? 'Camera decides' : v <= 800 ? 'Clean' : v <= 2500 ? 'Some grain' : 'Very grainy'; else if (c === SHUTTER) t = b < 30 ? 'Too slow, picture lags' : b < 60 ? 'Bright, soft movement' : b <= 60 ? 'Most light for live' : b <= 200 ? 'Sharp movement' : 'Very sharp, darker'; else t = v <= 200 ? 'Most light' : v <= 400 ? 'Less light' : 'Dark, all in focus';
        put(this.below, t); const f = c === FOCUS; cls(this.strip, 'hide', !f); cls(this.rule, 'hide', f || lay.short); if (f) this.kinds(); const menu = f && state.areas.length > 0 && !manual() && state.cam[FOCUS] >= 0; cls(this.areas, 'hide', !menu); for (const e of [this.reel, this.above, this.below]) cls(e, 'hide', menu); if (menu) this.area(); cls(this.minus, 'hide', f && lay.short); cls(this.plus, 'hide', f && lay.short); this.minus.style.opacity = this.plus.style.opacity = menu ? 0 : this.asleep ? .35 : 1;
    },
    want(c, v) { state.want[c] = v; this.hot = now(); send({a: 'cam', k: Object.keys(camOf).find(k => camOf[k] === c), v}); this.place(); this.words(); },
    dialled(p, done) {
        this.hot = now(); const c = camOf[param]; if (c === FOCUS) { if (!manual() && Math.abs(p - 2000) > 1) send({a: 'focus', v: 1}); const st = Math.trunc(p - this.focusAt); if (st) { send({a: 'near', v: st}); this.focusAt += st; } if (done) { this.focusAt = 2000; this.w.pos = 2000; } return; }
        this.words(); if (c == null) { const k = knobOf('kelvin'); set('kelvin', Math.round((k.lo + p * k.s) / (done ? k.s : 1)) * (done ? k.s : 1)); return; }
        clearTimeout(this.timer); const q = param; this.timer = setTimeout(() => { if (q === param && !this.w.held && !this.w.mode) this.want(c, this.raw[Math.round(this.w.pos)]); }, 450);      // sent once the wheel rests
    },
    step(d) { knock(); if (this.asleep) return; if (param === 'focus') { this.hot = now(); send({a: 'near', v: d}); return; } this.w.glide(Math.round(this.w.mode === 2 ? this.w.target : this.w.pos) + d, true); },
    fresh() { if (!this.items.length || !this.w) return this.load(); if (!this.w.held && !this.w.mode && now() - this.hot > 1200) { const p = this.posNow(); if (param !== 'focus' && Math.abs(p - this.w.pos) > .001) return this.w.glide(p, false); } if (!this.w.held && !this.w.mode) this.place(); this.words(); },
    name: () => ['Sony ZV-E10', state.live || 'Ready', state.bad]
};
let accNow = ''; function accent(c) { const t = css(c); if (t === accNow || page) return; accNow = t; document.documentElement.style.setProperty('--tone', t); $('#ring').style.setProperty('--acc', t); if (!state.bad) $('#title span').style.color = t; }

// ---------------------------------------------------------------- bars
const RAILS = {kelvin: ['#2D82FF', '#E8E4DE', '#FF962D'], tint: ['#32CD5F', '#E4E2E4', '#FF5FAA'], sat: ['#8A8A8A', '#D98A5A', '#FF5A2D'], hue: ['#FF5FAA', '#FF962D', '#A8D13A']};
class Bar {
    constructor(k, parent, opt = {}) {      // k = a knob from the Mac. opt: get, set, text, mark
        this.k = k; this.opt = opt; const e = this.e = el('div', 'bar', '<b></b><u></u><s></s><p></p><em></em><q></q><i></i>', parent); [this.name, this.val, this.rest, this.fill, this.norm, this.mark, this.dot] = e.children; put(this.name, k.t); const rail = RAILS[k.k]; this.rail = rail; this.both = k.lo < 0 || k.k === 'contrast'; e.style.setProperty('--c', k.k === 'glow' ? '#FF6A2D' : '#7FA2EA'); if (rail) this.rest.style.background = `linear-gradient(90deg,${rail})`; cls(this.fill, 'hide', rail); cls(this.mark, 'hide', opt.mark == null);
        if (k.tip) e.title = k.tip; e.setAttribute('role', 'slider'); e.setAttribute('aria-label', k.t); let v0 = 0, t = 0; pull(e, {down: () => { v0 = this.get(); cls(e, 'held', true); }, move: (dx, dy, q, far) => { if (!far) return; v0 = clamp(v0 + dx / (e.clientWidth - 17) * (k.hi - k.lo), k.lo, k.hi); this.to(k.lo + Math.round((v0 - k.lo) / k.s) * k.s); }, up: () => cls(e, 'held', false), tap: () => { if (now() - t < 330) { knock(); this.to(k.d); t = 0; } else t = now(); }}); this.draw();
    }
    get() { return this.opt.get ? this.opt.get() : state.s[this.k.k]; }
    to(v) { const k = this.k; v = +clamp(v, k.lo, k.hi).toFixed(5); if (Math.abs(v - this.get()) < k.s * .25) return; if (Math.abs(v - k.d) < k.s * .5 || v <= k.lo || v >= k.hi) knock(); if (this.opt.set) this.opt.set(v); else set(k.k, v); this.draw(); ringRow.draw(); }
    draw() {
        const k = this.k, v = this.get(), x = q => clamp((q - k.lo) / (k.hi - k.lo), 0, 1), at = q => `calc(8.5px + ${x(q)} * (100% - 17px))`, n = isNormal(k, v); put(this.val, this.opt.text ? this.opt.text(v) : knobText(k, v)); cls(this.e, 'norm', n); this.dot.style.left = at(v);
        if (this.rail) { const t = x(v) * 2, h = s => [1, 3, 5].map(i => parseInt(s.slice(i, i + 2), 16)); this.e.style.setProperty('--c', css(mix(h(this.rail[t < 1 ? 0 : 1]), h(this.rail[t < 1 ? 1 : 2]), t < 1 ? t : t - 1))); }
        else { const a = this.both ? Math.min(x(v), x(k.d)) : 0, b = this.both ? Math.max(x(v), x(k.d)) : x(v); this.fill.style.left = this.both ? `calc(8.5px + ${a} * (100% - 17px))` : '2px'; this.fill.style.width = `calc(${b - a} * (100% - 17px) + ${this.both ? 0 : 6.5}px)`; this.fill.style.opacity = b - a > .004 ? 1 : 0; }
        this.norm.style.left = at(k.d); cls(this.norm, 'hide', n || !(this.rail || this.both)); if (this.opt.mark) this.mark.style.left = at(this.opt.mark());
    }
}

// ---------------------------------------------------------------- the Light page
const KEYS = ['all', 'red', 'green', 'blue'], COL = ['#fff', '#F0605A', '#63C27B', '#7397EA'], straight = p => p[0][0] < .0005 && p[p.length - 1][0] > .9995 && p.every(q => Math.abs(q[0] - q[1]) < .0005);
function line(p) {      // a smooth line that never swings past its points (Fritsch-Carlson), the same as on the Mac
    const n = p.length, d = [], m = Array(n).fill(0); for (let i = 0; i + 1 < n; i++) d[i] = (p[i + 1][1] - p[i][1]) / Math.max(1e-6, p[i + 1][0] - p[i][0]); m[0] = d[0]; m[n - 1] = d[n - 2]; for (let i = 1; i + 1 < n; i++) m[i] = d[i - 1] * d[i] <= 0 ? 0 : (d[i - 1] + d[i]) / 2;
    for (let i = 0; i + 1 < n; i++) { if (!d[i]) { m[i] = m[i + 1] = 0; continue; } const a = m[i] / d[i], b = m[i + 1] / d[i], s = a * a + b * b; if (s > 9) { const t = 3 / Math.sqrt(s); m[i] = t * a * d[i]; m[i + 1] = t * b * d[i]; } }
    return x => { if (x <= p[0][0]) return p[0][1]; if (x >= p[n - 1][0]) return p[n - 1][1]; let i = 0; while (i + 2 < n && x > p[i + 1][0]) i++; const h = Math.max(1e-6, p[i + 1][0] - p[i][0]), t = (x - p[i][0]) / h, t2 = t * t, t3 = t2 * t; return clamp((2 * t3 - 3 * t2 + 1) * p[i][1] + (t3 - 2 * t2 + t) * h * m[i] + (3 * t2 - 2 * t3) * p[i + 1][1] + (t3 - t2) * h * m[i + 1], 0, 1); };
}
const tables = c => { const l = KEYS.map(k => line(c[k])); return [1, 2, 3].map(j => { const t = new Uint8ClampedArray(256); for (let i = 0; i < 256; i++) t[i] = l[j](l[0](i / 255)) * 255; return t; }); };
function pen(c, w, h) { const r = Math.min(3, devicePixelRatio || 1); if (c.width !== Math.round(w * r) || c.height !== Math.round(h * r)) { c.width = Math.round(w * r); c.height = Math.round(h * r); c.style.width = w + 'px'; c.style.height = h + 'px'; } const x = c.getContext('2d'); x.setTransform(r, 0, 0, r, 0, 0); x.clearRect(0, 0, w, h); return x; }
class Turn {      // a knob with the ticks of the wheel
    constructor(k, parent) {
        this.k = k; const c = this.c = el('canvas', 'touch', '', parent); c.setAttribute('role', 'slider'); c.setAttribute('aria-label', k.t); this.shown = null; this.lift = 0; let at = 0, t = 0;
        pull(c, {down: () => { at = this.turnOf(state.s[k.k]); this.held = true; this.move(); }, move: (dx, dy, q, far) => { if (!far) return; at = clamp(at + (dx - dy) / 140, -1, 1); this.to(at); }, up: () => { this.held = false; this.move(); }, tap: () => { if (now() - t < 330) { knock(); set(k.k, k.d); this.move(); ringRow.draw(); t = 0; } else t = now(); }});
    }
    turnOf(v) { const k = this.k; return v < k.d ? -(k.d - v) / (k.d - k.lo) : (v - k.d) / (k.hi - k.d); }
    to(t) { const k = this.k; let v = Math.abs(t) < .035 ? k.d : k.lo + Math.round(((t < 0 ? k.d + t * (k.d - k.lo) : k.d + t * (k.hi - k.d)) - k.lo) / k.s) * k.s; v = +clamp(v, k.lo, k.hi).toFixed(5); if (Math.abs(v - state.s[k.k]) < k.s * .25) return; if (v === k.d || v <= k.lo || v >= k.hi) knock(); set(k.k, v); this.move(); ringRow.draw(); }
    move() { if (!this.w) return; if (!this.on) { this.on = true; this.last = now(); requestAnimationFrame(() => this.frame()); } }
    frame() { this.on = false; const n = now(), dt = Math.min(.05, (n - this.last) / 1000), t = this.turnOf(state.s[this.k.k]), up = this.held ? 1 : 0; this.last = n; if (this.shown === null) this.shown = t; this.shown += (t - this.shown) * (1 - Math.exp(-dt * (this.held ? 45 : 13))); this.lift += (up - this.lift) * (1 - Math.exp(-dt * (up > this.lift ? 16 : 7))); const rest = Math.abs(t - this.shown) < .0015 && Math.abs(up - this.lift) < .004; if (rest) { this.shown = t; this.lift = up; } this.draw(); if (!rest) { this.on = true; requestAnimationFrame(() => this.frame()); } }
    place(x, y, w, h) { box(this.c, x, y); this.w = w; this.h = h; if (this.shown === null) this.shown = this.turnOf(state.s[this.k.k]); this.draw(); }
    draw() {
        const {w, h, k, lift} = this, x = pen(this.c, w, h), R = Math.min(w - 4, (h - 21) / .9) / 2, big = R > 45, cx = w / 2, cy = R + 1, t = this.shown, v = state.s[k.k], normal = isNormal(k, v) && Math.abs(t) < .01, A = q => (q * 140 - 90) * Math.PI / 180, tone = t < 0 ? mix([110, 165, 255], [45, 115, 255], -t) : mix([255, 180, 75], [255, 60, 60], t);
        x.lineCap = 'round'; const N = big ? 32 : 20; for (let i = -N; i <= N; i++) {
            const q = i / N, near = Math.exp(-(((q - t) / .10) ** 2)), up = near * (normal ? lift : .3 + .7 * lift), long = i % 2 === 0, lit = !normal && (t > 0 ? q > -.001 && q <= t + .001 : q < .001 && q >= t - .001), a = A(q), r1 = R * .635, r2 = R * ((long ? .925 : .83) + (long ? .07 : .15) * up);
            x.beginPath(); x.moveTo(cx + Math.cos(a) * r1, cy + Math.sin(a) * r1); x.lineTo(cx + Math.cos(a) * r2, cy + Math.sin(a) * r2); x.lineWidth = (long ? big ? 1.35 : 1 : big ? .7 : .55) * (1 + .5 * up); x.strokeStyle = lit ? css(tone, long ? 1 : .7) : css(mix([250, 241, 243], normal ? [255, 255, 255] : tone, up * .7), long ? .88 : .36 + .5 * up); x.stroke();
        }
        const lr = R * .575, arc = (a, b) => { x.beginPath(); x.arc(cx, cy, lr, A(Math.min(a, b)), A(Math.max(a, b))); }; arc(-1, 1); x.lineWidth = big ? 2 : 1.5; x.strokeStyle = 'rgba(255,255,255,.13)'; x.stroke();
        if (!normal) { x.save(); x.shadowColor = css(tone, .55 + .35 * lift); x.shadowBlur = (big ? 26 : 16) * (1 + .5 * lift); arc(0, t); x.lineWidth = (big ? 2.6 : 1.9) * (1 + .45 * lift); x.strokeStyle = css(tone); x.stroke(); x.shadowBlur = big ? 11 : 7; x.stroke(); x.restore(); arc(0, t); x.strokeStyle = css(mix(tone, [255, 255, 255], .18)); x.stroke(); }
        else { x.beginPath(); x.arc(cx, cy - lr, 1.6, 0, 7); x.fillStyle = 'rgba(255,255,255,.65)'; x.fill(); }
        const br = R * .52, ir = R * .42, g = x.createLinearGradient(0, cy - br, 0, cy + br); g.addColorStop(0, this.held ? '#A9A49D' : '#98938C'); g.addColorStop(.5, this.held ? '#7D7973' : '#6E6A65'); g.addColorStop(1, this.held ? '#625E59' : '#55524E'); x.save(); x.shadowColor = 'rgba(0,0,0,.55)'; x.shadowBlur = big ? 20 : 12; x.shadowOffsetY = big ? 8 : 4; x.beginPath(); x.arc(cx, cy, br, 0, 7); x.fillStyle = g; x.fill(); x.restore();
        x.beginPath(); x.arc(cx, cy, br - .5, 0, 7); x.lineWidth = 1; x.strokeStyle = 'rgba(255,255,255,.22)'; x.stroke(); x.beginPath(); x.arc(cx, cy, ir, 0, 7); x.fillStyle = '#181715'; x.fill(); x.strokeStyle = 'rgba(0,0,0,.55)'; x.stroke(); const m = (br + ir) / 2; x.beginPath(); x.arc(cx + Math.cos(A(t)) * m, cy + Math.sin(A(t)) * m, (br - ir) * .3 + .3, 0, 7); x.fillStyle = '#24221F'; x.fill();
        x.textAlign = 'center'; x.textBaseline = 'alphabetic'; x.fillStyle = normal ? 'rgba(255,255,255,.72)' : '#fff'; x.font = `600 ${big ? 16 : 11}px Sora`; x.fillText(knobText(k, v), cx, cy + (big ? 5.8 : 4)); x.fillStyle = 'rgba(255,255,255,.88)'; x.font = `700 ${big ? 13.5 : 11.5}px Manrope`; x.fillText(k.t, cx, h - 5);
    }
}
const lightPage = {
    ch: 0, pick: -1, graph: null, pic: null,
    build(p) {
        this.p = p; const c = this.c = el('canvas', 'touch', '', p); c.setAttribute('aria-label', 'Tone curve'); this.turns = hello.knobs.filter(k => k.g === 0).map(k => new Turn(k, p)); this.shots = ['Neutral', 'Soft Film', 'Punchy'].map((n, i) => { const b = el('button', 'shot', '<canvas></canvas><span></span>', p); put(b.lastChild, n); b.onclick = () => { knock(); send({a: 'ready', v: i}); delete touched.curve; }; return b; });
        this.auto = el('button', 'shot', `<i>${icon('wand')}</i><span>Auto</span>`, p); this.clear = el('button', 'shot', `<i>${icon('refresh')}</i><span>Reset</span>`, p); for (const b of [this.auto, this.clear]) b.querySelector('svg').style.width = '22px'; this.auto.onclick = () => { knock(); send({a: 'auto'}); }; this.clear.onclick = () => { knock(); send({a: 'light'}); };
        let t = 0, ox = 0, oy = 0, act = false; pull(c, {
            down: q => {
                const r = c.getBoundingClientRect(), x = q.clientX - r.left, y = q.clientY - r.top; act = false; for (let i = 0; i < 5; i++) { const b = this.button(i); if (x > b[0] - 4 && x < b[0] + b[2] + 4 && y > b[1] - 10 && y < b[1] + b[3] + 8) { knock(); if (i < 4) { this.ch = i; this.pick = -1; } else { this.pts().splice(0, 99, [0, 0], [1, 1]); this.pick = -1; this.tell(true); } this.draw(); return; } }
                if (y < this.b[1] - 14) return; let i = this.close(x, y); const p = this.pts(); if (now() - t < 330 && i >= 0) { t = 0; this.drop(i); return; } t = now(); const v = this.take(x, y);
                if (i < 0) { const px = clamp(v[0], .015, .985); if (p.length >= 12 || px <= p[0][0] || px >= p[p.length - 1][0] || p.some(q => Math.abs(q[0] - px) < .02)) return; const py = line(p)(px); i = p.findIndex(q => q[0] > px); p.splice(i, 0, [px, py]); knock(); this.tell(); }
                this.pick = i; act = this.held = true; ox = v[0] - p[i][0]; oy = v[1] - p[i][1]; this.draw();
            },
            move: (dx, dy, q) => { if (!act) return; const r = c.getBoundingClientRect(), x = q.clientX - r.left, y = q.clientY - r.top, p = this.pts(), i = this.pick, n = p.length, end = i === 0 || i === n - 1, b = this.b, out = !end && (y < b[1] - 34 || y > b[1] + b[3] + 34 || x < b[0] - 30 || x > b[0] + b[2] + 30); if (out !== this.away) { this.away = out; knock(); } const v = this.take(x, y); p[i] = [clamp(v[0] - ox, i ? p[i - 1][0] + .015 : 0, i < n - 1 ? p[i + 1][0] - .015 : 1), clamp(v[1] - oy, 0, 1)]; this.tell(); this.draw(); },
            up: () => { this.held = false; if (this.away) { this.away = false; this.drop(this.pick); } else if (act) this.tell(true); act = false; this.draw(); }
        });
    },
    pts() { return state.curve[KEYS[this.ch]]; },
    tell(end) { touched.curve = now(); if (end) { clearTimeout(this.tt); this.tt = 0; send({a: 'curve', v: state.curve}); } else this.tt ||= setTimeout(() => { this.tt = 0; send({a: 'curve', v: state.curve}); }, 40); ringRow.draw(); this.small(); },
    drop(i) { const p = this.pts(); if (i < 0 || i >= p.length) return; if (i === 0) p[0] = [0, 0]; else if (i === p.length - 1) p[i] = [1, 1]; else p.splice(i, 1); this.pick = -1; knock(); this.tell(true); this.draw(); },
    button(i) { const w = this.w, low = this.low; if (low) return i === 4 ? [w - 42, 14, 30, 28] : i ? [60 + (i - 1) * 33, 14, 28, 28] : [14, 14, 41, 28]; if (i === 4) return [w - 44, 13, 30, 28]; let x = w - 54; for (let k = 3; k >= 0; k--) { const b = k ? 30 : 44; x -= b; if (k === i) return [x, 13, b, 28]; x -= 8; } },
    at(p) { const b = this.b; return [b[0] + p[0] * b[2], b[1] + b[3] - p[1] * b[3]]; }, take(x, y) { const b = this.b; return [(x - b[0]) / b[2], (b[1] + b[3] - y) / b[3]]; },
    close(x, y) { let best = -1, d = 26; this.pts().forEach((p, i) => { const q = this.at(p), e = Math.hypot(q[0] - x, q[1] - y); if (e < d) { d = e; best = i; } }); return best; },
    size(L) {
        const x = 24, w = L.pw - 48, lh = L.bh - 6, tall = lh > 590, side = lh < 420, cw = Math.floor(w / (tall ? 3 : 5)), sh = tall ? 92 : 74, gap = tall ? 16 : 10, kh = tall ? Math.min(Math.round((cw - 8) * .9) + 21, Math.max(112, (lh - 260 - sh - 40) / 2)) : Math.min(L.short ? 74 : 124, Math.round((cw - 6) * .9) + 21), all = tall ? 2 * kh + 6 : kh, ch = Math.max(120, side ? lh - all - gap : Math.min(440, lh - all - sh - 2 * gap)), rc = side ? Math.round(clamp(w * .3, 104, 160)) : 0;
        this.w = side ? w - rc - 10 : w; this.h = ch; this.low = this.w < 320 || ch < 200; this.b = this.low ? [16, 52, this.w - 32, ch - 68] : [18, 54, this.w - 36, ch - 86]; box(this.c, x, 0); let y = ch + gap; this.turns.forEach((t, i) => tall ? i < 3 ? t.place(x + i * cw + 2, y, cw - 4, kh) : t.place(x + w / 2 + (i - 4) * cw + 2, y + kh + 6, cw - 4, kh) : t.place(x + i * cw + 1, y, cw - 2, kh)); y += all + gap;
        const sz = (b, X, Y, W, H, inside) => { box(b, X, Y, W); b.lastChild.style.display = ''; b.firstChild.style.height = H - (inside ? 0 : 24) + 'px'; cls(b, 'in', inside); }; if (side) { const rx = x + w - rc, bh = 44, ph = (ch - bh - 18) / 3; this.shots.forEach((b, i) => sz(b, rx, i * (ph + 6), rc, ph, true)); [this.auto, this.clear].forEach((b, i) => { sz(b, rx + i * (rc / 2 + 3), ch - bh, rc / 2 - 3, bh, true); b.lastChild.style.display = 'none'; }); }
        else { const bw = 56, pw = (w - 2 * bw - 48) / 3; this.shots.forEach((b, i) => sz(b, x + i * (pw + 10), y, pw, sh)); sz(this.clear, x + w - bw, y, bw, sh); sz(this.auto, x + w - 2 * bw - 10, y, bw, sh); } this.draw(); this.small();
    },
    fresh() { this.turns.forEach(t => { if (!t.held) t.move(); }); if (!this.held) { const s = JSON.stringify(state.curve) + this.ch; if (s !== this.was) { this.was = s; if (this.pick >= this.pts().length) this.pick = -1; this.draw(); this.small(); } } },
    small(m) {      // a small copy of the picture before the curve: the graph and the three ready-made pictures come from it
        const L = lightPage; if (m) { const c = L.off ||= new OffscreenCanvas(m.width, m.height), x = c.getContext('2d', {willReadFrequently: true}); x.drawImage(m, 0, 0); m.close(); const d = x.getImageData(0, 0, c.width, c.height).data, g = [null, new Float32Array(256), new Float32Array(256), new Float32Array(256)]; for (let i = 0; i < d.length; i += 4) { g[1][d[i]]++; g[2][d[i + 1]]++; g[3][d[i + 2]]++; } for (let j = 1; j < 4; j++) { const s = g[j]; const t = s.map((v, i) => (s[i ? i - 1 : 0] + 2 * v + s[i < 255 ? i + 1 : 255]) / 4); g[j] = L.graph ? t.map((v, i) => L.graph[j][i] * .55 + v * .45) : t; } L.graph = g; if (page === 1 && group === 0) L.draw(); }
        if (!L.off || page !== 1 || group) return; const src = L.tiny ||= new OffscreenCanvas(112, 63), x = src.getContext('2d', {willReadFrequently: true}); x.imageSmoothingEnabled = true; x.drawImage(L.off, 0, 0, 112, 63); const raw = x.getImageData(0, 0, 112, 63);
        L.shots.forEach((b, i) => { const t = tables(hello.curves[i]), d = new ImageData(new Uint8ClampedArray(raw.data), 112, 63), q = d.data; for (let k = 0; k < q.length; k += 4) { q[k] = t[0][q[k]]; q[k + 1] = t[1][q[k + 1]]; q[k + 2] = t[2][q[k + 2]]; } x.putImageData(d, 0, 0); cover(b.firstChild, src, 0, 0, 112, 63); cls(b, 'on', JSON.stringify(state.curve) === JSON.stringify(hello.curves[i])); });
    },
    draw() {
        if (!this.b) return; const w = this.w, h = this.h, x = pen(this.c, w, h), b = this.b, k = state.curve, ch = this.ch, sel = this.pick >= 0 && this.pick < this.pts().length, F = (f, c, t, X, Y, al = 'left') => { x.font = f; x.fillStyle = c; x.textAlign = al; x.fillText(t, X, Y); }; x.fillStyle = 'rgba(255,255,255,.07)'; x.beginPath(); x.roundRect(0, 0, w, h, 18); x.fill();
        if (!this.low) { x.letterSpacing = '1.6px'; F('700 12.5px Manrope', 'rgba(255,255,255,.7)', 'TONE CURVE', 18, 32); x.letterSpacing = '0px'; }
        for (let c = 0; c < 4; c++) { const q = this.button(c), on = c === ch; x.fillStyle = on ? COL[c] : 'rgba(255,255,255,.10)'; x.beginPath(); x.roundRect(...q, 14); x.fill(); F('800 12px Manrope', on ? '#1D1B19' : c ? COL[c] : 'rgba(255,255,255,.8)', ['All', 'R', 'G', 'B'][c], q[0] + q[2] / 2, q[1] + 18.5, 'center'); if (!straight(k[KEYS[c]])) { x.fillStyle = 'rgba(255,255,255,.8)'; x.beginPath(); x.arc(q[0] + q[2] / 2, q[1] + q[3] + 5, 2, 0, 7); x.fill(); } }
        const z = this.button(4), flat = straight(this.pts()); x.save(); x.translate(z[0] + z[2] / 2 - 8.5, z[1] + 5.5); x.scale(17 / 24, 17 / 24); x.strokeStyle = `rgba(255,255,255,${flat ? .25 : .8})`; x.lineWidth = 1.7; x.lineCap = x.lineJoin = 'round'; for (const m of (ICONS.refresh || '').matchAll(/ d="([^"]+)"/g)) x.stroke(new Path2D(m[1])); x.restore();
        x.save(); x.beginPath(); x.roundRect(...b, 10); x.clip(); x.fillStyle = '#1B1A19'; x.fillRect(...b); const list = ch ? [ch] : [1, 2, 3]; if (this.graph) { let top = 0; for (const c of list) top = Math.max(top, [...this.graph[c]].sort((p, q) => p - q)[249]); if (top > 0) { x.globalCompositeOperation = 'lighter'; for (const c of list) { x.beginPath(); x.moveTo(b[0], b[1] + b[3]); for (let i = 0; i < 256; i++) x.lineTo(b[0] + i / 255 * b[2], b[1] + b[3] - Math.min(1, this.graph[c][i] / top) ** .62 * b[3] * .86); x.lineTo(b[0] + b[2], b[1] + b[3]); x.globalAlpha = ch ? .34 : .26; x.fillStyle = COL[c]; x.fill(); } x.globalAlpha = 1; x.globalCompositeOperation = 'source-over'; } }
        x.fillStyle = 'rgba(255,255,255,.07)'; for (let i = 1; i < 4; i++) { x.fillRect(b[0] + b[2] * i / 4, b[1], 1, b[3]); x.fillRect(b[0], b[1] + b[3] * i / 4, b[2], 1); } if (!flat) { x.strokeStyle = 'rgba(255,255,255,.13)'; x.lineWidth = 1; x.beginPath(); x.moveTo(b[0], b[1] + b[3]); x.lineTo(b[0] + b[2], b[1]); x.stroke(); } x.restore(); x.strokeStyle = 'rgba(255,255,255,.10)'; x.lineWidth = 1; x.beginPath(); x.roundRect(...b, 10); x.stroke();
        const path = c => { const l = line(k[KEYS[c]]); x.beginPath(); for (let i = 0; i <= b[2]; i += 2) { const q = this.at([i / b[2], l(i / b[2])]); i ? x.lineTo(...q) : x.moveTo(...q); } x.lineJoin = x.lineCap = 'round'; }; for (let c = 0; c < 4; c++) if (c !== ch && !straight(k[KEYS[c]])) { path(c); x.globalAlpha = .45; x.strokeStyle = COL[c]; x.lineWidth = 1.5; x.stroke(); x.globalAlpha = 1; }
        path(ch); x.save(); x.shadowColor = 'rgba(0,0,0,.6)'; x.shadowBlur = 8; x.strokeStyle = COL[ch]; x.lineWidth = 2.5; x.stroke(); x.restore(); this.pts().forEach((p, i) => { if (this.away && i === this.pick) return; const q = this.at(p); x.beginPath(); x.arc(...q, i === this.pick ? 9 : 7, 0, 7); x.fillStyle = ch ? COL[ch] : '#6687C6'; x.fill(); x.strokeStyle = '#fff'; x.lineWidth = 2; x.stroke(); });
        const say = !sel ? '' : this.away ? 'let go to remove' : `${Math.round(this.pts()[this.pick][0] * 100)}  →  ${Math.round(this.pts()[this.pick][1] * 100)}`; if (this.low) { if (say && this.held) F('600 12px Sora', 'rgba(255,255,255,.9)', say, b[0] + 10, b[1] + 20); return; } const ly = b[1] + b[3] + 19; x.letterSpacing = '1.4px'; F('700 10.5px Manrope', 'rgba(255,255,255,.42)', 'BLACK', 18, ly); F('700 10.5px Manrope', 'rgba(255,255,255,.42)', 'WHITE', w - 17, ly, 'right'); x.letterSpacing = '0px'; if (say) F('600 12px Sora', 'rgba(255,255,255,.8)', say, w / 2, ly, 'center');
    }
};
function cover(c, src, sx, sy, sw, sh) {      // fills a small picture, turned like the big one
    const r = Math.min(2, devicePixelRatio || 1), W = Math.round(c.clientWidth * r), H = Math.round(c.clientHeight * r); if (!W || !H) return; if (c.width !== W || c.height !== H) { c.width = W; c.height = H; } const x = c.getContext('2d'), side = turn % 180 !== 0, k = side ? Math.max(W / sh, H / sw) : Math.max(W / sw, H / sh); x.setTransform(1, 0, 0, 1, W / 2, H / 2); x.rotate(turn * Math.PI / 180); x.drawImage(src, sx, sy, sw, sh, -sw * k / 2, -sh * k / 2, sw * k, sh * k);
}

// ---------------------------------------------------------------- Color, Noise, Glow: bars. Mode: small pictures
const barsPage = {
    build(p) { this.p = p; this.list = el('div', 'bars scroll', '', p); }, fill() { this.g = group; this.list.innerHTML = ''; this.bars = hello.knobs.filter(k => k.g === group).map(k => new Bar(k, this.list)); }, size(L) { if (this.g !== group) this.fill(); const h = clamp(L.bh / 5, 70, 108); this.bars.forEach(b => b.e.style.height = h + 'px'); }, fresh() { this.bars && this.bars.forEach(b => { if (!b.e.classList.contains('held')) b.draw(); }); }
};
function seg(names, pick, parent, wide) { const e = el('div', 'seg' + (wide ? ' wide' : ''), '', parent); names.forEach((n, i) => { const b = el('button', '', '', e); put(b, n); b.onclick = () => { knock(); pick(i); }; }); e.show = i => [...e.children].forEach((b, k) => cls(b, 'on', k === i)); return e; }
const modePage = {
    build(p) {
        this.p = p; const l = this.l = el('div', 'scroll soft abs', '', p); l.style.cssText = 'inset:-4px 0 0;padding:4px 24px 0'; const t = el('div', '', '', l); t.id = 'tiles'; this.t = hello.ready.map((r, i) => { const b = el('button', 'shot in', '<canvas></canvas><span></span>', t); put(b.lastChild, r.t); b.onclick = () => { knock(); send(r.g ? {a: 'mode', g: r.g, c: r.c} : {a: 'mode', g: 0}); }; return b; });
        this.n = el('p', 'sub', '', l); this.n.style.marginTop = '12px'; el('div', 'line', 'Gamma', l); this.g = seg(hello.gammas, i => send({a: 'mode', g: i + 1}), l, true); el('div', 'line', 'Color mode', l).style.marginTop = '8px'; this.c = seg(hello.colours, i => send({a: 'mode', c: i}), l, true); el('div', '', '', l).style.height = '10px';
    },
    size(L) { const h = clamp((L.bh - 200) / 2, 74, 150); this.t.forEach(b => b.firstChild.style.height = h + 'px'); if (this.last) this.tiles(this.last); },
    tiles(m) { const M = modePage; if (M.last && M.last !== m) M.last.close(); M.last = m; if (page !== 1 || group !== 4 || !M.t) return; const [w, h] = hello.tile; M.t.forEach((b, i) => cover(b.firstChild, m, 0, i * h, w, h)); },
    fresh() { const a = state.ready === 0, n = state.s.normal; this.t.forEach((b, i) => cls(b, 'on', i === state.ready)); this.g.show(a ? n ? 0 : 4 : state.s.gamma - 1); this.c.show(a ? n ? 0 : 1 : state.s.gamut); put(this.n, a ? 'Fits your LUT by itself' : state.s.lutOn ? 'Your LUT sits on top of this' : 'No LUT on top'); }
};

// ---------------------------------------------------------------- LUTs
const lutPage = {
    at: null,
    build(p) { this.p = p; this.f = el('div', '', '', p); this.f.id = 'folders'; this.l = el('div', 'scroll soft abs', '', p); this.s = el('div', 'abs', '', p); this.bar = new Bar(knobOf('look'), this.s); this.f.addEventListener('scroll', () => { if (this.jump && now() - this.jump < 600) return; let best = 0, d = 1e9; [...this.f.children].forEach((b, i) => { const e = Math.abs(b.offsetLeft - 24 - this.f.scrollLeft); if (e < d) { d = e; best = i; } }); if (luts && luts.folders[best] && luts.folders[best].id !== this.at) { this.at = luts.folders[best].id; this.rows(); knock(); } }); },
    home() { if (!luts) return; const f = luts.folders.filter(f => f.l.some(x => x[0] === state.lut)); if (!f.some(x => x.id === this.at)) this.at = (f.find(x => x.id !== 'Favorites') || f[0] || luts.folders[0] || {}).id; },
    fill() { if (!luts || !state) return; if (!luts.folders.some(f => f.id === this.at)) { this.at = null; this.home(); } this.f.innerHTML = ''; luts.folders.forEach(f => { const b = el('button', '', '', this.f); put(b, f.t); b.onclick = () => { knock(); this.at = f.id; this.jump = now(); this.rows(); this.slide(true); }; }); this.rows(); this.slide(); },
    slide(soft) { const i = luts.folders.findIndex(f => f.id === this.at), b = this.f.children[i]; if (b) { this.jump = now(); this.f.scrollTo({left: b.offsetLeft - 24, behavior: soft ? 'smooth' : 'instant'}); } },
    rows() {
        const f = luts.folders.find(f => f.id === this.at); [...this.f.children].forEach((b, i) => cls(b, 'on', luts.folders[i].id === this.at)); const stay = this.shown === this.at ? this.l.scrollTop : null; this.shown = this.at; this.l.innerHTML = ''; if (!f || !f.l.length) { el('div', 'none', f && f.id === 'Favorites' ? 'Tap the star next to a LUT and it shows up here.' : 'Nothing in here.', this.l); return; } const stars = new Set(luts.stars);
        for (const [k, n] of f.l) { const r = el('div', 'row', '<span></span>', this.l); put(r.firstChild, n); r.k = k; r.onclick = () => { knock(); state.lut = k; this.mark(); send({a: 'lut', k}); }; const s = el('button', stars.has(k) ? 'on' : '', icon('star'), r); s.ariaLabel = 'Favorite'; s.onclick = e => { e.stopPropagation(); knock(); s.classList.toggle('on'); send({a: 'star', k}); }; }
        this.mark(); if (stay !== null) this.l.scrollTop = stay; else { const on = this.l.querySelector('.on.row'); if (on) this.l.scrollTop = on.offsetTop - this.l.clientHeight / 2 + 23; }
    },
    mark() { for (const r of this.l.children) cls(r, 'on', r.k && r.k === state.lut); },
    size(L) { const s = L.short ? 66 : 76, y = 46; box(this.l, 0, y, L.pw, L.bh - y - s - 6); box(this.s, 24, L.bh - s, L.pw - 48, s); if (!this.f.children.length) { this.home(); this.fill(); } else this.slide(); },
    fresh() { if (this.was !== state.lut) { this.was = state.lut; this.mark(); } if (!this.bar.e.classList.contains('held')) this.bar.draw(); },
    name: () => ['LUT', !state.lut ? 'None yet' : state.s.lutOn ? state.lutName : 'Off']
};

// ---------------------------------------------------------------- looks
const lookPage = {
    build(p) { this.p = p; this.l = el('div', 'scroll soft abs', '', p); this.l.style.inset = '0'; }, size() { this.fill(); }, fresh() {},
    fill() { if (!looks) return; this.l.innerHTML = ''; if (!looks.l.length) return el('div', 'none', 'A look keeps the whole picture: LUT, light, color, noise and glow. Press Save look to keep the one you see now.', this.l); for (const [n, d] of looks.l) { const r = el('div', 'row', '<span></span><small></small>', this.l); put(r.children[0], n); put(r.children[1], d.split(' at ')[0].replace(/,? \d+:.*$/, '')); r.onclick = () => { knock(); send({a: 'look', k: n}); }; } },
    save() { const c = card('star', 'Save look', 'Keeps the picture as it is now: LUT, light, color, noise and glow.', 'Save', (v, c) => { if (!v || !v.trim()) return; send({a: 'saveLook', k: v.trim()}); c.classList.add('hide'); }, 'Name'); if (!c) return; const b = el('button', 'pill', 'Cancel', c.firstChild); b.style.marginLeft = '10px'; b.onclick = () => c.classList.add('hide'); c.querySelector('input').focus(); }
};

// ---------------------------------------------------------------- developer
const devPage = {
    build(p) {
        this.p = p; const l = this.l = el('div', 'scroll soft abs', '', p); l.style.cssText = 'inset:0;padding:0 24px'; this.n = el('p', 'sub', '', l); this.n.style.cssText = 'margin:0 0 12px;font-size:13px;line-height:20px;color:rgba(255,255,255,.66)'; const a = el('div', 'line', 'RAW', l); this.raw = seg(['Compressed', 'Full', 'Wide', '60 fps'], i => { state.raw = i; this.fresh(); send({a: 'raw', v: i}); }, l, true); this.rn = el('p', 'sub', '', l); this.rn.style.marginTop = '9px'; const b = el('div', 'line', '60 without HDMI', l); this.free = seg(['Off', 'On'], i => { state.free = !!i; this.fresh(); send({a: 'free', v: i}); }, b); this.free.children[0].style.minWidth = this.free.children[1].style.minWidth = '52px';
        this.late = new Bar({k: 'late', t: 'Latency', lo: 0, hi: 6, s: 1, d: 0}, l, {get: () => state.late, set: v => { state.late = v; this.hot = now(); send({a: 'late', v}); }, text: v => Math.round(v * state.beat) + ' ms', mark: () => state.advised}); this.late.e.style.marginTop = '8px'; this.ln = el('p', 'sub', '', l); this.ln.style.marginTop = '-2px'; this.bars = hello.adj.map(k => { const s = k.s; return new Bar({...k, m: 1}, l, {text: v => v.toFixed(s >= 1 ? 0 : s >= .1 ? 1 : s >= .01 ? 2 : 3)}); }); el('div', '', '', l).style.height = '12px';
    },
    size() {}, name: () => ['Developer', state.live || 'Ready', state.bad],
    fresh() { const f = state.fps; put(this.n, `${f[1]} pictures per second, ${state.lost + state.drops} lost. The Mac needs ${state.gpu} ms per picture.${state.obs ? ' OBS is connected.' : ''}`); this.raw.show(state.raw); put(this.rn, state.note); cls(this.rn, 'bad', state.noteBad); this.free.show(state.free ? 1 : 0); this.late.k.hi = state.most; put(this.ln, state.lateNote); cls(this.ln, 'bad', !state.lateGood); for (const b of [this.late, ...this.bars]) if (!b.e.classList.contains('held')) b.draw(); }
};

// ---------------------------------------------------------------- the frame: tabs, round buttons, arrangement
const pages = [cam, null, lutPage, lookPage, devPage], picks = [lightPage, barsPage, barsPage, barsPage, modePage], pageNow = () => page === 1 ? picks[group] : pages[page], GROUPS = ['Light', 'Color', 'Noise', 'Glow', 'Mode'];
const ringRow = {
    rows: [
        [['iso', 'gauge'], ['shutter', 'clock'], ['fstop', 'iris'], ['kelvin', 'flame'], ['focus', 'scan']].map(([k, i]) => ({t: camNames[k], i, on: () => param === k, act: () => { param = keep.param = k; cam.load(); fresh(); }})),
        ['sun', 'drop', 'spark', 'bulb', 'camera'].map((i, g) => ({t: GROUPS[g], i, on: () => group === g, dot: () => g === 4 ? state.s.gamma !== 0 : hello.knobs.some(k => k.g === g && !isNormal(k, state.s[k.k])) || g === 0 && KEYS.some(k => !straight(state.curve[k])), act: () => { group = keep.group = g; open(); }})),
        [{t: () => state.s.lutOn ? 'LUT on' : 'LUT off', i: 'toggle', white: () => state.s.lutOn, act: () => { state.s.lutOn = !state.s.lutOn; send({a: 'lutOn'}); fresh(); }}, {t: 'My LUT', i: 'home', white: () => state.mine, act: () => state.hasMine ? send({a: 'mine'}) : toast('Pick your LUT on the Mac first')}, {t: () => state.s.gamma ? state.mode : state.s.normal ? 'For normal' : 'For LOG', i: 'half', act: () => send({a: 'base'})}],
        [{t: 'Save look', i: 'plus', act: () => lookPage.save()}, {t: () => state.undo ? 'Undo' : 'Reset all', i: 'refresh', act: () => send({a: 'resetAll'})}],
        [{t: () => state.rec ? state.rec + ' s' : 'Record', i: 'camera', white: () => state.rec > 0, act: () => send({a: 'record'})}, {t: 'Fix delay', i: 'clock', act: () => send({a: 'fix'})}]
    ],
    build() { const r = $('#ring'); if (this.p === page) return; this.p = page; r.innerHTML = ''; if (page) r.style.removeProperty('--acc'); accNow = ''; this.b = this.rows[page].map(m => { const b = el('button', 'mode', `<i>${icon(m.i)}</i><span></span><em></em>`, r); b.onclick = () => { knock(); m.act(); this.draw(); }; return b; }); const n = this.b.length; r.style.padding = n < 4 ? `0 ${lay.pw ? Math.max(0, (lay.pw - 24) * (4 - n) / 8) : 0}px` : 0; },
    draw() { if (!state || !this.b) return; this.rows[page].forEach((m, i) => { const b = this.b[i]; put(b.children[1], typeof m.t === 'function' ? m.t() : m.t); cls(b, 'on', m.on && m.on()); cls(b, 'white', m.white && m.white()); cls(b, 'dot', m.dot && m.dot()); }); }
};
const VIEWS = ['Finished picture', 'Before the LUT', 'Focus help (green edges)', 'Too bright / too dark', 'Movement map', 'Sensor picture'], over = {};
// One glass icon for all buttons on the picture. A tap opens it. The lighter glass runs to the finger: its front edge is faster, so it stretches, and a pale one runs after it (the same numbers as okie_dock.h on the Mac).
const dock = {
    p: {}, v: {}, open: false, since: -1e4, pick: 5, n: 6, t: 0, items: [], at: {x: 0, y: 0, room: 340},
    build(list) {
        const d = this.e = el('div', '', '', $('#over')); d.id = 'dock'; this.in = el('div', 'in', '', d); this.tail = el('div', 'tail', '', this.in); this.pill = el('div', 'pill2', '', this.in); this.items = list.map(([k, i, name, label, act, stay], n) => { const b = over[k] = el('button', '', `${icon(i)}<span>${name}</span><em></em>`, this.in); b.ariaLabel = label; b.act = act; b.stay = stay; b.onclick = e => { if (!e.detail) this.press(n); }; return b; });
        this.dots = el('button', 'dots', '<i></i><i></i><i></i><i></i>', d); this.dots.ariaLabel = 'Options'; this.dots.ariaExpanded = 'false'; this.p = {o: 0, l: 0, r: 0, y: 0, gl: 0, gr: 0, gy: 0}; this.v = {}; this.hop = list.map(() => [0, 0]); this.open = false; let held = false;
        d.addEventListener('pointerdown', q => { if (q.button) return; q.stopPropagation(); try { d.setPointerCapture(q.pointerId); } catch {} if (!this.open) { this.show(true); held = false; return; } if (now() - this.since < 350) return; held = true; clearTimeout(this.t); this.to(this.under(q)); cls(d, 'down', true); });
        d.addEventListener('pointermove', q => { if (held) this.to(this.under(q)); }); d.addEventListener('pointercancel', () => { held = false; cls(d, 'down', false); this.later(3000); });
        d.addEventListener('pointerup', q => { cls(d, 'down', false); if (!held) return; held = false; const r = d.getBoundingClientRect(); if (q.clientY > r.bottom + 40 || q.clientY < r.top - 40) return this.later(2000); this.press(this.under(q)); });
        this.dots.onclick = e => { if (!e.detail) this.show(!this.open); };
    },
    under(q) { const r = this.e.getBoundingClientRect(), c = clamp(Math.floor((q.clientX - r.right + this.w - 4) / this.pw), 0, this.cols - 1), y = clamp(Math.floor((q.clientY - r.top - 4) / 56), 0, this.rows - 1); return y * this.cols + c; },
    place(right, y, room) {      // right edge, top, how wide it may get. A very narrow picture gets two rows
        this.cols = (room - 8) / 6 >= 46 ? 6 : 3; this.rows = 6 / this.cols; this.pw = Math.min(60, (room - 8) / this.cols); this.w = this.pw * this.cols + 8; this.h = 56 * this.rows + 8; this.e.style.right = right + 'px'; this.e.style.top = y + 'px'; this.in.style.width = this.w + 'px'; this.in.style.height = this.h + 'px';
        this.items.forEach((b, i) => { box(b, 4 + i % this.cols * this.pw, 4 + Math.floor(i / this.cols) * 56, this.pw, 56); b.tabIndex = this.open ? 0 : -1; }); this.jump(); this.draw();
    },
    goal() { const l = 4 + this.pick % this.cols * this.pw; return {l, r: l + this.pw, y: Math.floor(this.pick / this.cols) * 56}; },
    jump() { const g = this.goal(); Object.assign(this.p, {l: g.l, r: g.r, y: g.y, gl: g.l, gr: g.r, gy: g.y}); this.v = {o: this.v.o || 0}; },
    show(o) { if (o === this.open) return; this.open = o; this.since = now(); clearTimeout(this.t); knock(); this.dots.ariaExpanded = o; this.items.forEach(b => b.tabIndex = o ? 0 : -1); if (o) { this.pick = 5; this.jump(); this.later(4000); } else $('#menu').classList.add('hide'); cls($('#gauge'), 'gone', o); this.run(); },
    later(ms) { clearTimeout(this.t); if (ms) this.t = setTimeout(() => this.show(false), ms); },
    to(i) { if (i === this.pick) return; this.pick = i; this.hop[i][1] = -120; knock(); this.run(); },
    press(i) { this.to(i); this.hop[i][1] = -150; const b = this.items[i]; if (b !== over.eye) $('#menu').classList.add('hide'); knock(); b.act(); fresh(); this.later(b.stay || ($('#menu').classList.contains('hide') ? 2500 : 0)); this.run(); },
    run() { if (this.on || this.frozen) return; this.on = true; this.last = now(); requestAnimationFrame(t => this.frame()); },
    frame() { const t = now(), d = Math.min(1 / 30, (t - this.last) / 1000); this.last = t; if (this.step(d)) requestAnimationFrame(() => this.frame()); else this.on = false; },
    step(d) {
        const p = this.p, v = this.v, g = this.goal(), h = d / 4; let go = false; const s = (k, to, w, z, o = p, u = v) => { let x = o[k], a = u[k] || 0; for (let i = 0; i < 4; i++) { a += (w * w * (to - x) - 2 * z * w * a) * h; x += a * h; } if (Math.abs(to - x) < (k === 'o' ? .002 : .05) && Math.abs(a) < .5) { x = to; a = 0; } else go = true; o[k] = x; u[k] = a; };
        const right = g.l + g.r > p.l + p.r; s('o', +this.open, 15, .82); s('l', g.l, right ? 13.5 : 19, .76); s('r', g.r, right ? 19 : 13.5, .76); s('y', g.y, 16, .78); s('gl', g.l, 11, 1); s('gr', g.r, 11, 1); s('gy', g.y, 11, 1); this.hop.forEach(q => s(0, 0, 24, .42, q, {get 0() { return q[1]; }, set 0(a) { q[1] = a; }})); this.draw(); return go;
    },
    draw() {
        const p = this.p, o = p.o, e = this.e.style, w = 46 + (this.w - 46) * o, h = 46 + (this.h - 46) * o, st = clamp((p.r - p.l) / this.pw - 1, 0, .8), ph = 56 * (1 - .22 * st); e.width = w + 'px'; e.height = h + 'px'; e.borderRadius = Math.min(h / 2, 30) + 'px'; this.in.style.opacity = clamp(o * 1.6 - .2, 0, 1); this.in.style.pointerEvents = 'none';
        const a = (q, l, r, y, hh, al) => { q.style.transform = `translate(${l}px,${4 + y + (56 - hh) / 2}px)`; q.style.width = Math.max(30, r - l) + 'px'; q.style.height = hh + 'px'; q.style.opacity = al; }; a(this.pill, p.l, p.r, p.y, ph, 1); a(this.tail, p.gl, p.gr, p.gy, 52, clamp((Math.abs(p.gl - p.l) + Math.abs(p.gr - p.r) + Math.abs(p.gy - p.y)) / 40, 0, 1));
        this.items.forEach((b, i) => { const s = clamp(o * 1.9 - (this.cols - 1 - i % this.cols) * .15, 0, 1); b.style.opacity = s * (i === this.pick ? 1 : .8); b.firstChild.style.transform = `translateY(${this.hop[i][0]}px) scale(${.6 + .4 * s})`; }); const c = clamp(1 - o * 2.6, 0, 1); this.dots.style.opacity = c; this.dots.firstChild.parentNode.style.transform = `scale(${1 + (1 - c) * .8})`;
    }
};
function buildAll() {
    const t = $('#tabs'), b = $('#body'); t.innerHTML = b.innerHTML = ''; $('#over').innerHTML = $('#menu').innerHTML = ''; cam.items = []; cam.pool.clear(); lutPage.shown = barsPage.g = lightPage.was = lutPage.was = null; ringRow.p = -1;
    ['camera', 'sliders', 'half', 'star', 'code'].forEach((i, n) => { const e = el('button', '', icon(i), t); e.ariaLabel = ['Camera', 'Picture', 'LUT', 'Looks', 'Developer'][n]; e.onclick = () => { knock(); if (page === n) return; page = keep.page = n; open(); }; }); for (const p of new Set([cam, ...picks, lutPage, lookPage, devPage])) p.build(el('div', 'page', '', b));
    dock.build([['follow', 'follow', 'Follow', 'Follow me', () => send({a: 'follow', v: state.follow ? 0 : 1}), 3000], ['eye', 'eye', 'View', 'What the picture shows', () => cls($('#menu'), 'hide', !$('#menu').classList.contains('hide')), 0], ['grid', 'thirds', 'Grid', 'Grid lines on this device', () => { grid = !grid; keep.grid = grid ? '1' : '0'; layout(); }, 3000],
        ['turn', 'rotate', 'Turn', 'Turn the picture on this device', () => { turn = keep.turn = (turn + 270) % 360; layout(); }, 3000], ['photo', 'photo', 'Photo', 'Save a photo on the Mac', () => send({a: 'photo'}), 900], ['panel', 'sliders', 'Controls', 'Hide or show the controls', () => { off = !off; layout(); see(); }, 450]]);
    over.shape = seg(['9:16', '16:9'], i => { turn = keep.turn = i ? 0 : 90; layout(); }, $('#over')); over.shape.id = 'shape';
    VIEWS.forEach((v, i) => { const e = el('button', '', icon('check'), $('#menu')); e.append(v); e.onclick = () => { knock(); state.s.view = i; send({a: 'view', v: i}); dock.show(false); fresh(); }; }); open();
}
$('#gauge').onclick = () => { knock(); send({a: 'celsius'}); };
function open() { if (!built) return; ringRow.build(); layout(); see(); const p = pageNow().p; p.animate([{opacity: 0, transform: 'translateY(8px)'}, {opacity: 1, transform: 'none'}], {duration: 200, easing: 'ease-out'}); fresh(); }
// Opened from the home screen, iOS leaves the height of the status bar out of innerHeight, although the page is as tall as the screen. Only when exactly that much is missing the screen's own size is used (an iPad window can be smaller).
function tallness(w, bar) {
    const a = Math.min(screen.width, screen.height), b = Math.max(screen.width, screen.height), full = Math.abs(w - a) < 2 ? b : Math.abs(w - b) < 2 ? a : 0, miss = full - innerHeight;
    return navigator.standalone && miss > 0 && Math.abs(miss - bar) < 3 ? full : innerHeight;
}
function layout() {
    if (!built || turn === null) return; const w = innerWidth, q = getComputedStyle($('#probe')), sa = {t: parseFloat(q.paddingTop), r: parseFloat(q.paddingRight), b: parseFloat(q.paddingBottom), l: parseFloat(q.paddingLeft)}, h = tallness(w, sa.t); $('#app').style.height = h + 'px'; document.documentElement.style.height = h + 'px'; const side = w >= 700 || w > h, short = side && h < 520, phone = !side, tall = turn % 180 !== 0, ratio = tall ? 9 / 16 : 16 / 9;
    let px, pw, py, ph; if (side) { const least = short ? 390 + sa.r : 400; px = Math.round(clamp(tall ? h * 9 / 16 + (short ? sa.l : 0) : w - 440, 200, w - least)); pw = w - px; py = 0; ph = h; } else { py = Math.round(tall ? Math.max(sa.t + 230, h * .37) : sa.t + w * 9 / 16 + 40); px = 0; pw = w; ph = h - py; }
    const picW = side ? off ? w : px : w, picH = h, k = Math.min(picW / ratio, picH) , iw = Math.round(k * ratio), ih = Math.round(k), P = $('#panel'), T = $('#title'), hold = $('#hold'); box($('#pic'), 0, 0, picW, picH); lay = {w, h, pw: side ? pw - sa.r : pw, ph, phone, short, side, over: phone || short, gap: iw < picW - 2 || ih < picH - 2};
    const mid = Math.round((picH - ih) / 2), up = phone && !off ? tall ? Math.round(-ih * .06) : sa.t : mid; box(hold, Math.round((picW - iw) / 2), 0, iw, ih); hold.style.transform = `translateY(${up}px)`; cls($('#back'), 'hide', !lay.gap); cls($('#grid'), 'hide', !grid);
    const f = $('#fade'); cls(f, 'hide', side || off); box(f, 0, py - 120, null, 121); box(P, px, py, pw, ph); P.style.transform = off ? side ? 'translateX(100%)' : 'translateY(100%)' : 'none'; P.style.paddingRight = 0; const sb = short ? Math.max(4, sa.b - 10) : phone ? Math.max(8, sa.b - 6) : Math.max(14, sa.b), d = short ? 44 : phone ? 58 : 62, rh = d + (short ? 24 : 34), top = ph - sb - rh; P.style.setProperty('--d', d + 'px');
    const tabs = $('#tabs'); cls(tabs, 'up', short); if (short) { box(tabs, 8, Math.round((h - 246) / 2)); lay.pw -= 60; } else box(tabs, Math.round((lay.pw - 246) / 2), side ? Math.max(16, sa.t) : 4); const left = short ? 60 : 0, bt = short ? 10 : phone ? 62 : Math.max(16, sa.t) + 132; const B = $('#body'); box(B, left, bt, lay.pw, top - bt - (phone || short ? 4 : 10)); lay.bh = top - bt - (phone || short ? 4 : 10); lay.bt = bt; lay.wheelY = phone ? bt + (lay.bh - 98) / 2 : (bt + top - 116) / 2; const r = $('#ring'); r.style.left = left + 12 + 'px'; r.style.right = 'auto'; r.style.width = lay.pw - 24 + 'px'; r.style.top = top + 'px'; const n = ringRow.b ? ringRow.b.length : 4; r.style.padding = n < 4 ? `0 ${Math.max(0, (lay.pw - 24) * (4 - n) / 8)}px` : 0;
    cls(T, 'over', lay.over); if (phone) box(T, 24, off ? h - Math.max(20, sa.b) - 58 : py - 58, w - 48); else if (short) box(T, sa.l + 16, h - 58 - Math.max(8, sa.b - 8), picW - sa.l - 24); else box(T, px + 24, Math.max(16, sa.t) + 66, pw - 48); cls(T, 'hide', off && side && !short);
    const ty = Math.max(14, sa.t + (phone ? 2 : 0)), edge = 14 + (short && off ? sa.r : 0), left0 = side ? sa.l : 0, low = h - 56 - (side ? Math.max(0, sa.b - 14) : Math.max(20, sa.b)); dock.place(w - picW + edge, ty, picW - edge - 14 - left0); box(over.shape, 16, low + 2); cls(over.shape, 'hide', phone || short); cls(over.panel, 'on', !off); cls(over.grid, 'on', grid); over.shape.show(tall ? 0 : 1);
    const m = $('#menu'); m.style.right = w - picW + edge + 'px'; m.style.top = ty + dock.h + 8 + 'px'; m.style.maxHeight = h - ty - dock.h - 20 + 'px'; const g = $('#gauge'); box(g, 16 + left0, ty + 5); g.style.maxWidth = picW - edge - 46 - 12 - 16 - left0 + 'px'; const to = $('#toast'); to.style.width = 'max-content'; to.style.right = w - picW + 'px'; to.style.top = (phone && !off ? py - 110 : h * .8) + 'px';
    [...$('#body').children].forEach(e => cls(e, 'hide', e !== pageNow().p)); [...tabs.children].forEach((e, i) => cls(e, 'on', i === page)); if (state) pageNow().size(lay);
}
function fresh() {      // new values from the Mac, or something was touched here
    if (!built) return; if (ringRow.p !== page) ringRow.build(); pageNow().fresh(); ringRow.draw(); const p = pageNow(), [a, b, bad] = p.name ? p.name() : page === 1 ? ['Picture', group === 4 ? state.mode : GROUPS[group]] : ['Looks', 'Your saved pictures'], T = $('#title'); put(T.children[0], a); put(T.children[1], b); T.children[1].style.color = bad ? '#E0964F' : page === 0 && accNow ? accNow : '';
    const hot = (v, w, r) => v >= r ? 'hot' : v >= w ? 'warm' : '', deg = v => Math.round(state.s.celsius ? v / 10 : v * .18 + 32) + '°', g = []; if (state.body >= 0) g.push(['thermo', deg(state.body), hot(state.body, 500, 600)]); if (state.cell >= 0) g.push(['battery', deg(state.cell), hot(state.cell, 450, 550)]); if (state.min >= 0 && lay.side && !lay.short) g.push(['clock', `${Math.floor(state.min / 60)}:${String(state.min % 60).padStart(2, '0')}`, '']); const s = JSON.stringify(g); if (s !== fresh.g) { fresh.g = s; $('#gauge').innerHTML = g.map(x => `<span class="${x[2]}">${icon(x[0])}${x[1]}</span>`).join(''); }
    mark(); cls(over.follow, 'on', state.follow); cls(over.eye, 'on', state.s.view !== 0); [...$('#menu').children].forEach((e, i) => cls(e, 'on', i === state.s.view));
}
function mark() {      // the camera's own focus frames, drawn like on its screen: [kind, left, top, width, height] on the picture without a turn. Kind 1 = the whole frame of the tracking, 2 = the same, dim: the camera has not taken it yet, 4 to 7 = the arrows of the Zone: left, up, right, down
    const show = state.track || page === 0 && param === 'focus' || now() - (mark.at || 0) < 3000, l = show ? state.frames || [] : [], P = mark.pool || (mark.pool = []), r = view.getBoundingClientRect(), line = clamp(Math.max(r.width, r.height) / 380, 1.6, 3), low = lay.phone && !off ? $('#title').getBoundingClientRect().top - 18 : innerHeight; mark.tips = [];
    while (P.length < l.length) { const e = el('div', 'fr', '<i></i><i></i><i></i><i></i>', $('#pic')); P.push(e); } P.forEach((e, i) => {
        cls(e, 'hide', i >= l.length); if (i >= l.length) return; const [k, x, y, w, h] = l[i], [X, Y, A, B] = turn === 90 ? [1 - y - h, x, h, w] : turn === 270 ? [y, 1 - x - w, h, w] : turn === 180 ? [1 - x - w, 1 - y - h, w, h] : [x, y, w, h], pw = A * r.width, ph = B * r.height; cls(e, 'all', k > 0 && k < 4); cls(e, 'tip', k > 3); if (k > 3) { const s = Math.max(13, Math.max(r.width, r.height) * .0135 + 5), px = r.left + (X + A / 2) * r.width, side = (k + turn / 90) % 2 === 0, y0 = r.top + (Y + B / 2) * r.height, py = y0 <= low ? y0 : side ? (Math.max(0, r.top) + low) / 2 : low;      // never under the controls or on the words
            mark.tips.push([k, px, py]); e.style.width = e.style.height = s + 'px'; e.style.opacity = 1; e.style.transform = `translate(${px - s / 2}px, ${py - s / 2}px) rotate(${(k - 4) * 90 + turn}deg)`; return; } e.style.opacity = k === 2 ? .45 : 1;
        e.style.width = pw + 'px'; e.style.height = ph + 'px'; e.style.transform = `translate(${r.left + X * r.width}px, ${r.top + Y * r.height}px)`; e.style.setProperty('--l', Math.max(5, Math.min(pw, ph) * .17) + line + 'px'); e.style.setProperty('--b', line + 'px'); });
    const u = $('#untrack'); if (!u.firstChild) { u.innerHTML = icon('untrack') + '<span>Tracking Cancel</span>'; u.onclick = () => { knock(); send({a: 'untrack'}); }; } cls(u, 'hide', !state.track); if (state.track) { u.style.left = r.left + r.width / 2 + 'px'; u.style.top = Math.min(r.bottom, lay.phone && !off ? parseFloat($('#panel').style.top) - 66 : innerHeight) - 58 + 'px'; }
}
document.addEventListener('pointerdown', q => { if (dock.open && !dock.e.contains(q.target) && !$('#menu').contains(q.target)) dock.show(false); }, true);      // a touch anywhere else closes the bar
let tapAt = 0, tapX = 0, tapY = 0, zoneFrom = 0, zoneX = 0, zoneY = 0, zoneSent = 0; pull($('#pic'), {down: () => { zoneFrom = state && page === 0 && param === 'focus' ? state.zone : 0; zoneX = zoneY = 0; }, move: (dx, dy, q, far) => {      // pulling on the picture moves the Zone
    if (!zoneFrom) return; const r = view.getBoundingClientRect(); zoneX += dx / r.width; zoneY += dy / r.height; if (far && now() - zoneSent > 60) { zoneSent = now(); send({a: 'zone', v: zoneFrom, x: zoneX, y: zoneY, turn}); }
}, up: (q, far) => { if (zoneFrom && far) send({a: 'zone', v: zoneFrom, x: zoneX, y: zoneY, turn}); zoneFrom = 0; }, tap: q => {      // a tap on the picture: focus there, or show the whole picture
    if (!hello || !state) return; if (!dock.open && now() - dock.since < 700) return; const r = view.getBoundingClientRect(), x = (q.clientX - r.left) / r.width, y = (q.clientY - r.top) / r.height;
    const tip = (mark.tips || []).find(t => Math.hypot(q.clientX - t[1], q.clientY - t[2]) < 28); if (tip && state.zone) { knock(); send({a: 'step', v: tip[0]}); tapAt = 0; return; }      // an arrow of the Zone
    if (state.tap && x >= 0 && x <= 1 && y >= 0 && y <= 1) { const two = now() - tapAt < 350 && Math.hypot(q.clientX - tapX, q.clientY - tapY) < 30; tapAt = two ? 0 : now(); tapX = q.clientX; tapY = q.clientY; send({a: 'tap', x, y, turn, two});      // in Zone one tap moves it, two taps track
        mark.at = now(); knock(); if (!state.areas.length) { const e = el('div', 'ring', '', $('#pic')); box(e, q.clientX, q.clientY); setTimeout(() => e.remove(), 1700); } } else if (lay.phone || off) { off = !off; layout(); see(); }
}});
addEventListener('resize', layout); addEventListener('orientationchange', () => setTimeout(layout, 250)); for (const e of ['gesturestart', 'gesturechange', 'dblclick', 'contextmenu']) document.addEventListener(e, x => x.preventDefault(), {passive: false});
document.fonts.load('800 60px Sora').then(() => Promise.all([document.fonts.load('600 14px Sora'), document.fonts.load('700 14px Manrope')])).then(() => { cam.wide = {}; layout(); });
key = takeKey(location.hash.slice(1)) || keep.key || ''; connect();
