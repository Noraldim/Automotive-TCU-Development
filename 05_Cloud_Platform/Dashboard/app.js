"use strict";
/* All vehicle data is inserted with textContent: it comes from outside. */
const $ = (id) => document.getElementById(id);
const token = new URLSearchParams(location.hash.slice(1)).get("token") || "";   // http://host:8000/#token=...
const api = async (path, opt = {}) => {
  const r = await fetch("/api" + path, { ...opt, headers: { ...(token && { Authorization: "Bearer " + token }), ...(opt.body && { "Content-Type": "application/json" }) } });
  if (!r.ok) {
    const e = await r.json().catch(() => ({}));
    throw new Error(typeof e.detail === "string" ? e.detail : r.status === 422 ? "The request is not valid hex" : "Error " + r.status);
  }
  return r.json();
};
const el = (tag, props = {}, ...kids) => {
  const e = Object.assign(document.createElement(tag), props);
  e.append(...kids);
  return e;
};
const svg = (tag, attrs, text) => {
  const e = document.createElementNS("http://www.w3.org/2000/svg", tag);
  for (const k in attrs) e.setAttribute(k, attrs[k]);
  if (text !== undefined) e.textContent = text;
  return e;
};
const clock = (t) => new Date(t * 1000).toLocaleTimeString([], { hour: "2-digit", minute: "2-digit", second: "2-digit" });
const num = (v, d = 0) => (v === null || v === undefined ? "\u2013" : v.toFixed(d));

let vin = "", data = [];

/* ---------- charts ---------- */
function tip(ev, value, label) {
  const t = $("tip");
  t.replaceChildren(el("b", { textContent: value }), label);
  t.hidden = false;
  t.style.left = Math.min(ev.clientX + 14, innerWidth - t.offsetWidth - 8) + "px";
  t.style.top = Math.max(8, ev.clientY - t.offsetHeight - 10) + "px";
}

function ticks(lo, hi, n) {
  const raw = (hi - lo) / n, p = 10 ** Math.floor(Math.log10(raw));
  const step = [1, 2, 2.5, 5, 10].map((k) => k * p).find((s) => s >= raw);
  const out = [];
  for (let v = Math.ceil(lo / step) * step; v <= hi + step / 1e6; v += step) out.push(v);
  return out;
}

function lineChart(box, key, unit, digits, lo, hi) {
  const pts = data.filter((d) => d[key] !== null);
  if (pts.length < 2) { box.replaceChildren(el("p", { className: "none", textContent: "No data in this period." })); return; }
  const W = box.clientWidth, H = box.clientHeight, L = 38, R = 12, T = 8, B = 24;
  const t0 = data[0].ts, t1 = Math.max(data.at(-1).ts, t0 + 1);
  lo = Math.min(lo, ...pts.map((d) => d[key])); hi = Math.max(hi, ...pts.map((d) => d[key]));
  const x = (t) => L + (t - t0) / (t1 - t0) * (W - L - R), y = (v) => T + (hi - v) / (hi - lo) * (H - T - B);
  const s = svg("svg", { viewBox: `0 0 ${W} ${H}`, role: "img", "aria-label": `${key}, last value ${num(pts.at(-1)[key], digits)} ${unit}` });
  for (const v of ticks(lo, hi, 4)) {
    s.append(svg("line", { class: "gridline", x1: L, x2: W - R, y1: y(v), y2: y(v) }), svg("text", { x: L - 6, y: y(v) + 4, "text-anchor": "end" }, +v.toFixed(2)));
  }
  s.append(svg("text", { x: L, y: H - 6 }, clock(t0)), svg("text", { x: W - R, y: H - 6, "text-anchor": "end" }, clock(t1)));
  let path = "", prev = null;                     // a gap stays a gap
  for (const d of data) {
    if (d[key] === null) { prev = null; continue; }
    path += `${prev !== null && d.ts - prev < 75 ? "L" : "M"}${x(d.ts).toFixed(1)} ${y(d[key]).toFixed(1)}`;
    prev = d.ts;
  }
  const last = pts.at(-1);
  const hair = svg("line", { class: "hair", y1: T, y2: H - B, visibility: "hidden" }), dot = svg("circle", { class: "dot", r: 5, cx: x(last.ts), cy: y(last[key]) });
  s.append(svg("path", { class: "series", d: path }), hair, dot);
  s.onpointermove = (ev) => {
    const t = t0 + (ev.clientX - s.getBoundingClientRect().left - L) / (W - L - R) * (t1 - t0);
    const p = pts.reduce((a, b) => (Math.abs(b.ts - t) < Math.abs(a.ts - t) ? b : a));
    hair.setAttribute("x1", x(p.ts)); hair.setAttribute("x2", x(p.ts)); hair.setAttribute("visibility", "visible");
    dot.setAttribute("cx", x(p.ts)); dot.setAttribute("cy", y(p[key]));
    tip(ev, `${num(p[key], digits)} ${unit}`, clock(p.ts) + (p.buffered ? ", sent later" : ""));
  };
  s.onpointerleave = () => { hair.setAttribute("visibility", "hidden"); $("tip").hidden = true; dot.setAttribute("cx", x(last.ts)); dot.setAttribute("cy", y(last[key])); };
  box.replaceChildren(s);
}

function route(box) {
  const pts = data.filter((d) => d.lat !== null);
  if (pts.length < 2) { box.replaceChildren(el("p", { className: "none", textContent: "No position in this period." })); return; }
  const W = box.clientWidth, H = box.clientHeight, m = 22;
  const la = pts.map((d) => d.lat), lo = pts.map((d) => d.lon), c = Math.cos(la[0] * Math.PI / 180);
  const cx = (Math.min(...lo) + Math.max(...lo)) / 2, cy = (Math.min(...la) + Math.max(...la)) / 2;
  const k = Math.min((W - 2 * m) / Math.max((Math.max(...lo) - Math.min(...lo)) * c, 2e-4), (H - 2 * m) / Math.max(Math.max(...la) - Math.min(...la), 2e-4));
  const x = (d) => W / 2 + (d.lon - cx) * c * k, y = (d) => H / 2 - (d.lat - cy) * k;
  const s = svg("svg", { viewBox: `0 0 ${W} ${H}`, role: "img", "aria-label": "Driven route, north is up" });
  const km = [0.05, 0.1, 0.2, 0.5, 1, 2, 5, 10, 50].filter((v) => v / 111.32 * k < W / 3).pop() || 0.05, len = km / 111.32 * k;
  s.append(svg("path", { class: "series", d: "M" + pts.map((d) => `${x(d).toFixed(1)} ${y(d).toFixed(1)}`).join("L") }));
  const last = pts.at(-1), dot = svg("circle", { class: "dot", r: 6, cx: x(last), cy: y(last) });
  s.append(dot, svg("line", { class: "hair", x1: 8, x2: 8 + len, y1: H - 6, y2: H - 6 }), svg("text", { x: 8, y: H - 12 }, km < 1 ? km * 1000 + " m" : km + " km"), svg("text", { x: W - 8, y: 14, "text-anchor": "end" }, "N \u2191"));
  s.onpointermove = (ev) => {
    const r = s.getBoundingClientRect(), px = ev.clientX - r.left, py = ev.clientY - r.top;
    const p = pts.reduce((a, b) => (Math.hypot(x(b) - px, y(b) - py) < Math.hypot(x(a) - px, y(a) - py) ? b : a));
    dot.setAttribute("cx", x(p)); dot.setAttribute("cy", y(p));
    tip(ev, `${p.lat.toFixed(5)}, ${p.lon.toFixed(5)}`, `${clock(p.ts)}, ${num(p.speed)} km/h`);
  };
  s.onpointerleave = () => { $("tip").hidden = true; dot.setAttribute("cx", x(last)); dot.setAttribute("cy", y(last)); };
  box.replaceChildren(s);
}

/* ---------- panels ---------- */
const table = (head, rows) => el("table", {}, el("thead", {}, el("tr", {}, ...head.map((h) => el("th", { textContent: h })))), el("tbody", {}, ...rows.map((r) => el("tr", {}, ...r.map((c) => el("td", {}, c))))));
const none = (t) => el("p", { className: "none", textContent: t });
const tile = (label, value, unit = "", cls = "") => el("div", { className: "tile" }, el("span", { textContent: label }), el("b", { className: cls, textContent: value }), el("small", { textContent: unit && " " + unit }));

async function refresh() {
  if (!vin) return;
  const base = "/vehicles/" + vin;
  const [v, tele, dtcs, events] = await Promise.all([api(base), api(`${base}/telemetry?minutes=${$("period").value}`), api(base + "/dtcs"), api(base + "/events?limit=12")]);
  data = tele;
  const l = v.latest || {}, active = dtcs.filter((d) => d.active).length;
  const cls = { online: "good", sleep: "", offline: "bad" }[v.state] ?? "";
  $("tiles").replaceChildren(
    tile("Connection", { online: "Online", sleep: "Sleep", offline: "Offline" }[v.state] || "Unknown", "", "state " + cls),
    tile("Speed", num(l.speed), "km/h"), tile("Engine", num(l.rpm), "rpm"), tile("Fuel", num(l.fuel), "%"),
    tile("Supply", num(l.vbat, 1), "V"), tile("Board", num(l.temp), "\u00b0C"), tile("Satellites", num(l.sats)),
    tile("Active faults", String(active), "", "state " + (active ? "bad" : "good")));
  lineChart($("speed"), "speed", "km/h", 1, 0, 50);
  lineChart($("vbat"), "vbat", "V", 2, 11, 15);
  route($("route"));
  $("dtcs").replaceChildren(dtcs.length ? table(["Code", "Fault", "State", "Count"], dtcs.map((d) => [d.code, d.text,
    el("span", { className: "state " + (d.active ? "bad" : "warn"), textContent: d.active ? "Active" : "Stored" }), String(d.count)])) : none("No faults stored."));
  $("events").replaceChildren(events.length ? table(["Time", "Event"], events.map((e) => [el("time", { textContent: clock(e.ts) }), e.text])) : none("No events yet."));
  $("table").replaceChildren(table(["Time", "Speed km/h", "rpm", "Coolant \u00b0C", "Fuel %", "Supply V", "Latitude", "Longitude", "Sent later"],
    data.slice(-200).reverse().map((d) => [clock(d.ts), num(d.speed, 1), num(d.rpm), num(d.coolant), num(d.fuel), num(d.vbat, 2), num(d.lat, 5), num(d.lon, 5), d.buffered ? "yes" : "no"])));
  $("otastate").textContent = `Installed: ${v.sw || "unknown"}. Update state: ${v.ota_state || "unknown"}${v.ota_error ? ", error " + v.ota_error : ""}.`;
}

async function vehicles() {
  const list = await api("/vehicles");
  $("empty").hidden = list.length > 0; $("main").hidden = !list.length;
  if (list.length !== $("vehicle").options.length) $("vehicle").replaceChildren(...list.map((v) => el("option", { value: v.vin, textContent: v.vin })));
  if (!vin && list.length) vin = list[0].vin;
  $("vehicle").value = vin;
  const fw = await api("/firmware");
  $("fw").replaceChildren(...(fw.length ? fw.map((f) => el("option", { value: f.version, textContent: `${Math.floor(f.version / 10000)}.${Math.floor(f.version / 100) % 100}.${f.version % 100} (${f.name}, ${Math.ceil(f.size / 1024)} KB)` })) : [el("option", { textContent: "No firmware uploaded" })]));
  $("ota").disabled = !fw.length;
}

$("vehicle").onchange = () => { vin = $("vehicle").value; refresh(); };
$("period").onchange = refresh;
$("preset").onchange = () => { $("uds").value = $("preset").value; if (!$("uds").value) $("uds").focus(); };
$("send").onclick = async () => {
  const out = $("answer");
  $("send").disabled = true;
  out.textContent = "Waiting for the vehicle\u2026";
  try {
    const { id } = await api(`/vehicles/${vin}/uds`, { method: "POST", body: JSON.stringify({ request: $("uds").value.trim() }) });
    let c;
    do { await new Promise((r) => setTimeout(r, 300)); c = await api(`/vehicles/${vin}/commands/${id}`); } while (c.state === "waiting");
    out.textContent = c.state === "answered" ? `${c.text ?? "Vehicle answered"} (answer ${c.response.uds ?? ""}, ${((c.answered - c.created) * 1000).toFixed(0)} ms)` : "No answer within 15 seconds. The vehicle may be asleep or out of coverage.";
  } catch (e) { out.textContent = e.message; }
  $("send").disabled = false;
  refresh();
};
$("ota").onclick = async () => {
  try { await api(`/vehicles/${vin}/ota`, { method: "POST", body: JSON.stringify({ version: +$("fw").value }) }); $("otastate").textContent = "Update sent to the vehicle."; }
  catch (e) { $("otastate").textContent = e.message; }
};

let timer = 0;
const soon = () => { if (!timer) timer = setTimeout(async () => { timer = 0; try { if (!vin) await vehicles(); await refresh(); } catch (e) { $("live").textContent = e.message; } }, 250); };
const stream = new EventSource("/api/stream" + (token ? "?key=" + encodeURIComponent(token) : ""));
stream.onopen = () => { $("live").textContent = "Live"; $("live").className = "badge state good"; soon(); };
stream.onerror = () => { $("live").textContent = "Reconnecting"; $("live").className = "badge state warn"; };
stream.onmessage = (e) => { const m = JSON.parse(e.data); if (!vin || m.vin === vin) soon(); };
addEventListener("resize", soon);
vehicles().then(refresh).catch((e) => { $("live").textContent = e.message; });
