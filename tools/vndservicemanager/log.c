/* SPDX-License-Identifier: Apache-2.0 */
#include "log.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define TAG "vndservicemanager"
#define LOG_ID_MAIN 0

static int logd_fd = -2; /* -2: not tried yet, -1: unavailable */

/* android_log_header_t of logd's datagram protocol */
struct __attribute__((packed)) log_header {
	uint8_t id;
	uint16_t tid;
	uint32_t sec;
	uint32_t nsec;
};

static void send_to_logd(int prio, const char *msg)
{
	struct log_header h;
	struct timespec ts;
	char buf[1280];
	size_t n = 0, tag_len = sizeof(TAG), msg_len = strlen(msg);

	if (logd_fd == -2) {
		struct sockaddr_un sa = { .sun_family = AF_UNIX };

		strcpy(sa.sun_path, "/dev/socket/logdw");
		logd_fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
		if (logd_fd >= 0 && connect(logd_fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
			close(logd_fd);
			logd_fd = -1;
		}
	}
	if (logd_fd < 0)
		return;

	clock_gettime(CLOCK_REALTIME, &ts);
	h.id = LOG_ID_MAIN;
	h.tid = (uint16_t)syscall(SYS_gettid);
	h.sec = (uint32_t)ts.tv_sec;
	h.nsec = (uint32_t)ts.tv_nsec;
	if (sizeof(h) + 1 + tag_len + msg_len + 1 > sizeof(buf))
		msg_len = sizeof(buf) - sizeof(h) - 1 - tag_len - 1;
	memcpy(buf + n, &h, sizeof(h));
	n += sizeof(h);
	buf[n++] = (char)prio;
	memcpy(buf + n, TAG, tag_len); /* includes the NUL */
	n += tag_len;
	memcpy(buf + n, msg, msg_len);
	n += msg_len;
	buf[n++] = '\0';
	(void)!send(logd_fd, buf, n, MSG_DONTWAIT);
}

void vndsm_log(int prio, const char *fmt, ...)
{
	char msg[1000];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(msg, sizeof(msg), fmt, ap);
	va_end(ap);
	send_to_logd(prio, msg);
	if (getenv("VNDSM_LOG_STDERR"))
		fprintf(stderr, "%s: %s\n", TAG, msg);
}
