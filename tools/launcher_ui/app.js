/* ReRed Faction II launcher - the page half of tools/android_launcher.py. */
const $ = (s) => document.querySelector(s);
const $$ = (s) => [...document.querySelectorAll(s)];

const SAVE_KEY = "reredLauncher";
const state = {
  env: null,
  mode: "installer",          // installer | folder | translated
  since: 0,
  polling: false,
  apk: "",
  pickTarget: "source",       // source | data
  pickPath: "",
};

/* ---------------------------------------------------------------- helpers */
const saved = () => { try { return JSON.parse(localStorage.getItem(SAVE_KEY)) || {}; } catch (e) { return {}; } };
function save(patch) {
  const next = { ...saved(), ...patch };
  localStorage.setItem(SAVE_KEY, JSON.stringify(next));
}
function toast(text, bad) {
  const t = $("#toast");
  t.textContent = text;
  t.className = "toast show" + (bad ? " bad" : "");
  clearTimeout(t._timer);
  t._timer = setTimeout(() => (t.className = "toast"), 3200);
}
const basename = (p) => (p || "").replace(/[\\/]+$/, "").split(/[\\/]/).pop() || p;

/* ------------------------------------------------------------------- tabs */
const tabs = $$(".tab");
function selectTab(tab) {
  for (const t of tabs) {
    const on = t === tab;
    t.setAttribute("aria-selected", String(on));
    document.getElementById(t.getAttribute("aria-controls")).hidden = !on;
  }
  const guide = $("#guide");
  if (tab === tabs[3] && !guide.src.startsWith("http") && guide.dataset.src) guide.src = guide.dataset.src;
  history.replaceState(null, "", "#" + tab.id.slice(2));
}
tabs.forEach((t, i) => {
  t.addEventListener("click", () => selectTab(t));
  t.addEventListener("keydown", (e) => {
    const d = e.key === "ArrowRight" ? 1 : e.key === "ArrowLeft" ? -1 : 0;
    if (!d) return;
    const next = tabs[(i + d + tabs.length) % tabs.length];
    next.focus();
    selectTab(next);
  });
});
document.addEventListener("keydown", (e) => {
  if (e.target.matches("input, textarea") || e.metaKey || e.ctrlKey) return;
  const n = "1234".indexOf(e.key);
  if (n >= 0) { selectTab(tabs[n]); tabs[n].focus(); }
});
const start = location.hash.slice(1);
const startTab = tabs.find((t) => t.id === "t-" + start);
if (startTab) selectTab(startTab);

/* ------------------------------------------------------------------ setup */
function fieldValue(key) {
  const input = $("#f-" + key);
  return input ? input.value.trim() : "";
}
function applyEnv(env) {
  state.env = env;
  const keep = saved();
  for (const key of ["ndk", "sdk", "jdk", "cmake", "pcrecomp"]) {
    const input = $("#f-" + key);
    input.value = keep[key] || env[key] || "";
    if (!input.value) input.placeholder = env[key] || "not found";
  }
  $("#f-adb").value = env.adb || "";
  $("#f-adb").placeholder = env.adb ? "" : "not found - install platform-tools";

  const ok = env.ready || {};
  const tool = (key, good) => {
    const dot = $(`.tool[data-key="${key}"] .dot`);
    if (dot) dot.className = "dot " + (good ? "good" : "bad");
  };
  tool("ndk", ok.ndk);
  tool("sdk", ok.sdk);
  tool("jdk", ok.jdk);
  tool("cmake", ok.cmake);
  tool("pcrecomp", !!env.pcrecomp);
  tool("adb", !!env.adb);

  const all = ok.ndk && ok.sdk && ok.jdk && ok.cmake;
  const pill = $("#envPill");
  pill.className = "pill " + (all ? "good" : "bad");
  pill.innerHTML = `<i class="dot"></i> ${all ? "toolchain ready" : "something is missing"}`;

  const mark = (id, good, yes, no) => {
    const el = $("#" + id);
    el.textContent = good ? yes : no;
    el.className = good ? "good" : "bad";
  };
  mark("mini-gen", env.gen, "translated", "not yet");
  mark("mini-deps", env.deps, "built", "first build");
  mark("mini-gradle", env.gradlew, "copied", "needs setup");
  $("#mini-apk").textContent = env.apk ? basename(env.apk) : "none yet";
  $("#mini-apk-path").textContent = env.apk || "dist/";
  state.apk = env.apk || state.apk;
  renderDevices(env.devices || []);
}

async function loadEnv() {
  const env = await fetch("/api/env").then((r) => r.json());
  applyEnv(env);
  return env;
}

for (const key of ["ndk", "sdk", "jdk", "cmake", "pcrecomp"]) {
  $("#f-" + key).addEventListener("change", () => save({ [key]: fieldValue(key) }));
}
$("#recheck").addEventListener("click", async () => {
  await loadEnv();
  toast("Tools re-checked");
});

/* ------------------------------------------------------------------ build */
const HINTS = {
  installer: "Pick the GOG setup .exe — it is unpacked into work/gog for you.",
  folder: "Pick the folder that holds rf2.exe (for example work/gog/app).",
  translated: "Uses code already translated into build/gen: no translation step.",
};
function setMode(mode) {
  state.mode = mode;
  for (const c of $$(".choice")) c.setAttribute("aria-checked", String(c.dataset.mode === mode));
  const input = $("#sourcePath");
  const keep = saved();
  input.placeholder = mode === "translated" ? "build/gen"
    : mode === "installer" ? "Choose the GOG installer…" : "Choose the folder holding rf2.exe…";
  input.value = (mode === "translated" ? keep.gen : keep.source) || (mode === "translated" ? "build/gen" : "");
  $("#skipDeps").checked = !!keep.skipDeps;
  $("#buildHint").textContent = HINTS[mode];
  save({ mode });
}
for (const c of $$(".choice")) c.addEventListener("click", () => setMode(c.dataset.mode));
$("#sourcePath").addEventListener("change", () => {
  save(state.mode === "translated" ? { gen: $("#sourcePath").value.trim() } : { source: $("#sourcePath").value.trim() });
});
$("#skipDeps").addEventListener("change", () => save({ skipDeps: $("#skipDeps").checked }));

const STEP_RULES = [
  [/checking the tools/i, 0],
  [/unpacking/i, 1],
  [/translating/i, 2],
  [/building SDL2|linking libmain/i, 3],
  [/packaging the APK/i, 4],
];
function stepState(index, cls) {
  const li = $(`.steps li[data-step="${index}"]`);
  if (li) li.className = cls;
}
function resetSteps() { $$(".steps li").forEach((li) => (li.className = "")); }

function appendLine(text) {
  const log = $("#log");
  const span = document.createElement("span");
  let cls = "";
  if (text.startsWith("== ")) { cls = "l-step"; noteStep(text); }
  else if (text.startsWith("$ ")) cls = "l-cmd";
  else if (/\b(error|failed|no such|cannot|missing)\b/i.test(text)) cls = "l-bad";
  else if (/^APK:|^  install:/i.test(text)) cls = "l-good";
  span.className = cls;
  span.textContent = text + "\n";
  log.appendChild(span);
  while (log.childElementCount > 3000) log.removeChild(log.firstChild);
  log.scrollTop = log.scrollHeight;
}
let activeStep = -1;
function noteStep(line) {
  if (/== done/i.test(line)) {
    $$(".steps li").forEach((li, i) => stepState(i, "done"));
    activeStep = 9;
    return;
  }
  for (const [re, index] of STEP_RULES) {
    if (re.test(line)) {
      if (activeStep >= 0 && activeStep < 9) stepState(activeStep, "done");
      stepState(index, "active");
      activeStep = index;
      return;
    }
  }
}

function openDock() {
  document.body.classList.remove("dock-closed");
  $("#dockToggle").setAttribute("aria-expanded", "true");
}
$("#dockToggle").addEventListener("click", () => {
  const closed = document.body.classList.toggle("dock-closed");
  $("#dockToggle").setAttribute("aria-expanded", String(!closed));
});
$("#clearLog").addEventListener("click", () => { $("#log").textContent = ""; });

function jobPill(status, code) {
  const pill = $("#jobPill");
  const map = { running: ["busy", "running"], done: ["good", "done"], error: ["bad", "failed"], idle: ["", "idle"] };
  const [cls, text] = map[status] || ["", status];
  pill.className = "pill small " + cls;
  pill.textContent = text + (status === "error" && code !== null ? ` (${code})` : "");
}

async function post(url, body) {
  const res = await fetch(url, { method: "POST", headers: { "content-type": "application/json" }, body: JSON.stringify(body || {}) });
  const json = await res.json().catch(() => ({}));
  if (!res.ok) throw new Error(json.error || `request failed (${res.status})`);
  return json;
}

function envFromFields() {
  return {
    ndk: fieldValue("ndk"), sdk: fieldValue("sdk"), jdk: fieldValue("jdk"),
    cmake: fieldValue("cmake"), pcrecomp: fieldValue("pcrecomp"),
  };
}

async function build() {
  const source = $("#sourcePath").value.trim();
  if (state.mode !== "translated" && !source) return toast("Choose the game's installer or folder first", true);
  $("#log").textContent = "";
  resetSteps();
  activeStep = -1;
  openDock();
  try {
    await post("/api/build", {
      app: state.mode === "translated" ? "" : source,
      gen: state.mode === "translated" ? source || "build/gen" : "",
      skipDeps: $("#skipDeps").checked,
      skipTranslate: state.mode === "translated",
      env: envFromFields(),
    });
  } catch (e) {
    return toast(e.message, true);
  }
  $("#buildBtn").disabled = true;
  $("#result").hidden = true;
  state.since = 0;
  state.apk = "";
  poll();
}

async function poll() {
  if (state.polling) return;
  state.polling = true;
  const tick = async () => {
    let data;
    try {
      data = await fetch(`/api/log?since=${state.since}`).then((r) => r.json());
    } catch (e) {
      state.polling = false;
      jobPill("error");
      return toast("lost the launcher - is it still running?", true);
    }
    data.lines.forEach(appendLine);
    state.since += data.lines.length;
    jobPill(data.status, data.code);
    if (data.status === "running") {
      setTimeout(tick, 350);
      return;
    }
    state.polling = false;
    $("#buildBtn").disabled = false;
    $("#installBtn").disabled = false;
    $("#pushBtn").disabled = false;
    if (data.status === "done") {
      if (activeStep >= 0 && activeStep < 9) stepState(activeStep, "done");
      if (data.kind === "build" && data.apk) {
        state.apk = data.apk;
        $("#resultPath").textContent = data.apk;
        $("#result").hidden = false;
        toast("APK ready");
        loadEnv();
      } else if (data.kind === "install") toast("Installed");
      else if (data.kind === "push") toast("Game data copied");
    } else {
      if (activeStep >= 0 && activeStep < 9) stepState(activeStep, "failed");
      toast("That step failed - the log says why", true);
    }
  };
  tick();
}

$("#buildBtn").addEventListener("click", build);
$("#resultInstall").addEventListener("click", () => { selectTab(tabs[2]); install(); });
$("#resultCopy").addEventListener("click", async () => {
  try { await navigator.clipboard.writeText($("#resultPath").textContent); toast("Path copied"); }
  catch (e) { toast("Could not copy", true); }
});

/* ---------------------------------------------------------------- install */
function renderDevices(list) {
  const box = $("#devices");
  box.innerHTML = "";
  if (!list.length) {
    box.innerHTML = '<span class="sub">no phone connected — USB debugging on, then accept the prompt</span>';
    return;
  }
  for (const serial of list) {
    const row = document.createElement("div");
    row.className = "device";
    row.innerHTML = `<i class="dot good"></i><span>${serial}</span>`;
    box.appendChild(row);
  }
}
$("#refreshBtn").addEventListener("click", async () => { await loadEnv(); toast("Phone list refreshed"); });

async function install() {
  openDock();
  $("#installBtn").disabled = true;
  try {
    await post("/api/install", { apk: state.apk || "" });
  } catch (e) {
    $("#installBtn").disabled = false;
    return toast(e.message, true);
  }
  state.since = 0;
  poll();
}
$("#installBtn").addEventListener("click", install);

async function pushData() {
  const data = $("#dataPath").value.trim();
  if (!data) return toast("Choose the folder that holds rf2.exe", true);
  openDock();
  $("#pushBtn").disabled = true;
  try {
    await post("/api/push", { data });
  } catch (e) {
    $("#pushBtn").disabled = false;
    return toast(e.message, true);
  }
  state.since = 0;
  poll();
}
$("#pushBtn").addEventListener("click", pushData);
$("#dataPath").addEventListener("change", () => save({ data: $("#dataPath").value.trim() }));
$("#browseData").addEventListener("click", () => openPicker("data"));

/* ----------------------------------------------------------------- picker */
const picker = $("#picker");
function openPicker(target) {
  state.pickTarget = target;
  $("#pickerTitle").textContent = target === "data" ? "Choose the game folder" : "Choose the installer or folder";
  $("#pickerHere").hidden = target !== "data";
  const startPath = target === "data"
    ? ($("#dataPath").value.trim() || state.env?.root || "")
    : ($("#sourcePath").value.trim() || state.env?.root || "");
  picker.showModal();
  loadDir(startPath);
}
async function loadDir(path) {
  const data = await fetch("/api/browse?path=" + encodeURIComponent(path || "")).then((r) => r.json());
  state.pickPath = data.path;
  $("#crumbs").textContent = data.path + (data.error ? " — " + data.error : "");
  const list = $("#listing");
  list.innerHTML = "";
  for (const dir of data.dirs) {
    const b = document.createElement("button");
    b.className = "entry";
    b.innerHTML = `<span class="ico">📁</span><b></b>`;
    b.querySelector("b").textContent = dir.name;
    b.addEventListener("click", () => loadDir(dir.path));
    list.appendChild(b);
  }
  for (const file of data.files) {
    const b = document.createElement("button");
    b.className = "entry";
    b.innerHTML = `<span class="ico">${file.name.toLowerCase().endsWith(".exe") ? "💾" : "📦"}</span><b></b><small></small>`;
    b.querySelector("b").textContent = file.name;
    b.querySelector("small").textContent = (file.size / 1048576).toFixed(1) + " MB";
    b.addEventListener("click", () => choose(file.path));
    list.appendChild(b);
  }
  if (!data.dirs.length && !data.files.length) {
    list.innerHTML = '<p class="sub" style="padding:12px">Nothing here to pick.</p>';
  }
}
function choose(path) {
  picker.close();
  if (state.pickTarget === "data") {
    $("#dataPath").value = path;
    save({ data: path });
  } else if (state.mode === "translated") {
    $("#sourcePath").value = path;
    save({ gen: path });
  } else {
    $("#sourcePath").value = path;
    if (!/\.[eE][xX][eE]$/.test(path)) setMode("folder");
    else setMode("installer");
    $("#sourcePath").value = path;
    save({ source: path });
  }
}
$("#browseBtn").addEventListener("click", () => openPicker("source"));
$("#pickerUp").addEventListener("click", () => {
  const up = state.pickPath.replace(/[\\/][^\\/]*$/, "");
  loadDir(up || state.pickPath);
});
$("#pickerHere").addEventListener("click", () => choose(state.pickPath));
$("#pickerClose").addEventListener("click", () => picker.close());

/* -------------------------------------------------------------------- boot */
(async function boot() {
  const keep = saved();
  setMode(keep.mode || "installer");
  $("#dataPath").value = keep.data || "";
  try {
    await loadEnv();
  } catch (e) {
    $("#envPill").className = "pill bad";
    $("#envPill").textContent = "launcher offline";
  }
})();
