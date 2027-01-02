// The page around the camera code. camera.wasm is the plugin itself (menu, wheel, keys, touch, drawing) with a pretend camera behind it, see screen/demo/demo.c in the project.
// This file only shows its 640 x 480 picture, hands in fingers, keys and dials, and draws what Sony's own software would show.
{
const $ = id => document.getElementById(id), W = 640, H = 480;
const KEY = { menu: 0x150100F0, fn: 0x15010100, play: 0x150100D0, del: 0x150100E0, c1: 0x150102A0, shutter: 0x15010020, wide: [0x15010210, 0x15010214], tele: [0x15010200, 0x15010204], ring: [0x15010050, 0x15010070, 0x15010060, 0x15010080] };
const GET = { home: 0, menu: 1, mode: 2, profile: 3, look: 5, strength: 6, away: 7, wheel: 8, drawer: 9, recording: 10, movie: 12, bright: 14, view: 15, kelvin: 4, raw: 11, goal: 18, menuPress: 19, fnPress: 24, fnPage: 25, gamma: 40, black: 41, colors: 49, saturation: 50, phase: 51, signs: 22, remote: 23, iso: 30, shutter: 31, f: 32, ev: 33 };
const SET = { ready: 0, recording: 10, raw: 11, movie: 12, sound: 20, body: 21, battery: 22, cameraMenu: 23, playback: 24, iso: 30, shutter: 31, f: 32, ev: 33, goal: 40 };
const glass = $("glass"), ui = $("ui").getContext("2d"), sony = $("sony"), sc = sony.getContext("2d"), image = ui.createImageData(W, H), out = new Uint32Array(image.data.buffer);
let cam = null, screen = null, seen = -1, on = true, page = "", pick = "", focus = null, last = 0, dirty = true, sonyOnly = false;

/* ---- what Sony shows by itself: exposure line, battery, its own pages */
const TIMER = ["Off", "2 s", "5 s", "10 s"], FIRST = { iso: "500", shutter: "1/125", f: "1.4", ev: "0.0" }; let timer = 0;
function value(k) {      // ISO, shutter, f-stop and exposure live in the pretend camera, our wheel changes them there
  if (k === "timer") return TIMER[timer]; let s = FIRST[k]; if (cam) { const b = new Uint8Array(cam.memory.buffer), p = cam.demo_text(GET[k] - 30); let e = p; while (b[e]) e++; s = String.fromCharCode(...b.subarray(p, e)); }
  return k === "ev" && s === "0.0" ? "±0.0" : s;
}
const NAME = { iso: "ISO", ev: "Exposure Comp.", timer: "Self-timer" }, OWN = { menu: ["Sony's own menu", "MENU goes back"], fn: ["Sony's own Fn menu", "Fn goes back"], play: ["Sony's playback", "The play button goes back"] };
function drawSony() {
  const d = Math.min(3, devicePixelRatio || 1), w = Math.round(glass.clientWidth * d), h = Math.round(w * .75); if (!w) return;
  if (sony.width !== w) { sony.width = w; sony.height = h; }
  sc.setTransform(w / W, 0, 0, h / H, 0, 0); sc.clearRect(0, 0, W, H); sc.fillStyle = "#000"; sc.fillRect(0, 0, W, 34); sc.fillRect(0, 394, W, 86);
  const text = (s, x, y, size, color = "#fff", align = "left") => { sc.font = `500 ${size}px "Helvetica Neue", Helvetica, Arial, sans-serif`; sc.fillStyle = color; sc.textAlign = align; sc.fillText(s, x, y); };
  if (page) { sc.fillStyle = page === "play" ? "#000a" : "#0b0b0c"; sc.fillRect(0, 0, W, H); text(OWN[page][0], 320, 224, 30, "#fff", "center"); text("Only on the real camera. " + OWN[page][1], 320, 262, 20, "#a9a8a4", "center"); return; }
  const m = cam ? cam.demo_get(GET.mode) : 4, hot = "#ff9a3c"; if (cam && !cam.demo_get(GET.signs) && !pick) return;      // our screen has switched Sony's own signs off
  text(value("shutter"), 70, 463, 25); text("F" + value("f"), 215, 463, 25); text(value("ev"), 350, 463, 25, pick === "ev" ? hot : "#fff"); text("ISO " + value("iso"), 500, 463, 25, pick === "iso" ? hot : "#fff");
  sc.strokeStyle = "#fff"; sc.lineWidth = 2; sc.strokeRect(591, 10, 33, 15); sc.fillStyle = "#fff"; sc.fillRect(625, 14, 2, 7); sc.fillRect(594, 13, 20, 9);
  if (sonyOnly) { text(["", "P", "A", "S", "M"][m] || "Auto", 16, 26, 22); text("60p 50M", 64, 26, 20); }
  if (pick) { sc.fillStyle = "#000b"; sc.fillRect(190, 320, 260, 62); text(NAME[pick], 320, 343, 17, "#c9c8c4", "center"); text("‹  " + value(pick) + "  ›", 320, 371, 23, "#fff", "center"); }
  if (focus) { sc.strokeStyle = focus.t > performance.now() - 450 ? "#e6e6e6" : "#3ddc64"; sc.lineWidth = 2.5; sc.strokeRect(focus.x - 34, focus.y - 26, 68, 52); }
}
function turnSony(top, way) {           // the camera got the turn, not our screen
  const m = cam.demo_get(GET.mode), k = pick || (top ? "f" : "shutter"); if (page || (!pick && !(m === 4 || (m === 2 && k === "f") || (m === 3 && k === "shutter")))) return;
  if (k === "timer") timer = Math.max(0, Math.min(TIMER.length - 1, timer + way)); else cam.demo_set(SET[k], cam.demo_get(GET[k]) + way); dirty = true;
}
/* the look (only with the picture profile off, like on the camera), the profile and the view change the picture on the screen, so they do it here too (only roughly) */
const LOOK = [[], [["sepia", .35], ["saturate", 1.2]], [["hue-rotate", 12, "deg"], ["saturate", .9], ["brightness", 1.05]], [["contrast", 1.18], ["saturate", .82], ["sepia", .16]], [["hue-rotate", -14, "deg"], ["saturate", 1.25]], [["contrast", .78], ["brightness", 1.15], ["saturate", .75]], [["grayscale", 1], ["contrast", 1.12]], [["brightness", .72], ["contrast", 1.25], ["saturate", 1.15]]];
let shown = "", warm = "";
function paintLook() {
  const g = n => cam.demo_get(n), s = g(GET.strength) / 10, zero = { sepia: 0, grayscale: 0, "hue-rotate": 0 }, pp = g(GET.profile), flat = pp && [8, 9].includes(g(GET.gamma)) && !g(GET.view), m = g(GET.mode), iso = g(GET.iso);
  // M with a fixed ISO: the picture gets lighter and darker with every value. Else the camera keeps it even, only the exposure value counts
  const stops = m === 4 && iso ? (iso - 8 - (g(GET.shutter) - 15) - g(GET.f)) / 3 : (g(GET.ev) - 6) / 3, b = (g(GET.bright) - 2) * .14 + Math.max(.12, Math.min(3.2, 2 ** (stops * .5))) - 1;
  // the values inside a picture profile, only roughly
  const deep = !pp ? "" : [[g(GET.saturation) - 32, v => `saturate(${(1 + v / 40).toFixed(2)})`], [g(GET.phase) - 7, v => `hue-rotate(${v * 3}deg)`], [g(GET.black) - 15, v => `brightness(${(1 + v / 90).toFixed(2)})`], [g(GET.colors) === 5, () => "grayscale(1)"]].filter(x => x[0]).map(([v, t]) => t(v) + " ").join("");
  const f = (flat ? "contrast(.88) saturate(.86) brightness(1.05) " : "") + deep + ((!g(GET.profile) && LOOK[g(GET.look)]) || []).map(([n, v, unit]) => { const o = zero[n] ?? 1; return `${n}(${(o + (v - o) * s).toFixed(3)}${unit || ""})`; }).join(" ") + (b ? ` brightness(${(1 + b).toFixed(2)})` : "");
  if (f !== shown) { shown = f; $("view").style.filter = f || "none"; }
  // color temperature: a higher number makes the picture warmer, a lower one colder, like on every camera. 5200 K = as it is
  const w = Math.max(-1, Math.min(1, Math.log2(g(GET.kelvin) / 5200) / .95)), c = v => Math.round(255 * (1 - v)), tint = w > 0 ? `rgb(255,${c(w * .13)},${c(w * .45)})` : `rgb(${c(-w * .45)},${c(-w * .16)},255)`;
  if (tint !== warm) { warm = tint; $("warm").style.background = tint; }
}

/* ---- fingers, keys, dials */
const press = (code, down) => { if (!cam || !on) return 0; return cam.demo_key(code, down); };
function own(name, got) {               // a key that opens a page of Sony's
  if (!got) return; const same = page === name; page = same || page ? "" : name; cam.demo_set(SET.cameraMenu, page === "menu" || page === "fn" ? 1 : 0); cam.demo_set(SET.playback, page === "play" ? 1 : 0); pick = ""; sonyOnly = false; dirty = true;
}
function leave() { if (page) { page = ""; cam.demo_set(SET.cameraMenu, 0); cam.demo_set(SET.playback, 0); } pick = ""; dirty = true; }
function hold(el, down, up) {           // a real button: down when the finger comes, up when it goes
  let is = false; const go = () => { if (!is) { is = true; el.classList.add("on"); down(); } }, stop = () => { if (is) { is = false; el.classList.remove("on"); up && up(); } };
  el.addEventListener("pointerdown", e => { e.preventDefault(); try { el.setPointerCapture(e.pointerId); } catch {} go(); });
  for (const n of ["pointerup", "pointercancel", "lostpointercapture"]) el.addEventListener(n, stop);
  el.addEventListener("click", e => { if (e.detail === 0) { go(); setTimeout(stop, 90); } }); el.go = go; el.stop = stop;
}
function sonyKey(name) { let got = 0, t = 0; return [() => { t = performance.now(); got = press(KEY[name], 1); }, () => { got = press(KEY[name], 0) || got; if (name === "fn" && performance.now() - t > 450) return; own(name, got); }]; }
hold($("menu"), ...sonyKey("menu")); hold($("fn"), ...sonyKey("fn")); hold($("play"), ...sonyKey("play"));
hold($("del"), () => press(KEY.del, 1), () => press(KEY.del, 0));
hold($("c1"), () => { if (page || pick) leave(); press(KEY.c1, 1); sonyOnly = false; }, () => press(KEY.c1, 0));
hold($("shutter"), () => { press(KEY.shutter, 1); leave(); if (!cam.demo_get(GET.movie) && !cam.demo_get(GET.menu)) { $("view").style.opacity = 0; setTimeout(() => $("view").style.opacity = 1, 110); } }, () => press(KEY.shutter, 0));
hold($("rec"), () => { if (!cam || !on) return; leave(); const r = !cam.demo_get(GET.recording); if (r && !cam.demo_get(GET.movie)) cam.demo_set(SET.movie, 1); cam.demo_set(SET.recording, r ? 1 : 0); $("rec").classList.toggle("run", r); });
hold($("mode"), () => { if (cam && on && !cam.demo_get(GET.recording)) { leave(); cam.demo_set(SET.movie, cam.demo_get(GET.movie) ? 0 : 1); } });
hold($("power"), () => { on = !on; glass.classList.toggle("off", !on); $("power").dataset.on = on ? 1 : 0; });
let zoom = 1, zooming = 0; for (const [id, way] of [["wide", -1], ["tele", 1]]) hold($(id), () => { const got = press(KEY[id][0], 1); press(KEY[id][1], 1); clearInterval(zooming); if (got && !page) zooming = setInterval(() => { zoom = Math.max(1, Math.min(1.5, zoom + way * .02)); $("view").style.setProperty("--zoom", zoom.toFixed(2)); }, 60); }, () => { clearInterval(zooming); press(KEY[id][0], 0); press(KEY[id][1], 0); });      // the zoom lever: Sony zooms with it (roughly), or it does what our menu says
hold($("ok"), () => { if (cam && on && cam.demo_ok(1) && pick) leave(); }, () => cam && on && cam.demo_ok(0));
function turn(top, way) { if (!cam || !on) return; if (cam.demo_dial(top ? 1 : 0, way)) turnSony(top, way); }
const PICK = [null, "iso", "ev", "timer"];
function arrow(i, down) { const got = press(KEY.ring[i], down); if (down && got && PICK[i] && !page && !cam.demo_get(GET.menu)) { if (pick && (i === 1 || i === 3)) turnSony(false, i === 1 ? 1 : -1); else pick = pick === PICK[i] ? "" : PICK[i]; dirty = true; } }

{ // the ring: a push at one side is a key, going round turns it
  const ring = $("ring"); let from = null, sum = 0, rot = 0, moved = false, side = -1;
  const ang = e => { const r = ring.getBoundingClientRect(); return Math.atan2(e.clientY - r.top - r.height / 2, e.clientX - r.left - r.width / 2) * 180 / Math.PI; };
  ring.addEventListener("pointerdown", e => { if (e.target.closest(".ok")) return; e.preventDefault(); try { ring.setPointerCapture(e.pointerId); } catch {} from = ang(e); sum = 0; moved = false; side = Math.round((from + 450) / 90) % 4; ring.dataset.p = side; });
  ring.addEventListener("pointermove", e => { if (from === null) return; const a = ang(e); let d = a - from; if (d > 180) d -= 360; if (d < -180) d += 360; from = a; sum += d; rot += d; if (Math.abs(sum) > 9 && !moved) { moved = true; delete ring.dataset.p; sum = Math.sign(sum) * 9; } if (moved) { ring.style.setProperty("--r", rot + "deg"); while (Math.abs(sum) >= 18) { turn(false, Math.sign(sum)); sum -= Math.sign(sum) * 18; } } });
  const end = e => { if (from === null) return; from = null; delete ring.dataset.p; if (!moved && e.type === "pointerup") { const s = side; arrow(s, 1); setTimeout(() => arrow(s, 0), 80); } };
  ring.addEventListener("pointerup", end); ring.addEventListener("pointercancel", end);
  ring.querySelectorAll("[data-k]").forEach(b => b.addEventListener("click", e => { if (e.detail === 0) { arrow(+b.dataset.k, 1); setTimeout(() => arrow(+b.dataset.k, 0), 80); } }));
  ring.spin = way => { rot += way * 18; ring.style.setProperty("--r", rot + "deg"); };
}
{ // the dial on top: pull it sideways, or tap its left or right half
  const dial = $("dial"); let x = null, sum = 0, all = 0, moved = false; const roll = d => { all += d; dial.style.setProperty("--x", all + "px"); };
  dial.addEventListener("pointerdown", e => { e.preventDefault(); try { dial.setPointerCapture(e.pointerId); } catch {} x = e.clientX; sum = 0; moved = false; });
  dial.addEventListener("pointermove", e => { if (x === null) return; const d = e.clientX - x; x = e.clientX; sum += d; if (Math.abs(sum) > 5) moved = true; roll(d); while (Math.abs(sum) >= 14) { turn(true, Math.sign(sum)); sum -= Math.sign(sum) * 14; } });
  dial.addEventListener("pointerup", e => { if (x === null) return; x = null; if (!moved) { const r = dial.getBoundingClientRect(), way = e.clientX < r.left + r.width / 2 ? -1 : 1; roll(way * 7); turn(true, way); } });
  dial.addEventListener("pointercancel", () => x = null); dial.addEventListener("wheel", e => { e.preventDefault(); e.stopPropagation(); wheel(e, true); }, { passive: false });
  dial.addEventListener("click", e => { if (e.detail === 0) turn(true, 1); });
}
let rolled = 0, rolledAt = 0; function wheel(e, top) { if (e.timeStamp - rolledAt > 250) rolled = 0; rolledAt = e.timeStamp; rolled += (Math.abs(e.deltaY) > Math.abs(e.deltaX) ? e.deltaY : e.deltaX) * (e.deltaMode ? 30 : 1); while (Math.abs(rolled) >= 40) { const w = Math.sign(rolled); turn(top, w); if (!top) $("ring").spin(w); rolled -= w * 40; } }
$("cam").addEventListener("wheel", e => { e.preventDefault(); wheel(e, false); }, { passive: false });

{ // the screen
  let id = null, ours = false, start = null; const spot = e => { const r = glass.getBoundingClientRect(); return [Math.max(0, Math.min(W - 1, Math.round((e.clientX - r.left) * W / r.width))), Math.max(0, Math.min(H - 1, Math.round((e.clientY - r.top) * H / r.height)))]; };
  glass.addEventListener("pointerdown", e => { if (!cam || !on || id !== null) return; e.preventDefault(); try { glass.setPointerCapture(e.pointerId); } catch {} id = e.pointerId; const [x, y] = start = spot(e); ours = !!cam.demo_touch(x, y, 1); });
  glass.addEventListener("pointermove", e => { if (e.pointerId === id) cam.demo_touch(...spot(e), 1); });
  const end = e => { if (e.pointerId !== id) return; id = null; const [x, y] = spot(e); ours = !!cam.demo_touch(x, y, 0) || ours; if (ours) return; if (page) { leave(); return; } if (cam.demo_get(GET.menu)) return; if (pick) { leave(); return; } if (y > 40 && y < 388) { focus = { x: Math.max(40, Math.min(600, x)), y: Math.max(66, Math.min(362, y)), t: performance.now() }; dirty = true; } };
  glass.addEventListener("pointerup", end); glass.addEventListener("pointercancel", end);
  // scrolling with a mouse or two fingers over a value: like a finger on it, then the wheel turns
  glass.addEventListener("wheel", e => { if (!cam || !on || page || id !== null || !cam.demo_get(GET.home) || cam.demo_get(GET.wheel)) return; const [x, y] = spot(e); if (y < 394) return; cam.demo_touch(x, y, 1); cam.demo_step(50); cam.demo_touch(x, y, 0); cam.demo_step(50); });
}
addEventListener("contextmenu", e => { if (e.target.closest(".cam")) e.preventDefault(); });
{ // keys on a computer
  const map = { ArrowUp: 0, ArrowRight: 1, ArrowDown: 2, ArrowLeft: 3 }, but = { c: "c1", C: "c1", m: "menu", M: "menu", Escape: "menu", f: "fn", F: "fn", p: "play", P: "play", r: "rec", R: "rec" }; const down = new Set();
  const busy = e => e.ctrlKey || e.metaKey || e.altKey || ((e.key === "Enter" || e.key === " ") && document.activeElement?.matches("button:focus-visible"));
  addEventListener("keydown", e => { if (busy(e)) return; if (e.key === "," || e.key === ".") { const w = e.key === "." ? 1 : -1; turn(false, w); $("ring").spin(w); return; } if (e.key in map) { e.preventDefault(); if (!e.repeat || cam?.demo_get(GET.menu)) { arrow(map[e.key], 1); down.add(e.key); } } else if (e.key in but || e.key === "Enter" || e.key === " ") { e.preventDefault(); if (!e.repeat) { down.add(e.key); $(but[e.key] || "ok").go(); } } });
  addEventListener("keyup", e => { if (!down.delete(e.key)) return; if (e.key in map) arrow(map[e.key], 0); else $(but[e.key] || "ok").stop(); });
}
const flip = (b, f) => b.addEventListener("click", () => { const v = b.getAttribute("aria-pressed") !== "true"; b.setAttribute("aria-pressed", v); if (cam) f(v ? 1 : 0); });
flip($("music"), v => cam.demo_set(SET.sound, v)); flip($("mac"), v => cam.demo_set(SET.raw, v)); flip($("goal"), v => cam.demo_set(SET.goal, v));

/* ---- one line that says what works right now */
let said = ""; function say() {
  const g = n => cam.demo_get(n), t = !on ? "The camera is off. Press the ON button." : page ? "This page is Sony's, so it is empty here. The same button goes back." : pick ? "Sony's own value. Turn the ring, OK closes it." : g(GET.fnPage) ? "Turn the ring to go through the settings. OK opens one, the ring changes it, OK is done. On PROFILE: left or right goes inside it." : g(GET.menu) ? "Tap, swipe, or use the ring: arrows move, OK opens. MENU closes it." : g(GET.wheel) ? "Turn the ring or roll the numbers with a finger. Left and right change the value." : g(16) & 128 ? "Only the picture. DISP brings the info back." : g(21) === 1 ? "Guide lines. DISP again: the level." : g(21) === 2 ? "The level: green = straight. DISP again: only the picture." : sonyOnly ? (g(GET.away) ? "Sony's screen for a moment. The new one comes back by itself." : "Now only Sony's screen. C1 brings the new one back.") : g(18) ? "Scroll or tap 5200K, 1/125, F1.4, ISO, M or PP8: the wheel. DISP: guide lines, level, nothing. MENU: our menu." : g(GET.raw) ? "The values come from RawCam on the Mac. Scroll or tap one: the wheel. DISP: guide lines, only the picture. MENU: our menu." : "The values come from the camera itself. Turn the ring, or scroll or tap one: the wheel. DISP: guide lines, only the picture. MENU: our menu.";
  if (t !== said) { said = t; $("say").textContent = t; }
}

/* ---- the loop */
const PIX = new Uint32Array(65536); for (let i = 0; i < 65536; i++) PIX[i] = (((i & 15) * 17) << 24 | ((i >> 4 & 15) * 17) << 16 | ((i >> 8 & 15) * 17) << 8 | (i >> 12) * 17) >>> 0;
let slow = 0, was = "", menuSeen = 0, fnSeen = 0;
function loop(t) {
  requestAnimationFrame(loop); const ms = Math.min(100, t - last); last = t; if (!on) { say(); return; }
  cam.demo_step(Math.round(ms));
  const c = cam.demo_commits(); if (c !== seen) { seen = c; if (screen.buffer !== cam.memory.buffer) screen = new Uint16Array(cam.memory.buffer, cam.demo_screen(), W * H); for (let i = 0; i < W * H; i++) out[i] = PIX[screen[i]]; ui.putImageData(image, 0, 0); }
  if (t - slow > 100) {
    slow = t; const mp = cam.demo_get(GET.menuPress); if (mp !== menuSeen) { menuSeen = mp; if (page !== "menu") { page = ""; own("menu", 1); } } const fp = cam.demo_get(GET.fnPress); if (fp !== fnSeen) { fnSeen = fp; if (page !== "fn") { page = ""; own("fn", 1); } }
    paintLook(); const away = cam.demo_get(GET.away), so = !page && !pick && !cam.demo_get(GET.menu) && !cam.demo_get(GET.home); if (so !== sonyOnly) { sonyOnly = so; dirty = true; }
    if (pick && !away) { pick = ""; dirty = true; } if (focus) { dirty = true; if (t - focus.t > 1600) focus = null; }
    const st = [cam.demo_get(GET.mode), cam.demo_get(GET.iso), cam.demo_get(GET.shutter), cam.demo_get(GET.f), cam.demo_get(GET.ev), cam.demo_get(GET.signs), glass.clientWidth, devicePixelRatio].join(); if (st !== was) { was = st; dirty = true; } say();
    if (Math.random() < .01) { cam.demo_set(SET.body, 360 + Math.round(Math.random() * 14)); cam.demo_set(SET.battery, 308 + Math.round(Math.random() * 9)); }
  }
  if (dirty) { dirty = false; drawSony(); }
}

/* ---- start */
async function start() {
  const r = await fetch("camera.wasm"); if (!r.ok) throw Error("file " + r.status);
  const all = 2222360, parts = []; let n = 0; if (r.body) { const rd = r.body.getReader(); for (;;) { const { done, value } = await rd.read(); if (done) break; parts.push(value); n += value.length; $("bar").value = Math.min(1, n / all); } } else parts.push(new Uint8Array(await r.arrayBuffer()));
  const bytes = new Uint8Array(await new Blob(parts).arrayBuffer()), m = await WebAssembly.compile(bytes), dec = new TextDecoder(), env = {}; let mem;
  for (const { name } of WebAssembly.Module.imports(m)) env[name] = name === "js_log" ? (p, l) => { if (window.camlog) console.log(dec.decode(new Uint8Array(mem.buffer, p, l))); } : name === "missing" ? () => {} : name.startsWith("fmod") ? (a, b) => a % b : Math[name] || Math[name.replace(/f$/, "")];
  const x = (await WebAssembly.instantiate(m, { env })).exports; mem = x.memory; x.demo_boot(); cam = x; screen = new Uint16Array(mem.buffer, x.demo_screen(), W * H);
  if ($("music").getAttribute("aria-pressed") !== "true") x.demo_set(SET.sound, 0); if ($("mac").getAttribute("aria-pressed") === "true") x.demo_set(SET.raw, 1); if ($("goal").getAttribute("aria-pressed") !== "true") x.demo_set(SET.goal, 0);
  $("load").remove(); setTimeout(() => x.demo_set(SET.ready, 1), 700); last = performance.now(); requestAnimationFrame(loop);
}
drawSony(); start().catch(e => { $("loadtext").textContent = "The camera did not load. Open the page again."; $("bar").remove(); console.error(e); });
window.demo = { get cam() { return cam; }, KEY, GET, SET };
}
