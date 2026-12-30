// Made by Alaric Shiran
#include "PrinterEngine.h"
#include "config.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint32_t REPLY_TIMEOUT_MS = 10000;  // Marlin says "busy" every 2 s
static const uint32_t SHAKE_RETRY_MS = 3000;
static const uint32_t QUIET_MS = 100;
static const int MAX_TIMEOUTS = 6;
static const int MAX_RESENDS = 10;

static bool startsWith(const char* s, const char* p) { return strncmp(s, p, strlen(p)) == 0; }

// True if the line is this command, e.g. isCmd("G1 X5", 'G', 1)
static bool isCmd(const char* s, char letter, int code) {
  if (s[0] != letter || !isdigit((unsigned char)s[1])) return false;
  char* end;
  long n = strtol(s + 1, &end, 10);
  return n == code && *end != '.';
}

static bool param(const char* s, char letter, float& out) {
  for (const char* p = s + 1; *p; p++) {
    if (*p == letter) {
      char* end;
      float v = strtof(p + 1, &end);
      if (end == p + 1) return false;
      out = v;
      return true;
    }
  }
  return false;
}

const char* PrinterEngine::stateName() const {
  static const char* names[] = {"idle", "printing", "pausing", "paused", "resuming", "cancelling", "finishing"};
  return names[state_];
}

// ------------------------------------------------------------------ serial link

void PrinterEngine::transmit(uint32_t n) {
  const char* text = history_[n % HISTORY];
  char line[MAX_TEXT + 24];
  int len = snprintf(line, sizeof line, "N%lu ", (unsigned long)n);
  // Marlin doesn't need the spaces inside a move, and the line gets there sooner without them.
  bool isMove = text[0] == 'G' && text[1] >= '0' && text[1] <= '3' && text[2] == ' ';
  for (const char* p = text; *p; p++)
    if (!isMove || *p != ' ') line[len++] = *p;
  uint8_t cs = 0;
  for (int i = 0; i < len; i++) cs ^= (uint8_t)line[i];
  len += snprintf(line + len, sizeof line - len, "*%u\n", cs);
  port_.write(line, len);
  lastTx_ = lastRx_ = now_;
}

void PrinterEngine::sendNew(const char* text) {
  snprintf(history_[next_ % HISTORY], MAX_TEXT + 1, "%s", text);
  transmit(next_++);
}

// Resets the line counter on both sides.
void PrinterEngine::handshake() {
  const char* text = "N0 M110 N0";
  uint8_t cs = 0;
  for (const char* p = text; *p; p++) cs ^= (uint8_t)*p;
  char line[32];
  int len = snprintf(line, sizeof line, "\n%s*%u\n", text, cs);
  port_.write(line, len);
  shaking_ = everShook_ = true;
  settling_ = probing_ = false;
  resendTo_ = 0;
  cur_ = next_ = 1;
  timeouts_ = resends_ = 0;
  lastTx_ = lastRx_ = now_;
}

void PrinterEngine::linkLost(const char* why) {
  linked_ = shaking_ = settling_ = probing_ = false;
  resendTo_ = 0;
  cur_ = next_ = 1;
  lastTx_ = now_;
  queue_.clear();
  movable_ = false;
  if (preheatAt_) recover_ = true;
  preheatAt_ = 0;
  if (busy()) {
    endMessage_ = why;
    endFailed_ = true;
    toIdle();
    recover_ = true;  // if it answers again, make sure the heaters are off
  }
}

void PrinterEngine::readSerial() {
  for (int budget = 512, c; budget && (c = port_.read()) >= 0; budget--) {
    if (c == '\n' || c == '\r') {
      rx_[rxLen_] = 0;
      if (rxLen_) handleLine(rx_);
      rxLen_ = 0;
    } else if (rxLen_ < sizeof rx_ - 1) {
      rx_[rxLen_++] = (char)c;
    }
  }
}

void PrinterEngine::handleLine(char* s) {
  while (*s == ' ') s++;
  lastRx_ = now_;
  timeouts_ = 0;

  if (startsWith(s, "ok")) {
    if (strstr(s, "T:")) parseTemps(s);
    if (shaking_) {
      shaking_ = false;
      linked_ = true;
      printerError_.clear();
      estopped_ = false;
      settling_ = true;  // let any leftover replies drain first
      if (recover_) {
        recover_ = false;
        pushSafeOff(false);
      }
      if (!lcd_.empty()) push(lcd_.c_str());
    } else if (settling_) {
      // counted by finishSettling()
    } else if (probing_) {
      settling_ = true;
    } else if (cur_ < next_) {
      resends_ = 0;
      if (++cur_ < next_) transmit(cur_);
    }
    return;
  }

  const char* r = strstr(s, "Resend:");
  if (r && linked_) {
    uint32_t n = strtoul(r + 7, nullptr, 10);
    uint32_t oldest = next_ > (uint32_t)HISTORY ? next_ - HISTORY : 1;
    resendTo_ = (n >= oldest && n <= next_) ? n : cur_;
    settling_ = true;
    return;
  }

  if (strstr(s, "Printer halted") || strstr(s, "kill()")) {
    if (estopped_) {  // expected, and the message is already on screen
      linkLost("");
      return;
    }
    std::string why = "The printer stopped itself";
    if (!printerError_.empty()) why += " (" + printerError_ + ")";
    why += ". Check it, then switch it off and on.";
    linkLost(why.c_str());
    message_ = why;
    failed_ = true;
    return;
  }
  if (startsWith(s, "Error:")) {
    // Checksum and line number errors are followed by a resend request.
    if (!strstr(s, "Last Line")) {
      message_ = printerError_ = s + 6;
      failed_ = true;
    }
    return;
  }
  if (strcmp(s, "start") == 0) {
    if (everShook_) linkLost("The printer restarted during the print.");
    return;
  }
  if (startsWith(s, "X:") && strstr(s, "E:")) parsePosition(s);
  else if (startsWith(s, "T:")) parseTemps(s);
}

void PrinterEngine::parseTemps(const char* s) {
  const char* t = strstr(s, "T:");
  float a, b;
  if (t && sscanf(t, "T:%f /%f", &a, &b) == 2) { hotend = a; hotendTarget = b; tempsFresh_ = true; }
  t = strstr(s, "B:");
  if (t && sscanf(t, "B:%f /%f", &a, &b) == 2) { bed = a; bedTarget = b; }
}

void PrinterEngine::parsePosition(const char* s) {
  if (!wantPos_) return;
  float e;
  if (sscanf(s, "X:%f Y:%f Z:%f E:%f", &px_, &py_, &pz_, &e) == 4) gotPos_ = true;
}

// After a resend request or a probe, wait for the line to go quiet so that
// exactly one command is in flight, then carry on from the agreed number.
void PrinterEngine::finishSettling() {
  settling_ = probing_ = false;
  if (!resendTo_) {
    cur_ = next_;
    return;
  }
  if (++resends_ > MAX_RESENDS) {
    linkLost("Too many transmission errors. Check the wires to the printer.");
    return;
  }
  cur_ = resendTo_;
  resendTo_ = 0;
  if (cur_ < next_) transmit(cur_);
}

// No reply. Repeating the line is unsafe because some Marlin versions silently
// ignore a repeat. A new numbered M105 shows which line the printer is at.
void PrinterEngine::onTimeout() {
  if (++timeouts_ > MAX_TIMEOUTS) {
    linkLost("The printer stopped answering. If it is hot, switch it off at the power switch.");
    return;
  }
  probing_ = true;
  if (next_ - cur_ < (uint32_t)HISTORY - 1) sendNew("M105");
  else transmit(next_ - 1);
}

// -------------------------------------------------------------------- main loop

bool PrinterEngine::step(uint32_t now) {
  if (state_ == PRINTING && heat_ == NONE) activeMs_ += now - now_;
  now_ = now;
  readSerial();

  if (!linked_) {
    if (!everShook_ || now_ - lastTx_ >= SHAKE_RETRY_MS) handshake();
    return false;
  }
  if (settling_) {
    if (now_ - lastRx_ >= QUIET_MS) finishSettling();
    return false;
  }
  if (cur_ < next_) {
    if (now_ - lastRx_ >= REPLY_TIMEOUT_MS) onTimeout();
    return false;
  }

  // The printer has accepted everything sent so far.
  uint32_t pollEvery = heat_ != NONE ? 1000 : 3000;
  if (now_ - lastPoll_ >= pollEvery) {
    lastPoll_ = now_;
    sendNew("M105");
    return true;
  }
  if (!queue_.empty() && heat_ == NONE) {
    std::string cmd = queue_.front();
    queue_.pop_front();
    if (state_ == IDLE) lastMove_ = now_;
    dispatch(cmd.c_str());
    return true;
  }

  switch (state_) {
    case IDLE:
      if (preheatAt_ && now_ - preheatAt_ >= PREHEAT_OFF_MIN * 60000UL) {
        coolDown();
        message_ = "Preheat was switched off because no print was started.";
        return true;
      }
      return false;

    case PAUSING:
      if (wantPos_) {
        wantPos_ = false;
        if (gotPos_) {
          char m[48];
          push("G91");
          push("M83");
          retracted_ = hotend > 175 && hotendTarget > 175;
          if (retracted_) {
            snprintf(m, sizeof m, "G1 E-%d F1800", PARK_RETRACT);
            push(m);
          }
          snprintf(m, sizeof m, "G1 Z%d F600", PARK_LIFT_Z);
          push(m);
          push("G90");
          snprintf(m, sizeof m, "G1 X%d Y%d F6000", PARK_X, PARK_Y);
          push(m);
          parked_ = true;
          return true;
        }
      }
      state_ = PAUSED;
      pausedAt_ = now_;
      return true;

    case PAUSED:
      if (heat_ == NONE && !cooled_ && hotendTarget > 0 && now_ - pausedAt_ >= PAUSE_HOTEND_OFF_MIN * 60000UL) {
        cooled_ = true;
        push("M104 S0");
        message_ = "The nozzle was switched off after a long pause. Resume heats it again.";
        return true;
      }
      if (heat_ != NONE) checkHeat();
      return false;

    case RESUMING:
      if (heat_ != NONE) { checkHeat(); return false; }
      state_ = PRINTING;
      parked_ = cooled_ = false;
      return true;

    case CANCELLING:
    case FINISHING:
      toIdle();
      return false;

    case PRINTING: {
      if (heat_ != NONE) { checkHeat(); return false; }
      char line[MAX_TEXT + 1];
      switch (nextFileLine(line)) {
        case GOT_LINE: dispatch(line); return true;
        case SKIPPED: return true;
        case NOT_YET: return false;
        case TOO_LONG: stopPrint("The file has a line that is too long for the printer.", true); return true;
        case READ_ERROR: stopPrint("The file could not be read to the end. Check the SD card.", true); return true;
        case NO_MORE:
          file_.close();
          state_ = FINISHING;
          endMessage_ = "Finished " + name_;
          endFailed_ = false;
          push("M400");  // wait for the last moves
          pushSafeOff(false);
          return true;
      }
    }
  }
  return false;
}

// -------------------------------------------------------------------- the file

PrinterEngine::LineResult PrinterEngine::nextFileLine(char* out) {
  char note[40];
  // Long stretches without commands, such as preview pictures, are read in small
  // portions so that the website gets a turn in between.
  for (int lines = 0; lines < 16; lines++) {
    if (bufPos_ >= bufLen_ && pos_ < size_ && !file_.ready()) return NOT_YET;
    size_t n = 0, noteLen = 0;
    bool comment = false, tooLong = false, ended = false;
    for (;;) {
      if (bufPos_ >= bufLen_) {
        bufLen_ = pos_ < size_ ? file_.read(buf_, sizeof buf_) : 0;
        bufPos_ = 0;
        if (bufLen_ <= 0) {
          bufLen_ = 0;
          if (pos_ < size_) return READ_ERROR;
          ended = true;
          break;
        }
      }
      char c = buf_[bufPos_++];
      pos_++;
      if (c == '\n' || c == '\r') break;
      if (comment && noteLen < sizeof note - 1) note[noteLen++] = c;
      if (c == ';') comment = true;
      if (comment || (n == 0 && (c == ' ' || c == '\t'))) continue;
      if (n < MAX_TEXT) out[n++] = c;
      else tooLong = true;
    }
    while (n && (out[n - 1] == ' ' || out[n - 1] == '\t')) n--;
    out[n] = 0;
    note[noteLen] = 0;
    if (!n && noteLen) readComment(note);
    if (n) {
      // These would upset the line numbering, start a write to the printer's own
      // SD card, or fill the link with reports that hide a lost reply.
      bool skip = isCmd(out, 'M', 110) || isCmd(out, 'M', 28) || isCmd(out, 'M', 29) || isCmd(out, 'M', 155);
      if (tooLong && !isCmd(out, 'M', 117) && !isCmd(out, 'M', 118)) return TOO_LONG;
      if (!skip) return GOT_LINE;
    }
    if (ended) return NO_MORE;
  }
  return SKIPPED;
}

void PrinterEngine::trackModes(const char* s) {
  float v;
  if (isCmd(s, 'G', 0) || isCmd(s, 'G', 1) || isCmd(s, 'G', 2) || isCmd(s, 'G', 3)) {
    if (param(s, 'F', v)) feed_ = v;
  } else if (isCmd(s, 'G', 28)) homed_ = true;
  else if (isCmd(s, 'G', 90)) relXYZ_ = relE_ = false;
  else if (isCmd(s, 'G', 91)) relXYZ_ = relE_ = true;
  else if (isCmd(s, 'M', 73) && param(s, 'R', v)) setRemaining(v * 60);  // PrusaSlicer, OrcaSlicer
  else if (isCmd(s, 'M', 82)) relE_ = false;
  else if (isCmd(s, 'M', 83)) relE_ = true;
  else if ((isCmd(s, 'M', 104) || isCmd(s, 'M', 109)) && (param(s, 'S', v) || param(s, 'R', v))) fileHotTarget_ = (int)v;
}

// "Heat and wait" (M109, M190) would block Marlin, and Cancel with it. Send the
// version that doesn't wait, and do the waiting here.
void PrinterEngine::dispatch(const char* text) {
  if (state_ == PRINTING) trackModes(text);
  bool hot = isCmd(text, 'M', 109), bd = isCmd(text, 'M', 190);
  float v;
  if (hot || bd) {
    bool s = param(text, 'S', v);
    bool r = !s && param(text, 'R', v);
    if (s || r) {
      char m[24];
      snprintf(m, sizeof m, "%s S%d", hot ? "M104" : "M140", (int)v);
      sendNew(m);
      if ((int)v > 0) {
        heat_ = hot ? HOTEND : BED;
        heatTarget_ = (int)v;
        heatExact_ = r;
        heatStable_ = tempsFresh_ = false;
        heatStart_ = lastPoll_ = now_;
      }
      return;
    }
  }
  sendNew(text);
}

void PrinterEngine::checkHeat() {
  if (now_ - heatStart_ > 30 * 60000UL) {
    stopPrint("Heating took more than 30 minutes.", true);
    return;
  }
  if (!tempsFresh_) return;
  tempsFresh_ = false;
  float t = heat_ == HOTEND ? hotend : bed;
  float slack = heat_ == HOTEND ? 3 : 1;
  bool ok = t >= heatTarget_ - slack && (!heatExact_ || t <= heatTarget_ + 3);
  if (!ok) heatStable_ = false;
  else if (!heatStable_) { heatStable_ = true; heatSince_ = now_; }
  else if (now_ - heatSince_ >= 5000) heat_ = NONE;
}

// ------------------------------------------------------------------- controls

void PrinterEngine::pushSafeOff(bool lift) {
  push("M104 S0");
  push("M140 S0");
  push("M107");
  if (lift) {
    push("G91");
    push("G1 Z10 F600");
  }
  push("G90");
  char m[24];
  snprintf(m, sizeof m, "M84 S%d", STEPPER_TIMEOUT_S);
  push(m);
  if (lift) push("M84 X Y E");
}

void PrinterEngine::toIdle() {
  file_.close();
  lastElapsed_ = (now_ - startedAt_) / 1000;
  state_ = IDLE;
  heat_ = NONE;
  wantPos_ = parked_ = cooled_ = movable_ = false;
  message_ = endMessage_;
  failed_ = endFailed_;
}

void PrinterEngine::stopPrint(const std::string& msg, bool failed) {
  file_.close();
  queue_.clear();
  heat_ = NONE;
  wantPos_ = false;
  endMessage_ = msg;
  endFailed_ = failed;
  state_ = CANCELLING;
  pushSafeOff(homed_ && !parked_);
}

void PrinterEngine::setLcdText(const char* text) {
  lcd_ = std::string("M117 ") + text;
  if (linked_ && state_ == IDLE) push(lcd_.c_str());
}

bool PrinterEngine::start(const char* name, std::string& why) {
  if (busy()) { why = "A print is already running."; return false; }
  if (!linked_) { why = "The printer is not connected."; return false; }
  if (!file_.open(name)) { why = "That file could not be opened."; return false; }
  name_ = name;
  size_ = file_.size();
  if (!size_) { file_.close(); why = "That file is empty."; return false; }
  pos_ = 0;
  bufLen_ = bufPos_ = 0;
  heat_ = NONE;
  homed_ = relXYZ_ = relE_ = false;
  wantPos_ = parked_ = cooled_ = retracted_ = false;
  feed_ = 0;
  fileHotTarget_ = 0;
  message_.clear();
  failed_ = false;
  startedAt_ = now_;
  activeMs_ = leftSetAt_ = 0;
  slicerTotal_ = 0;
  slicerLeft_ = -1;
  movable_ = false;
  preheatAt_ = 0;
  state_ = PRINTING;
  push("G90");
  push("M82");
  push("M84 S0");  // motors must hold position while heating and while paused
  return true;
}

bool PrinterEngine::pause() {
  if (state_ != PRINTING) return false;
  state_ = PAUSING;
  parked_ = cooled_ = retracted_ = gotPos_ = false;
  wantPos_ = homed_ && heat_ == NONE;
  if (wantPos_) push("M114");
  return true;
}

bool PrinterEngine::resume() {
  if (state_ != PAUSED) return false;
  state_ = RESUMING;
  message_.clear();
  char m[64];
  if (cooled_) {
    snprintf(m, sizeof m, "M109 S%d", fileHotTarget_);
    push(m);
  }
  if (!parked_) return true;
  push("G90");
  snprintf(m, sizeof m, "G1 X%.2f Y%.2f F6000", px_, py_);
  push(m);
  snprintf(m, sizeof m, "G1 Z%.3f F600", pz_);
  push(m);
  if (retracted_) {
    push("M83");
    snprintf(m, sizeof m, "G1 E%d F1800", PARK_RETRACT);
    push(m);
  }
  if (feed_ > 0) {
    snprintf(m, sizeof m, "G1 F%.0f", feed_);
    push(m);
  }
  push(relXYZ_ ? "G91" : "G90");
  push(relE_ ? "M83" : "M82");
  return true;
}

bool PrinterEngine::cancel() {
  if (state_ == IDLE || state_ == CANCELLING || state_ == FINISHING) return false;
  stopPrint("Cancelled " + name_, false);
  return true;
}

void PrinterEngine::emergencyStop() {
  // Sent without waiting for a reply. Marlin's emergency parser reads it straight
  // from the serial line, even while it is busy moving or heating.
  static const char m[] = "\nM112\nM112\n";
  port_.write(m, sizeof m - 1);
  const char* text = "Emergency stop sent. Check that the printer has stopped, then switch it off and on.";
  linkLost(text);
  message_ = text;
  failed_ = estopped_ = true;
  recover_ = true;  // if it is still running after all, at least turn the heaters off
}

// ------------------------------------------------------------------ time left

void PrinterEngine::setRemaining(float seconds) {
  slicerLeft_ = seconds > 0 ? seconds : 0;
  leftSetAt_ = activeMs_;
}

// Cura writes ";TIME:5400" at the top and ";TIME_ELAPSED:123.4" after each layer.
void PrinterEngine::readComment(const char* s) {
  if (startsWith(s, "TIME:")) setRemaining(slicerTotal_ = strtof(s + 5, nullptr));
  else if (startsWith(s, "TIME_ELAPSED:") && slicerTotal_ > 0) setRemaining(slicerTotal_ - strtof(s + 13, nullptr));
}

int PrinterEngine::remainingSeconds() const {
  if (state_ != PRINTING && state_ != PAUSING && state_ != PAUSED && state_ != RESUMING) return -1;
  if (slicerLeft_ >= 0) {
    float left = slicerLeft_ - (activeMs_ - leftSetAt_) / 1000.0f;
    return left > 0 ? (int)left : 0;
  }
  float done = size_ ? (float)pos_ / size_ : 0;
  if (activeMs_ < 60000 || done < 0.02f) return -1;
  return (int)(activeMs_ / 1000.0f * (1 - done) / done);
}

// ------------------------------------------------- buttons for an idle printer

const char* PrinterEngine::notReady() const {
  if (busy()) return "Not while a print is running.";
  if (!linked_) return "The printer is not connected.";
  if (queue_.size() > 12) return "Still working on the last buttons you pressed.";
  return nullptr;
}

const char* PrinterEngine::preheat(int nozzle, int bedTemp) {
  if (const char* why = notReady()) return why;
  char m[24];
  snprintf(m, sizeof m, "M140 S%d", bedTemp);
  push(m);
  snprintf(m, sizeof m, "M104 S%d", nozzle);
  push(m);
  preheatAt_ = now_ | 1;
  message_.clear();
  failed_ = false;
  return nullptr;
}

const char* PrinterEngine::coolDown() {
  if (busy()) return "Not while a print is running.";
  if (!linked_) return "The printer is not connected.";
  push("M104 S0");
  push("M140 S0");
  preheatAt_ = 0;
  return nullptr;
}

const char* PrinterEngine::home() {
  if (const char* why = notReady()) return why;
  push("G28");
  push("M400");
  movable_ = true;
  lastMove_ = now_;
  return nullptr;
}

// Marlin only respects the ends of the axes after homing, and forgets the exact
// position once the motors time out, so ask for a new Home in both cases.
bool PrinterEngine::canMove() const {
  if (busy() || !linked_ || !movable_) return false;
  return !queue_.empty() || now_ - lastMove_ < (STEPPER_TIMEOUT_S - 10) * 1000UL;
}

const char* PrinterEngine::move(char axis, float mm) {
  if (const char* why = notReady()) return why;
  if (!canMove()) return "Press Home first.";
  if ((axis != 'X' && axis != 'Y' && axis != 'Z') || !(fabsf(mm) >= 0.1f && fabsf(mm) <= 50)) return "That move is not allowed.";
  char m[32];
  push("G91");
  snprintf(m, sizeof m, "G1 %c%.1f F%d", axis, mm, axis == 'Z' ? 600 : 3000);
  push(m);
  push("G90");
  return nullptr;
}
