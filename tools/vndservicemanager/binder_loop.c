/* SPDX-License-Identifier: Apache-2.0 */
/*
 * The binder driver side: becomes context manager of the device, reads BR_* commands and turns
 * them into calls on the registry in svcmgr.c.
 */
#include "binder_loop.h"

#include <errno.h>
#include <fcntl.h>
#include "binder_uapi.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "log.h"
#include "svcmgr.h"

#define MAP_SIZE ((size_t)1024 * 1024 - 2 * 4096)
#define READ_BUF_WORDS (8 * 1024)

static int trace; /* VNDSM_TRACE set: log every request and reply with a hex dump */

static void hex(char *out, size_t outsz, const void *data, size_t len)
{
	const uint8_t *p = data;
	size_t n = len > 96 ? 96 : len, o = 0;

	for (size_t i = 0; i < n && o + 3 < outsz; i++)
		o += (size_t)snprintf(out + o, outsz - o, "%02x%s", p[i], (i % 4 == 3) ? " " : "");
	if (len > n && o + 4 < outsz)
		snprintf(out + o, outsz - o, "...");
	else if (o < outsz)
		out[o] = '\0';
}

struct driver {
	int fd;
	struct vndsm sm;
};

/* Writes BC_* commands without reading. */
static void bc_write(struct driver *d, const void *buf, size_t len)
{
	struct binder_write_read bwr;
	size_t done = 0;

	while (done < len) {
		memset(&bwr, 0, sizeof(bwr));
		bwr.write_size = len - done;
		bwr.write_buffer = (binder_uintptr_t)(uintptr_t)((const uint8_t *)buf + done);
		if (ioctl(d->fd, BINDER_WRITE_READ, &bwr) < 0) {
			if (errno == EINTR)
				continue;
			vndsm_log(VNDSM_LOG_ERROR, "BINDER_WRITE_READ (write): %s", strerror(errno));
			return;
		}
		if (bwr.write_consumed == 0) {
			vndsm_log(VNDSM_LOG_ERROR, "driver consumed none of %zu command bytes", len - done);
			return;
		}
		done += bwr.write_consumed;
	}
}

static void tp_acquire(void *ctx, uint32_t handle)
{
	struct {
		uint32_t incref, h1, acquire, h2;
	} cmd = { BC_INCREFS, handle, BC_ACQUIRE, handle };

	bc_write(ctx, &cmd, sizeof(cmd));
}

static void tp_release(void *ctx, uint32_t handle)
{
	struct {
		uint32_t release, h1, decref, h2;
	} cmd = { BC_RELEASE, handle, BC_DECREFS, handle };

	bc_write(ctx, &cmd, sizeof(cmd));
}

static void death_cmd(void *ctx, uint32_t code, uint32_t handle, uint64_t cookie)
{
	struct __attribute__((packed)) {
		uint32_t cmd;
		struct binder_handle_cookie hc;
	} cmd = { code, { handle, cookie } };

	bc_write(ctx, &cmd, sizeof(cmd));
}

static void tp_watch_death(void *ctx, uint32_t handle, uint64_t cookie)
{
	death_cmd(ctx, BC_REQUEST_DEATH_NOTIFICATION, handle, cookie);
}

static void tp_unwatch_death(void *ctx, uint32_t handle, uint64_t cookie)
{
	death_cmd(ctx, BC_CLEAR_DEATH_NOTIFICATION, handle, cookie);
}

static void tp_send_oneway(void *ctx, uint32_t handle, uint32_t code, const struct wparcel *p)
{
	struct __attribute__((packed)) {
		uint32_t cmd;
		struct binder_transaction_data tr;
	} cmd;

	memset(&cmd, 0, sizeof(cmd));
	cmd.cmd = BC_TRANSACTION;
	cmd.tr.target.handle = handle;
	cmd.tr.code = code;
	cmd.tr.flags = TF_ONE_WAY;
	cmd.tr.data_size = p->size;
	cmd.tr.offsets_size = p->noffs * sizeof(binder_size_t);
	cmd.tr.data.ptr.buffer = (binder_uintptr_t)(uintptr_t)p->data;
	cmd.tr.data.ptr.offsets = (binder_uintptr_t)(uintptr_t)p->offs;
	bc_write(ctx, &cmd, sizeof(cmd));
}

static void free_buffer(struct driver *d, binder_uintptr_t buffer)
{
	struct __attribute__((packed)) {
		uint32_t cmd;
		binder_uintptr_t buffer;
	} cmd = { BC_FREE_BUFFER, buffer };

	bc_write(d, &cmd, sizeof(cmd));
}

/* Frees the request buffer and, for synchronous requests, answers in the same write. */
static void answer(struct driver *d, const struct binder_transaction_data *req, const struct vndsm_result *res)
{
	struct __attribute__((packed)) {
		uint32_t cmd_free;
		binder_uintptr_t buffer;
		uint32_t cmd_reply;
		struct binder_transaction_data tr;
	} cmd;

	if (req->flags & TF_ONE_WAY) {
		free_buffer(d, req->data.ptr.buffer);
		return;
	}
	memset(&cmd, 0, sizeof(cmd));
	cmd.cmd_free = BC_FREE_BUFFER;
	cmd.buffer = req->data.ptr.buffer;
	cmd.cmd_reply = BC_REPLY;
	if (res->kind == VNDSM_STATUS) {
		int32_t status = res->status;

		cmd.tr.flags = TF_STATUS_CODE;
		cmd.tr.data_size = sizeof(status);
		cmd.tr.data.ptr.buffer = (binder_uintptr_t)(uintptr_t)&status;
		bc_write(d, &cmd, sizeof(cmd)); /* status is still in scope: the write is synchronous */
		return;
	}
	cmd.tr.data_size = res->reply.size;
	cmd.tr.offsets_size = res->reply.noffs * sizeof(binder_size_t);
	cmd.tr.data.ptr.buffer = (binder_uintptr_t)(uintptr_t)res->reply.data;
	cmd.tr.data.ptr.offsets = (binder_uintptr_t)(uintptr_t)res->reply.offs;
	bc_write(d, &cmd, sizeof(cmd));
}

static void handle_transaction(struct driver *d, const struct binder_transaction_data *tr)
{
	struct vndsm_txn t = {
		.code = tr->code,
		.uid = tr->sender_euid,
		.pid = tr->sender_pid,
		.data = (const void *)(uintptr_t)tr->data.ptr.buffer,
		.data_size = tr->data_size,
		.offsets = (const uint64_t *)(uintptr_t)tr->data.ptr.offsets,
		.noffsets = tr->offsets_size / sizeof(binder_size_t),
	};
	struct vndsm_result res;

	if (tr->target.ptr != 0) {
		/* we never export a binder object of our own; just let the sender go */
		struct vndsm_result bad = { .kind = VNDSM_STATUS, .status = -EBADMSG };

		answer(d, tr, &bad);
		return;
	}
	if (trace) {
		char h[400];

		hex(h, sizeof(h), t.data, t.data_size);
		vndsm_log(VNDSM_LOG_DEBUG, "txn code=%u uid=%u pid=%d flags=0x%x size=%zu offs=%zu data=%s", t.code,
			  t.uid, t.pid, tr->flags, t.data_size, t.noffsets, h);
	}
	vndsm_transact(&d->sm, &t, &res);
	if (trace) {
		char h[400];

		if (res.kind == VNDSM_STATUS) {
			vndsm_log(VNDSM_LOG_DEBUG, "  -> status %d", res.status);
		} else {
			hex(h, sizeof(h), res.reply.data, res.reply.size);
			vndsm_log(VNDSM_LOG_DEBUG, "  -> reply size=%zu offs=%zu(@%llu) data=%s", res.reply.size,
				  res.reply.noffs, res.reply.noffs ? (unsigned long long)res.reply.offs[0] : 0ULL, h);
		}
	}
	answer(d, tr, &res);
	vndsm_flush(&d->sm); /* only now: a failed oneway would block the commands written after it */
	wp_free(&res.reply);
}

/* Walks one buffer of BR_* commands. */
static void parse(struct driver *d, const uint8_t *p, size_t len)
{
	const uint8_t *end = p + len;

	while (end - p >= (ptrdiff_t)sizeof(uint32_t)) {
		uint32_t cmd;
		size_t size;

		memcpy(&cmd, p, sizeof(cmd));
		p += sizeof(cmd);
		size = _IOC_SIZE(cmd);
		if ((size_t)(end - p) < size) {
			vndsm_log(VNDSM_LOG_ERROR, "truncated command 0x%08x", cmd);
			return;
		}
		switch (cmd) {
		case BR_TRANSACTION: {
			struct binder_transaction_data tr;

			memcpy(&tr, p, sizeof(tr));
			handle_transaction(d, &tr);
			break;
		}
		case BR_DEAD_BINDER: {
			binder_uintptr_t cookie;
			struct __attribute__((packed)) {
				uint32_t cmd;
				binder_uintptr_t cookie;
			} done = { BC_DEAD_BINDER_DONE, 0 };

			memcpy(&cookie, p, sizeof(cookie));
			done.cookie = cookie;
			/* acknowledge first: releasing the handle afterwards frees the death record */
			bc_write(d, &done, sizeof(done));
			vndsm_on_death(&d->sm, cookie);
			break;
		}
		case BR_ERROR: {
			int32_t err;

			memcpy(&err, p, sizeof(err));
			vndsm_log(VNDSM_LOG_ERROR, "BR_ERROR %d", err);
			break;
		}
		case BR_FAILED_REPLY:
		case BR_DEAD_REPLY:
			vndsm_log(VNDSM_LOG_WARN, "reply or callback transaction failed (0x%08x)", cmd);
			break;
		default: /* NOOP, TRANSACTION_COMPLETE, INCREFS & co, SPAWN_LOOPER, ...: nothing to do */
			break;
		}
		p += size;
	}
}

int vndsm_run(const char *device)
{
	static uint32_t readbuf[READ_BUF_WORDS];
	struct driver d = { 0 };
	struct vndsm_transport tp = {
		.ctx = &d,
		.acquire = tp_acquire,
		.release = tp_release,
		.watch_death = tp_watch_death,
		.unwatch_death = tp_unwatch_death,
		.send_oneway = tp_send_oneway,
	};
	struct binder_version version = { 0 };
	struct flat_binder_object mgr;
	uint32_t max_threads = 0;
	uint32_t enter = BC_ENTER_LOOPER;

	trace = getenv("VNDSM_TRACE") != NULL;
	d.fd = open(device, O_RDWR | O_CLOEXEC);
	if (d.fd < 0) {
		vndsm_log(VNDSM_LOG_ERROR, "cannot open %s: %s", device, strerror(errno));
		return 1;
	}
	if (ioctl(d.fd, BINDER_VERSION, &version) < 0 || version.protocol_version != BINDER_CURRENT_PROTOCOL_VERSION) {
		vndsm_log(VNDSM_LOG_ERROR, "binder protocol version %d, expected %d", version.protocol_version,
			  BINDER_CURRENT_PROTOCOL_VERSION);
		return 1;
	}
	if (mmap(NULL, MAP_SIZE, PROT_READ, MAP_PRIVATE | MAP_NORESERVE, d.fd, 0) == MAP_FAILED) {
		vndsm_log(VNDSM_LOG_ERROR, "mmap %s: %s", device, strerror(errno));
		return 1;
	}
	ioctl(d.fd, BINDER_SET_MAX_THREADS, &max_threads);

	memset(&mgr, 0, sizeof(mgr));
	mgr.flags = FLAT_BINDER_FLAG_ACCEPTS_FDS;
	if (ioctl(d.fd, BINDER_SET_CONTEXT_MGR_EXT, &mgr) < 0 && ioctl(d.fd, BINDER_SET_CONTEXT_MGR, 0) < 0) {
		vndsm_log(VNDSM_LOG_ERROR, "cannot become the context manager of %s: %s", device, strerror(errno));
		return 1;
	}

	vndsm_init(&d.sm, &tp);
	bc_write(&d, &enter, sizeof(enter));
	vndsm_log(VNDSM_LOG_INFO, "context manager of %s, no SELinux checks", device);

	for (;;) {
		struct binder_write_read bwr;

		memset(&bwr, 0, sizeof(bwr));
		bwr.read_size = sizeof(readbuf);
		bwr.read_buffer = (binder_uintptr_t)(uintptr_t)readbuf;
		if (ioctl(d.fd, BINDER_WRITE_READ, &bwr) < 0) {
			if (errno == EINTR)
				continue;
			vndsm_log(VNDSM_LOG_ERROR, "BINDER_WRITE_READ: %s", strerror(errno));
			return 1;
		}
		parse(&d, (const uint8_t *)readbuf, bwr.read_consumed);
	}
}
