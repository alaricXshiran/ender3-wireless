// Made by Alaric Shiran
// A thin layer over the ESP32's own web server (esp_http_server). It keeps
// connections open between requests and serves several browsers at once, so one
// slow or idle browser can't hold up the others.
#pragma once
#include <Arduino.h>
#include <memory>
#include <esp_http_server.h>

// One request and its answer
class Http {
 public:
  explicit Http(httpd_req_t* r) : req(r), left_(r->content_len) {}

  bool is(httpd_method_t m) const { return req->method == m; }
  String path() const;
  String header(const char* name) const;
  String arg(const char* name);  // from the address, or from a small form
  const String& body();          // small bodies only, see MAX_FORM

  int read(uint8_t* buf, size_t len);  // 0 at the end, -1 if the sender went away
  size_t left() const { return left_; }
  void skipBody();

  void add(const char* name, const String& value);  // a header for the answer
  void send(int code, const char* type, const char* text, size_t len);
  void send(int code, const char* type, const String& text) { send(code, type, text.c_str(), text.length()); }
  void text(int code, const char* t) { send(code, "text/plain", t, strlen(t)); }
  bool broken() const { return broken_; }

  httpd_req_t* const req;

 private:
  static const size_t MAX_FORM = 2048;
  void write(const char* data, size_t len);
  size_t left_;
  bool bodyRead_ = false, broken_ = false;
  String body_, extra_;
};

using HttpHandler = void (*)(Http&);
struct Route {
  const char* path;
  httpd_method_t method;
  HttpHandler run;
};

bool startHttpServer(const Route* routes, size_t count, HttpHandler notFound);

// Carries on with a request in a task of its own, so that a long upload doesn't
// keep the buttons waiting. `run` gets the text passed in `note`.
bool runInBackground(Http& h, void (*run)(Http&, const String& note), const String& note);

// Splits a multipart form as it arrives, without holding it in memory.
struct FormParts {
  virtual void fileStart(const String& fileName) = 0;
  virtual void fileData(const uint8_t* data, size_t len) = 0;
  virtual void field(const String& name, const String& value) = 0;
  virtual ~FormParts() {}
};
bool readMultipart(Http& h, FormParts& parts);  // false if it is broken or cut off
