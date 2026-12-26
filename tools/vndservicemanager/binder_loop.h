/* SPDX-License-Identifier: Apache-2.0 */
#ifndef VNDSM_BINDER_LOOP_H
#define VNDSM_BINDER_LOOP_H

/* Opens the binder device, becomes its context manager and serves requests. Returns only on
 * a fatal error (the return value is the exit code). */
int vndsm_run(const char *device);

#endif
