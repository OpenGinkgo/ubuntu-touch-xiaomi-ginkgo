/* SPDX-License-Identifier: Apache-2.0 */
/* The kernel's binder.h uses pid_t and uid_t without including <sys/types.h> on some
 * linux-libc-dev versions (seen on the GitHub runner), so include it first. */
#ifndef VNDSM_BINDER_UAPI_H
#define VNDSM_BINDER_UAPI_H

#include <stdint.h>
#include <sys/ioctl.h>
#include <sys/types.h>

#include <linux/android/binder.h>

#endif
