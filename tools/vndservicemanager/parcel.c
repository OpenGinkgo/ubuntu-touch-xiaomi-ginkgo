/* SPDX-License-Identifier: Apache-2.0 */
#include "parcel.h"

#include "binder_uapi.h"
#include <stdlib.h>
#include <string.h>

#define STRICT_MODE_PENALTY_GATHER ((int32_t)0x80000000) /* seen on the device: bytes 00 00 00 80 */
#define UNSET_WORK_SOURCE (-1)

/* ---- writer ---- */

void wp_init(struct wparcel *p)
{
	memset(p, 0, sizeof(*p));
}

void wp_free(struct wparcel *p)
{
	free(p->data);
	free(p->offs);
	wp_init(p);
}

static void wp_raw(struct wparcel *p, const void *src, size_t n)
{
	if (p->failed)
		return;
	if (p->size + n > p->cap) {
		size_t cap = p->cap ? p->cap * 2 : 128;
		while (cap < p->size + n)
			cap *= 2;
		uint8_t *d = realloc(p->data, cap);
		if (!d) {
			p->failed = true;
			return;
		}
		p->data = d;
		p->cap = cap;
	}
	memcpy(p->data + p->size, src, n);
	p->size += n;
}

static void wp_offset(struct wparcel *p, uint64_t off)
{
	if (p->failed)
		return;
	if (p->noffs == p->ocap) {
		size_t cap = p->ocap ? p->ocap * 2 : 4;
		uint64_t *o = realloc(p->offs, cap * sizeof(*o));
		if (!o) {
			p->failed = true;
			return;
		}
		p->offs = o;
		p->ocap = cap;
	}
	p->offs[p->noffs++] = off;
}

void wp_i32(struct wparcel *p, int32_t v)
{
	wp_raw(p, &v, sizeof(v));
}

void wp_string16(struct wparcel *p, const char *utf8)
{
	size_t n = strlen(utf8);
	static const uint8_t zeros[4];

	wp_i32(p, (int32_t)n);
	for (size_t i = 0; i < n; i++) {
		uint16_t u = (uint8_t)utf8[i] < 0x80 ? (uint8_t)utf8[i] : '?';
		wp_raw(p, &u, sizeof(u));
	}
	wp_raw(p, zeros, 2); /* terminator */
	wp_raw(p, zeros, (4 - ((n + 1) * 2) % 4) % 4);
}

void wp_handle(struct wparcel *p, uint32_t handle, int32_t stability)
{
	struct flat_binder_object o;

	memset(&o, 0, sizeof(o));
	o.hdr.type = BINDER_TYPE_HANDLE;
	o.flags = 0x7f | FLAT_BINDER_FLAG_ACCEPTS_FDS;
	o.handle = handle;
	wp_offset(p, p->size);
	wp_raw(p, &o, sizeof(o));
	wp_i32(p, stability);
}

void wp_null_binder(struct wparcel *p)
{
	struct flat_binder_object o;

	/* libbinder writes a null binder without an offset entry */
	memset(&o, 0, sizeof(o));
	o.hdr.type = BINDER_TYPE_BINDER;
	o.flags = 0x7f | FLAT_BINDER_FLAG_ACCEPTS_FDS;
	wp_raw(p, &o, sizeof(o));
	wp_i32(p, 0); /* stability of "no binder": undeclared */
}

void wp_interface_token(struct wparcel *p, uint32_t header, const char *descriptor)
{
	wp_i32(p, STRICT_MODE_PENALTY_GATHER);
	wp_i32(p, UNSET_WORK_SOURCE);
	wp_i32(p, (int32_t)header);
	wp_string16(p, descriptor);
}

/* ---- reader ---- */

void rp_init(struct rparcel *p, const void *data, size_t size, const uint64_t *offs, size_t noffs)
{
	p->data = data;
	p->size = size;
	p->pos = 0;
	p->offs = offs;
	p->noffs = noffs;
}

bool rp_i32(struct rparcel *p, int32_t *v)
{
	if (p->pos > p->size || p->size - p->pos < 4)
		return false;
	memcpy(v, p->data + p->pos, 4);
	p->pos += 4;
	return true;
}

int rp_string(struct rparcel *p, char *out, size_t outsz)
{
	int32_t len;
	size_t chars, bytes, padded;

	if (!rp_i32(p, &len))
		return -1;
	if (len == -1)
		return 1;
	if (len < 0 || (size_t)len >= outsz)
		return -1;
	chars = (size_t)len;
	bytes = (chars + 1) * 2;
	padded = (bytes + 3) & ~(size_t)3;
	if (p->pos > p->size || p->size - p->pos < padded)
		return -1;
	for (size_t i = 0; i < chars; i++) {
		uint16_t u;

		memcpy(&u, p->data + p->pos + i * 2, 2);
		if (u == 0 || u >= 0x80)
			return -1; /* names are ASCII; anything else is rejected */
		out[i] = (char)u;
	}
	out[chars] = '\0';
	p->pos += padded;
	return 0;
}

int rp_handle(struct rparcel *p, uint32_t *handle, int32_t *stability)
{
	struct flat_binder_object o;
	bool registered = false;

	if (p->pos > p->size || p->size - p->pos < sizeof(o))
		return -1;
	memcpy(&o, p->data + p->pos, sizeof(o));
	for (size_t i = 0; i < p->noffs; i++) {
		if (p->offs[i] == p->pos) {
			registered = true;
			break;
		}
	}
	p->pos += sizeof(o);
	if (registered) {
		if (o.hdr.type != BINDER_TYPE_HANDLE)
			return -1;
		*handle = o.handle;
		return rp_i32(p, stability) ? 0 : -1;
	}
	/* Not translated by the kernel: only a null binder is acceptable. */
	if (o.hdr.type == BINDER_TYPE_BINDER && o.binder == 0) {
		int32_t ignored;

		(void)rp_i32(p, &ignored); /* the stability that follows it, if the client wrote one */
		return 1;
	}
	return -1;
}

bool rp_interface_token(struct rparcel *p, uint32_t *header, char *descriptor, size_t descsz)
{
	int32_t strict, work, hdr;

	if (!rp_i32(p, &strict) || !rp_i32(p, &work) || !rp_i32(p, &hdr))
		return false;
	*header = (uint32_t)hdr;
	return rp_string(p, descriptor, descsz) == 0;
}
