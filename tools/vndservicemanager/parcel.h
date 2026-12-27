/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Minimal reader and writer for the Android Parcel wire format, only as far as the
 * service manager protocol needs it (int32, UTF-16 strings, flat binder objects).
 */
#ifndef VNDSM_PARCEL_H
#define VNDSM_PARCEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VNDSM_NAME_MAX 127 /* longest valid service name, as in AOSP */

/* ---- writer ---- */

struct wparcel {
	uint8_t *data;
	size_t size, cap;
	uint64_t *offs; /* positions of the flat binder objects */
	size_t noffs, ocap;
	bool failed; /* out of memory: every later call is a no-op */
};

void wp_init(struct wparcel *p);
void wp_free(struct wparcel *p);
void wp_i32(struct wparcel *p, int32_t v);
/* Length prefixed, NUL terminated UTF-16, padded to 4 bytes. Same layout for
 * writeString16 and writeUtf8AsUtf16. Non-ASCII bytes become '?'. */
void wp_string16(struct wparcel *p, const char *utf8);
/* A strong binder as libbinder (Android 10 and later) writes it: the flat object, then an int32
 * with the stability level of the binder (vendor 3, system 12, vintf 63). */
void wp_handle(struct wparcel *p, uint32_t handle, int32_t stability);
void wp_null_binder(struct wparcel *p);
/* strict mode policy, work source, header, descriptor */
void wp_interface_token(struct wparcel *p, uint32_t header, const char *descriptor);

/* ---- reader ---- */

struct rparcel {
	const uint8_t *data;
	size_t size, pos;
	const uint64_t *offs;
	size_t noffs;
};

void rp_init(struct rparcel *p, const void *data, size_t size, const uint64_t *offs, size_t noffs);
bool rp_i32(struct rparcel *p, int32_t *v);
/* 0: ok, 1: null string (length -1), -1: malformed, too long or not representable */
int rp_string(struct rparcel *p, char *out, size_t outsz);
/* 0: ok (*handle and *stability set), 1: null binder, -1: malformed or not a registered handle object */
int rp_handle(struct rparcel *p, uint32_t *handle, int32_t *stability);
/* Reads the header written by wp_interface_token. */
bool rp_interface_token(struct rparcel *p, uint32_t *header, char *descriptor, size_t descsz);

#endif
