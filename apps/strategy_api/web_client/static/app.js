// SPDX-FileCopyrightText: 2026 Alexey Tkachenko
// SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

"use strict";

const byId = id => document.getElementById(id);
const states = {
  starting: "Starting", trading: "Trading", nonTradable: "Non-tradable",
  stopping: "Stopping", stopped: "Stopped", finished: "Finished", failed: "Failed"
};
const kinds = {
  accepted: "Accepted", fill: "Fill", rejected: "Rejected",
  cancelled: "Cancelled", cancelRejected: "Cancel rejected"
};
const sides = { buy: "Buy", sell: "Sell" };
let latest = null;
let connected = false;
let pending = null;
let commandError = "";

function decimal(value) {
  if (value == null || value === "") return "—";
  const [whole, fraction] = value.split(".");
  const grouped = whole.replace(/\B(?=(\d{3})+(?!\d))/g, ",");
  return fraction === undefined ? grouped : grouped + "." + fraction;
}

function utc(us) {
  if (!us) return "—";
  const iso = new Date(Math.floor(us / 1000)).toISOString();
  return iso.slice(0, 23).replace("T", " ") + String(us % 1000).padStart(3, "0");
}

function connection(state) {
  const labels = {
    connecting: "Connecting", live: "Connected", ended: "Session ended",
    reconnecting: "Reconnecting", offline: "Browser offline"
  };
  const warnings = {
    connecting: "Waiting for poc_server to publish its first snapshot.",
    reconnecting: "Strategy connection lost. Showing the last snapshot while reconnecting.",
    offline: "Web client disconnected. This page will reconnect automatically."
  };
  connected = state === "live";
  byId("connection").className = "connection " + state;
  if (byId("connection").textContent !== labels[state]) byId("connection").textContent = labels[state];
  byId("notice").textContent = warnings[state] || "";
  byId("notice").hidden = !warnings[state];
}

function renderBook({ bids, asks, mid, spread }) {
  byId("mid").textContent = decimal(mid);
  byId("bid").textContent = decimal(bids[0]?.price);
  byId("ask").textContent = decimal(asks[0]?.price);
  byId("spread").textContent = decimal(spread);
  const depth = Math.max(bids.length, asks.length);
  byId("depth").textContent = bids.length === asks.length
    ? depth + " levels" : bids.length + " bids · " + asks.length + " asks";
  byId("book-empty").hidden = depth !== 0;
  byId("book-empty").textContent = "No book available";

  const levels = byId("levels");
  levels.closest("table").classList.toggle("full", depth === 10);
  while (levels.rows.length > depth) levels.deleteRow(-1);
  const peak = Math.max(0, ...[...bids, ...asks].map(level => Number(level.quantity)));
  for (let i = 0; i < depth; ++i) {
    if (!levels.rows[i]) {
      const row = levels.insertRow();
      for (const name of ["", "bid", "ask", ""]) row.insertCell().className = name;
    }
    const cells = levels.rows[i].cells;
    const values = [bids[i]?.quantity, bids[i]?.price, asks[i]?.price, asks[i]?.quantity];
    values.forEach((value, j) => {
      const text = decimal(value);
      if (cells[j].textContent !== text) cells[j].textContent = text;
    });
    for (const [cell, level] of [[cells[1], bids[i]], [cells[2], asks[i]]]) {
      const width = peak && level ? 200 * Number(level.quantity) / peak : 0;
      cell.style.setProperty("--depth", width + "%");
    }
  }
}

function reportDetails(order) {
  const fields = byId("fields");
  fields.replaceChildren();
  function field(name, value) {
    const label = document.createElement("dt");
    label.textContent = name;
    const content = document.createElement("dd");
    content.textContent = value;
    fields.append(label, content);
  }
  field("Sequence", order.seq);
  field("Order ID", order.orderId);
  field("Event", kinds[order.kind]);
  field("Side", sides[order.side]);
  field("Delivery UTC", utc(order.timeUs));
  field("Exchange UTC", utc(order.exchangeUs));
  field("Limit price", decimal(order.limitPrice));
  field("Order size", decimal(order.quantity));
  if (order.kind === "fill") {
    field("Fill price", decimal(order.fillPrice));
    field("Fill size", decimal(order.fillQuantity));
  }
  field("Remaining", decimal(order.remaining));
  byId("detail").showModal();
}

function renderOrders() {
  const view = latest;
  if (!view) return;
  const kind = byId("filter").value;
  const orders = view.orders.filter(order => !kind || order.kind === kind).reverse();
  const body = byId("orders");
  // Keep existing rows and their detail buttons in place while new reports arrive.
  const newest = body.rows[0]?.dataset.seq;
  let index = 0;
  for (const order of orders) {
    if (String(order.seq) === newest) break;
    const row = body.insertRow(index++);
    row.dataset.seq = order.seq;
    row.insertCell().textContent = order.seq;
    row.insertCell().textContent = utc(order.timeUs).slice(11, 23) || "—";
    const event = document.createElement("span");
    event.className = "tag " + order.kind;
    event.textContent = kinds[order.kind];
    row.insertCell().append(event);
    row.insertCell().textContent = order.orderId;
    const side = row.insertCell();
    side.textContent = sides[order.side];
    side.className = order.side;
    const fill = order.kind === "fill";
    row.insertCell().textContent = decimal(fill ? order.fillPrice : order.limitPrice);
    row.insertCell().textContent = decimal(fill ? order.fillQuantity : order.quantity);
    row.insertCell().textContent = decimal(order.remaining);
    const open = document.createElement("button");
    open.setAttribute("aria-label", "View report " + order.seq);
    open.textContent = "›";
    row.insertCell().append(open);
    row.onclick = () => reportDetails(order);
  }
  while (body.rows.length > orders.length) body.deleteRow(-1);
  byId("flow-empty").hidden = orders.length !== 0;
  byId("flow-empty").textContent = kind ? "No matching events in recent reports" : "No order events yet";
  const summary = kind ? orders.length + " of " + view.orders.length : view.orders.length;
  byId("window").textContent = summary + " recent reports";
  byId("missing").hidden = !view.missingOrders;
  byId("missing").textContent = view.missingOrders + " unavailable in this run";
}

byId("filter").onchange = () => {
  byId("orders").replaceChildren();
  document.querySelector(".scroll").scrollTop = 0;
  renderOrders();
};

const chart = byId("chart");
const ctx = chart.getContext("2d");
let range = 60;
let pointer = null;

function drawHistory() {
  const width = chart.clientWidth;
  const height = chart.clientHeight;
  const scale = window.devicePixelRatio || 1;
  if (chart.width !== Math.round(width * scale) || chart.height !== Math.round(height * scale)) {
    chart.width = Math.round(width * scale);
    chart.height = Math.round(height * scale);
  }
  ctx.setTransform(scale, 0, 0, scale, 0, 0);
  ctx.clearRect(0, 0, width, height);
  const tip = byId("tip");
  tip.hidden = true;
  const history = latest?.history || [];
  const end = history.at(-1)?.[0];
  const samples = history.filter(([time]) => time >= end - range * 1e6);
  const prices = samples.filter(([, price]) => price !== null).map(([, price]) => Number(price));
  byId("chart-empty").hidden = prices.length > 0;
  if (!prices.length) return;

  const start = samples[0][0];
  const low = Math.min(...prices);
  const high = Math.max(...prices);
  const padding = Math.max((high - low) * .15, .1);
  const span = high - low + 2 * padding;
  const left = 65, right = width - 10, top = 12, bottom = height - 27;
  const x = time => left + (time - start) / (end - start || 1) * (right - left);
  const y = price => top + (high + padding - price) / span * (bottom - top);

  ctx.fillStyle = "#647a80";
  ctx.strokeStyle = "#e3ebec";
  ctx.lineWidth = 1;
  ctx.textBaseline = "middle";
  ctx.font = "11px Arial, sans-serif";
  ctx.textAlign = "right";
  const unit = 10 ** Math.floor(Math.log10(span / 6));
  const step = unit * [1, 2, 2.5, 5, 10].find(n => n * unit >= span / 6);
  const first = Math.ceil((low - padding) / step);
  for (let i = 0; i <= 6; ++i) {
    const price = step * (first + i);
    if (price > high + padding) break;
    ctx.fillText(decimal(price.toFixed(2)), left - 9, y(price));
    ctx.beginPath();
    ctx.moveTo(left, y(price));
    ctx.lineTo(right, y(price));
    ctx.stroke();
  }
  const ticks = Math.min(6, Math.floor((right - left) / 83), Math.floor((end - start) / 1e6));
  for (let i = 0; i <= ticks; ++i) {
    const time = Math.round(start + i * (end - start) / (ticks || 1));
    ctx.textAlign = i === ticks ? "right" : i === 0 ? "left" : "center";
    ctx.fillText(utc(time).slice(11, 19), ticks ? x(time) : right, bottom + 17);
  }

  // Draw only observed book samples. A missing two-sided quote breaks the line.
  const area = ctx.createLinearGradient(0, top, 0, bottom);
  area.addColorStop(0, "#13b98a40");
  area.addColorStop(1, "#13b98a04");
  ctx.strokeStyle = "#00866a";
  ctx.lineWidth = 2;
  ctx.lineJoin = "round";
  let firstX;
  for (let i = 0; i < samples.length; ++i) {
    const [time, price] = samples[i];
    if (price === null) continue;
    if (firstX === undefined) {
      firstX = x(time);
      ctx.beginPath();
      ctx.moveTo(firstX, y(price));
    } else {
      ctx.lineTo(x(time), y(samples[i - 1][1]));
    }
    ctx.lineTo(x(time), y(price));
    if (samples[i + 1]?.[1] == null) {
      ctx.stroke();
      ctx.lineTo(x(time), bottom);
      ctx.lineTo(firstX, bottom);
      ctx.fillStyle = area;
      ctx.fill();
      firstX = undefined;
    }
  }
  let point = samples.at(-1);
  if (pointer !== null) {
    point = samples.reduce((a, b) => Math.abs(x(a[0]) - pointer) < Math.abs(x(b[0]) - pointer) ? a : b);
    const px = x(point[0]);
    ctx.lineWidth = 1;
    ctx.strokeStyle = "#65837f";
    ctx.setLineDash([3, 3]);
    ctx.beginPath();
    ctx.moveTo(px, top);
    ctx.lineTo(px, bottom);
    ctx.stroke();
    ctx.setLineDash([]);
    tip.textContent = utc(point[0]).slice(11, 23) + " · " + decimal(point[1]);
    tip.hidden = false;
    tip.style.left = Math.max(0, Math.min(px + 10, width - tip.offsetWidth)) + "px";
  }
  if (point[1] !== null) {
    ctx.beginPath();
    ctx.arc(x(point[0]), y(point[1]), 4, 0, 2 * Math.PI);
    ctx.fillStyle = "#00866a";
    ctx.fill();
    ctx.strokeStyle = "white";
    ctx.lineWidth = 1.5;
    ctx.stroke();
  }
}

new ResizeObserver(drawHistory).observe(chart);
chart.onpointermove = e => { pointer = e.offsetX; drawHistory(); };
chart.onpointerleave = () => { pointer = null; drawHistory(); };
const ranges = document.querySelectorAll("[data-range]");
for (const button of ranges) {
  button.onclick = () => {
    range = Number(button.dataset.range);
    for (const other of ranges) other.setAttribute("aria-pressed", String(other === button));
    drawHistory();
  };
}

const money = new Intl.NumberFormat("en-US", {minimumFractionDigits: 2, maximumFractionDigits: 4});

function renderAccount({account, equity, pnl, reportingAsset}) {
  function metric(key, value, asset) {
    const cell = byId(key);
    cell.textContent = !value ? "—" : key === "position" ? decimal(value) : money.format(value);
    cell.title = value || "";
    byId(key + "-unit").textContent = asset || "";
  }
  metric("pnl", pnl, reportingAsset);
  metric("equity", equity, reportingAsset);
  metric("position", account.base.total, account.base.asset);
  metric("cash", account.quote.total, account.quote.asset);
  byId("pnl").className = pnl > 0 ? "bid" : pnl < 0 ? "ask" : "";
  if (pnl > 0) byId("pnl").textContent = "+" + byId("pnl").textContent;
  for (const side of ["base", "quote"]) {
    const balance = account[side];
    byId(side + "-asset").textContent = balance.asset || "—";
    for (const key of ["available", "locked", "total"]) {
      byId(side + "-" + key).textContent = decimal(balance[key]);
    }
  }
}

const hints = {
  starting: "Waiting for the first book.",
  trading: "Stop cancels open orders and keeps your position.",
  nonTradable: "Quoting is blocked by the book or position limit.",
  stopping: "Waiting for outstanding orders to settle.",
  stopped: "Replay continues. Start resumes quoting on the next tradable book.",
  finished: "Replay complete. Final balances are shown below.",
  failed: "Replay failed. Check the server log."
};

function renderControls() {
  const state = latest?.status;
  byId("start").disabled = !connected || !!pending || state !== "stopped";
  byId("stop").disabled = !connected || !!pending || !["trading", "nonTradable"].includes(state);
  const feedback = byId("feedback");
  feedback.className = commandError ? "ask" : "";
  const progress = pending === "startStrategy" ? "Starting strategy…" : "Stopping strategy…";
  const hint = connected || ["finished", "failed"].includes(state)
    ? hints[state] : "Waiting for a live strategy connection.";
  const message = commandError || (pending ? progress : hint);
  if (feedback.textContent !== message) feedback.textContent = message;
}

async function command(kind) {
  const runId = latest.runId;
  pending = kind;
  commandError = "";
  renderControls();
  try {
    const response = await fetch("/api/v1/commands", {
      method: "POST",
      headers: {"Content-Type": "application/json"},
      body: JSON.stringify({runId, requestId: crypto.randomUUID(), kind}),
      signal: AbortSignal.timeout(10000)
    });
    const result = await response.json();
    if (!response.ok && latest.runId === runId) commandError = result.error;
  } catch {
    if (latest.runId === runId) commandError = "Command outcome unknown. Check the latest strategy status.";
  } finally {
    if (latest.runId === runId) {
      pending = null;
      renderControls();
    }
  }
}

byId("start").onclick = () => command("startStrategy");
byId("stop").onclick = () => command("stopStrategy");

function render(view) {
  connection(view.connection);
  if (!view.runId) return renderControls();
  const previous = latest;
  latest = view;
  const changed = previous?.runId !== view.runId;
  if (changed) {
    const [venue, symbol] = view.symbol.split(".");
    byId("venue").textContent = symbol ? venue.replaceAll("_", " ") : "Market";
    byId("symbol").textContent = symbol || view.symbol;
    byId("symbol").title = view.symbol;
    byId("run").textContent = view.runId;
    byId("detail").close();
    byId("filter").value = "";
    byId("orders").replaceChildren();
    pending = null;
    commandError = "";
    document.querySelector(".scroll").scrollTop = 0;
    renderOrders();
  } else if (previous.lastOrderSeq !== view.lastOrderSeq) {
    renderOrders();
  }

  const status = byId("status");
  status.hidden = false;
  status.className = view.status;
  status.textContent = states[view.status];
  byId("revision").textContent = view.revision;
  byId("seq").textContent = view.lastOrderSeq;
  const stamp = utc(view.bookTimeUs);
  byId("date").textContent = view.bookTimeUs ? stamp.slice(0, 10) : "";
  byId("time").textContent = stamp.slice(11, 23) || "—";
  renderBook(view);
  renderAccount(view);
  renderControls();
  if (changed || previous.bookTimeUs !== view.bookTimeUs) drawHistory();
}

const stream = new EventSource("/api/v1/stream");
stream.addEventListener("snapshot", event => render(JSON.parse(event.data)));
stream.onerror = () => {
  connection("offline");
  renderControls();
};
