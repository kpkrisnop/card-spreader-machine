// UI state: 'disconnected' | 'connected' | 'dealing'
let uiState = "disconnected";

// Persisted settings keys
const STORAGE_KEYS = ["kp", "ki", "kd", "startOffset", "startSpeed", "feederSpeed"];
const SETTINGS_DEFAULTS = {
  kp: 0.2,
  ki: 0.02,
  kd: 0.5,
  startOffset: 250,
  startSpeed: 180,
  feederSpeed: 255,
};

const connectBtn = document.getElementById("connect-btn");
const dealBtn = document.getElementById("deal-btn");
const cardCountInput = document.getElementById("card-count");
const countDownBtn = document.getElementById("count-down");
const countUpBtn = document.getElementById("count-up");
const dirCwBtn = document.getElementById("dir-cw");
const dirCcwBtn = document.getElementById("dir-ccw");
const statusDot = document.getElementById("status-dot");
const statusText = document.getElementById("status-text");
const statusMeta = document.getElementById("status-meta");
const readoutNum = document.getElementById("readout-num");
const readoutLabel = document.getElementById("readout-label");
const readoutSub = document.getElementById("readout-sub");
const saveSettingsBtn = document.getElementById("save-settings");

let direction = 1; // 1 = CW, -1 = CCW
let battery = null; // last reported %
let _pidLogBuffer = [];
let _pidChart = null;
let _pidCsvRows = [];

const STATUS_LABEL = {
  disconnected: "Disconnected",
  connected: "Ready",
  dealing: "Dealing",
};
const DOT_CLASS = {
  disconnected: "cm-dot cm-dot-err",
  connected: "cm-dot cm-dot-ok",
  dealing: "cm-dot cm-dot-warn",
};

function pad2(n) {
  return String(n).padStart(2, "0");
}

function renderReadout() {
  const cards = parseInt(cardCountInput.value, 10);
  const n = isNaN(cards) ? 0 : cards;
  readoutNum.textContent = pad2(n);
  readoutLabel.textContent = n === 1 ? "Card" : "Cards";
  readoutSub.textContent = direction === 1 ? "CLOCKWISE" : "COUNTER-CLOCKWISE";
}

function renderStatusMeta() {
  const id = uiState === "disconnected" ? "—" : "CM-A1";
  const bat = battery == null ? "—" : `${battery} %`;
  statusMeta.textContent = `${id} · ${bat}`;
}

function setState(state) {
  uiState = state;
  connectBtn.textContent = state === "disconnected" ? "Connect" : "Disconnect";
  dealBtn.disabled = state !== "connected";
  dealBtn.textContent = state === "dealing" ? "Dealing…" : "Deal";
  cardCountInput.disabled = state === "dealing";
  countDownBtn.disabled =
    state === "dealing" || parseInt(cardCountInput.value, 10) <= 1;
  countUpBtn.disabled =
    state === "dealing" || parseInt(cardCountInput.value, 10) >= 13;
  dirCwBtn.disabled = state === "dealing";
  dirCcwBtn.disabled = state === "dealing";
  statusText.textContent = STATUS_LABEL[state];
  statusDot.className = DOT_CLASS[state];
  statusDot.dataset.state = state;
  saveSettingsBtn.disabled = state === "disconnected";
  renderStatusMeta();
}

function setDirection(dir) {
  direction = dir;
  localStorage.setItem("direction", dir);
  dirCwBtn.classList.toggle("on", dir === 1);
  dirCcwBtn.classList.toggle("on", dir === -1);
  renderReadout();
}

function clampCount(n) {
  if (isNaN(n)) return 1;
  return Math.max(1, Math.min(13, n));
}

function setCount(n) {
  const v = clampCount(n);
  cardCountInput.value = v;
  localStorage.setItem("cardCount", v);
  countDownBtn.disabled = uiState === "dealing" || v <= 1;
  countUpBtn.disabled = uiState === "dealing" || v >= 13;
  renderReadout();
}

function loadSettingsInputs() {
  STORAGE_KEYS.forEach((key) => {
    const el = document.getElementById(`setting-${key}`);
    if (el) el.value = localStorage.getItem(key) ?? SETTINGS_DEFAULTS[key];
  });
}

function saveSettingsToStorage() {
  STORAGE_KEYS.forEach((key) => {
    const el = document.getElementById(`setting-${key}`);
    if (el) localStorage.setItem(key, el.value);
  });
}

function getSettingsValues() {
  return {
    kp: parseFloat(document.getElementById("setting-kp").value),
    ki: parseFloat(document.getElementById("setting-ki").value),
    kd: parseFloat(document.getElementById("setting-kd").value),
    startOffset: parseInt(
      document.getElementById("setting-startOffset").value,
      10,
    ),
    startSpeed: parseInt(
      document.getElementById("setting-startSpeed").value,
      10,
    ),
    feederSpeed: parseInt(
      document.getElementById("setting-feederSpeed").value,
      10,
    ),
  };
}

setBleCallbacks({
  onConnected: () => {
    setState("connected");
    battery = null;
    renderStatusMeta();
  },
  onDisconnected: () => {
    setState("disconnected");
    battery = null;
    renderStatusMeta();
  },
  onDealDone: () => {
    if (_pidLogBuffer.length > 0) {
      renderPidLog(_pidLogBuffer);
      _pidLogBuffer = [];
    }
    setState("connected");
  },
  onBattery: (pct) => {
    battery = pct;
    renderStatusMeta();
  },
  onPidLog: (line) => {
    _pidLogBuffer.push(line);
  },
});

connectBtn.addEventListener("click", async () => {
  if (uiState === "disconnected") {
    try {
      connectBtn.disabled = true;
      connectBtn.textContent = "Connecting…";
      await bleConnect();
    } catch (err) {
      console.error("Connect failed:", err);
      setState("disconnected");
    } finally {
      connectBtn.disabled = false;
    }
  } else {
    bleDisconnect();
  }
});

dealBtn.addEventListener("click", async () => {
  if (uiState !== "connected") return;
  const cards = parseInt(cardCountInput.value, 10);
  if (isNaN(cards) || cards < 1 || cards > 13) {
    alert("Card count must be between 1 and 13.");
    return;
  }
  try {
    setState("dealing");
    await bleSendDeal(cards, direction);
  } catch (err) {
    console.error("Deal failed:", err);
    setState("connected");
  }
});

dirCwBtn.addEventListener("click", () => setDirection(1));
dirCcwBtn.addEventListener("click", () => setDirection(-1));

countDownBtn.addEventListener("click", () =>
  setCount(parseInt(cardCountInput.value, 10) - 1),
);
countUpBtn.addEventListener("click", () =>
  setCount(parseInt(cardCountInput.value, 10) + 1),
);
cardCountInput.addEventListener("input", () =>
  setCount(parseInt(cardCountInput.value, 10)),
);
cardCountInput.addEventListener("blur", () =>
  setCount(parseInt(cardCountInput.value, 10)),
);

document.querySelectorAll("#settings-disclosure input").forEach((el) => {
  el.addEventListener("keydown", (e) => {
    if (e.key === "Enter") saveSettingsBtn.click();
  });
});

saveSettingsBtn.addEventListener("click", async () => {
  const s = getSettingsValues();
  if (Object.values(s).some(isNaN)) {
    alert("All settings must be valid numbers.");
    return;
  }
  saveSettingsToStorage();
  try {
    await bleSendSettings(s.kp, s.ki, s.kd, s.startOffset, s.startSpeed, s.feederSpeed);
    saveSettingsBtn.textContent = "Saved";
    setTimeout(() => {
      saveSettingsBtn.textContent = "Save tuning";
    }, 1500);
  } catch (err) {
    console.error("Save settings failed:", err);
    alert("Failed to send settings to machine.");
  }
});

function parseMetaCaption(line) {
  const pairs = {};
  line.slice(1).split(",").forEach((p) => {
    const [k, v] = p.split(":");
    pairs[k] = v;
  });
  const dir = pairs["dir"] === "1" ? "CW" : "CCW";
  return `${pairs["cards"]} cards · ${dir} · ${pairs["t"]}`;
}

function renderPidLog(lines) {
  const labels = [];
  const errData = [], pidData = [], spdData = [];
  const csvRows = [];
  let caption = "";

  for (const line of lines) {
    if (line.startsWith("#")) {
      caption = parseMetaCaption(line);
      continue;
    }
    csvRows.push(line);
    if (line.startsWith("card,")) continue;
    const [card, err, pid, spd] = line.split(",");
    labels.push(parseInt(card, 10));
    errData.push(parseFloat(err));
    pidData.push(parseFloat(pid));
    spdData.push(parseFloat(spd));
  }

  document.getElementById("log-caption").textContent = caption;
  _pidCsvRows = csvRows;
  const copyBtn = document.getElementById("copy-log-btn");
  copyBtn.disabled = csvRows.length <= 1;
  copyBtn.textContent = "Copy CSV";

  const emptyEl = document.getElementById("log-empty");
  const canvas = document.getElementById("log-chart");
  const hasData = labels.length > 0;
  emptyEl.style.display = hasData ? "none" : "";
  canvas.style.display = hasData ? "" : "none";

  if (_pidChart) {
    _pidChart.destroy();
    _pidChart = null;
  }

  if (!hasData) return;

  _pidChart = new Chart(canvas, {
    type: "line",
    data: {
      labels,
      datasets: [
        {
          label: "Error (ticks)",
          data: errData,
          borderColor: "#1a0f08",
          backgroundColor: "rgba(26,15,8,0.05)",
          yAxisID: "yLeft",
          tension: 0.3,
          pointRadius: 3,
          pointHoverRadius: 6,
          borderWidth: 2,
          fill: false,
        },
        {
          label: "PID Output",
          data: pidData,
          borderColor: "#b0522a",
          backgroundColor: "rgba(176,82,42,0.05)",
          yAxisID: "yLeft",
          tension: 0.3,
          pointRadius: 3,
          pointHoverRadius: 6,
          borderWidth: 2,
          fill: false,
        },
        {
          label: "Motor Speed",
          data: spdData,
          borderColor: "#3a8c5b",
          backgroundColor: "rgba(58,140,91,0.05)",
          yAxisID: "yRight",
          tension: 0.3,
          pointRadius: 3,
          pointHoverRadius: 6,
          borderWidth: 2,
          fill: false,
        },
      ],
    },
    options: {
      responsive: true,
      maintainAspectRatio: true,
      interaction: { mode: "index", intersect: false },
      plugins: {
        legend: {
          labels: {
            color: "#7a6a60",
            font: { size: 11, family: "-apple-system, BlinkMacSystemFont, 'Segoe UI', sans-serif" },
            boxWidth: 12,
            padding: 14,
          },
        },
      },
      scales: {
        x: {
          ticks: { color: "#7a6a60", font: { size: 10 } },
          grid: { color: "#e5d5c8" },
          title: { display: true, text: "Card", color: "#a99a90", font: { size: 10 } },
        },
        yLeft: {
          type: "linear",
          position: "left",
          ticks: { color: "#7a6a60", font: { size: 10 } },
          grid: { color: "#e5d5c8" },
          title: { display: true, text: "Ticks", color: "#a99a90", font: { size: 10 } },
        },
        yRight: {
          type: "linear",
          position: "right",
          ticks: { color: "#3a8c5b", font: { size: 10 } },
          grid: { drawOnChartArea: false },
          title: { display: true, text: "PWM", color: "#3a8c5b", font: { size: 10 } },
        },
      },
    },
  });

  document.getElementById("logging-disclosure").open = true;
}

document.getElementById("copy-log-btn").addEventListener("click", () => {
  if (_pidCsvRows.length === 0) return;
  const btn = document.getElementById("copy-log-btn");
  navigator.clipboard.writeText(_pidCsvRows.join("\n")).then(() => {
    btn.textContent = "Copied!";
    setTimeout(() => { btn.textContent = "Copy CSV"; }, 1500);
  });
});

document.addEventListener("keydown", (e) => {
  if (e.target.tagName === "INPUT" || e.target.tagName === "TEXTAREA") return;
  if (e.metaKey || e.ctrlKey || e.altKey) return;
  switch (e.key) {
    case "d":
      if (uiState === "connected") dealBtn.click();
      break;
    case "c":
      if (uiState !== "dealing") setDirection(direction === 1 ? -1 : 1);
      break;
    case "+":
    case "=":
      if (uiState !== "dealing") setCount(parseInt(cardCountInput.value, 10) + 1);
      break;
    case "-":
      if (uiState !== "dealing") setCount(parseInt(cardCountInput.value, 10) - 1);
      break;
  }
});

// Init
setState("disconnected");
setDirection(parseInt(localStorage.getItem("direction") ?? "1", 10));
loadSettingsInputs();
setCount(parseInt(localStorage.getItem("cardCount") ?? cardCountInput.value, 10));
