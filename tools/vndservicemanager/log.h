/* SPDX-License-Identifier: Apache-2.0 */
#ifndef VNDSM_LOG_H
#define VNDSM_LOG_H

enum { VNDSM_LOG_ERROR = 6, VNDSM_LOG_WARN = 5, VNDSM_LOG_INFO = 4, VNDSM_LOG_DEBUG = 3 };

/* Android logcat (tag "vndservicemanager") through the logd socket, plus stderr when
 * VNDSM_LOG_STDERR is set. Silent if neither is reachable. */
void vndsm_log(int prio, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

#endif
