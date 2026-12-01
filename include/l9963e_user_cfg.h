/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Compile-time options of the L9963E library for this project
 * (activated in platformio.ini with -DL9963E_USER_CFG_FILE=\"l9963e_user_cfg.h\").
 * Every option is optional; defaults: l9963e-lib include/l9963e/l9963e_cfg.h.
 */
#ifndef L9963E_USER_CFG_H
#define L9963E_USER_CFG_H

/* Number of devices the handle can hold (1..31). Smaller = less RAM. */
#define L9963E_MAX_DEVICES (8u)

/* Register names/metadata in flash (dumps, read-only write protection). */
/* #define L9963E_ENABLE_REG_META (1) */

/* Allow NVM erase/program. Leave 0 unless you really re-trim devices. */
/* #define L9963E_ENABLE_NVM_WRITE (0) */

#endif /* L9963E_USER_CFG_H */
