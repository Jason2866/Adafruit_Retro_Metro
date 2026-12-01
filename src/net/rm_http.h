// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// A small HTTP/1.1 client for GETs over the board's hal_net sockets (TLS
// for https: the co-processor does it). One request per connection; a
// Content-Length or chunked body; follows a few redirects. For the
// scraper's downloads. Call it from the network worker. Board-agnostic.

#ifndef RM_HTTP_H
#define RM_HTTP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Gets the body piece by piece; false stops the transfer.
typedef bool (*rm_http_sink_fn)(const void *data, size_t len, void *ctx);

// GETs `url` ("https://host/path", the path already escaped). The body goes
// to `sink` only for a 2xx answer. Returns the HTTP status, or -1 with `err`
// saying why (no connection, a stall, the sink said stop).
int rm_http_get(const char *url, rm_http_sink_fn sink, void *ctx, char *err, size_t err_cap);
// The same from byte `from` on (a Range request, to finish a download that
// broke off): 206 if the server sent just the rest, 200 if it sent it all.
int rm_http_get_from(const char *url, uint64_t from, rm_http_sink_fn sink, void *ctx, char *err, size_t err_cap);

// Escapes a piece of a URL path (spaces, brackets, '#', '?', ...); '/' too
// unless `keep_slash`.
void rm_http_escape(const char *in, bool keep_slash, char *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif  // RM_HTTP_H
