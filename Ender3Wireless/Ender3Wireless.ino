// Wireless printing for an Ender 3 Pro with an SKR Mini E3 V2.
// Upload G-code from a browser, then print it over the board's TFT serial pins.
// Settings are in config.h.

#include <DNSServer.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <SD.h>
#include <SPI.h>
#include <WebServer.h>
#include <WiFi.h>

#include "PrinterEngine.h"
#include "config.h"
#include "page.h"

static const char* DIR_PATH = "/gcode";
static const char* TEMP_PATH = "/gcode/upload.tmp";

WebServer server(80);
DNSServer dns;
Preferences prefs;
fs::FS* store = nullptr;
bool onSD = false;
bool setupMode = false;

// ------------------------------------------------------------ printer and file

struct UartPort : SerialPort {
  int read() override { return Serial2.read(); }
  void write(const char* data, size_t len) override { Serial2.write((const uint8_t*)data, len); }
} port;

struct StoredFile : GcodeFile {
  File f;
  bool open(const char* name) override {
    if (!store) return false;
    f = store->open(String(DIR_PATH) + "/" + name, FILE_READ);
    return f && !f.isDirectory();
  }
  int read(char* buf, size_t len) override { return f.read((uint8_t*)buf, len); }
  uint32_t size() override { return f.size(); }
  void close() override { if (f) f.close(); }
} gcodeFile;

PrinterEngine engine(port, gcodeFile);
SemaphoreHandle_t engineLock;

struct Locked {
  Locked() { xSemaphoreTake(engineLock, portMAX_DELAY); }
  ~Locked() { xSemaphoreGive(engineLock); }
};

bool isBusy() {
  Locked l;
  return engine.busy();
}

// Printing has its own task with a higher priority than the website, so a slow
// browser or a WiFi dropout can't hold up the print.
void printerTask(void*) {
  Preferences p;
  p.begin("job", false);
  bool marked = p.getBool("active", false);
  if (marked) {
    Locked l;
    engine.recoverOnConnect();
  }
  for (;;) {
    bool more, busy, settled;
    {
      Locked l;
      more = engine.step(millis());
      busy = engine.busy() || engine.preheating();
      settled = engine.linked() && engine.settled();
    }
    // Remember in flash that the heaters are in use, so that a restart in the
    // middle of one turns the heaters off.
    if (busy && !marked) p.putBool("active", marked = true);
    else if (settled && marked) p.putBool("active", marked = false);
    if (!more) vTaskDelay(1);
  }
}

// --------------------------------------------------------------------- storage

void startStorage() {
  SPI.begin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CS_PIN);
  // Try a quick speed first, then a slow one for long or loose wires.
  onSD = SD.begin(SD_CS_PIN, SPI, 10000000) || (SD.end(), SD.begin(SD_CS_PIN, SPI, 1000000));
  if (onSD) store = &SD;
  else if (LittleFS.begin(true)) store = &LittleFS;
  if (!store) {
    Serial.println("No storage available");
    return;
  }
  store->mkdir(DIR_PATH);
  store->remove(TEMP_PATH);
  Serial.println(onSD ? "Storing files on the SD card" : "No SD card found, using the ESP32's own memory");
}

uint64_t freeSpace() {
  if (!store) return 0;
  return onSD ? SD.totalBytes() - SD.usedBytes() : LittleFS.totalBytes() - LittleFS.usedBytes();
}

bool validName(const String& n) {
  if (n.length() < 3 || n.length() > 46 || n[0] == '.') return false;
  for (char c : n)
    if (!isalnum((unsigned char)c) && c != '_' && c != '-' && c != '.') return false;
  return n.endsWith(".gcode") || n.endsWith(".gco") || n.endsWith(".g");
}

String pathOf(const String& name) { return String(DIR_PATH) + "/" + name; }

// --------------------------------------------------------------------- website

String jsonText(const std::string& s) {
  String out = "\"";
  for (unsigned char c : s) {
    if (c == '"' || c == '\\') { out += '\\'; out += (char)c; }
    else if (c < 32 || c > 126) out += '?';
    else out += (char)c;
  }
  return out + "\"";
}

void reply(int code, const char* text) { server.send(code, "text/plain", text); }

// Other websites open in the same browser can't send this header, so they
// can't start a print behind your back.
bool allowed() {
  if (server.header("X-Printer") == "1") return true;
  reply(403, "Use the printer's own page.");
  return false;
}

void handleStatus() {
  String j;
  j.reserve(400);
  {
    Locked l;
    j = "{\"linked\":" + String(engine.linked() ? "true" : "false") + ",\"state\":\"" + engine.stateName() +
        "\",\"heating\":" + (engine.heating() ? "true" : "false") + ",\"failed\":" + (engine.lastFailed() ? "true" : "false") +
        ",\"message\":" + jsonText(engine.message()) + ",\"file\":" + jsonText(engine.fileName()) +
        ",\"size\":" + String(engine.fileSize()) + ",\"pos\":" + String(engine.filePos()) +
        ",\"elapsed\":" + String(engine.elapsedSeconds(millis())) + ",\"left\":" + String(engine.remainingSeconds()) +
        ",\"canMove\":" + (engine.canMove() ? "true" : "false") + ",\"hot\":" + String(engine.hotend, 1) +
        ",\"hotT\":" + String(engine.hotendTarget, 1) + ",\"bed\":" + String(engine.bed, 1) +
        ",\"bedT\":" + String(engine.bedTarget, 1) + "}";
  }
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", j);
}

// The list is kept in memory so that opening the page during a print doesn't
// compete with the print for the SD card.
String fileList;

void refreshFiles() {
  String j = "{\"sd\":" + String(onSD ? "true" : "false") + ",\"free\":" + String(freeSpace()) + ",\"files\":[";
  if (store) {
    File dir = store->open(DIR_PATH);
    bool first = true;
    while (dir) {
      File f = dir.openNextFile();
      if (!f) break;
      String n = f.name();
      if (f.isDirectory() || !validName(n)) continue;
      if (!first) j += ",";
      first = false;
      j += "{\"name\":\"" + n + "\",\"size\":" + String((uint32_t)f.size()) + "}";
    }
  }
  fileList = j + "]}";
}

void handleFiles() {
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", fileList);
}

File upFile;
String upName, upError;
size_t upGot;

void uploadBegin(const String& name, uint64_t size) {
  upError = "";
  upGot = 0;
  upName = name;
  if (isBusy()) upError = "You can upload again when this print ends.";
  else if (!store) upError = "There is nowhere to store files.";
  else if (!validName(upName)) upError = "That file name can't be used.";
  else if (size + 65536 > freeSpace())
    upError = onSD ? "The SD card is too full." : "Too big for the ESP32's own memory. Add the SD card module.";
  else if (!(upFile = store->open(TEMP_PATH, FILE_WRITE))) upError = "The file could not be saved.";
}

void uploadWrite(const uint8_t* data, size_t len) {
  if (!upFile || upError.length()) return;
  if (upFile.write(data, len) != len) upError = "Saving failed. The storage may be full.";
  upGot += len;
}

void uploadAbort() {
  if (upFile) upFile.close();
  if (store && !isBusy()) store->remove(TEMP_PATH);
  upError = "The upload was interrupted. Try again.";
}

// Gives the finished file its real name. False if anything went wrong.
bool uploadFinish() {
  if (upFile) upFile.close();
  if (upError.isEmpty() && !upGot) upError = "The upload was incomplete. Try again.";
  if (upError.isEmpty()) {
    store->remove(pathOf(upName));
    if (!store->rename(TEMP_PATH, pathOf(upName))) upError = "The file could not be saved.";
  }
  if (!isBusy()) {
    if (upError.length() && store) store->remove(TEMP_PATH);
    refreshFiles();
  }
  upGot = 0;  // a request without a file must not count as this one again
  return upError.isEmpty();
}

bool startPrint(const String& name, std::string& why) {
  Locked l;
  return engine.start(name.c_str(), why);
}

// Upload from the website: the file is the whole request body.
void uploadChunk() {
  HTTPRaw& raw = server.raw();
  if (raw.status == RAW_START) {
    if (server.header("X-Printer") == "1") uploadBegin(server.header("X-Name"), server.header("X-Size").toInt());
    else upError = "Use the printer's own page.";
  } else if (raw.status == RAW_WRITE) uploadWrite(raw.buf, raw.currentSize);
  else if (raw.status == RAW_ABORTED) uploadAbort();
}

void uploadDone() {
  if (upError.isEmpty() && upGot != (size_t)server.header("X-Size").toInt()) upError = "The upload was incomplete. Try again.";
  if (uploadFinish()) reply(200, "ok");
  else reply(409, upError.c_str());
}

void handlePrint() {
  if (!allowed()) return;
  String name = server.arg("name");
  if (!validName(name)) return reply(400, "That file name can't be used.");
  std::string why;
  if (startPrint(name, why)) reply(200, "ok");
  else reply(409, why.c_str());
}

void handleDelete() {
  if (!allowed()) return;
  String name = server.arg("name");
  if (!store || !validName(name)) return reply(400, "That file name can't be used.");
  if (isBusy()) return reply(409, "Files can't be deleted during a print.");
  bool ok = store->remove(pathOf(name));
  refreshFiles();
  if (ok) reply(200, "ok");
  else reply(404, "That file was not found.");
}

void control(bool (PrinterEngine::*action)(), const char* refused) {
  if (!allowed()) return;
  bool ok;
  {
    Locked l;
    ok = (engine.*action)();
  }
  if (ok) reply(200, "ok");
  else reply(409, refused);
}

void answer(const char* problem) {
  if (problem) reply(409, problem);
  else reply(200, "ok");
}

void handleEmergencyStop() {
  if (!allowed()) return;
  {
    Locked l;
    engine.emergencyStop();
  }
  reply(200, "ok");
}

void handlePreheat() {
  if (!allowed()) return;
  String what = server.arg("what");
  Locked l;
  if (what == "pla") answer(engine.preheat(PREHEAT_PLA_NOZZLE, PREHEAT_PLA_BED));
  else if (what == "petg") answer(engine.preheat(PREHEAT_PETG_NOZZLE, PREHEAT_PETG_BED));
  else if (what == "off") answer(engine.coolDown());
  else reply(400, "Unknown preheat setting.");
}

void handleHome() {
  if (!allowed()) return;
  Locked l;
  answer(engine.home());
}

void handleMove() {
  if (!allowed()) return;
  String axis = server.arg("axis");
  Locked l;
  answer(engine.move(axis.length() == 1 ? axis[0] : '?', server.arg("mm").toFloat()));
}

// ---------------------------------------------------------------- slicer upload
// Slicers already know how to send files to OctoPrint, so this answers the few
// OctoPrint addresses that PrusaSlicer, OrcaSlicer and Cura's plugin use.

String apiKey;

void loadApiKey() {
  Preferences p;
  p.begin("slicer", false);
  apiKey = p.getString("key", "");
  if (apiKey.length() != 32) {
    apiKey = "";
    for (int i = 0; i < 4; i++) {
      char part[9];
      snprintf(part, sizeof part, "%08lx", (unsigned long)esp_random());
      apiKey += part;
    }
    p.putString("key", apiKey);
  }
}

bool hasKey() { return server.header("X-Api-Key") == apiKey; }

bool slicerAllowed() {
  if (hasKey()) return true;
  server.send(403, "application/json", "{\"error\":\"Wrong API key. Copy it from the printer's website.\"}");
  return false;
}

void sendJson(int code, const String& j) { server.send(code, "application/json", j); }

// Names from slicers can hold spaces, accents and folders
String cleanName(String n) {
  n = n.substring(n.lastIndexOf('/') + 1);
  int dot = n.lastIndexOf('.');
  if (dot < 0) return "";
  String ext = n.substring(dot), out;
  ext.toLowerCase();
  for (int i = 0; i < dot && out.length() < 40; i++) {
    char c = n[i];
    if (isalnum((unsigned char)c) || c == '-' || c == '_') out += c;
    else if (!out.endsWith("_")) out += '_';
  }
  return (out.length() ? out : String("file")) + ext;
}

void slicerChunk() {
  // The same handler is called for bodies that are not forms. Ignore those.
  if (!server.header("Content-Type").startsWith("multipart/")) {
    upError = "Expected a form upload.";
    return;
  }
  HTTPUpload& up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    if (hasKey()) uploadBegin(cleanName(up.filename), server.header("Content-Length").toInt());
    else upError = "Wrong API key.";
  } else if (up.status == UPLOAD_FILE_WRITE) uploadWrite(up.buf, up.currentSize);
  else if (up.status == UPLOAD_FILE_ABORTED) uploadAbort();
}

void slicerDone() {
  if (!slicerAllowed()) {
    upError = "";
    return;
  }
  bool ok = uploadFinish();
  String error = upError;
  upError = "";
  if (ok && server.arg("print") == "true") {
    std::string why;
    if (!startPrint(upName, why)) {
      ok = false;
      error = "The file was saved, but the print did not start. " + String(why.c_str());
    }
  }
  if (!ok) return sendJson(409, "{\"error\":" + jsonText(error.c_str()) + "}");
  String url = "http://" + server.hostHeader() + "/api/files/local/" + upName;
  server.sendHeader("Location", url);
  sendJson(201, "{\"done\":true,\"files\":{\"local\":{\"name\":\"" + upName + "\",\"path\":\"" + upName +
                    "\",\"origin\":\"local\",\"refs\":{\"resource\":\"" + url + "\"}}}}");
}

void slicerPrinter() {
  if (!slicerAllowed()) return;
  Locked l;
  if (!engine.linked()) return sendJson(409, "{\"error\":\"The printer is not connected.\"}");
  PrinterEngine::State s = engine.state();
  auto flag = [](bool b) { return b ? "true" : "false"; };
  auto temp = [](float now, float target) { return "{\"actual\":" + String(now, 1) + ",\"target\":" + String(target, 1) + "}"; };
  sendJson(200, "{\"temperature\":{\"tool0\":" + temp(engine.hotend, engine.hotendTarget) + ",\"bed\":" + temp(engine.bed, engine.bedTarget) +
                    "},\"state\":{\"text\":\"" + engine.stateName() + "\",\"flags\":{\"operational\":true,\"error\":false,\"closedOrError\":false" +
                    ",\"ready\":" + flag(s == PrinterEngine::IDLE) + ",\"paused\":" + flag(s == PrinterEngine::PAUSED) +
                    ",\"pausing\":" + flag(s == PrinterEngine::PAUSING) + ",\"cancelling\":" + flag(s == PrinterEngine::CANCELLING) +
                    ",\"printing\":" + flag(engine.busy() && s != PrinterEngine::PAUSED && s != PrinterEngine::CANCELLING) + "}}}");
}

void slicerJob() {
  if (!slicerAllowed()) return;
  static const char* names[] = {"Operational", "Printing", "Pausing", "Paused", "Printing", "Cancelling", "Printing"};
  Locked l;
  int left = engine.remainingSeconds();
  bool busy = engine.busy();
  sendJson(200, "{\"job\":{\"file\":{\"name\":" + jsonText(busy ? engine.fileName() : "") + "}},\"progress\":{\"completion\":" +
                    String(busy && engine.fileSize() ? 100.0f * engine.filePos() / engine.fileSize() : 0.0f, 1) +
                    ",\"printTime\":" + String(busy ? engine.elapsedSeconds(millis()) : 0) + ",\"printTimeLeft\":" + (left < 0 ? String("null") : String(left)) +
                    "},\"state\":\"" + (engine.linked() ? names[engine.state()] : "Offline") + "\"}");
}

void slicerJobCommand() {
  if (!slicerAllowed()) return;
  String body = server.arg("plain");
  bool ok = false;
  {
    Locked l;
    if (body.indexOf("\"cancel\"") >= 0) ok = engine.cancel();
    else if (body.indexOf("\"pause\"") >= 0) {
      if (body.indexOf("\"resume\"") >= 0) ok = engine.resume();
      else if (body.indexOf("\"toggle\"") >= 0 && engine.state() == PrinterEngine::PAUSED) ok = engine.resume();
      else ok = engine.pause();
    }
  }
  if (ok) server.send(204);
  else sendJson(409, "{\"error\":\"That is not possible right now.\"}");
}

void handleInfo() {
  server.sendHeader("Cache-Control", "no-store");
  sendJson(200, "{\"key\":\"" + apiKey + "\",\"ip\":\"" + WiFi.localIP().toString() + "\",\"pla\":[" + PREHEAT_PLA_NOZZLE + "," + PREHEAT_PLA_BED +
                    "],\"petg\":[" + PREHEAT_PETG_NOZZLE + "," + PREHEAT_PETG_BED + "],\"offMin\":" + PREHEAT_OFF_MIN + "}");
}

// ------------------------------------------------------------------------ WiFi

String setupPage;

void buildSetupPage() {
  String options;
  int n = WiFi.scanNetworks();
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i);
    s.replace("&", "&amp;");
    s.replace("\"", "&quot;");
    s.replace("<", "&lt;");
    if (s.length()) options += "<option value=\"" + s + "\">";
  }
  WiFi.scanDelete();
  setupPage = FPSTR(PAGE_SETUP);
  setupPage.replace("%OPTIONS%", options);
}

void handleSetupSave() {
  String ssid = server.arg("ssid"), pass = server.arg("pass");
  if (ssid.isEmpty() || ssid.length() > 32 || pass.length() > 63) return reply(400, "Check the network name and password.");
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  server.send(200, "text/html",
              "<!DOCTYPE html><meta name=viewport content='width=device-width'><body style='font:18px sans-serif;padding:24px'>"
              "Saved. Go back to your normal WiFi and open <b>http://" DEVICE_NAME ".local</b> in about 20 seconds. "
              "The address also appears on the printer's screen.");
  delay(1500);
  ESP.restart();
}

void startWifi() {
  prefs.begin("wifi", false);
  String ssid = prefs.getString("ssid", ""), pass = prefs.getString("pass", "");
  setupMode = ssid.isEmpty();
  WiFi.setHostname(DEVICE_NAME);
  if (setupMode) {
    WiFi.mode(WIFI_AP_STA);  // station side is only for finding networks
    buildSetupPage();
    WiFi.softAP(SETUP_AP_NAME, SETUP_AP_PASS);
    dns.start(53, "*", WiFi.softAPIP());
    Serial.printf("Join the WiFi \"%s\" (password %s) and open http://%s\n", SETUP_AP_NAME, SETUP_AP_PASS,
                  WiFi.softAPIP().toString().c_str());
  } else {
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.setAutoReconnect(true);
    WiFi.begin(ssid, pass);
    Serial.printf("Connecting to %s\n", ssid.c_str());
  }
}

void startServer() {
  static const char* headers[] = {"X-Printer", "X-Name", "X-Size", "X-Api-Key", "Content-Type", "Content-Length"};
  server.collectHeaders(headers, 6);
  if (setupMode) {
    server.on("/setup", HTTP_POST, handleSetupSave);
    server.on("/", HTTP_GET, [] { server.send(200, "text/html", setupPage); });
    server.onNotFound([] {  // makes phones and PCs open the setup page by themselves
      server.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/");
      server.send(302, "text/plain", "");
    });
  } else {
    server.on("/", HTTP_GET, [] { server.send_P(200, "text/html", PAGE_MAIN); });
    server.on("/api/status", HTTP_GET, handleStatus);
    server.on("/api/files", HTTP_GET, handleFiles);
    server.on("/api/upload", HTTP_POST, uploadDone, uploadChunk);
    server.on("/api/print", HTTP_POST, handlePrint);
    server.on("/api/delete", HTTP_POST, handleDelete);
    server.on("/api/pause", HTTP_POST, [] { control(&PrinterEngine::pause, "Nothing is printing."); });
    server.on("/api/resume", HTTP_POST, [] { control(&PrinterEngine::resume, "The print is not paused."); });
    server.on("/api/cancel", HTTP_POST, [] { control(&PrinterEngine::cancel, "There is nothing to cancel."); });
    server.on("/api/stop", HTTP_POST, handleEmergencyStop);
    server.on("/api/preheat", HTTP_POST, handlePreheat);
    server.on("/api/home", HTTP_POST, handleHome);
    server.on("/api/move", HTTP_POST, handleMove);
    server.on("/api/info", HTTP_GET, handleInfo);
    // OctoPrint addresses for slicers
    server.on("/api/version", HTTP_GET, [] {
      if (slicerAllowed()) sendJson(200, "{\"api\":\"0.1\",\"server\":\"1.10.0\",\"text\":\"OctoPrint compatible (Ender3Wireless)\"}");
    });
    server.on("/api/settings", HTTP_GET, [] {
      if (slicerAllowed()) sendJson(200, "{\"feature\":{\"sdSupport\":false}}");
    });
    server.on("/api/printerprofiles", HTTP_GET, [] {
      if (slicerAllowed()) sendJson(200, "{\"profiles\":{}}");
    });
    server.on("/api/login", HTTP_POST, [] {
      if (slicerAllowed()) sendJson(200, "{\"name\":\"printer\"}");
    });
    server.on("/api/files/local", HTTP_POST, slicerDone, slicerChunk);
    server.on("/api/printer", HTTP_GET, slicerPrinter);
    server.on("/api/job", HTTP_GET, slicerJob);
    server.on("/api/job", HTTP_POST, slicerJobCommand);
    server.onNotFound([] { reply(404, "Not found"); });
  }
  server.begin();
}

// Hold BOOT for 3 seconds to forget the WiFi. Ignored during a print.
void checkResetButton() {
  static uint32_t since = 0;
  if (digitalRead(WIFI_RESET_PIN) == HIGH) since = 0;
  else if (!since) since = millis() | 1;
  else if (millis() - since > 3000 && !isBusy()) {
    prefs.clear();
    Serial.println("WiFi settings cleared, restarting");
    delay(200);
    ESP.restart();
  }
}

void showAddress() {
  static bool was = false;
  bool on = WiFi.status() == WL_CONNECTED;
  if (on && !was) {
    String ip = WiFi.localIP().toString();
    Serial.printf("Open http://%s.local or http://%s\n", DEVICE_NAME, ip.c_str());
    MDNS.end();
    if (MDNS.begin(DEVICE_NAME)) MDNS.addService("http", "tcp", 80);
    Locked l;
    engine.setLcdText(ip.c_str());
  }
  was = on;
}

void setup() {
  Serial.begin(115200);
  Serial.println("\nEnder 3 wireless printing");
  pinMode(WIFI_RESET_PIN, INPUT_PULLUP);
  engineLock = xSemaphoreCreateMutex();
  startStorage();
  refreshFiles();
  Serial2.setRxBufferSize(2048);
  Serial2.begin(PRINTER_BAUD, SERIAL_8N1, PRINTER_RX_PIN, PRINTER_TX_PIN);
  xTaskCreatePinnedToCore(printerTask, "printer", 8192, nullptr, 3, nullptr, 1);
  startWifi();
  loadApiKey();
  startServer();
}

void loop() {
  if (setupMode) dns.processNextRequest();
  else showAddress();
  server.handleClient();
  checkResetButton();
  delay(1);
}
