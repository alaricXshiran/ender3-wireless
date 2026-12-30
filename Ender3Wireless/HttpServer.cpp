// Made by Alaric Shiran
#include "HttpServer.h"
#include <lwip/sockets.h>

// ------------------------------------------------------------- reading a request

static String decode(const char* s, size_t len) {
  String out;
  out.reserve(len);
  for (size_t i = 0; i < len; i++) {
    if (s[i] == '+') out += ' ';
    else if (s[i] == '%' && i + 2 < len && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
      char hex[3] = {s[i + 1], s[i + 2], 0};
      out += (char)strtol(hex, nullptr, 16);
      i += 2;
    } else out += s[i];
  }
  return out;
}

static bool findArg(const char* s, const char* name, String& out) {
  size_t nameLen = strlen(name);
  while (s && *s) {
    const char* end = strchr(s, '&');
    size_t len = end ? end - s : strlen(s);
    if (len > nameLen && s[nameLen] == '=' && !strncmp(s, name, nameLen)) {
      out = decode(s + nameLen + 1, len - nameLen - 1);
      return true;
    }
    s = end ? end + 1 : nullptr;
  }
  return false;
}

String Http::path() const {
  const char* q = strchr(req->uri, '?');
  String p = req->uri;
  return q ? p.substring(0, q - req->uri) : p;
}

String Http::header(const char* name) const {
  size_t len = httpd_req_get_hdr_value_len(req, name);
  if (!len) return "";
  std::unique_ptr<char[]> buf(new char[len + 1]);
  return httpd_req_get_hdr_value_str(req, name, buf.get(), len + 1) == ESP_OK ? String(buf.get()) : String();
}

String Http::arg(const char* name) {
  String out;
  const char* q = strchr(req->uri, '?');
  if (q && findArg(q + 1, name, out)) return out;
  if (header("Content-Type").startsWith("application/x-www-form-urlencoded")) findArg(body().c_str(), name, out);
  return out;
}

const String& Http::body() {
  if (bodyRead_) return body_;
  bodyRead_ = true;
  if (left_ > MAX_FORM) return body_;
  char buf[257];
  int n;
  while ((n = read((uint8_t*)buf, sizeof buf - 1)) > 0) {
    buf[n] = 0;
    body_ += buf;
  }
  return body_;
}

int Http::read(uint8_t* buf, size_t len) {
  if (!left_) return 0;
  if (broken_) return -1;
  // WiFi can drop out for a moment, so give the sender a few chances.
  for (int tries = 0; tries < 4; tries++) {
    int n = httpd_req_recv(req, (char*)buf, min(len, left_));
    if (n > 0) {
      left_ -= n;
      return n;
    }
    if (n != HTTPD_SOCK_ERR_TIMEOUT) break;
  }
  broken_ = true;
  return -1;
}

void Http::skipBody() {
  uint8_t buf[512];
  while (read(buf, sizeof buf) > 0) {}
}

// -------------------------------------------------------------------- answering

void Http::add(const char* name, const String& value) {
  extra_ += name;
  extra_ += ": ";
  extra_ += value;
  extra_ += "\r\n";
}

static const char* reason(int code) {
  switch (code) {
    case 200: return "OK";
    case 201: return "Created";
    case 204: return "No Content";
    case 302: return "Found";
    case 304: return "Not Modified";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 409: return "Conflict";
    case 429: return "Too Many Requests";
    default: return "Error";
  }
}

void Http::write(const char* data, size_t len) {
  while (len && !broken_) {
    int n = httpd_send(req, data, len);
    if (n <= 0) broken_ = true;
    else {
      data += n;
      len -= n;
    }
  }
}

// Everything small goes out in one packet, which is what makes it feel quick.
void Http::send(int code, const char* type, const char* text, size_t len) {
  String out;
  bool small = len <= 1024;
  out.reserve(160 + extra_.length() + (small ? len : 0));
  out = "HTTP/1.1 ";
  out += code;
  out += ' ';
  out += reason(code);
  out += "\r\n";
  if (code != 204 && code != 304) {
    out += "Content-Type: ";
    out += type;
    out += "\r\nContent-Length: ";
    out += (unsigned)len;
    out += "\r\n";
  }
  out += extra_;
  out += "\r\n";
  if (small && len) out.concat(text, len);
  write(out.c_str(), out.length());
  if (!small) write(text, len);
}

// ------------------------------------------------------------------- the server

static const Route* routes;
static size_t routeCount;
static HttpHandler fallback;

static esp_err_t dispatch(httpd_req_t* r) {
  Http h(r);
  String path = h.path();
  HttpHandler run = fallback;
  for (size_t i = 0; i < routeCount; i++) {
    if ((int)routes[i].method == r->method && path == routes[i].path) {
      run = routes[i].run;
      break;
    }
  }
  run(h);
  return h.broken() ? ESP_FAIL : ESP_OK;
}

// Send small answers at once instead of waiting to fill a packet
static esp_err_t opened(httpd_handle_t, int sock) {
  int on = 1;
  setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
  return ESP_OK;
}

bool startHttpServer(const Route* r, size_t count, HttpHandler notFound) {
  routes = r;
  routeCount = count;
  fallback = notFound;
  httpd_config_t c = HTTPD_DEFAULT_CONFIG();
  c.task_priority = 2;  // below the printer
  c.core_id = 0;        // the printer has the other one
  c.stack_size = 8192;
  c.max_open_sockets = 11;
  c.lru_purge_enable = true;  // a new browser replaces the one that was quiet longest
  c.max_req_hdr_len = 4096;
  c.recv_wait_timeout = 3;
  c.open_fn = opened;
  c.uri_match_fn = httpd_uri_match_wildcard;
  httpd_handle_t server = nullptr;
  if (httpd_start(&server, &c) != ESP_OK) return false;
  for (httpd_method_t m : {HTTP_GET, HTTP_POST}) {
    httpd_uri_t any = {};
    any.uri = "/*";
    any.method = m;
    any.handler = dispatch;
    httpd_register_uri_handler(server, &any);
  }
  return true;
}

struct Job {
  httpd_req_t* req;
  void (*run)(Http&, const String&);
  String note;
};

static void jobTask(void* p) {
  Job* job = (Job*)p;
  {
    Http h(job->req);
    job->run(h, job->note);
    // Whatever is left of the body would be mistaken for the next request.
    if (h.broken() || h.left()) httpd_sess_trigger_close(job->req->handle, httpd_req_to_sockfd(job->req));
  }
  httpd_req_async_handler_complete(job->req);
  delete job;
  vTaskDelete(nullptr);
}

bool runInBackground(Http& h, void (*run)(Http&, const String&), const String& note) {
  Job* job = new Job{nullptr, run, note};
  if (httpd_req_async_handler_begin(h.req, &job->req) != ESP_OK) {
    delete job;
    return false;
  }
  if (xTaskCreatePinnedToCore(jobTask, "upload", 8192, job, 1, nullptr, 0) == pdPASS) return true;
  httpd_req_async_handler_complete(job->req);
  delete job;
  return false;
}

// --------------------------------------------------------------- multipart forms

static String between(const String& s, const char* from, char to) {
  int a = s.indexOf(from);
  if (a < 0) return "";
  a += strlen(from);
  int b = s.indexOf(to, a);
  return b < 0 ? "" : s.substring(a, b);
}

bool readMultipart(Http& h, FormParts& parts) {
  String type = h.header("Content-Type");
  int at = type.indexOf("boundary=");
  if (at < 0) return false;
  String mark = type.substring(at + 9);
  int semi = mark.indexOf(';');
  if (semi >= 0) mark = mark.substring(0, semi);
  mark.trim();
  mark.replace("\"", "");
  if (mark.isEmpty() || mark.length() > 100) return false;
  mark = "\r\n--" + mark;

  static const size_t SIZE = 4096;
  std::unique_ptr<uint8_t[]> buf(new (std::nothrow) uint8_t[SIZE]);
  if (!buf) return false;
  memcpy(buf.get(), "\r\n", 2);  // so that the first mark looks like all the others
  size_t have = 2;
  enum { FIND_MARK, AFTER_MARK, HEADERS, FILE_BODY, FIELD_BODY } state = FIND_MARK;
  String name, value;

  for (;;) {
    // Use up as much of the buffer as possible, then read more.
    bool more = false;
    size_t used = 0;
    if (state == AFTER_MARK) {
      if (have < 2) more = true;
      else if (!memcmp(buf.get(), "--", 2)) return true;
      else {
        used = 2;
        state = HEADERS;
      }
    } else if (state == HEADERS) {
      uint8_t* end = (uint8_t*)memmem(buf.get(), have, "\r\n\r\n", 4);
      if (!end) {
        if (have == SIZE) return false;
        more = true;
      } else {
        String head;
        head.concat((const char*)buf.get(), end - buf.get());
        name = between(head, " name=\"", '"');
        value = "";
        if (head.indexOf("filename=\"") >= 0) {
          state = FILE_BODY;
          parts.fileStart(between(head, "filename=\"", '"'));
        } else state = FIELD_BODY;
        used = end + 4 - buf.get();
      }
    } else {
      uint8_t* end = (uint8_t*)memmem(buf.get(), have, mark.c_str(), mark.length());
      size_t n = end ? end - buf.get() : have >= mark.length() ? have - mark.length() + 1 : 0;
      if (n && state == FILE_BODY) parts.fileData(buf.get(), n);
      if (n && state == FIELD_BODY && value.length() + n < 512) value.concat((const char*)buf.get(), n);
      used = n;
      if (end) {
        if (state == FIELD_BODY) parts.field(name, value);
        state = AFTER_MARK;
        used += mark.length();
      } else more = true;
    }
    have -= used;
    memmove(buf.get(), buf.get() + used, have);
    if (more) {
      int got = h.read(buf.get() + have, SIZE - have);
      if (got <= 0) return false;
      have += got;
    }
  }
}
