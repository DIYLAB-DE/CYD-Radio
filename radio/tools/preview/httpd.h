// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE.

#ifndef HTTPD_H
#define HTTPD_H

/**
 * @brief Waits for requests and answers those that have arrived
 * @param ms Longest waiting time
 *
 * The server listens on 127.0.0.1, the environment variable CYD_PORT selects the port.
 */
void httpd_host_serve(int ms);

#endif // HTTPD_H
