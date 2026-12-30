// Made by Alaric Shiran
// Talks to Marlin over serial: line numbers, checksums, resends, heating,
// pause/resume/cancel. No Arduino code in here, so it can be tested on a PC.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <deque>
#include <string>

struct SerialPort {
  virtual int read() = 0;  // -1 when nothing is waiting
  virtual void write(const char* data, size_t len) = 0;
  virtual ~SerialPort() {}
};

struct GcodeFile {
  virtual bool open(const char* name) = 0;
  virtual int read(char* buf, size_t len) = 0;  // <= 0 at the end or on failure
  virtual uint32_t size() = 0;
  virtual bool ready() { return true; }  // false while the next lines are still being fetched
  virtual void close() = 0;
  virtual ~GcodeFile() {}
};

class PrinterEngine {
 public:
  enum State { IDLE, PRINTING, PAUSING, PAUSED, RESUMING, CANCELLING, FINISHING };

  PrinterEngine(SerialPort& port, GcodeFile& file) : port_(port), file_(file) {}

  // Call as often as possible. Returns true if there may be more to do at once.
  bool step(uint32_t now);

  bool start(const char* name, std::string& why);
  bool pause();
  bool resume();
  bool cancel();
  void emergencyStop();  // halts Marlin at once; the printer then needs a restart

  // Buttons for when nothing is printing. They return why not, or nullptr.
  const char* preheat(int nozzle, int bed);
  const char* coolDown();
  const char* home();
  const char* move(char axis, float mm);
  bool canMove() const;
  bool preheating() const { return preheatAt_ != 0; }

  void setLcdText(const char* text);  // shown on the printer's screen when idle
  // Turn the heaters off at first contact, after a restart in mid-print.
  void recoverOnConnect() { recover_ = true; }

  State state() const { return state_; }
  const char* stateName() const;
  bool busy() const { return state_ != IDLE; }
  bool linked() const { return linked_; }
  // False until any heaters-off commands have been accepted by the printer.
  bool settled() const { return state_ == IDLE && !recover_ && !preheatAt_ && queue_.empty() && cur_ == next_; }
  bool heating() const { return heat_ != NONE; }
  bool lastFailed() const { return failed_; }
  const std::string& message() const { return message_; }
  const std::string& fileName() const { return name_; }
  uint32_t fileSize() const { return size_; }
  uint32_t filePos() const { return pos_; }
  uint32_t elapsedSeconds(uint32_t now) const { return busy() ? (now - startedAt_) / 1000 : lastElapsed_; }

  int remainingSeconds() const;  // -1 when unknown

  float hotend = 0, hotendTarget = 0, bed = 0, bedTarget = 0;

 private:
  enum Heat { NONE, HOTEND, BED };
  enum LineResult { GOT_LINE, SKIPPED, NOT_YET, NO_MORE, READ_ERROR, TOO_LONG };
  static const int HISTORY = 8;
  static const size_t MAX_TEXT = 80;  // Marlin accepts 96 with number and checksum

  // serial link
  void readSerial();
  void handleLine(char* s);
  void parseTemps(const char* s);
  void parsePosition(const char* s);
  void sendNew(const char* text);
  void transmit(uint32_t n);
  void handshake();
  void finishSettling();
  void onTimeout();
  void linkLost(const char* why);

  // printing
  void dispatch(const char* text);
  void trackModes(const char* text);
  void readComment(const char* text);
  void setRemaining(float seconds);
  const char* notReady() const;
  LineResult nextFileLine(char* out);
  void push(const char* text) { queue_.push_back(text); }
  void pushSafeOff(bool lift);
  void stopPrint(const std::string& msg, bool failed);
  void toIdle();
  void checkHeat();

  SerialPort& port_;
  GcodeFile& file_;
  uint32_t now_ = 0;

  char rx_[200];
  size_t rxLen_ = 0;
  uint32_t lastRx_ = 0, lastTx_ = 0;

  bool linked_ = false, shaking_ = false, everShook_ = false;
  char history_[HISTORY][MAX_TEXT + 1];
  uint32_t cur_ = 1, next_ = 1;  // lines cur_..next_-1 are not acknowledged yet
  bool probing_ = false, settling_ = false;
  uint32_t resendTo_ = 0;
  int timeouts_ = 0, resends_ = 0;

  std::deque<std::string> queue_;
  uint32_t lastPoll_ = 0;
  bool tempsFresh_ = false;

  State state_ = IDLE;
  std::string name_, message_, endMessage_, printerError_, lcd_;
  bool failed_ = false, endFailed_ = false, recover_ = false;
  uint32_t size_ = 0, pos_ = 0, startedAt_ = 0, lastElapsed_ = 0;
  char buf_[1024];
  int bufLen_ = 0, bufPos_ = 0;

  Heat heat_ = NONE;
  int heatTarget_ = 0;
  bool heatExact_ = false, heatStable_ = false;
  uint32_t heatSince_ = 0, heatStart_ = 0;

  bool homed_ = false, relXYZ_ = false, relE_ = false;
  float feed_ = 0;
  int fileHotTarget_ = 0;

  bool wantPos_ = false, gotPos_ = false, parked_ = false, cooled_ = false, retracted_ = false;
  float px_ = 0, py_ = 0, pz_ = 0;
  uint32_t pausedAt_ = 0;

  bool estopped_ = false, movable_ = false;
  uint32_t preheatAt_ = 0, lastMove_ = 0;

  // Time left: from the slicer's own notes if it leaves any, else from progress
  uint32_t activeMs_ = 0, leftSetAt_ = 0;
  float slicerTotal_ = 0, slicerLeft_ = -1;
};
