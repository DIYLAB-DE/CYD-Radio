// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE.

/** Entry point of the page: connects the interface with the real board. The simulation replaces only this file. */

import { browserHint, connectDevice } from "./device.js";
import { start } from "./flasher.js";

start({ browserHint, connectDevice });
