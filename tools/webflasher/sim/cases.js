// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE.

/** Operates the page with the simulated board through all cases. Runs in the browser at /_sim/cases.html, with ?de or ?en only in this language. tools/webflasher/test_webflasher.py starts it. */

import { TEXTS, text } from "./texts.js";

const LANGUAGES = location.search ? [location.search.slice(1)] : ["de", "en"];
const TIME = 100; // duration of a simulated write in ms
const LIMIT = 15000;
const WIDTHS = [320, 390, 800]; // of the page in pixels, the last one stays
const FINGER = 44; // smallest height of a button or a choice in pixels
const VIEWS = ["start", "busy", "found", "done", "failed"];
const frame = document.getElementById("page");
const manifest = await (await fetch("firmware/manifest.json")).json();
const files = await Promise.all(manifest.files.map(async (file) => ({ ...file, data: new Uint8Array(await (await fetch(`firmware/${file.path}`)).arrayBuffer()) })));
const [bootloader, table, program, selection] = files;

const wait = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
const el = (id) => frame.contentDocument.getElementById(id);
const view = () => VIEWS.filter((name) => !el(name).hidden).join("+");

function check(condition, message) {
  if (!condition) throw new Error(message);
}

function same(a, b) {
  return a.length === b.length && a.every((byte, i) => byte === b[i]);
}

async function until(names) {
  const begin = Date.now();
  while (!names.includes(view())) {
    check(Date.now() - begin < LIMIT, `stays in the view ${view()}`);
    await wait(10);
  }
  checkTexts();
  checkLayout();
  return view();
}

/** Nothing may be wider than the page, and everything that can be operated must be high enough for a finger. */
function checkLayout() {
  for (const width of WIDTHS) {
    frame.width = width;
    const page = frame.contentDocument.documentElement;
    check(page.scrollWidth <= page.clientWidth, `page is wider than ${width} pixels in the view ${view()}`);
    for (const element of frame.contentDocument.querySelectorAll("button, select, summary, #confirmBox")) {
      check(element.getClientRects().length === 0 || element.getBoundingClientRect().height >= FINGER, `${element.id || element.tagName} is too low`);
    }
  }
}

/** Every text on the page must be the one of the chosen language, without gaps and open placeholders. */
function checkTexts() {
  const language = el("language").value;
  check(frame.contentDocument.documentElement.lang === language, "language of the document");
  for (const element of frame.contentDocument.querySelectorAll("[data-i18n]")) {
    const { i18n: key, values } = element.dataset;
    check(key in TEXTS[language], `text ${key} is missing`);
    check(element.textContent === text(language, key, JSON.parse(values || "{}")), `text ${key} is not in ${language}`);
    check(!/[{}]/.test(element.textContent), `open placeholder in ${key}`);
  }
}

function switchLanguage(language) {
  el("language").value = language;
  el("language").dispatchEvent(new Event("change"));
  checkTexts();
  checkLayout();
}

/** Loads the page in the language and waits until it is ready for operation. */
async function load(query, language) {
  localStorage.setItem("cyd-radio.language", language);
  await new Promise((resolve) => {
    frame.addEventListener("load", resolve, { once: true });
    frame.src = `/_sim/?time=${TIME}&${query}`;
  });
  const begin = Date.now();
  while (el("firmware").dataset.i18n !== "start.firmware") {
    check(Date.now() - begin < LIMIT, "firmware is not found");
    await wait(10);
  }
  check(el("language").value === language, "stored language");
  checkTexts();
}

/** Confirms the plan and waits for the end. */
async function install() {
  if (el("plan").dataset.i18n === "found.first") {
    check(el("install").disabled, "first installation possible without confirmation");
    el("confirm").click();
  } else {
    check(el("confirmBox").hidden, "update asks for permission to delete");
  }
  check(!el("install").disabled, "installation is locked");
  el("install").click();
  return until(["done", "failed"]);
}

// Expected content of the flash
const { flashSize } = manifest;
const end = (part) => part.address + Math.ceil(part.size / 0x1000) * 0x1000;
const states = {
  unchanged: (mock) => mock.before,
  updated: (mock) => {
    const flash = mock.before.slice();
    flash.fill(0xff, program.address, end(program));
    flash.set(program.data, program.address);
    flash.set(selection.data, selection.address);
    return flash;
  },
  installed: (mock) => {
    const flash = states.updated(mock);
    for (const area of manifest.erase) flash.fill(0xff, area.address, area.address + area.size);
    for (const part of [bootloader, table]) {
      flash.fill(0xff, part.address, end(part));
      flash.set(part.data, part.address);
    }
    return flash;
  },
};

/**
 * One case. plan: expected view of the board. cancel: cancel there. error: expected message. written: whether writing had begun at the error. otherSize: the warning about the size of the flash is expected. retry: the second attempt must succeed with the same plan. state: expected content of the flash at the end.
 */
const CASES = [
  { name: "Update", query: "board=update", plan: "update", state: "updated" },
  { name: "Erstinstallation über fremdem Programm", query: "board=first", plan: "first", state: "installed" },
  { name: "Erstinstallation auf leerem Board", query: "board=blank", plan: "first", state: "installed" },
  { name: "Update abgebrochen", query: "board=update", plan: "update", cancel: true, state: "unchanged" },
  { name: "Erstinstallation abgebrochen", query: "board=first", plan: "first", cancel: true, state: "unchanged" },
  { name: "Falscher Chip", query: "chip=ESP32-S3", error: "error.chip", state: "unchanged" },
  { name: "Erstinstallation auf Board mit 16 MB", query: "board=first&flash=16", plan: "first", otherSize: true, state: "installed" },
  { name: "2 MB Flash", query: "board=blank&flash=2", error: "error.flashSmall", state: "unchanged" },
  { name: "Flashgröße nicht lesbar", query: "flash=unknown", error: "error.flashUnknown", state: "unchanged" },
  { name: "Kein Anschluss gewählt", query: "fail=noport", error: "error.noPort", retry: "update", state: "updated" },
  { name: "Board antwortet nicht", query: "fail=noanswer", error: "error.noAnswer", retry: "update", state: "updated" },
  { name: "Störung beim Lesen der Partitionstabelle", query: "fail=noise", error: "error.noAnswer", retry: "update", state: "updated" },
];
for (const board of ["update", "first"]) {
  const title = board === "update" ? "Update" : "Erstinstallation";
  const state = board === "update" ? "updated" : "installed";
  for (const [fail, name, error, written] of [
    ["download", "Firmware fehlt auf dem Server", "error.download", false],
    ["damaged", "Firmware kommt beschädigt an", "error.damaged", false],
    ["write", "Schreiben bricht ab", "error.write", true],
    ["unplugged", "Kabel gezogen", "error.unplugged", true],
    ["verify", "Vergleich scheitert", "error.verify", true],
  ]) CASES.push({ name: `${title}: ${name}`, query: `board=${board}&fail=${fail}`, plan: board, error, written, retry: board, state });
}

async function runCase({ query, plan, cancel, error, written = false, otherSize = false, retry, state }, language) {
  await load(query, language);
  const other = language === "de" ? "en" : "de";
  el("connect").click();
  let now = await until(["found", "failed"]);
  const { mock } = frame.contentWindow;
  if (plan) {
    check(now === "found" && el("plan").dataset.i18n === `found.${plan}`, `plan ${el("plan").dataset.i18n} in ${now}`);
    check(el("firstNote").hidden === (plan === "update") && el("sizeNote").hidden === !otherSize, "notes about the board");
    switchLanguage(other);
    switchLanguage(language);
    if (cancel) {
      el("cancel").click();
      await until(["start"]);
    } else {
      now = await install();
    }
  }
  if (error) {
    check(now === "failed" && el("errorText").dataset.i18n === error, `message ${el("errorText").dataset.i18n} in ${now}`);
    check(written || same(mock.flash, mock.before), "flash changed before the error");
    check(el("errorNote").hidden === (written && plan === "first"), "note below the message");
    if (!el("errorNote").hidden) check(el("errorNote").dataset.i18n === (written ? "error.kept" : "error.unchanged"), "text of the note");
    if (mock.calls.includes("close")) check(mock.calls.includes("restart") !== written, "restart after the error");
    switchLanguage(other);
    switchLanguage(language);
  }
  if (retry) {
    el("retry").click();
    check((await until(["found", "failed"])) === "found" && el("plan").dataset.i18n === `found.${retry}`, "second attempt has another plan");
    now = await install();
  }
  if (retry || (plan && !cancel && !error)) check(now === "done" && el("doneText").dataset.i18n === `done.${retry ?? plan}`, `end in ${now}`);
  check(mock.flash.length === flashSize && same(mock.flash, states[state](mock)), `flash is not ${state}`);
  checkOrder(mock.calls, state);
  const connected = mock.calls.filter((call) => call.startsWith("md5") || call.startsWith("write") || call === "restart").length > 0;
  check(!connected || mock.calls.at(-1) === "close", "port not released");
}

/** Every attempt writes the expected parts in this order, one that broke off only the first of them. */
function checkOrder(calls, state) {
  const expected = { unchanged: [], updated: [program, selection], installed: [...manifest.erase, bootloader, program, selection, table] }[state].map((part) => `write ${part.address.toString(16)}`);
  const attempts = calls.join().split("connect").map((attempt) => attempt.split(",").filter((call) => call.startsWith("write")));
  for (const attempt of attempts) check(attempt.join() === expected.slice(0, attempt.length).join(), `order of writing: ${attempt}`);
  check(attempts.at(-1).length === expected.length, `parts written: ${attempts.at(-1)}`);
}

async function runHint(hint, language) {
  await load(`hint=${hint}`, language);
  check(el("connect").disabled && !el("browser").hidden && el("browser").dataset.i18n === `browser.${hint}`, "hint for the browser");
}

const results = [];
async function record(name, job) {
  let error = null;
  try {
    await job();
  } catch (problem) {
    error = problem.message;
  }
  results.push({ name, error });
  const line = document.createElement("li");
  line.textContent = `${name}: ${error ?? "ok"}`;
  document.getElementById("list").append(line);
}

await record("Beide Sprachen haben dieselben Schlüssel und Platzhalter", async () => {
  check(Object.keys(TEXTS.de).join() === Object.keys(TEXTS.en).join(), "different keys");
  const marks = (value) => (value.match(/\{\w+\}/g) ?? []).sort().join();
  for (const key in TEXTS.de) check(marks(TEXTS.de[key]) === marks(TEXTS.en[key]), `placeholders of ${key}`);
});
for (const language of LANGUAGES) {
  for (const entry of CASES) await record(`${language}: ${entry.name}`, () => runCase(entry, language));
  await record(`${language}: Browser ohne Zugriff auf Anschlüsse`, () => runHint("missing", language));
  await record(`${language}: Handy oder Tablet`, () => runHint("mobile", language));
}
const failed = results.filter((result) => result.error).length;
document.getElementById("result").textContent = `${results.length} cases, ${failed} failed`;
document.title = `Web flasher: ${failed ? "FAILED" : "ok"}`;
await fetch(`/_sim/result${location.search}`, { method: "POST", body: JSON.stringify(results) });
