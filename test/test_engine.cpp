// Made by Alaric Shiran
// Runs the real print engine against a simulated Marlin printer.
#include "../Ender3Wireless/PrinterEngine.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>
#include <cmath>
#include <cctype>
using namespace std;

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("  FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

struct Sim : SerialPort {
  bool emergencyParser = true, newMarlin = true, dead = false, halted = false;
  double loss = 0;             // chance per byte of corruption, both directions
  double loseOk = 0;           // chance an ok disappears
  mt19937 rng{42};
  uint32_t t = 0;
  long lastN = 0;
  string in; deque<pair<string,uint32_t>> cmds; deque<char> out;
  vector<string> done;
  uint32_t busyUntil = 0, nextBusy = 0; bool running = false;
  double hot = 20, bed = 20, hotT = 0, bedT = 0;
  bool heaterBroken = false; bool relE = false, rel = false; double x = 0, y = 0, z = 0, e = 0;
  int maxInFlight = 0;

  bool chance(double p) { return p > 0 && uniform_real_distribution<>(0, 1)(rng) < p; }
  void say(string s) { if (s.rfind("ok",0)==0 && chance(loseOk)) return; for (char c : s + "\n") out.push_back(chance(loss) ? 'z' : c); }
  int read() override { if (out.empty()) return -1; char c = out.front(); out.pop_front(); return (unsigned char)c; }
  void write(const char* d, size_t n) override {
    if (dead || halted) return;
    for (size_t i = 0; i < n; i++) {
      char c = chance(loss) ? '?' : d[i];
      if (c == '\n') { line(in); in.clear(); } else in += c;
    }
  }
  void err(const char* m) { char b[120]; sprintf(b, "Error:%s%ld", m, lastN); say(b); sprintf(b, "Resend: %ld", lastN + 1); say(b); say("ok"); }
  void line(string s) {
    if (s.empty()) return;
    if (s == "M112" && emergencyParser) { say("Error:Printer halted. kill() called!"); halted = true; hotT = bedT = 0; return; }
    if (s.size() > 95) { printf("  too long: %s\n", s.c_str()); fails++; }
    if (s[0] == 'N') {
      long n = atol(s.c_str() + 1);
      bool m110 = s.find("M110") != string::npos;
      if (m110) { size_t p = s.find('N', 4); if (p != string::npos) n = atol(s.c_str() + p + 1); }
      if (n != lastN + 1 && !m110) {
        if (newMarlin && (n == lastN || n == lastN - 1)) return;
        return err("Line Number is not Last Line Number+1, Last Line: ");
      }
      size_t a = s.rfind('*');
      if (a == string::npos) return err("No Checksum with line number, Last Line: ");
      unsigned char cs = 0; for (size_t i = 0; i < a; i++) cs ^= s[i];
      if (cs != atoi(s.c_str() + a + 1)) return err("checksum mismatch, Last Line: ");
      lastN = n;
      size_t sp = s.find(' ');
      s = s.substr(sp + 1, a - sp - 1);
    }
    if (s.size() > 2 && s[0] == 'G' && s[1] >= '0' && s[1] <= '3' && !isdigit(s[2])) {  // moves arrive without spaces
      if (s.find(' ') != string::npos) { printf("  move sent with spaces: %s\n", s.c_str()); fails++; }
      string w; for (size_t i = 0; i < s.size(); i++) { if (i && isalpha(s[i])) w += ' '; w += s[i]; }
      s = w;
    }
    cmds.push_back({s, t});
    maxInFlight = max(maxInFlight, (int)cmds.size());
  }
  double p(const string& s, char l, double d) { size_t i = s.find(l, 1); return i == string::npos ? d : atof(s.c_str() + i + 1); }
  void tick() {
    t++;
    if (dead || halted) return;
    double dt = 0.001;
    if (!heaterBroken) hot += hot < hotT ? 3 * dt : (hot > hotT && hot > 20 ? -1 * dt : 0);
    bed += bed < bedT ? 0.7 * dt : (bed > bedT && bed > 20 ? -0.3 * dt : 0);
    if (running) {
      if (t >= busyUntil) { running = false; say("ok"); }
      else if (t >= nextBusy) { say("echo:busy: processing"); nextBusy = t + 2000; }
      return;
    }
    if (cmds.empty()) return;
    string c = cmds.front().first; cmds.pop_front();
    char b[160];
    if (c.rfind("M105", 0) == 0) { sprintf(b, "ok T:%.2f /%.2f B:%.2f /%.2f @:0 B@:0", hot, hotT, bed, bedT); say(b); return; }
    if (c.rfind("M110", 0) == 0) { say("ok"); return; }
    if (c[0] == '?') { say("echo:Unknown command"); say("ok"); return; }  // a damaged N hides the line number
    done.push_back(c);
    if (c.rfind("M104", 0) == 0) hotT = p(c, 'S', 0);
    if (c.rfind("M140", 0) == 0) bedT = p(c, 'S', 0);
    if (c == "G90") rel = relE = false;
    if (c == "G91") rel = relE = true;
    if (c == "M82") relE = false;
    if (c == "M83") relE = true;
    if (c.rfind("G1 ", 0) == 0) {
      bool hx = c.find('X') != string::npos, hy = c.find('Y') != string::npos, hz = c.find('Z') != string::npos, he = c.find('E') != string::npos;
      if (hx) x = p(c,'X',0) + (rel ? x : 0);
      if (hy) y = p(c,'Y',0) + (rel ? y : 0);
      if (hz) z = p(c,'Z',0) + (rel ? z : 0);
      if (he) e = p(c,'E',0) + (relE ? e : 0);
    }
    if (c == "M114") { sprintf(b, "X:%.2f Y:%.2f Z:%.2f E:%.2f Count X:0 Y:0 Z:0", x, y, z, e); say(b); }
    if (c.rfind("G28", 0) == 0) { x = y = z = 0; running = true; busyUntil = t + 25000; nextBusy = t + 2000; return; }
    say("ok");
  }
};

struct MemFile : GcodeFile {
  string d; size_t at = 0; bool isOpen = false; size_t failAt = SIZE_MAX;
  int slow = 0, calls = 0;  // slow = how many times in a row the card is not ready
  bool ready() override { if (!slow || ++calls > slow) { calls = 0; return true; } return false; }
  bool open(const char* n) override { at = 0; isOpen = true; return strcmp(n, "missing"); }
  int read(char* b, size_t n) override { if (at >= failAt) return -1; n = min(n, d.size() - at); memcpy(b, d.data() + at, n); at += n; return n; }
  uint32_t size() override { return d.size(); }
  void close() override { isOpen = false; }
};

struct Rig {
  Sim s; MemFile f; PrinterEngine e{s, f}; uint32_t t = 0;
  void run(uint32_t ms) { while (ms--) { t++; s.tick(); while (e.step(t)) {} } }
  template <class F> bool until(F fn, uint32_t ms) { while (ms--) { run(1); if (fn()) return true; } return false; }
  bool begin() { string w; if (!until([&]{ return e.linked(); }, 60000)) return false; run(300); s.done.clear(); return e.start("a.gcode", w); }
  bool finish(uint32_t ms = 3600000) { return until([&]{ return e.state() == PrinterEngine::IDLE; }, ms); }
};

static string gcode(int moves, vector<string>* expect, bool relE = true) {
  string g = "; thumbnail AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\r\n"
             "M140 S60\r\nM104 S200 ; comment\n\n  G28\nM190 S60\nM109 S200\nM155 S2\nM110 N55\n";
  vector<string> x = {"M140 S60", "M104 S200", "G28", "M140 S60", "M104 S200"};
  auto add = [&](string s) { g += s + "\n"; x.push_back(s); };
  add("G90"); add(relE ? "M83" : "M82");
  for (int i = 0; i < moves; i++) { char b[80]; sprintf(b, "G1 X%d.%03d Y%d.5 E%.5f F%d", i % 200, i % 1000, i % 180, relE ? 0.03 : i * 0.03, i%2?1500:1800); add(b); }
  g += "G1 X1 Y1"; x.push_back("G1 X1 Y1");  // no newline at the end
  if (expect) *expect = x;
  return g;
}
static const vector<string> HEAD = {"G90", "M82", "M84 S0"};
static const vector<string> OFF = {"M104 S0", "M140 S0", "M107", "G90", "M84 S120"};
static void append(vector<string>& a, const vector<string>& b) { a.insert(a.end(), b.begin(), b.end()); }
static vector<string> full(vector<string> x) { vector<string> w = HEAD; append(w, x); w.push_back("M400"); append(w, OFF); return w; }

static void cleanOrNoisy(const char* name, bool newer, double loss, double loseOk, int moves) {
  printf("%s\n", name);
  Rig r; r.s.newMarlin = newer; vector<string> x; r.f.d = gcode(moves, &x);
  CHECK(r.begin()); r.s.loss = loss; r.s.loseOk = loseOk;
  uint32_t t0 = r.t; CHECK(r.finish(20000000)); r.s.loss = r.s.loseOk = 0;
  CHECK(!r.e.lastFailed());
  if (r.e.lastFailed()) printf("  %s\n", r.e.message().c_str());
  { auto w = full(x); for (size_t i = 0; i < w.size() && i < r.s.done.size(); i++) if (w[i] != r.s.done[i]) { printf("  #%zu want [%s] got [%s]\n", i, w[i].c_str(), r.s.done[i].c_str()); break; } }
  CHECK(r.s.done == full(x)); CHECK(r.s.hotT == 0 && r.s.bedT == 0); CHECK(!r.f.isOpen);
  printf("  %zu commands, %u s simulated, at most %d queued\n", r.s.done.size(), (r.t - t0) / 1000, r.s.maxInFlight);
}

int main() {
  cleanOrNoisy("clean print, new Marlin", true, 0, 0, 5000);
  cleanOrNoisy("clean print, BTT 2.0.8 Marlin", false, 0, 0, 5000);
  cleanOrNoisy("noisy wires, new Marlin", true, 0.0005, 0, 5000);
  cleanOrNoisy("noisy wires, BTT Marlin", false, 0.0005, 0, 5000);
  cleanOrNoisy("lost oks, new Marlin", true, 0, 0.01, 3000);
  cleanOrNoisy("lost oks + noise, BTT Marlin", false, 0.0005, 0.01, 3000);
  cleanOrNoisy("lost oks + noise, new Marlin", true, 0.0005, 0.01, 3000);

  { puts("slow SD card, and a preview picture that must not block the website");
    Rig r; vector<string> x; string pic; for (int i = 0; i < 3000; i++) pic += "; " + string(76, 'A') + "\n";
    r.f.d = pic + gcode(3000, &x); r.f.slow = 50; CHECK(r.begin());
    CHECK(r.until([&]{ return r.e.filePos() > pic.size(); }, 600000));
    CHECK(r.finish()); CHECK(!r.e.lastFailed()); CHECK(r.s.done == full(x)); }

  { puts("pause and resume (relative and absolute E)");
    for (bool relE : {true, false}) {
      Rig r; vector<string> x; r.f.d = gcode(20000, &x, relE); CHECK(r.begin());
      CHECK(r.until([&]{ return r.s.done.size() > 3000; }, 900000));
      CHECK(r.e.pause()); CHECK(!r.e.pause());
      double X, Y, Z, E;
      CHECK(r.until([&]{ if (!r.s.done.empty() && r.s.done.back() == "M114") { X = r.s.x; Y = r.s.y; Z = r.s.z; E = r.s.e; } return r.e.state() == PrinterEngine::PAUSED; }, 60000));
      size_t n = r.s.done.size(); r.run(60000); CHECK(r.s.done.size() == n);
      CHECK(r.s.x == 5 && r.s.y == 200 && fabs(r.s.z - Z - 5) < 1e-6 && fabs(r.s.e - E + 2) < 1e-6); CHECK(r.s.hotT == 200);
      CHECK(r.e.resume());
      CHECK(r.until([&]{ return r.e.state() == PrinterEngine::PRINTING; }, 60000));
      // Back to the same place before any file line is sent
      CHECK(fabs(r.s.x - X) < .011 && fabs(r.s.y - Y) < .011 && fabs(r.s.z - Z) < .01 && fabs(r.s.e - E) < 0.05);
      CHECK(r.s.relE == relE && !r.s.rel);
      CHECK(r.finish()); vector<string> got; bool skip = false;
      for (auto& c : r.s.done) { if (c == "M114") { skip = true; continue; } if (skip) { if (c == (relE ? "M83" : "M82") && got.size() && r.s.done[&c - &r.s.done[0] - 1] == "G90") skip = false; continue; } got.push_back(c); }
      CHECK(got == full(x)); } }

  { puts("long pause cools the nozzle, resume reheats before extruding");
    Rig r; r.f.d = gcode(20000, nullptr); CHECK(r.begin()); r.until([&]{ return r.s.done.size() > 3000; }, 900000); r.e.pause();
    r.run(35 * 60000); CHECK(r.s.hotT == 0); CHECK(r.s.bedT == 60); CHECK(r.s.hot < 30);
    r.e.resume(); size_t n = r.s.done.size();
    CHECK(r.until([&]{ for (size_t i = n; i < r.s.done.size(); i++) if (r.s.done[i].find("G1") == 0) return true; return false; }, 300000)); CHECK(r.s.hot > 195);
    CHECK(r.finish()); CHECK(!r.e.lastFailed()); }

  { puts("cancel while heating turns heaters off quickly");
    Rig r; r.f.d = gcode(100, nullptr); CHECK(r.begin()); CHECK(r.until([&]{ return r.e.heating(); }, 100000)); r.run(3000);
    CHECK(r.e.cancel()); CHECK(r.until([&]{ return r.s.hotT == 0 && r.s.bedT == 0; }, 1000)); CHECK(r.finish(5000)); CHECK(!r.e.lastFailed()); }

  { puts("cancel while printing, then print again");
    Rig r; vector<string> x; r.f.d = gcode(5000, &x); CHECK(r.begin()); r.until([&]{ return r.s.done.size() > 1000; }, 900000);
    CHECK(r.e.cancel()); CHECK(r.until([&]{ return r.s.hotT == 0 && r.s.bedT == 0; }, 1000)); CHECK(r.finish(5000)); CHECK(!r.f.isOpen);
    CHECK(r.begin()); CHECK(r.finish()); CHECK(r.s.done == full(x)); }

  { puts("cancel while paused; pause while heating");
    Rig r; r.f.d = gcode(50000, nullptr); CHECK(r.begin()); r.until([&]{ return r.e.heating(); }, 100000); CHECK(r.e.pause()); r.run(200);
    CHECK(r.e.state() == PrinterEngine::PAUSED); r.run(200000); CHECK(r.e.resume()); r.run(20000); CHECK(r.e.pause()); r.run(3000);
    CHECK(r.e.state() == PrinterEngine::PAUSED); CHECK(r.e.cancel()); CHECK(r.finish(5000)); CHECK(r.s.hotT == 0 && r.s.bedT == 0); }

  { puts("printer dies mid-print, comes back, heaters switched off");
    Rig r; r.f.d = gcode(5000, nullptr); CHECK(r.begin()); r.until([&]{ return r.s.done.size() > 1000; }, 900000); r.s.dead = true;
    CHECK(r.finish(90000)); CHECK(r.e.lastFailed()); CHECK(!r.e.linked()); CHECK(!r.e.settled()); printf("  %s\n", r.e.message().c_str());
    r.s.dead = false; r.run(8000); CHECK(r.e.linked() && r.e.settled()); CHECK(r.s.hotT == 0 && r.s.bedT == 0); }

  { puts("printer restarts mid-print");
    Rig r; r.f.d = gcode(5000, nullptr); CHECK(r.begin()); r.until([&]{ return r.s.done.size() > 1000; }, 900000);
    r.s.cmds.clear(); r.s.lastN = 0; r.s.say("start"); CHECK(r.finish(2000)); CHECK(r.e.lastFailed()); r.run(8000); CHECK(r.e.linked()); }

  { puts("thermal runaway halt");
    Rig r; r.f.d = gcode(5000, nullptr); CHECK(r.begin()); r.until([&]{ return r.s.done.size() > 1000; }, 900000);
    r.s.say("Error:Thermal Runaway, system stopped! Heater_ID: 0"); r.s.say("Error:Printer halted. kill() called!"); r.s.halted = true;
    CHECK(r.finish(2000)); CHECK(r.e.lastFailed()); printf("  %s\n", r.e.message().c_str()); r.run(20000); CHECK(!r.e.linked()); }

  { puts("SD card fails mid-print; line too long; missing file; not connected");
    Rig r; r.f.d = gcode(5000, nullptr); r.f.failAt = 20000; CHECK(r.begin()); CHECK(r.finish()); CHECK(r.e.lastFailed()); CHECK(r.s.hotT == 0);
    r.f.failAt = SIZE_MAX; r.f.d = "M117 " + string(200, 'a') + "\nM104 S200\nG1 X1" + string(200, '1') + "\n"; CHECK(r.begin()); CHECK(r.finish()); CHECK(r.e.lastFailed()); CHECK(r.s.hotT == 0);
    string w; CHECK(!r.e.start("missing", w)); Rig q; CHECK(!q.e.start("a", w)); }

  { puts("ESP32 restarted mid-print: heaters off at first contact");
    Rig r; r.s.hotT = 200; r.s.bedT = 60; r.e.recoverOnConnect(); r.e.setLcdText("192.168.1.50"); CHECK(!r.e.settled()); r.run(2500);
    CHECK(r.s.hotT == 0 && r.s.bedT == 0 && r.e.settled()); CHECK(r.s.done.back() == "M117 192.168.1.50"); }

  { puts("heater that never warms up");
    Rig r; r.s.heaterBroken = true; r.f.d = gcode(10, nullptr); CHECK(r.begin()); CHECK(r.finish()); CHECK(r.e.lastFailed()); CHECK(r.s.hotT == 0 && r.s.bedT == 0); }

  { puts("emergency stop: during homing, while printing, while idle, then a restart");
    for (int when = 0; when < 3; when++) {
      Rig r; r.f.d = gcode(5000, nullptr); CHECK(r.begin());
      if (when == 0) r.until([&]{ return r.s.running; }, 100000);
      if (when == 1) r.until([&]{ return r.s.done.size() > 1000; }, 900000);
      if (when == 2) { CHECK(r.finish()); r.run(1000); }
      r.e.emergencyStop(); r.run(50); CHECK(r.s.halted); CHECK(!r.e.busy()); CHECK(!r.f.isOpen); r.run(10000);
      CHECK(r.e.message().find("Emergency stop") == 0); CHECK(r.e.lastFailed()); CHECK(!r.e.linked()); CHECK(!r.e.settled());
      r.s.halted = false; r.s.cmds.clear(); r.s.running = false; r.s.lastN = 0; r.s.in.clear(); r.s.done.clear(); r.s.say("start"); r.run(8500);
      CHECK(r.e.linked()); CHECK(r.e.settled()); CHECK(r.s.done.size() && r.s.done[0] == "M104 S0"); string w; CHECK(r.e.start("a", w)); CHECK(r.finish()); CHECK(!r.e.lastFailed()); } }

  { puts("emergency stop that the printer ignores still turns the heaters off");
    Rig r; r.s.emergencyParser = false; r.f.d = gcode(5000, nullptr); CHECK(r.begin()); r.until([&]{ return r.s.done.size() > 1000; }, 900000);
    r.e.emergencyStop(); r.run(6000); CHECK(!r.e.busy()); CHECK(r.s.hotT == 0 && r.s.bedT == 0); CHECK(r.e.message().find("Emergency stop") == 0); }

  { puts("preheat, automatic off, home and move");
    Rig r; CHECK(r.e.preheat(200, 60)); CHECK(r.until([&]{ return r.e.linked(); }, 9000)); r.run(300);
    CHECK(r.e.move('X', 10)); CHECK(!r.e.preheat(200, 60)); r.run(500); CHECK(r.s.hotT == 200 && r.s.bedT == 60); CHECK(!r.e.settled());
    CHECK(!r.e.home()); CHECK(!r.e.move('X', 10)); CHECK(!r.e.move('Z', 0.1f)); CHECK(!r.e.move('X', -1)); CHECK(r.e.move('E', 1)); CHECK(r.e.move('X', 5000)); CHECK(r.e.move('X', 0)); CHECK(r.e.move('X', NAN));
    r.run(27000); CHECK(fabs(r.s.x - 9) < 1e-6 && fabs(r.s.z - 0.1) < 1e-6 && !r.s.rel); CHECK(r.e.canMove());
    for (int i = 0; i < 130; i++) r.run(1000); 
    CHECK(!r.e.canMove()); CHECK(r.e.move('X', 1)); CHECK(r.s.hotT == 200);
    r.run(30 * 60000); CHECK(r.s.hotT == 0 && r.s.bedT == 0); CHECK(r.e.settled()); CHECK(r.e.message().find("Preheat") == 0);
    CHECK(!r.e.preheat(200, 60)); r.run(500); CHECK(!r.e.coolDown()); r.run(500); CHECK(r.s.hotT == 0 && r.e.settled());
    for (int i = 0; i < 40; i++) { r.e.home(); }
    CHECK(r.e.home()); }

  { puts("preheat, then print: buttons are refused and heaters stay with the print");
    Rig r; vector<string> x; r.f.d = gcode(3000, &x); r.until([&]{ return r.e.linked(); }, 9000); r.run(300); r.e.preheat(200, 60); r.e.home(); r.run(40000);
    r.s.done.clear(); string w; CHECK(r.e.start("a", w)); CHECK(r.e.preheat(100, 50) && r.e.home() && r.e.move('X', 1) && r.e.coolDown()); CHECK(!r.e.canMove()); CHECK(r.finish()); CHECK(r.s.done == full(x)); CHECK(r.e.settled()); CHECK(!r.e.canMove()); }

  { puts("time left: PrusaSlicer, Cura, and no slicer notes");
    string body; for (int i = 0; i < 100000; i++) body += "G1 X1 Y1\n";
    Rig r; r.f.d = "M73 P0 R90\nM73 Q0 S95\nG28\n" + body + "M73 P50 R45\n" + body; CHECK(r.begin()); CHECK(r.e.remainingSeconds() == -1); r.run(2000); CHECK(abs(r.e.remainingSeconds() - 5398) <= 2);
    r.e.pause(); r.run(300000); int a = r.e.remainingSeconds(); r.run(60000); CHECK(a == r.e.remainingSeconds()); r.e.resume();
    CHECK(r.until([&]{ return r.e.filePos() > 1000000; }, 9000000)); CHECK(r.e.remainingSeconds() < 2700 && r.e.remainingSeconds() > 2000); CHECK(r.finish()); CHECK(r.e.remainingSeconds() == -1);
    Rig c; c.f.d = ";FLAVOR:Marlin\n;TIME:3600\n;TIME_FAKE\n" + body + ";TIME_ELAPSED:1800.5\n" + body; CHECK(c.begin()); c.run(1000); CHECK(abs(c.e.remainingSeconds() - 3599) <= 1);
    CHECK(c.until([&]{ return c.e.filePos() > 910000; }, 9000000)); CHECK(c.e.remainingSeconds() <= 1799 && c.e.remainingSeconds() > 1700); c.e.cancel(); CHECK(c.e.remainingSeconds() == -1);
    Rig n; n.f.d = body + body + body; CHECK(n.begin()); n.run(30000); CHECK(n.e.remainingSeconds() == -1); n.run(70000); int left = n.e.remainingSeconds(); uint32_t t = n.t; CHECK(n.finish()); int real = (n.t - t) / 1000; printf("  progress estimate %d s, actual %d s\n", left, real); CHECK(abs(left - real) < 10 + real / 10); }

  printf(fails ? "\n%d checks FAILED\n" : "\nAll checks passed\n", fails);
  return fails != 0;
}
