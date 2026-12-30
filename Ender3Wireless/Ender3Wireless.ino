// Wireless printing for an Ender 3 Pro with an SKR Mini E3 V2.
// Upload G-code from a browser, then print it over the board's TFT serial pins.
// Settings are in config.h.
// Made by Alaric Shiran

#include <DNSServer.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <SD.h>
#include <SPI.h>
#include <WiFi.h>
#include <atomic>
#include <vector>
#include <esp_netif.h>
#include <lwip/dns.h>
#include <lwip/netif.h>
#include <mbedtls/sha256.h>

#include "HttpServer.h"
#include "PrinterEngine.h"
#include "config.h"
#include "page.h"

static const char* DIR_PATH = "/gcode";
static const char* TEMP_PATH = "/gcode/upload.tmp";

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

// Reads ahead in a task of its own, so that the next lines are already in memory
// when the printer asks for them, even if the SD card takes a short break.
struct StoredFile : GcodeFile {
  static const size_t AHEAD = 16384, CHUNK = 2048;
  File f;
  StreamBufferHandle_t ahead = nullptr;
  TaskHandle_t task = nullptr;
  uint32_t length = 0;
  volatile bool reading = false, stop = false;

  void begin() {
    ahead = xStreamBufferCreate(AHEAD, 1);
    xTaskCreatePinnedToCore([](void* me) { ((StoredFile*)me)->readAhead(); }, "file", 4096, this, 3, &task, 1);
  }
  void readAhead() {
    static uint8_t chunk[CHUNK];
    for (;;) {
      ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
      while (reading && !stop) {
        size_t n = f.read(chunk, CHUNK), sent = 0;
        if (!n || n > CHUNK) break;  // the end, or the card failed
        while (sent < n && !stop) sent += xStreamBufferSend(ahead, chunk + sent, n - sent, pdMS_TO_TICKS(50));
      }
      if (f) f.close();
      reading = false;
    }
  }
  bool open(const char* name) override {
    close();
    for (int i = 0; reading && i < 200; i++) delay(5);  // the last print may still be letting go
    if (!store || reading) return false;
    f = store->open(String(DIR_PATH) + "/" + name, FILE_READ);
    if (!f || f.isDirectory()) return false;
    length = f.size();
    xStreamBufferReset(ahead);
    stop = false;
    reading = true;
    xTaskNotifyGive(task);
    return true;
  }
  bool ready() override {
    bool ended = !reading;  // look at this first: the last bytes arrive before it changes
    return ended || xStreamBufferBytesAvailable(ahead) >= 1024;
  }
  int read(char* buf, size_t len) override {
    for (;;) {
      bool ended = !reading;
      size_t n = xStreamBufferReceive(ahead, buf, len, ended ? 0 : pdMS_TO_TICKS(20));
      if (n || ended) return n;
    }
  }
  uint32_t size() override { return length; }
  void close() override { stop = true; }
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

// Everything the website shows, copied in one go. Building the answer and sending
// it then happens without holding up the printer.
struct Snapshot {
  bool linked, busy, heating, failed, canMove;
  PrinterEngine::State state;
  const char* stateName;
  std::string message, file;
  uint32_t size, pos, elapsed;
  int left;
  float hot, hotT, bed, bedT;

  Snapshot() {
    Locked l;
    linked = engine.linked(), busy = engine.busy(), heating = engine.heating(), failed = engine.lastFailed(), canMove = engine.canMove();
    state = engine.state(), stateName = engine.stateName();
    message = engine.message(), file = engine.fileName();
    size = engine.fileSize(), pos = engine.filePos(), elapsed = engine.elapsedSeconds(millis()), left = engine.remainingSeconds();
    hot = engine.hotend, hotT = engine.hotendTarget, bed = engine.bed, bedT = engine.bedTarget;
  }
};

TaskHandle_t printerHandle = nullptr;

// Makes the printer task act now instead of at its next look
void wakePrinter() {
  if (printerHandle) xTaskNotifyGive(printerHandle);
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
    // Sleeps until the printer answers, a button is pressed, or 5 ms have passed.
    if (!more) ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5));
  }
}

// --------------------------------------------------------------------- storage

void startStorage() {
  SPI.begin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CS_PIN);
  // Try the normal speed first, then a slow one for long or loose wires.
  onSD = SD.begin(SD_CS_PIN, SPI, SD_SPEED_HZ) || (SD.end(), SD.begin(SD_CS_PIN, SPI, 1000000));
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

// ------------------------------------------------------------ website password
// Kept in flash as a salted hash. A login gives the browser a random session
// cookie, which also survives a restart of the ESP32.

static const unsigned MIN_PASSWORD = 4, MAX_PASSWORD = 63;
String passSalt, passHash, sessionId;  // no password is set while passHash is empty

String randomHex(int words) {
  String out;
  for (int i = 0; i < words; i++) {
    char part[9];
    snprintf(part, sizeof part, "%08lx", (unsigned long)esp_random());
    out += part;
  }
  return out;
}

String hashPassword(const String& salt, const String& password) {
  String text = salt + password;
  uint8_t sum[32];
  mbedtls_sha256((const uint8_t*)text.c_str(), text.length(), sum, 0);
  String out;
  for (uint8_t b : sum) {
    char part[3];
    snprintf(part, sizeof part, "%02x", b);
    out += part;
  }
  return out;
}

void loadPassword() {
  passSalt = prefs.getString("salt", "");
  passHash = prefs.getString("hash", "");
  sessionId = prefs.getString("session", "");
}

// Also ends every login made with the old password.
void savePassword(const String& password) {
  passSalt = randomHex(4);
  passHash = hashPassword(passSalt, password);
  sessionId = randomHex(4);
  prefs.putString("salt", passSalt);
  prefs.putString("hash", passHash);
  prefs.putString("session", sessionId);
}

bool passwordOk(const String& p) { return p.length() >= MIN_PASSWORD && p.length() <= MAX_PASSWORD; }

bool loggedIn(Http& h) {
  if (passHash.isEmpty()) return true;
  if (sessionId.length() != 32) return false;
  String c = "; " + h.header("Cookie") + ";";
  return c.indexOf("; session=" + sessionId + ";") >= 0;
}

void giveSession(Http& h) {
  h.add("Set-Cookie", "session=" + sessionId + "; Path=/; Max-Age=31536000; HttpOnly; SameSite=Strict");
}

// Five wrong guesses, then a 30 second wait. People already logged in don't notice.
bool checkPassword(Http& h, const String& given) {
  static int wrong = 0;
  static uint32_t lockedAt = 0;
  if (wrong >= 5) {
    if (millis() - lockedAt < 30000) {
      h.text(429, "Too many wrong tries. Wait 30 seconds.");
      return false;
    }
    wrong = 0;
  }
  if (hashPassword(passSalt, given) == passHash) {
    wrong = 0;
    return true;
  }
  if (++wrong >= 5) lockedAt = millis();
  h.text(403, "Wrong password.");
  return false;
}

void handleLogin(Http& h) {
  if (passHash.length() && !checkPassword(h, h.arg("pass"))) return;
  giveSession(h);
  h.text(200, "ok");
}

bool needLogin(Http& h) {
  if (loggedIn(h)) return false;
  h.text(401, "Log in first.");
  return true;
}

// Other websites open in the same browser can't send this header, so they
// can't start a print behind your back.
bool allowed(Http& h) {
  if (h.header("X-Printer") != "1") {
    h.text(403, "Use the printer's own page.");
    return false;
  }
  return !needLogin(h);
}

// Set the first password, or change it
void handlePassword(Http& h) {
  if (!allowed(h)) return;
  String fresh = h.arg("new");
  if (!passwordOk(fresh)) return h.text(400, "Use 4 to 63 characters.");
  if (passHash.length() && !checkPassword(h, h.arg("old"))) return;
  savePassword(fresh);
  giveSession(h);
  h.text(200, "ok");
}

// Logs out this browser only
void handleLogout(Http& h) {
  if (!allowed(h)) return;
  h.add("Set-Cookie", "session=; Path=/; Max-Age=0; HttpOnly; SameSite=Strict");
  h.text(200, "ok");
}

void sendJson(Http& h, int code, const String& j) {
  h.add("Cache-Control", "no-store");
  h.send(code, "application/json", j);
}

const char* yesNo(bool b) { return b ? "true" : "false"; }

std::atomic<uint32_t> filesVersion{1};  // tells every open page when to fetch the list again
std::atomic<bool> uploading{false};
std::atomic<uint32_t> uploadGot{0}, uploadSize{0};  // for the upload bar

void handleStatus(Http& h) {
  if (needLogin(h)) return;
  Snapshot s;
  char numbers[400];
  snprintf(numbers, sizeof numbers,
           "{\"linked\":%s,\"state\":\"%s\",\"heating\":%s,\"failed\":%s,\"canMove\":%s,\"size\":%lu,\"pos\":%lu,\"elapsed\":%lu,"
           "\"left\":%d,\"hot\":%.1f,\"hotT\":%.1f,\"bed\":%.1f,\"bedT\":%.1f,\"files\":%lu,\"uploading\":%s,\"got\":%lu,\"of\":%lu",
           yesNo(s.linked), s.stateName, yesNo(s.heating), yesNo(s.failed), yesNo(s.canMove), (unsigned long)s.size, (unsigned long)s.pos,
           (unsigned long)s.elapsed, s.left, s.hot, s.hotT, s.bed, s.bedT, (unsigned long)filesVersion.load(), yesNo(uploading),
           (unsigned long)uploadGot.load(), (unsigned long)uploadSize.load());
  String j;
  j.reserve(500);
  j = numbers;
  j += ",\"message\":";
  j += jsonText(s.message);
  j += ",\"file\":";
  j += jsonText(s.file);
  j += "}";
  sendJson(h, 200, j);
}

// The list is kept in memory, so opening the page never has to wait for the SD
// card, and doesn't compete with a print for it.
struct Entry {
  String name;
  uint32_t size;
};
std::vector<Entry> files;
uint64_t spaceLeft = 0;
bool filesRead = false;
SemaphoreHandle_t filesLock;

struct FilesLocked {
  FilesLocked() { xSemaphoreTake(filesLock, portMAX_DELAY); }
  ~FilesLocked() { xSemaphoreGive(filesLock); }
};

void readFiles() {
  std::vector<Entry> found;
  if (store) {
    File dir = store->open(DIR_PATH);
    while (dir) {
      File f = dir.openNextFile();
      if (!f) break;
      if (!f.isDirectory() && validName(f.name())) found.push_back({f.name(), (uint32_t)f.size()});
    }
  }
  uint64_t space = freeSpace();
  FilesLocked l;
  files.swap(found);
  spaceLeft = space;
  filesRead = true;
  filesVersion++;
}

// Newest first. A size of 0 means that the file is gone.
void fileChanged(const String& name, uint32_t size) {
  uint64_t space = freeSpace();
  FilesLocked l;
  for (size_t i = 0; i < files.size(); i++) {
    if (files[i].name.equalsIgnoreCase(name)) files.erase(files.begin() + i--);
  }
  if (size) files.insert(files.begin(), {name, size});
  spaceLeft = space;
  filesVersion++;
}

void handleFiles(Http& h) {
  if (needLogin(h)) return;
  String j;
  {
    FilesLocked l;
    j.reserve(80 + files.size() * 60);
    j = "{\"ready\":" + String(yesNo(filesRead)) + ",\"sd\":" + yesNo(onSD) + ",\"free\":" + String(spaceLeft) + ",\"files\":[";
    for (size_t i = 0; i < files.size(); i++) {
      if (i) j += ',';
      j += "{\"name\":\"" + files[i].name + "\",\"size\":" + String(files[i].size) + "}";
    }
  }
  sendJson(h, 200, j + "]}");
}

// One file on its way in. It is written in large pieces, which SD cards handle
// much faster than many small ones.
struct Upload {
  static const size_t PIECE = 16384;
  File file;
  String name, error;
  size_t got = 0, filled = 0;
  bool mine = false;
  std::unique_ptr<uint8_t[]> piece{new (std::nothrow) uint8_t[PIECE]};

  void begin(const String& n, uint64_t size) {
    if (mine) return fail("Send one file at a time.");
    name = n;
    if (!piece) return fail("The ESP32 is short of memory. Try again in a moment.");
    if (uploading.exchange(true)) return fail("Another upload is still running.");
    mine = true;
    uploadGot = 0;
    uploadSize = size;
    if (isBusy()) fail("You can upload again when this print ends.");
    else if (!store) fail("There is nowhere to store files.");
    else if (!validName(name)) fail("That file name can't be used.");
    else if (size + 65536 > freeSpace()) fail(onSD ? "The SD card is too full." : "Too big for the ESP32's own memory. Add the SD card module.");
    else if (!(file = store->open(TEMP_PATH, FILE_WRITE))) fail("The file could not be saved.");
  }
  void fail(const char* why) {
    if (error.isEmpty()) error = why;
  }
  bool good() const { return mine && error.isEmpty(); }
  void add(const uint8_t* data, size_t len) {
    got += len;
    while (len && good()) {
      size_t n = min(len, PIECE - filled);
      memcpy(piece.get() + filled, data, n);
      filled += n;
      data += n;
      len -= n;
      if (filled == PIECE) save();
    }
  }
  void save() {
    if (good() && filled && file.write(piece.get(), filled) != filled) fail("Saving failed. The storage may be full.");
    uploadGot += filled;
    filled = 0;
  }
  // Gives the finished file its real name. False if anything went wrong.
  bool finish() {
    if (!got) fail("The upload was incomplete. Try again.");
    save();
    if (file) file.close();
    if (good()) {
      String path = pathOf(name);
      store->remove(path);
      if (!store->rename(TEMP_PATH, path)) fail("The file could not be saved.");
      else fileChanged(name, got);
    }
    bool ok = error.isEmpty();
    release();
    return ok;
  }
  void release() {
    if (!mine) return;
    if (file) file.close();
    if (error.length() && store) store->remove(TEMP_PATH);
    mine = false;
    uploading = false;
  }
  ~Upload() {
    if (mine) fail("cut off");
    release();
  }
};

bool startPrint(const String& name, std::string& why) {
  bool ok;
  {
    Locked l;
    if (uploading) {
      why = "Wait until the upload has finished.";
      return false;
    }
    ok = engine.start(name.c_str(), why);
  }
  wakePrinter();
  return ok;
}

// Upload from the website: the file is the whole request body.
void receiveUpload(Http& h, const String& problem) {
  Upload up;
  if (problem.length()) up.fail(problem.c_str());
  else up.begin(h.header("X-Name"), h.left());
  while (up.good() && h.left()) {
    int n = h.read(up.piece.get() + up.filled, Upload::PIECE - up.filled);
    if (n < 0) break;
    up.got += n;
    up.filled += n;
    if (up.filled == Upload::PIECE) up.save();
  }
  if (up.error.length()) h.skipBody();
  if (h.broken()) return;  // the sender went away, and the half file is removed
  if (up.finish()) h.text(200, "ok");
  else h.text(problem.startsWith("Log in") ? 401 : 409, up.error.c_str());
}

void handleUpload(Http& h) {
  const char* problem = h.header("X-Printer") != "1" ? "Use the printer's own page." : !loggedIn(h) ? "Log in first." : "";
  if (!runInBackground(h, receiveUpload, problem)) h.text(409, "The ESP32 is busy. Try again in a moment.");
}

void answer(Http& h, const char* problem) {
  wakePrinter();
  if (problem) h.text(409, problem);
  else h.text(200, "ok");
}

void handlePrint(Http& h) {
  if (!allowed(h)) return;
  String name = h.arg("name");
  if (!validName(name)) return h.text(400, "That file name can't be used.");
  std::string why;
  answer(h, startPrint(name, why) ? nullptr : why.c_str());
}

void handleDelete(Http& h) {
  if (!allowed(h)) return;
  String name = h.arg("name");
  if (!store || !validName(name)) return h.text(400, "That file name can't be used.");
  if (isBusy()) return h.text(409, "Files can't be deleted during a print.");
  if (!store->remove(pathOf(name))) return h.text(404, "That file was not found.");
  fileChanged(name, 0);
  h.text(200, "ok");
}

void control(Http& h, bool (PrinterEngine::*action)(), const char* refused) {
  if (!allowed(h)) return;
  bool ok;
  {
    Locked l;
    ok = (engine.*action)();
  }
  answer(h, ok ? nullptr : refused);
}

void handleEmergencyStop(Http& h) {
  if (!allowed(h)) return;
  {
    Locked l;
    engine.emergencyStop();
  }
  answer(h, nullptr);
}

void handlePreheat(Http& h) {
  if (!allowed(h)) return;
  String what = h.arg("what");
  const char* problem = "Unknown preheat setting.";
  {
    Locked l;
    if (what == "pla") problem = engine.preheat(PREHEAT_PLA_NOZZLE, PREHEAT_PLA_BED);
    else if (what == "petg") problem = engine.preheat(PREHEAT_PETG_NOZZLE, PREHEAT_PETG_BED);
    else if (what == "off") problem = engine.coolDown();
  }
  answer(h, problem);
}

void handleHome(Http& h) {
  if (!allowed(h)) return;
  const char* problem;
  {
    Locked l;
    problem = engine.home();
  }
  answer(h, problem);
}

void handleMove(Http& h) {
  if (!allowed(h)) return;
  String axis = h.arg("axis");
  float mm = h.arg("mm").toFloat();
  const char* problem;
  {
    Locked l;
    problem = engine.move(axis.length() == 1 ? axis[0] : '?', mm);
  }
  answer(h, problem);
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
    apiKey = randomHex(4);
    p.putString("key", apiKey);
  }
}

bool hasKey(Http& h) { return h.header("X-Api-Key") == apiKey; }

bool slicerAllowed(Http& h) {
  if (hasKey(h)) return true;
  sendJson(h, 403, "{\"error\":\"Wrong API key. Copy it from the printer's website.\"}");
  return false;
}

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

struct SlicerUpload : FormParts {
  Upload up;
  size_t size;
  bool print = false;
  void fileStart(const String& fileName) override { up.begin(cleanName(fileName), size); }
  void fileData(const uint8_t* data, size_t len) override { up.add(data, len); }
  void field(const String& name, const String& value) override {
    if (name == "print") print = value == "true";
  }
};

void receiveSlicerUpload(Http& h, const String& problem) {
  SlicerUpload form;
  form.size = h.left();
  if (problem.isEmpty() && !readMultipart(h, form)) form.up.fail("The upload was incomplete. Try again.");
  h.skipBody();
  if (h.broken()) return;
  if (problem.length()) return (void)slicerAllowed(h);  // says why
  String error;
  if (!form.up.finish()) error = form.up.error;
  const String& name = form.up.name;
  std::string why;
  if (error.isEmpty() && form.print && !startPrint(name, why)) error = "The file was saved, but the print did not start. " + String(why.c_str());
  if (error.length()) return sendJson(h, 409, "{\"error\":" + jsonText(error.c_str()) + "}");
  String url = "http://" + h.header("Host") + "/api/files/local/" + name;
  h.add("Location", url);
  sendJson(h, 201, "{\"done\":true,\"files\":{\"local\":{\"name\":\"" + name + "\",\"path\":\"" + name +
                       "\",\"origin\":\"local\",\"refs\":{\"resource\":\"" + url + "\"}}}}");
}

void slicerFile(Http& h) {
  if (!runInBackground(h, receiveSlicerUpload, hasKey(h) ? "" : "key")) sendJson(h, 409, "{\"error\":\"The ESP32 is busy.\"}");
}

void slicerPrinter(Http& h) {
  if (!slicerAllowed(h)) return;
  Snapshot s;
  if (!s.linked) return sendJson(h, 409, "{\"error\":\"The printer is not connected.\"}");
  bool paused = s.state == PrinterEngine::PAUSED, cancelling = s.state == PrinterEngine::CANCELLING;
  auto temp = [](float now, float target) { return "{\"actual\":" + String(now, 1) + ",\"target\":" + String(target, 1) + "}"; };
  sendJson(h, 200, "{\"temperature\":{\"tool0\":" + temp(s.hot, s.hotT) + ",\"bed\":" + temp(s.bed, s.bedT) +
                       "},\"state\":{\"text\":\"" + s.stateName + "\",\"flags\":{\"operational\":true,\"error\":false,\"closedOrError\":false" +
                       ",\"ready\":" + yesNo(!s.busy) + ",\"paused\":" + yesNo(paused) + ",\"pausing\":" + yesNo(s.state == PrinterEngine::PAUSING) +
                       ",\"cancelling\":" + yesNo(cancelling) + ",\"printing\":" + yesNo(s.busy && !paused && !cancelling) + "}}}");
}

void slicerJob(Http& h) {
  if (!slicerAllowed(h)) return;
  static const char* names[] = {"Operational", "Printing", "Pausing", "Paused", "Printing", "Cancelling", "Printing"};
  Snapshot s;
  sendJson(h, 200, "{\"job\":{\"file\":{\"name\":" + jsonText(s.busy ? s.file : "") + "}},\"progress\":{\"completion\":" +
                       String(s.busy && s.size ? 100.0f * s.pos / s.size : 0.0f, 1) + ",\"printTime\":" + String(s.busy ? s.elapsed : 0) +
                       ",\"printTimeLeft\":" + (s.left < 0 ? String("null") : String(s.left)) + "},\"state\":\"" +
                       (s.linked ? names[s.state] : "Offline") + "\"}");
}

void slicerJobCommand(Http& h) {
  if (!slicerAllowed(h)) return;
  const String& body = h.body();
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
  wakePrinter();
  if (ok) h.send(204, "", "");
  else sendJson(h, 409, "{\"error\":\"That is not possible right now.\"}");
}

// Fixed answers that slicers ask for before they send anything
void slicerFixed(Http& h, const char* json) {
  if (slicerAllowed(h)) sendJson(h, 200, json);
}

void handleInfo(Http& h) {
  if (needLogin(h)) return;
  char j[320];
  snprintf(j, sizeof j, "{\"key\":\"%s\",\"ip\":\"%s\",\"pla\":[%d,%d],\"petg\":[%d,%d],\"offMin\":%d,\"password\":%s}", apiKey.c_str(),
           WiFi.localIP().toString().c_str(), PREHEAT_PLA_NOZZLE, PREHEAT_PLA_BED, PREHEAT_PETG_NOZZLE, PREHEAT_PETG_BED, PREHEAT_OFF_MIN,
           yesNo(passHash.length()));
  sendJson(h, 200, j);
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

void handleSetupSave(Http& h) {
  String ssid = h.arg("ssid"), pass = h.arg("pass"), site = h.arg("site");
  if (ssid.isEmpty() || ssid.length() > 32 || pass.length() > 63) return h.text(400, "Check the network name and password.");
  if (!passwordOk(site)) return h.text(400, "The website password needs 4 to 63 characters.");
  savePassword(site);
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  h.text(200, "Saved. Go back to your normal WiFi and open http://" DEVICE_NAME ".local in about 20 seconds. "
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

// ----------------------------------------------------- nothing leaves your home
// Nothing in this program contacts the internet. To make sure of it, forget the
// router's gateway and DNS addresses: the network code then has no way to send
// anything beyond the home network, and can't answer anyone outside it either.

esp_err_t forgetGateway(void*) {
  struct netif* n;
  NETIF_FOREACH(n) {
    if (!ip4_addr_isany_val(*netif_ip4_gw(n))) netif_set_gw(n, IP4_ADDR_ANY4);
  }
  for (int i = 0; i < DNS_MAX_SERVERS; i++) dns_setserver(i, nullptr);
  return ESP_OK;
}

// The router repeats its address now and then, so this has to be repeated too.
void stayLocal() {
  static uint32_t last = 0;
  if (millis() - last < 500) return;
  last = millis();
  esp_netif_tcpip_exec(forgetGateway, nullptr);
}

// The browser keeps its copy of a page and only asks whether it has changed, so
// opening the site again is almost instant.
struct Page {
  const char* html;
  String tag;
  Page(const char* text) : html(text) {
    uint32_t sum = 2166136261u;
    for (const char* p = text; *p; p++) sum = (sum ^ (uint8_t)*p) * 16777619u;
    tag = "\"" + String(sum, HEX) + "\"";
  }
  void send(Http& h) const {
    // Tells the browser to refuse any connection from our pages to other addresses
    h.add("Content-Security-Policy",
          "default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; connect-src 'self'; "
          "form-action 'self'; base-uri 'none'; frame-ancestors 'none'");
    h.add("Referrer-Policy", "no-referrer");
    h.add("Cache-Control", "no-cache");  // ask every time: the same address shows the login or the site
    h.add("Vary", "Cookie");
    h.add("ETag", tag);
    if (h.header("If-None-Match") == tag) h.send(304, "", "");
    else h.send(200, "text/html", html, strlen(html));
  }
};

void handleHomePage(Http& h) {
  static const Page site(PAGE_MAIN), login(PAGE_LOGIN);
  (loggedIn(h) ? site : login).send(h);
}

static const Route SITE[] = {
    {"/", HTTP_GET, handleHomePage},
    {"/api/enter", HTTP_POST, handleLogin},
    {"/api/leave", HTTP_POST, handleLogout},
    {"/api/password", HTTP_POST, handlePassword},
    {"/api/status", HTTP_GET, handleStatus},
    {"/api/files", HTTP_GET, handleFiles},
    {"/api/info", HTTP_GET, handleInfo},
    {"/api/upload", HTTP_POST, handleUpload},
    {"/api/print", HTTP_POST, handlePrint},
    {"/api/delete", HTTP_POST, handleDelete},
    {"/api/pause", HTTP_POST, [](Http& h) { control(h, &PrinterEngine::pause, "Nothing is printing."); }},
    {"/api/resume", HTTP_POST, [](Http& h) { control(h, &PrinterEngine::resume, "The print is not paused."); }},
    {"/api/cancel", HTTP_POST, [](Http& h) { control(h, &PrinterEngine::cancel, "There is nothing to cancel."); }},
    {"/api/stop", HTTP_POST, handleEmergencyStop},
    {"/api/preheat", HTTP_POST, handlePreheat},
    {"/api/home", HTTP_POST, handleHome},
    {"/api/move", HTTP_POST, handleMove},
    // OctoPrint addresses for slicers
    {"/api/version", HTTP_GET, [](Http& h) { slicerFixed(h, "{\"api\":\"0.1\",\"server\":\"1.10.0\",\"text\":\"OctoPrint compatible (Ender3Wireless)\"}"); }},
    {"/api/settings", HTTP_GET, [](Http& h) { slicerFixed(h, "{\"feature\":{\"sdSupport\":false}}"); }},
    {"/api/printerprofiles", HTTP_GET, [](Http& h) { slicerFixed(h, "{\"profiles\":{}}"); }},
    {"/api/login", HTTP_POST, [](Http& h) { slicerFixed(h, "{\"name\":\"printer\"}"); }},
    {"/api/files/local", HTTP_POST, slicerFile},
    {"/api/printer", HTTP_GET, slicerPrinter},
    {"/api/job", HTTP_GET, slicerJob},
    {"/api/job", HTTP_POST, slicerJobCommand},
};

static const Route SETUP[] = {
    {"/", HTTP_GET, [](Http& h) { h.send(200, "text/html", setupPage); }},
    {"/setup", HTTP_POST, handleSetupSave},
};

void startServer() {
  bool ok = setupMode ? startHttpServer(SETUP, sizeof SETUP / sizeof *SETUP,
                                        [](Http& h) {  // makes phones and PCs open the setup page by themselves
                                          h.add("Location", "http://" + WiFi.softAPIP().toString() + "/");
                                          h.text(302, "");
                                        })
                      : startHttpServer(SITE, sizeof SITE / sizeof *SITE, [](Http& h) { h.text(404, "Not found"); });
  if (!ok) Serial.println("The website could not start");
}

// Hold BOOT for 3 seconds to forget the WiFi and the website password. Ignored during a print.
void checkResetButton() {
  static uint32_t since = 0;
  if (digitalRead(WIFI_RESET_PIN) == HIGH) since = 0;
  else if (!since) since = millis() | 1;
  else if (millis() - since > 3000 && !isBusy()) {
    prefs.clear();
    Serial.println("WiFi and password cleared, restarting");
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
  filesLock = xSemaphoreCreateMutex();
  startStorage();
  gcodeFile.begin();
  Serial2.setRxBufferSize(2048);
  Serial2.begin(PRINTER_BAUD, SERIAL_8N1, PRINTER_RX_PIN, PRINTER_TX_PIN);
  Serial2.setRxTimeout(1);  // report an answer as soon as it is complete
  Serial2.onReceive(wakePrinter);
  xTaskCreatePinnedToCore(printerTask, "printer", 8192, nullptr, 5, &printerHandle, 1);
  startWifi();
  loadPassword();
  loadApiKey();
  startServer();
  readFiles();  // last, because a full card takes a moment and the site can open meanwhile
}

// The website, the uploads and the printer each have their own task. Only small
// chores are left for here.
void loop() {
  if (setupMode) dns.processNextRequest();
  else {
    showAddress();
    stayLocal();
  }
  checkResetButton();
  delay(10);
}
