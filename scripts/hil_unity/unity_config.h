/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Unity configuration of the env "hil". The ESP32 frameworks define UNITY_INCLUDE_CONFIG_H and
 * ship their own unity_config.h (output via their console); scripts/hil_sources.py puts this
 * directory first in the include path, so Unity uses this file instead.
 */
#ifndef HIL_UNITY_CONFIG_H
#define HIL_UNITY_CONFIG_H

#ifdef __cplusplus
extern "C" {
#endif
void hil_putc(int c);
#ifdef __cplusplus
}
#endif

#define UNITY_INCLUDE_DOUBLE
#define UNITY_OUTPUT_CHAR(a) hil_putc(a)

#endif /* HIL_UNITY_CONFIG_H */
