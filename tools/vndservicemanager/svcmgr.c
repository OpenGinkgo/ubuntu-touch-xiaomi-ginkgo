/* SPDX-License-Identifier: Apache-2.0 */
#include "svcmgr.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "log.h"

#define IFACE_SERVICE_MANAGER "android.os.IServiceManager"
#define IFACE_SERVICE_CALLBACK "android.os.IServiceCallback"

#define B_PACK_CHARS(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))
#define HEADER_VENDOR B_PACK_CHARS('V', 'N', 'D', 'R')
#define PING_TRANSACTION B_PACK_CHARS('_', 'P', 'N', 'G')
#define INTERFACE_TRANSACTION B_PACK_CHARS('_', 'N', 'T', 'F')

/* Transaction codes of IServiceManager.aidl (Android 11 and later, append-only) */
enum {
	GET_SERVICE = 1,
	CHECK_SERVICE,
	ADD_SERVICE,
	LIST_SERVICES,
	REGISTER_FOR_NOTIFICATIONS,
	UNREGISTER_FOR_NOTIFICATIONS,
	IS_DECLARED,
	GET_DECLARED_INSTANCES,
	UPDATABLE_VIA_APEX,
	GET_CONNECTION_INFO,
	REGISTER_CLIENT_CALLBACK,
	TRY_UNREGISTER_SERVICE,
	GET_SERVICE_DEBUG_INFO,
};
#define ON_REGISTRATION 1 /* IServiceCallback.onRegistration */

/* android.os.Status exception codes */
#define EX_SECURITY (-1)
#define EX_ILLEGAL_ARGUMENT (-3)
#define EX_NULL_POINTER (-4)
#define EX_ILLEGAL_STATE (-5)
#define EX_UNSUPPORTED_OPERATION (-7)

#define AID_APP 10000
#define AID_USER_OFFSET 100000

#define STATUS_UNKNOWN_TRANSACTION (-EBADMSG)
#define STATUS_BAD_VALUE (-EINVAL)
#define STATUS_PERMISSION_DENIED (-EPERM)

/* ---- small helpers ---- */

static bool valid_name(const char *n)
{
	size_t len = strlen(n);

	if (len == 0 || len > VNDSM_NAME_MAX)
		return false;
	for (; *n; n++) {
		char c = *n;

		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
		    c == '_' || c == '-' || c == '.' || c == '/')
			continue;
		return false;
	}
	return true;
}

static void *grow(void *arr, size_t n, size_t *cap, size_t elem)
{
	if (n < *cap)
		return arr;
	size_t ncap = *cap ? *cap * 2 : 16;
	void *p = realloc(arr, ncap * elem);

	if (!p)
		return NULL;
	*cap = ncap;
	return p;
}

static void reply_ok(struct vndsm_result *res)
{
	res->kind = VNDSM_REPLY;
	wp_init(&res->reply);
	wp_i32(&res->reply, 0); /* android.os.Status: EX_NONE */
}

static void reply_exception(struct vndsm_result *res, int32_t ex, const char *msg)
{
	res->kind = VNDSM_REPLY;
	wp_init(&res->reply);
	wp_i32(&res->reply, ex);
	wp_string16(&res->reply, msg);
	wp_i32(&res->reply, 0); /* empty remote stack trace header */
}

static void reply_status(struct vndsm_result *res, int32_t status)
{
	res->kind = VNDSM_STATUS;
	res->status = status;
	wp_init(&res->reply);
}

/* ---- handle references (one acquire and one death watch per handle) ---- */

static struct vndsm_ref *ref_find(struct vndsm *sm, uint32_t handle)
{
	for (size_t i = 0; i < sm->nref; i++)
		if (sm->ref[i].handle == handle)
			return &sm->ref[i];
	return NULL;
}

static bool ref_get(struct vndsm *sm, uint32_t handle)
{
	struct vndsm_ref *r = ref_find(sm, handle);

	if (r) {
		r->count++;
		return true;
	}
	struct vndsm_ref *a = grow(sm->ref, sm->nref, &sm->cref, sizeof(*sm->ref));

	if (!a)
		return false;
	sm->ref = a;
	uint64_t cookie = ((uint64_t)++sm->generation << 32) | handle;

	sm->ref[sm->nref++] = (struct vndsm_ref){ .handle = handle, .count = 1, .cookie = cookie };
	sm->tp.acquire(sm->tp.ctx, handle);
	sm->tp.watch_death(sm->tp.ctx, handle, cookie);
	return true;
}

static void ref_put(struct vndsm *sm, uint32_t handle)
{
	struct vndsm_ref *r = ref_find(sm, handle);

	if (!r)
		return;
	if (--r->count > 0)
		return;
	sm->tp.unwatch_death(sm->tp.ctx, handle, r->cookie);
	sm->tp.release(sm->tp.ctx, handle);
	*r = sm->ref[--sm->nref];
}

/* ---- registry ---- */

static struct vndsm_service *svc_find(struct vndsm *sm, const char *name)
{
	for (size_t i = 0; i < sm->nsvc; i++)
		if (strcmp(sm->svc[i].name, name) == 0)
			return &sm->svc[i];
	return NULL;
}

static void notify(struct vndsm *sm, const struct vndsm_callback *cb, const char *name, uint32_t handle,
		   int32_t stability)
{
	struct vndsm_pending *a = grow(sm->pend, sm->npend, &sm->cpend, sizeof(*sm->pend));
	struct wparcel p;

	if (!a)
		return;
	sm->pend = a;
	wp_init(&p);
	wp_interface_token(&p, cb->header, IFACE_SERVICE_CALLBACK);
	wp_string16(&p, name);
	wp_handle(&p, handle, stability);
	if (p.failed) {
		wp_free(&p);
		return;
	}
	sm->pend[sm->npend++] = (struct vndsm_pending){ .handle = cb->handle, .code = ON_REGISTRATION, .data = p };
}

void vndsm_flush(struct vndsm *sm)
{
	for (size_t i = 0; i < sm->npend; i++) {
		sm->tp.send_oneway(sm->tp.ctx, sm->pend[i].handle, sm->pend[i].code, &sm->pend[i].data);
		wp_free(&sm->pend[i].data);
	}
	sm->npend = 0;
}

/* ---- the IServiceManager methods ---- */

static void do_get(struct vndsm *sm, struct rparcel *in, struct vndsm_result *res)
{
	char name[VNDSM_NAME_MAX + 1];
	struct vndsm_service *s;

	if (rp_string(in, name, sizeof(name)) != 0) {
		reply_status(res, STATUS_BAD_VALUE);
		return;
	}
	s = valid_name(name) ? svc_find(sm, name) : NULL;
	reply_ok(res);
	if (s)
		wp_handle(&res->reply, s->handle, s->stability);
	else
		wp_null_binder(&res->reply);
}

static void do_add(struct vndsm *sm, const struct vndsm_txn *t, struct rparcel *in, struct vndsm_result *res)
{
	char name[VNDSM_NAME_MAX + 1];
	uint32_t handle = 0;
	int32_t stability = 0, allow_isolated, dump_priority;
	int rc;

	if (rp_string(in, name, sizeof(name)) < 0 || (rc = rp_handle(in, &handle, &stability)) < 0) {
		reply_status(res, STATUS_BAD_VALUE);
		return;
	}
	if (t->uid % AID_USER_OFFSET >= AID_APP) {
		reply_exception(res, EX_SECURITY, "apps cannot add services");
		return;
	}
	if (rc == 1) {
		reply_exception(res, EX_ILLEGAL_ARGUMENT, "null binder");
		return;
	}
	if (!rp_i32(in, &allow_isolated) || !rp_i32(in, &dump_priority)) {
		reply_status(res, STATUS_BAD_VALUE);
		return;
	}
	if (!valid_name(name)) {
		vndsm_log(VNDSM_LOG_ERROR, "addService: invalid name '%s' from uid %u", name, t->uid);
		reply_exception(res, EX_ILLEGAL_ARGUMENT, "Invalid service name");
		return;
	}

	struct vndsm_service *s = svc_find(sm, name);

	if (!s) {
		struct vndsm_service *a;

		if (sm->nsvc >= VNDSM_MAX_SERVICES ||
		    !(a = grow(sm->svc, sm->nsvc, &sm->csvc, sizeof(*sm->svc)))) {
			reply_exception(res, EX_ILLEGAL_STATE, "too many services");
			return;
		}
		sm->svc = a;
	}
	if (!ref_get(sm, handle)) {
		reply_exception(res, EX_ILLEGAL_STATE, "out of memory");
		return;
	}
	if (s) {
		ref_put(sm, s->handle); /* the old registration is overwritten */
	} else {
		s = &sm->svc[sm->nsvc++];
		snprintf(s->name, sizeof(s->name), "%s", name);
	}
	s->handle = handle;
	s->stability = stability;
	s->allow_isolated = allow_isolated;
	s->dump_priority = dump_priority;
	s->debug_pid = t->pid;
	vndsm_log(VNDSM_LOG_INFO, "added '%s' (handle %u, stability %d) for uid %u pid %d", name, handle, stability,
		  t->uid, t->pid);

	for (size_t i = 0; i < sm->ncb; i++)
		if (strcmp(sm->cb[i].name, name) == 0)
			notify(sm, &sm->cb[i], name, handle, stability);
	reply_ok(res);
}

static void do_list(struct vndsm *sm, struct rparcel *in, struct vndsm_result *res)
{
	int32_t priority, count = 0;

	if (!rp_i32(in, &priority)) {
		reply_status(res, STATUS_BAD_VALUE);
		return;
	}
	for (size_t i = 0; i < sm->nsvc; i++)
		if (sm->svc[i].dump_priority & priority)
			count++;
	reply_ok(res);
	wp_i32(&res->reply, count);
	for (size_t i = 0; i < sm->nsvc; i++)
		if (sm->svc[i].dump_priority & priority)
			wp_string16(&res->reply, sm->svc[i].name);
}

static void do_register(struct vndsm *sm, struct rparcel *in, uint32_t header, struct vndsm_result *res)
{
	char name[VNDSM_NAME_MAX + 1];
	uint32_t handle = 0;
	int32_t stability;
	int rc;

	if (rp_string(in, name, sizeof(name)) < 0 || (rc = rp_handle(in, &handle, &stability)) < 0) {
		reply_status(res, STATUS_BAD_VALUE);
		return;
	}
	if (!valid_name(name)) {
		reply_exception(res, EX_ILLEGAL_ARGUMENT, "Invalid service name");
		return;
	}
	if (rc == 1) {
		reply_exception(res, EX_NULL_POINTER, "null callback");
		return;
	}
	for (size_t i = 0; i < sm->ncb; i++) {
		if (sm->cb[i].handle == handle && strcmp(sm->cb[i].name, name) == 0) {
			reply_ok(res); /* already registered */
			return;
		}
	}
	struct vndsm_callback *a = grow(sm->cb, sm->ncb, &sm->ccb, sizeof(*sm->cb));

	if (a)
		sm->cb = a; /* grow() may have moved the array */
	if (!a || sm->ncb >= VNDSM_MAX_SERVICES * 4 || !ref_get(sm, handle)) {
		reply_exception(res, EX_ILLEGAL_STATE, "cannot register callback");
		return;
	}
	struct vndsm_callback *c = &sm->cb[sm->ncb++];

	snprintf(c->name, sizeof(c->name), "%s", name);
	c->handle = handle;
	c->header = header;

	struct vndsm_service *s = svc_find(sm, name);

	if (s)
		notify(sm, c, name, s->handle, s->stability);
	reply_ok(res);
}

static void do_unregister(struct vndsm *sm, struct rparcel *in, struct vndsm_result *res)
{
	char name[VNDSM_NAME_MAX + 1];
	uint32_t handle = 0;
	int32_t stability;
	int rc;

	if (rp_string(in, name, sizeof(name)) < 0 || (rc = rp_handle(in, &handle, &stability)) < 0) {
		reply_status(res, STATUS_BAD_VALUE);
		return;
	}
	if (rc == 1) {
		reply_exception(res, EX_NULL_POINTER, "null callback");
		return;
	}
	for (size_t i = 0; i < sm->ncb; i++) {
		if (sm->cb[i].handle == handle && strcmp(sm->cb[i].name, name) == 0) {
			sm->cb[i] = sm->cb[--sm->ncb];
			ref_put(sm, handle);
			reply_ok(res);
			return;
		}
	}
	reply_exception(res, EX_ILLEGAL_STATE, "callback not registered");
}

/* ---- entry points ---- */

void vndsm_init(struct vndsm *sm, const struct vndsm_transport *tp)
{
	memset(sm, 0, sizeof(*sm));
	sm->tp = *tp;
}

void vndsm_destroy(struct vndsm *sm)
{
	free(sm->svc);
	free(sm->cb);
	free(sm->ref);
	for (size_t i = 0; i < sm->npend; i++)
		wp_free(&sm->pend[i].data);
	free(sm->pend);
	memset(sm, 0, sizeof(*sm));
}

void vndsm_transact(struct vndsm *sm, const struct vndsm_txn *t, struct vndsm_result *res)
{
	struct rparcel in;
	char descriptor[128];
	uint32_t header = 0;

	memset(res, 0, sizeof(*res));
	rp_init(&in, t->data, t->data_size, t->offsets, t->noffsets);

	if (t->code == PING_TRANSACTION) {
		res->kind = VNDSM_REPLY;
		wp_init(&res->reply);
		return;
	}
	if (t->code == INTERFACE_TRANSACTION) {
		res->kind = VNDSM_REPLY;
		wp_init(&res->reply);
		wp_string16(&res->reply, IFACE_SERVICE_MANAGER);
		return;
	}
	if (t->code < GET_SERVICE || t->code > GET_SERVICE_DEBUG_INFO) {
		reply_status(res, STATUS_UNKNOWN_TRANSACTION);
		return;
	}
	if (!rp_interface_token(&in, &header, descriptor, sizeof(descriptor)) ||
	    strcmp(descriptor, IFACE_SERVICE_MANAGER) != 0) {
		vndsm_log(VNDSM_LOG_WARN, "code %u from uid %u: bad interface token", t->code, t->uid);
		reply_status(res, STATUS_PERMISSION_DENIED);
		return;
	}
	if (header != HEADER_VENDOR)
		vndsm_log(VNDSM_LOG_WARN, "code %u from uid %u: header 0x%08x is not VNDR", t->code, t->uid, header);

	switch (t->code) {
	case GET_SERVICE:
	case CHECK_SERVICE:
		do_get(sm, &in, res);
		break;
	case ADD_SERVICE:
		do_add(sm, t, &in, res);
		break;
	case LIST_SERVICES:
		do_list(sm, &in, res);
		break;
	case REGISTER_FOR_NOTIFICATIONS:
		do_register(sm, &in, header, res);
		break;
	case UNREGISTER_FOR_NOTIFICATIONS:
		do_unregister(sm, &in, res);
		break;
	case IS_DECLARED: /* vendor build: no VINTF manifest, as in AOSP's VENDORSERVICEMANAGER */
		reply_ok(res);
		wp_i32(&res->reply, 0);
		break;
	case GET_DECLARED_INSTANCES:
		reply_ok(res);
		wp_i32(&res->reply, 0); /* empty array */
		break;
	case UPDATABLE_VIA_APEX:
		reply_ok(res);
		wp_i32(&res->reply, -1); /* null string */
		break;
	case GET_CONNECTION_INFO:
		reply_ok(res);
		wp_i32(&res->reply, 0); /* null parcelable */
		break;
	default: /* client callbacks, tryUnregisterService, debug info: lazy services, not used here */
		reply_exception(res, EX_UNSUPPORTED_OPERATION, "not supported by this service manager");
		break;
	}
	if (res->reply.failed) {
		wp_free(&res->reply);
		reply_exception(res, EX_ILLEGAL_STATE, "out of memory");
	}
	if (res->kind == VNDSM_STATUS) {
		vndsm_log(VNDSM_LOG_WARN, "code %u from uid %u pid %d: answered with status %d", t->code, t->uid,
			  t->pid, res->status);
	} else if (res->reply.size >= 4) {
		int32_t ex;

		memcpy(&ex, res->reply.data, sizeof(ex));
		if (ex != 0)
			vndsm_log(VNDSM_LOG_WARN, "code %u from uid %u pid %d: exception %d", t->code, t->uid,
				  t->pid, ex);
	}
}

void vndsm_on_death(struct vndsm *sm, uint64_t cookie)
{
	uint32_t handle = (uint32_t)cookie;
	struct vndsm_ref *r = ref_find(sm, handle);

	if (!r || r->cookie != cookie)
		return; /* stale: the handle number was released and reused since */
	for (size_t i = 0; i < sm->nsvc;) {
		if (sm->svc[i].handle == handle) {
			vndsm_log(VNDSM_LOG_INFO, "'%s' died", sm->svc[i].name);
			sm->svc[i] = sm->svc[--sm->nsvc];
		} else {
			i++;
		}
	}
	for (size_t i = 0; i < sm->ncb;) {
		if (sm->cb[i].handle == handle)
			sm->cb[i] = sm->cb[--sm->ncb];
		else
			i++;
	}
	sm->tp.release(sm->tp.ctx, handle); /* the death watch is gone with the node */
	*r = sm->ref[--sm->nref];
}
