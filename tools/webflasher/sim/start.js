// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE.

/** Entry point of the simulation: the local server delivers this file as /_sim/start.js instead of webflasher/start.js. Page, sequence and firmware are the real ones, only the board is simulated. */

import { start } from "./flasher.js";
import { createMock } from "./mock.js";

const params = new URLSearchParams(location.search);
if (params.has("picture")) {
  // For tools/webflasher/pictures.py: takes the language from the address, stays without the banner and connects by itself unless the start is wanted. The start is shown down to the button, the board found alone.
  const [language, view] = params.get("picture").split("-");
  localStorage.setItem("cyd-radio.language", language);
  await start(createMock(params));
  if (view === "start") {
    for (const element of document.querySelectorAll("#action ~ *")) element.hidden = true;
  } else {
    document.getElementById("connect").click();
    while (document.getElementById("found").hidden) await new Promise((resolve) => setTimeout(resolve, 10));
    for (const element of document.querySelectorAll("main > :not(#action)")) element.hidden = true;
  }
} else {
  showBanner();
  start(createMock(params));
}

function showBanner() {
  const banner = document.createElement("p");
  banner.id = "simulation";
  banner.textContent = "SIMULATION: no board is accessed and nothing is transferred.";
  banner.style.cssText = "position: sticky; top: 0; margin: 0; padding: 10px; background: #b00020; color: #fff; font-weight: bold; text-align: center";
  document.body.prepend(banner);
}
