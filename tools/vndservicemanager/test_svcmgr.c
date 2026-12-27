/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Host tests for the registry. The requests are serialised the way an AIDL client does it
 * (parcel.c writer), the replies are read back with the reader. This checks the logic and the
 * memory safety, not the compatibility with the real libbinder: that needs the device.
 */
#include <errno.h>
#include "binder_uapi.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "parcel.h"
#include "svcmgr.h"

#define VNDR 0x564e4452u
#define SYST 0x53595354u
#define IFACE "android.os.IServiceManager"

static int failures, checks;

#define CHECK(cond)                                                                   \
	do {                                                                          \
		checks++;                                                             \
		if (!(cond)) {                                                        \
			failures++;                                                   \
			fprintf(stderr, "%s:%d: FAILED: %s\n", __FILE__, __LINE__, #cond); \
		}                                                                     \
	} while (0)

/* ---- fake transport ---- */

struct fake {
	int acquired[64], released[64], watched[64], unwatched[64];
	uint64_t cookie[64];
	int sent_count;
	uint32_t sent_handle[16], sent_code[16];
	struct wparcel sent[16];
};

static void f_acquire(void *c, uint32_t h) { ((struct fake *)c)->acquired[h]++; }
static void f_release(void *c, uint32_t h) { ((struct fake *)c)->released[h]++; }
static void f_watch(void *c, uint32_t h, uint64_t k)
{
	((struct fake *)c)->watched[h]++;
	((struct fake *)c)->cookie[h] = k;
}
static void f_unwatch(void *c, uint32_t h, uint64_t k) { (void)k; ((struct fake *)c)->unwatched[h]++; }
static void f_send(void *c, uint32_t h, uint32_t code, const struct wparcel *p)
{
	struct fake *f = c;
	int i = f->sent_count++;

	f->sent_handle[i] = h;
	f->sent_code[i] = code;
	f->sent[i].data = malloc(p->size);
	memcpy(f->sent[i].data, p->data, p->size);
	f->sent[i].size = p->size;
	f->sent[i].offs = malloc(p->noffs * 8 + 8);
	memcpy(f->sent[i].offs, p->offs, p->noffs * 8);
	f->sent[i].noffs = p->noffs;
}

static struct fake fake;
static struct vndsm sm;

static void setup(void)
{
	struct vndsm_transport tp = { &fake, f_acquire, f_release, f_watch, f_unwatch, f_send };

	for (int i = 0; i < fake.sent_count; i++)
		wp_free(&fake.sent[i]);
	memset(&fake, 0, sizeof(fake));
	vndsm_destroy(&sm);
	vndsm_init(&sm, &tp);
}

/* ---- request helpers ---- */

static void call(uint32_t code, uint32_t uid, const struct wparcel *req, struct vndsm_result *res)
{
	struct vndsm_txn t = { .code = code, .uid = uid, .pid = 42, .data = req->data, .data_size = req->size,
			       .offsets = req->offs, .noffsets = req->noffs };

	vndsm_transact(&sm, &t, res);
	/* the driver loop flushes after the reply; do the same here so tests see the oneways */
	vndsm_flush(&sm);
}

static void begin(struct wparcel *p, uint32_t header)
{
	wp_init(p);
	wp_interface_token(p, header, IFACE);
}

static int32_t add(const char *name, uint32_t handle, uint32_t uid, int32_t prio)
{
	struct wparcel p;
	struct vndsm_result r;
	int32_t ex = 99;
	struct rparcel in;

	begin(&p, VNDR);
	wp_string16(&p, name);
	wp_handle(&p, handle, 3);
	wp_i32(&p, 0);
	wp_i32(&p, prio);
	call(3, uid, &p, &r);
	if (r.kind == VNDSM_STATUS) {
		ex = r.status;
	} else {
		rp_init(&in, r.reply.data, r.reply.size, NULL, 0);
		rp_i32(&in, &ex);
	}
	wp_free(&p);
	wp_free(&r.reply);
	return ex;
}

/* returns the handle, or -1 for a null binder, or -2 on error */
static long get(uint32_t code, const char *name)
{
	struct wparcel p;
	struct vndsm_result r;
	struct rparcel in;
	int32_t ex;
	uint32_t h = 0;
	int32_t st = 0;
	long out = -2;

	begin(&p, VNDR);
	wp_string16(&p, name);
	call(code, 1000, &p, &r);
	if (r.kind == VNDSM_REPLY) {
		rp_init(&in, r.reply.data, r.reply.size, r.reply.offs, r.reply.noffs);
		if (rp_i32(&in, &ex) && ex == 0) {
			int rc = rp_handle(&in, &h, &st);

			out = rc == 0 && st == 3 ? (long)h : rc == 1 ? -1 : -2; /* vendor stability echoed */
		}
	}
	wp_free(&p);
	wp_free(&r.reply);
	return out;
}

static int32_t register_cb(uint32_t code, const char *name, uint32_t handle, uint32_t header)
{
	struct wparcel p;
	struct vndsm_result r;
	struct rparcel in;
	int32_t ex = 99;

	begin(&p, header);
	wp_string16(&p, name);
	wp_handle(&p, handle, 3);
	call(code, 1000, &p, &r);
	if (r.kind == VNDSM_REPLY) {
		rp_init(&in, r.reply.data, r.reply.size, NULL, 0);
		rp_i32(&in, &ex);
	}
	wp_free(&p);
	wp_free(&r.reply);
	return ex;
}

/* ---- tests ---- */

/* The first 96 bytes of a real addService("display.qservice") request, captured on the device with
 * VNDSM_TRACE (Android 11 libbinder, /dev/vndbinder). */
static const uint8_t golden_add_request[96] = {
	0x00, 0x00, 0x00, 0x80, 0xff, 0xff, 0xff, 0xff, 0x52, 0x44, 0x4e, 0x56, 0x1a, 0x00, 0x00, 0x00,
	0x61, 0x00, 0x6e, 0x00, 0x64, 0x00, 0x72, 0x00, 0x6f, 0x00, 0x69, 0x00, 0x64, 0x00, 0x2e, 0x00,
	0x6f, 0x00, 0x73, 0x00, 0x2e, 0x00, 0x49, 0x00, 0x53, 0x00, 0x65, 0x00, 0x72, 0x00, 0x76, 0x00,
	0x69, 0x00, 0x63, 0x00, 0x65, 0x00, 0x4d, 0x00, 0x61, 0x00, 0x6e, 0x00, 0x61, 0x00, 0x67, 0x00,
	0x65, 0x00, 0x72, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x64, 0x00, 0x69, 0x00,
	0x73, 0x00, 0x70, 0x00, 0x6c, 0x00, 0x61, 0x00, 0x79, 0x00, 0x2e, 0x00, 0x71, 0x00, 0x73, 0x00,
};

static void test_golden(void)
{
	struct wparcel p;
	struct rparcel in;
	char name[64];
	uint32_t hdr;
	char iface[64];

	/* our writer produces exactly the bytes libbinder produced */
	begin(&p, VNDR);
	wp_string16(&p, "display.qservice");
	CHECK(p.size == 112); /* the checkService request of the same name was 112 bytes on the device */
	CHECK(memcmp(p.data, golden_add_request, sizeof(golden_add_request)) == 0);
	wp_free(&p);

	/* and the reader takes the captured header apart */
	rp_init(&in, golden_add_request, sizeof(golden_add_request), NULL, 0);
	CHECK(rp_interface_token(&in, &hdr, iface, sizeof(iface)) && hdr == VNDR);
	CHECK(strcmp(iface, "android.os.IServiceManager") == 0);
	(void)name; /* the capture stops after 96 bytes, in the middle of the name */

	/* addService is 148 bytes on the device: 112 + flat object (24) + stability + isolated + priority */
	begin(&p, VNDR);
	wp_string16(&p, "display.qservice");
	wp_handle(&p, 1, 3);
	wp_i32(&p, 0);
	wp_i32(&p, 8);
	CHECK(p.size == 148 && p.noffs == 1 && p.offs[0] == 112);
	wp_free(&p);

	/* a binder reply is 32 bytes: status, flat object, stability */
	setup();
	CHECK(add("display.qservice", 1, 1000, 8) == 0);
	begin(&p, VNDR);
	wp_string16(&p, "display.qservice");
	struct vndsm_result r;

	call(2, 1000, &p, &r);
	CHECK(r.kind == VNDSM_REPLY && r.reply.size == 32 && r.reply.noffs == 1 && r.reply.offs[0] == 4);
	int32_t stability;

	memcpy(&stability, r.reply.data + 28, 4);
	CHECK(stability == 3);
	wp_free(&p);
	wp_free(&r.reply);
}

static void test_add_get(void)
{
	setup();
	CHECK(get(1, "display.qservice") == -1); /* unknown: null binder */
	CHECK(add("display.qservice", 7, 1000, 8) == 0);
	CHECK(get(1, "display.qservice") == 7);
	CHECK(get(2, "display.qservice") == 7);
	CHECK(get(1, "other") == -1);
	CHECK(fake.acquired[7] == 1 && fake.watched[7] == 1);

	CHECK(add("display.qservice", 9, 1000, 8) == 0); /* overwrite */
	CHECK(get(1, "display.qservice") == 9);
	CHECK(fake.released[7] == 1 && fake.unwatched[7] == 1); /* old node let go */
}

static void test_rejections(void)
{
	struct wparcel p;
	struct vndsm_result r;
	struct rparcel in;
	int32_t ex;

	setup();
	CHECK(add("bad name", 3, 1000, 1) == -3);
	CHECK(add("", 3, 1000, 1) == -3);
	CHECK(add("a/b.c-d_e", 3, 1000, 1) == 0);
	CHECK(add("x", 3, 10042, 1) == -1);          /* app uid */
	CHECK(add("x", 3, 100000 + 10042, 1) == -1); /* app uid of user 1 */
	CHECK(add("x", 3, 9999, 1) == 0);

	/* null binder */
	begin(&p, VNDR);
	wp_string16(&p, "nullsvc");
	wp_null_binder(&p);
	wp_i32(&p, 0);
	wp_i32(&p, 1);
	call(3, 1000, &p, &r);
	CHECK(r.kind == VNDSM_REPLY);
	rp_init(&in, r.reply.data, r.reply.size, NULL, 0);
	rp_i32(&in, &ex);
	CHECK(ex == -3);
	wp_free(&p);
	wp_free(&r.reply);
	CHECK(get(1, "nullsvc") == -1);

	/* a handle object that is not listed in the offsets must not be trusted */
	begin(&p, VNDR);
	wp_string16(&p, "forged");
	wp_handle(&p, 5, 3);
	p.noffs = 0;
	wp_i32(&p, 0);
	wp_i32(&p, 1);
	call(3, 1000, &p, &r);
	CHECK(r.kind == VNDSM_STATUS && r.status == -EINVAL);
	wp_free(&p);
	wp_free(&r.reply);
	CHECK(get(1, "forged") == -1);

	/* name of 128 characters */
	char longname[129];

	memset(longname, 'a', 128);
	longname[128] = 0;
	CHECK(add(longname, 3, 1000, 1) == -EINVAL); /* does not fit the parcel reader: bad value */
	longname[127] = 0;
	CHECK(add(longname, 3, 1000, 1) == 0);
}

static void test_other_codes(void)
{
	struct wparcel p;
	struct vndsm_result r;
	struct rparcel in;
	int32_t v;

	setup();
	/* wrong interface */
	wp_init(&p);
	wp_interface_token(&p, VNDR, "android.os.IBogus");
	wp_string16(&p, "x");
	call(1, 1000, &p, &r);
	CHECK(r.kind == VNDSM_STATUS && r.status == -EPERM);
	wp_free(&p);
	wp_free(&r.reply);

	/* unknown code */
	begin(&p, VNDR);
	call(99, 1000, &p, &r);
	CHECK(r.kind == VNDSM_STATUS && r.status == -EBADMSG);
	wp_free(&p);

	/* ping: empty reply */
	wp_init(&p);
	call(('_' << 24) | ('P' << 16) | ('N' << 8) | 'G', 1000, &p, &r);
	CHECK(r.kind == VNDSM_REPLY && r.reply.size == 0);
	wp_free(&p);
	wp_free(&r.reply);

	/* isDeclared is false, getDeclaredInstances empty, unsupported ones raise */
	begin(&p, VNDR);
	wp_string16(&p, "x");
	call(7, 1000, &p, &r);
	rp_init(&in, r.reply.data, r.reply.size, NULL, 0);
	CHECK(rp_i32(&in, &v) && v == 0 && rp_i32(&in, &v) && v == 0);
	wp_free(&r.reply);
	call(11, 1000, &p, &r);
	rp_init(&in, r.reply.data, r.reply.size, NULL, 0);
	CHECK(rp_i32(&in, &v) && v == -7);
	wp_free(&r.reply);
	wp_free(&p);

	/* a system-header client is served too (only logged) */
	begin(&p, SYST);
	wp_string16(&p, "none");
	call(1, 1000, &p, &r);
	CHECK(r.kind == VNDSM_REPLY);
	wp_free(&p);
	wp_free(&r.reply);

	/* truncated request */
	begin(&p, VNDR);
	p.size -= 6;
	call(1, 1000, &p, &r);
	CHECK(r.kind == VNDSM_STATUS);
	wp_free(&p);
	wp_free(&r.reply);
}

static void test_list(void)
{
	struct wparcel p;
	struct vndsm_result r;
	struct rparcel in;
	int32_t v, n;
	char s[64];

	setup();
	add("a", 1, 1000, 1);
	add("b", 2, 1000, 2);
	add("c", 3, 1000, 3);
	begin(&p, VNDR);
	wp_i32(&p, 2);
	call(4, 1000, &p, &r);
	rp_init(&in, r.reply.data, r.reply.size, NULL, 0);
	CHECK(rp_i32(&in, &v) && v == 0 && rp_i32(&in, &n) && n == 2);
	CHECK(rp_string(&in, s, sizeof(s)) == 0 && strcmp(s, "b") == 0);
	CHECK(rp_string(&in, s, sizeof(s)) == 0 && strcmp(s, "c") == 0);
	wp_free(&p);
	wp_free(&r.reply);
}

static void test_notifications(void)
{
	struct rparcel in;
	char name[64], iface[64];
	uint32_t hdr, h;
	int32_t v, st;

	setup();
	/* callback first, service afterwards */
	CHECK(register_cb(5, "svc", 20, VNDR) == 0);
	CHECK(fake.sent_count == 0);
	CHECK(fake.acquired[20] == 1);
	CHECK(add("svc", 11, 1000, 1) == 0);
	CHECK(fake.sent_count == 1 && fake.sent_handle[0] == 20 && fake.sent_code[0] == 1);
	rp_init(&in, fake.sent[0].data, fake.sent[0].size, fake.sent[0].offs, fake.sent[0].noffs);
	CHECK(rp_interface_token(&in, &hdr, iface, sizeof(iface)));
	CHECK(strcmp(iface, "android.os.IServiceCallback") == 0 && hdr == VNDR);
	CHECK(rp_string(&in, name, sizeof(name)) == 0 && strcmp(name, "svc") == 0);
	CHECK(rp_handle(&in, &h, &st) == 0 && h == 11 && st == 3);

	/* callback after the service: immediate notification, using the client's header */
	CHECK(register_cb(5, "svc", 21, SYST) == 0);
	CHECK(fake.sent_count == 2 && fake.sent_handle[1] == 21);
	rp_init(&in, fake.sent[1].data, fake.sent[1].size, fake.sent[1].offs, fake.sent[1].noffs);
	CHECK(rp_interface_token(&in, &hdr, iface, sizeof(iface)) && hdr == SYST);

	/* duplicate registration does not notify twice */
	CHECK(register_cb(5, "svc", 21, SYST) == 0);
	CHECK(fake.sent_count == 2 && fake.acquired[21] == 1);

	/* unregister */
	CHECK(register_cb(6, "svc", 20, VNDR) == 0);
	CHECK(register_cb(6, "svc", 20, VNDR) == -5); /* not registered any more */
	CHECK(fake.released[20] == 1);
	CHECK(add("svc", 12, 1000, 1) == 0);
	CHECK(fake.sent_count == 3 && fake.sent_handle[2] == 21);
	(void)v;
}

static void test_notifications_are_deferred(void)
{
	struct wparcel p;
	struct vndsm_result r;

	setup();
	register_cb(5, "svc", 20, VNDR);
	begin(&p, VNDR);
	wp_string16(&p, "svc");
	wp_handle(&p, 11, 3);
	wp_i32(&p, 0);
	wp_i32(&p, 1);
	struct vndsm_txn t = { .code = 3, .uid = 1000, .data = p.data, .data_size = p.size,
			       .offsets = p.offs, .noffsets = p.noffs };

	vndsm_transact(&sm, &t, &r);
	CHECK(fake.sent_count == 0); /* the driver loop writes the reply first */
	vndsm_flush(&sm);
	CHECK(fake.sent_count == 1);
	vndsm_flush(&sm);
	CHECK(fake.sent_count == 1); /* nothing is sent twice */
	wp_free(&p);
	wp_free(&r.reply);
}

static void test_death(void)
{
	setup();
	add("one", 4, 1000, 1);
	add("two", 4, 1000, 1); /* same node under two names: one acquire */
	add("three", 5, 1000, 1);
	register_cb(5, "later", 4, VNDR);
	CHECK(fake.acquired[4] == 1 && fake.watched[4] == 1);

	vndsm_on_death(&sm, fake.cookie[4]);
	CHECK(get(1, "one") == -1 && get(1, "two") == -1);
	CHECK(get(1, "three") == 5);
	CHECK(fake.released[4] == 1);
	CHECK(add("later", 6, 1000, 1) == 0);
	CHECK(fake.sent_count == 0); /* its callback died with the node */
	vndsm_on_death(&sm, fake.cookie[4]); /* second notification is harmless */
	CHECK(fake.released[4] == 1);

	/* a stale cookie (handle number reused after a release) must not remove the new service */
	setup();
	add("s", 10, 1000, 1);
	uint64_t old_cookie = fake.cookie[10];

	add("s", 11, 1000, 1); /* handle 10 released */
	add("t", 10, 1000, 1); /* handle number 10 reused for another node */
	CHECK(fake.cookie[10] != old_cookie);
	vndsm_on_death(&sm, old_cookie);
	CHECK(get(1, "t") == 10 && get(1, "s") == 11);
	vndsm_on_death(&sm, fake.cookie[10]);
	CHECK(get(1, "t") == -1);

	/* releasing one of two names of the same node keeps the node referenced */
	setup();
	add("p", 8, 1000, 1);
	add("q", 8, 1000, 1);
	add("p", 9, 1000, 1);
	CHECK(fake.released[8] == 0);
	add("q", 9, 1000, 1);
	CHECK(fake.released[8] == 1 && fake.unwatched[8] == 1);
}

static uint32_t rnd_state = 12345;
static uint32_t rnd(void)
{
	rnd_state = rnd_state * 1664525u + 1013904223u;
	return rnd_state >> 8;
}

static void test_fuzz(void)
{
	setup();
	add("seed", 1, 1000, 1);
	for (int i = 0; i < 200000; i++) {
		struct wparcel p;
		struct vndsm_result r;
		uint64_t offs[4];
		size_t noffs = rnd() % 4;
		uint32_t code = rnd() % 20;

		wp_init(&p);
		if (rnd() % 2)
			wp_interface_token(&p, VNDR, IFACE);
		size_t n = rnd() % 120;

		for (size_t k = 0; k < n; k++) {
			uint8_t b = rnd();

			if (rnd() % 4 == 0)
				b = "a.-/_"[rnd() % 5];
			else if (rnd() % 8 == 0)
				b = 0;
			wp_i32(&p, 0); /* keeps the buffer 4-aligned and non-empty */
			p.size -= 4;
			if (!p.failed) {
				p.data[p.size++] = b;
			}
		}
		for (size_t k = 0; k < noffs; k++)
			offs[k] = rnd() % (p.size + 8);
		struct vndsm_txn t = { .code = code, .uid = rnd() % 3 ? 1000 : 10001, .pid = 1,
				       .data = p.data, .data_size = p.size, .offsets = offs, .noffsets = noffs };

		vndsm_transact(&sm, &t, &r);
		vndsm_flush(&sm);
		wp_free(&r.reply);
		wp_free(&p);
		if (rnd() % 50 == 0)
			vndsm_on_death(&sm, ((uint64_t)(rnd() % 8) << 32) | (rnd() % 64));
	}
	CHECK(1);
}

int main(void)
{
	test_golden();
	test_add_get();
	test_rejections();
	test_other_codes();
	test_list();
	test_notifications();
	test_notifications_are_deferred();
	test_death();
	test_fuzz();
	vndsm_destroy(&sm);
	for (int i = 0; i < fake.sent_count; i++)
		wp_free(&fake.sent[i]);
	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
