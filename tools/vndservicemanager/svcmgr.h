/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Service registry behind /dev/vndbinder: the android.os.IServiceManager protocol of Android 11
 * without any SELinux check. It never touches the binder driver itself, it talks to it through
 * the transport callbacks, which keeps it testable on a PC.
 */
#ifndef VNDSM_SVCMGR_H
#define VNDSM_SVCMGR_H

#include <stddef.h>
#include <stdint.h>

#include "parcel.h"

#define VNDSM_MAX_SERVICES 4096

struct vndsm_transport {
	void *ctx;
	/* keep a handle alive (BC_INCREFS + BC_ACQUIRE) and let it go again */
	void (*acquire)(void *ctx, uint32_t handle);
	void (*release)(void *ctx, uint32_t handle);
	/* BC_REQUEST_DEATH_NOTIFICATION / BC_CLEAR_DEATH_NOTIFICATION */
	void (*watch_death)(void *ctx, uint32_t handle, uint64_t cookie);
	void (*unwatch_death)(void *ctx, uint32_t handle, uint64_t cookie);
	/* fire-and-forget transaction to a handle */
	void (*send_oneway)(void *ctx, uint32_t handle, uint32_t code, const struct wparcel *data);
};

struct vndsm_txn {
	uint32_t code;
	uint32_t uid;
	int32_t pid;
	const void *data;
	size_t data_size;
	const uint64_t *offsets;
	size_t noffsets;
};

enum vndsm_reply_kind {
	VNDSM_REPLY,  /* answer with the parcel in .reply */
	VNDSM_STATUS, /* answer with a bare status_t (TF_STATUS_CODE) in .status */
};

struct vndsm_result {
	enum vndsm_reply_kind kind;
	int32_t status;
	struct wparcel reply;
};

struct vndsm_service {
	char name[VNDSM_NAME_MAX + 1];
	uint32_t handle;
	int32_t dump_priority;
	int32_t allow_isolated;
	int32_t stability; /* handed back to clients as the registering process declared it */
	int32_t debug_pid;
};

struct vndsm_callback {
	char name[VNDSM_NAME_MAX + 1];
	uint32_t handle;
	uint32_t header;
};

struct vndsm_ref {
	uint32_t handle;
	unsigned count;
	uint64_t cookie; /* death watch cookie: generation << 32 | handle, so a stale one is recognised */
};

/* A oneway notification waiting to be sent once the reply to the current request is out. */
struct vndsm_pending {
	uint32_t handle;
	uint32_t code;
	struct wparcel data;
};

struct vndsm {
	struct vndsm_transport tp;
	struct vndsm_service *svc;
	size_t nsvc, csvc;
	struct vndsm_callback *cb;
	size_t ncb, ccb;
	struct vndsm_ref *ref;
	size_t nref, cref;
	struct vndsm_pending *pend;
	size_t npend, cpend;
	uint32_t generation;
};

void vndsm_init(struct vndsm *sm, const struct vndsm_transport *tp);
void vndsm_destroy(struct vndsm *sm);
/* Handles one transaction. res->reply is owned by the caller (wp_free it). */
void vndsm_transact(struct vndsm *sm, const struct vndsm_txn *t, struct vndsm_result *res);
/* Sends the notifications queued by vndsm_transact. Call it after the reply has been written: a
 * failed oneway transaction makes the driver ignore the next commands until it is read. */
void vndsm_flush(struct vndsm *sm);
/* A watched handle died (BR_DEAD_BINDER); cookie is the value given to watch_death. */
void vndsm_on_death(struct vndsm *sm, uint64_t cookie);

#endif
