// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// See rm_http.h.

#include "net/rm_http.h"

#include "hal/rm_hal_net.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

namespace {

const uint32_t IDLE_MS = 20000;     // a stalled download gives up
const size_t HEADER_MAX = 8192;
const size_t IO = 4000;             // the AirLift's chunk

uint32_t now_ms() {
  using namespace std::chrono;
  return (uint32_t)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

void set_err(char *err, size_t cap, const char *what) {
  if (err && cap) snprintf(err, cap, "%s", what);
}

// Bytes from the socket, with what's left over from the last read first.
struct Reader {
  int sock;
  std::vector<char> buf;
  size_t pos = 0, len = 0;
  bool eof = false;

  explicit Reader(int s) : sock(s), buf(IO) {}

  // Fills the buffer if it's empty. False at the end or on a stall.
  bool fill() {
    if (pos < len) return true;
    if (eof) return false;
    uint32_t last = now_ms();
    for (;;) {
      int n = hal_net_read(sock, buf.data(), buf.size());
      if (n > 0) {
        pos = 0;
        len = (size_t)n;
        return true;
      }
      if (n < 0) {
        eof = true;
        return false;
      }
      if (now_ms() - last > IDLE_MS) return false;
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
  }

  bool line(std::string *out) {  // up to "\r\n", which is dropped
    out->clear();
    while (fill()) {
      char c = buf[pos++];
      if (c == '\n') {
        if (!out->empty() && out->back() == '\r') out->pop_back();
        return true;
      }
      if (out->size() > HEADER_MAX) return false;
      *out += c;
    }
    return false;
  }
};

struct Url {
  bool tls = false;
  std::string host, path;
  uint16_t port = 80;
};

bool parse_url(const std::string &u, Url *out) {
  size_t p;
  if (u.compare(0, 8, "https://") == 0) out->tls = true, p = 8, out->port = 443;
  else if (u.compare(0, 7, "http://") == 0) p = 7;
  else return false;
  size_t slash = u.find('/', p);
  std::string hostport = u.substr(p, slash == std::string::npos ? std::string::npos : slash - p);
  out->path = slash == std::string::npos ? "/" : u.substr(slash);
  size_t colon = hostport.find(':');
  out->host = hostport.substr(0, colon);
  if (colon != std::string::npos) out->port = (uint16_t)atoi(hostport.c_str() + colon + 1);
  return !out->host.empty();
}

// One request. Returns the status (with *location for a redirect), or -1.
int get_once(const Url &u, uint64_t from, rm_http_sink_fn sink, void *ctx, std::string *location, char *err,
             size_t cap) {
  int sock = hal_net_open(u.host.c_str(), u.port, u.tls);
  if (sock < 0) {
    char m[96];
    snprintf(m, sizeof(m), "%s: %s", u.host.c_str(), hal_net_last_error());
    set_err(err, cap, m);
    return -1;
  }
  std::string req = "GET " + u.path + " HTTP/1.1\r\nHost: " + u.host +
                    "\r\nUser-Agent: RetroMetro/0.1\r\nAccept-Encoding: identity\r\nConnection: close\r\n";
  if (from) req += "Range: bytes=" + std::to_string((unsigned long long)from) + "-\r\n";
  req += "\r\n";
  if (hal_net_write(sock, req.data(), req.size()) != (int)req.size()) {
    hal_net_close(sock);
    set_err(err, cap, "couldn't send the request");
    return -1;
  }
  Reader r(sock);
  std::string line;
  if (!r.line(&line) || line.compare(0, 5, "HTTP/") != 0) {
    hal_net_close(sock);
    set_err(err, cap, "no answer");
    return -1;
  }
  size_t sp = line.find(' ');
  int status = sp == std::string::npos ? 0 : atoi(line.c_str() + sp + 1);
  long long length = -1;
  bool chunked = false;
  while (r.line(&line) && !line.empty()) {
    size_t colon = line.find(':');
    if (colon == std::string::npos) continue;
    std::string name = line.substr(0, colon), value = line.substr(colon + 1);
    std::transform(name.begin(), name.end(), name.begin(), ::tolower);
    while (!value.empty() && value[0] == ' ') value.erase(0, 1);
    if (name == "content-length") length = atoll(value.c_str());
    else if (name == "transfer-encoding") chunked = value.find("chunked") != std::string::npos;
    else if (name == "location") *location = value;
  }
  if (status < 200 || status >= 300) {
    hal_net_close(sock);
    return status;
  }
  bool ok = true;
  size_t got = 0;
  auto give = [&](size_t n) {  // n bytes from the reader's buffer to the sink
    while (n && ok) {
      if (!r.fill()) {
        ok = false;
        if (err && cap)
          snprintf(err, cap, "the download stopped part way (%u of %lld bytes, %s)", (unsigned)got, length,
                   r.eof ? "closed" : "stalled");
        break;
      }
      size_t k = std::min(n, r.len - r.pos);
      if (!sink(r.buf.data() + r.pos, k, ctx)) {
        ok = false;
        set_err(err, cap, "stopped");
      }
      r.pos += k;
      n -= k;
      got += k;
    }
  };
  if (chunked) {
    for (;;) {
      if (!r.line(&line)) { ok = false; set_err(err, cap, "the download stopped part way"); break; }
      size_t n = strtoul(line.c_str(), nullptr, 16);
      if (!n) break;
      give(n);
      if (!ok || !r.line(&line)) { ok = false; break; }  // the chunk's "\r\n"
    }
  } else if (length >= 0) {
    give((size_t)length);
  } else {  // to the end
    while (ok && r.fill()) {
      size_t k = r.len - r.pos;
      if (!sink(r.buf.data() + r.pos, k, ctx)) ok = false, set_err(err, cap, "stopped");
      r.pos += k;
    }
  }
  hal_net_close(sock);
  return ok ? status : -1;
}

}  // namespace

int rm_http_get(const char *url, rm_http_sink_fn sink, void *ctx, char *err, size_t err_cap) {
  return rm_http_get_from(url, 0, sink, ctx, err, err_cap);
}

int rm_http_get_from(const char *url, uint64_t from, rm_http_sink_fn sink, void *ctx, char *err, size_t err_cap) {
  std::string u = url ? url : "";
  for (int hops = 0; hops < 4; hops++) {
    Url p;
    if (!parse_url(u, &p)) {
      set_err(err, err_cap, "not a URL");
      return -1;
    }
    std::string location;
    int status = get_once(p, from, sink, ctx, &location, err, err_cap);
    if ((status == 301 || status == 302 || status == 303 || status == 307 || status == 308) && !location.empty()) {
      if (location[0] == '/') location = std::string(p.tls ? "https://" : "http://") + p.host + location;
      u = location;
      continue;
    }
    return status;
  }
  set_err(err, err_cap, "too many redirects");
  return -1;
}

void rm_http_escape(const char *in, bool keep_slash, char *out, size_t cap) {
  if (!cap) return;
  size_t n = 0;
  for (const unsigned char *p = (const unsigned char *)in; *p && n + 4 < cap; p++) {
    unsigned char c = *p;
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~' || (keep_slash && c == '/')) {
      out[n++] = (char)c;
    } else {
      static const char *hex = "0123456789ABCDEF";
      out[n++] = '%';
      out[n++] = hex[c >> 4];
      out[n++] = hex[c & 15];
    }
  }
  out[n] = 0;
}
