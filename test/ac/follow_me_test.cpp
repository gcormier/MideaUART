// Follow Me over UART: frame encoding and AirConditioner behaviour against a simulated appliance.
// Run from the repository root: bash test/ac/run.sh
#include <cassert>
#include <cmath>
#include <cstdio>
#include <deque>
#include <vector>
#include "Appliance/AirConditioner/AirConditioner.h"

using namespace dudanov;
using namespace dudanov::midea;
using namespace dudanov::midea::ac;
using Bytes = std::vector<uint8_t>;

static uint8_t crc8(const Bytes &body) {
  // Same CRC as FrameData: appending the CRC must make the CRC of the whole body zero.
  FrameData data(body.data(), body.size());
  data.appendCRC();
  return data.data()[data.size() - 1];
}

// Minimal appliance model: answers 0x41 status queries, the 0x41 Follow Me report and 0x40 SET_STATUS
// with a 0xC0 status frame. Follow Me behaviour follows the reports in mill1000/midea-msmart and
// dudanov/MideaUART#60: a report enables Follow Me and replaces the indoor temperature.
class FakeAppliance : public Stream {
 public:
  std::deque<uint8_t> input;
  std::vector<Bytes> bodies;  // every request body (without id/CRC), in order
  std::vector<uint8_t> types;
  bool followMe{};
  uint8_t indoorRaw{90};      // 20.0 °C, raw = celsius * 2 + 50
  uint8_t ownSensorRaw{90};
  bool mute{};                // drop requests to test timeouts
  uint8_t modeTemp{(MODE_COOL << 5) | 8};  // status byte 2: cool, 24 °C
  uint8_t newTemp{};
  uint8_t display{};          // status byte 14, bits 4..6 (7 = off)
  uint8_t outdoorRaw{0xFF};   // status byte 12 (0xFF = no reading)
  bool purifier{};
  bool vaneMute{};            // ignore 0xB0 requests
  std::vector<Bytes> vaneFrames;          // status byte 13: new-format setpoint (celsius - 12), 0 = absent
  unsigned followMeReports{};
  bool ignoresFollowMe{};
  bool power{true};     // a unit that never keeps Follow Me on

  int available() override { return input.size(); }
  int read() override {
    if (input.empty()) return -1;
    const uint8_t byte = input.front();
    input.pop_front();
    return byte;
  }
  int peek() override { return input.empty() ? -1 : input.front(); }
  size_t write(uint8_t byte) override { return write(&byte, 1); }
  size_t write(const uint8_t *data, size_t size) override {
    const Bytes frame(data, data + size);
    // Outer checksum over bytes 1..end must be zero.
    uint8_t sum = 0;
    for (size_t i = 1; i < frame.size(); ++i) sum += frame[i];
    assert(frame[0] == 0xAA && sum == 0 && frame[2] == 0xAC);
    const uint8_t type = frame[9];
    const Bytes body(frame.begin() + 10, frame.end() - 1);
    assert(FrameData(body.data(), body.size()).hasValidCRC());
    bodies.push_back(body);
    types.push_back(type);
    if (mute) return size;
    if (type == DEVICE_QUERY && body[0] == 0x41 && body[4] == 0x01 && (body[1] & 0x21) == 0x21) {
      ++followMeReports;
      followMe = !ignoresFollowMe;
      if (body[5] != 0xFF) indoorRaw = body[5];
      reply(DEVICE_QUERY);
    } else if (type == DEVICE_QUERY && body[0] == 0x41) {
      reply(DEVICE_QUERY);
    } else if (type == DEVICE_CONTROL && body[0] == 0xB0) {
      vaneFrames.push_back(body);
      if (vaneMute) return size;
      // Echo each property as <id lo> <id hi> <result 0> <length> <value>.
      Bytes rbody{0xB0, body[1]};
      for (size_t pos = 2, n = 0; n < body[1]; ++n, pos += 4) {
        const Bytes prop{body[pos], body[pos + 1], 0x00, body[pos + 2], body[pos + 3]};
        rbody.insert(rbody.end(), prop.begin(), prop.end());
      }
      rbody.push_back(0x00);
      rbody.push_back(crc8(rbody));
      Frame frame(0xAC, 0x03, DEVICE_CONTROL, FrameData(rbody.data(), rbody.size()));
      input.insert(input.end(), frame.data(), frame.data() + frame.size());
    } else if (type == DEVICE_CONTROL && body[0] == 0x40) {
      purifier = body[9] & 0x20;
      power = body[1] & 0x01;
      followMe = (body[8] & 0x80) && !ignoresFollowMe;
      if (!followMe) indoorRaw = ownSensorRaw;
      reply(DEVICE_CONTROL);
    }
    return size;
  }
  void flush() override {}

  Bytes status() const {
    Bytes body(22, 0);
    body[0] = 0xC0;
    body[1] = power ? 0x01 : 0x00;
    body[2] = modeTemp;
    body[3] = FAN_AUTO;
    body[4] = 0x7F;
    body[5] = 0x7F;
    body[7] = 0x30;
    body[8] = followMe ? 0x80 : 0x00;
    body[9] = purifier ? 0x20 : 0x00;
    body[11] = indoorRaw;
    body[12] = outdoorRaw;
    body[13] = newTemp;
    body[14] = display << 4;
    body.push_back(crc8(body));
    return body;
  }
  void reply(uint8_t type) {
    Frame frame(0xAC, 0x03, type, FrameData(status().data(), status().size()));
    input.insert(input.end(), frame.data(), frame.data() + frame.size());
  }
  // Requests of one kind
  std::vector<Bytes> followMeFrames() const {
    std::vector<Bytes> out;
    for (size_t i = 0; i < bodies.size(); ++i)
      if (types[i] == DEVICE_QUERY && bodies[i][0] == 0x41 && bodies[i][4] == 0x01 && (bodies[i][1] & 0x21) == 0x21)
        out.push_back(bodies[i]);
    return out;
  }
  std::vector<Bytes> setStatusFrames() const {
    std::vector<Bytes> out;
    for (size_t i = 0; i < bodies.size(); ++i)
      if (types[i] == DEVICE_CONTROL && bodies[i][0] == 0x40) out.push_back(bodies[i]);
    return out;
  }
};

struct Rig {
  FakeAppliance unit;
  AirConditioner ac;
  unsigned updates{};
  Rig() {
    test_clock_us = 1000000;
    TimerManager clock;
    clock.task();
    ac.setAutoconf(false);
    ac.setStream(&unit);
    ac.addOnStateCallback([this] { ++updates; });
    ac.setup();
    run(3000);  // network notify and the first status query
  }
  void run(uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += 10) {
      test_clock_us += 10000;
      ac.loop();
    }
  }
};

static void testEncoding() {
  uint8_t v;
  auto enc = [&](float c) { return FollowMeData::encodeTemp(c, v) ? int(v) : -1; };
  assert(enc(0) == 50);
  assert(enc(20) == 90);
  assert(enc(23.5F) == 97);
  assert(enc(37) == 124);
  // Nearest 0.5 °C
  assert(enc(23.2F) == 96);
  assert(enc(23.3F) == 97);
  assert(enc(23.7F) == 97);
  assert(enc(23.8F) == 98);
  // Range: 0x00 .. 0xFE, 0xFF reserved
  assert(enc(-25.0F) == 0);
  assert(enc(-25.5F) == -1);
  assert(enc(102.0F) == 254);
  assert(enc(102.5F) == -1);
  assert(enc(NAN) == -1);
  assert(enc(INFINITY) == -1);
  assert(enc(-INFINITY) == -1);
  assert(enc(1e30F) == -1);
  assert(FollowMeData::decodeTemp(97) == 23.5F);
}

static void testFrameLayout() {
  FollowMeData quiet(96, false);
  const Bytes q(quiet.data(), quiet.data() + quiet.size());
  assert(q.size() == 15);
  assert((Bytes(q.begin(), q.begin() + 6) == Bytes{0x41, 0x21, 0x00, 0xFF, 0x01, 96}));
  assert((Bytes(q.begin() + 6, q.begin() + 13) == Bytes(7, 0)));
  assert(quiet.hasValidCRC());
  FollowMeData loud(96, true);
  assert(loud.data()[1] == 0x61 && loud.hasValidCRC());
  // Whole UART frame as sent by ApplianceBase
  Frame frame(0xAC, 0x03, DEVICE_QUERY, quiet);
  assert(frame.data()[0] == 0xAA && frame.data()[1] == frame.size() - 1 && frame.data()[9] == 0x03);
  assert(frame.isValid());
}

static void testStatusFlag() {
  StatusData s;
  assert(!s.getFollowMe());
  s.setFollowMe(true);
  assert(s.getFollowMe() && s.data()[8] == 0x80);
  s.setPreset(PRESET_TURBO);  // turbo shares byte 8 (0x20) and must not clear Follow Me
  assert(s.getFollowMe() && s.data()[8] == 0xA0);
  s.setFollowMe(false);
  assert(!s.getFollowMe() && s.data()[8] == 0x20);
}

static void testReportUpdatesState() {
  Rig r;
  assert(!r.ac.getFollowMe() && r.ac.getIndoorTemp() == 20.0F);
  const unsigned before = r.updates;
  assert(r.ac.setFollowMeTemp(23.4F));
  r.run(2000);
  const auto frames = r.unit.followMeFrames();
  assert(frames.size() == 1);
  assert(frames[0][1] == 0x21 && frames[0][5] == 97);  // beeper off, 23.5 °C
  assert(r.ac.getFollowMe());
  assert(r.ac.getIndoorTemp() == 23.5F);
  assert(r.updates > before);
}

static void testBeeper() {
  Rig r;
  r.ac.setBeeper(true);
  r.ac.setFollowMeTemp(21);
  r.run(2000);
  assert(r.unit.followMeFrames().at(0)[1] == 0x61);
  // The periodic repeat of an unchanged value is quiet.
  r.run(182000);
  auto frames = r.unit.followMeFrames();
  assert(frames.size() == 2 && frames[1][1] == 0x21 && frames[1][5] == 92);
  // A new value follows the beeper setting again.
  r.ac.setFollowMeTemp(22);
  r.run(16000);
  frames = r.unit.followMeFrames();
  assert(frames.size() == 3 && frames[2][1] == 0x61);
}

static void testCoalescing() {
  Rig r;
  // Many reports at once: the first goes out, only the newest of the rest is kept and goes out
  // once the minimum gap has passed.
  for (int i = 0; i < 20; ++i) r.ac.setFollowMeTemp(18.0F + i * 0.5F);
  r.run(10000);
  assert(r.unit.followMeFrames().size() == 1);
  r.run(6000);
  const auto frames = r.unit.followMeFrames();
  assert(frames.size() == 2);
  assert(frames[0][5] == 86);   // 18.0 °C
  assert(frames[1][5] == 105);  // 27.5 °C
  assert(r.ac.getIndoorTemp() == 27.5F);
  // Gap passed: the next change goes out at once.
  r.run(15000);
  r.ac.setFollowMeTemp(22);
  r.run(3000);
  assert(r.unit.followMeFrames().size() == 3);
}

// A sensor that holds a steady value is not reported again by the caller: the library repeats it
// before the appliance falls back to its own sensor.
static void testSteadyValueRepeated() {
  Rig r;
  r.ac.setFollowMeTemp(20);
  r.run(2000);
  assert(r.unit.followMeFrames().size() == 1);
  // Same value again: nothing new.
  r.ac.setFollowMeTemp(20);
  r.run(170000);
  assert(r.unit.followMeFrames().size() == 1);
  r.run(12000);  // past 180 s after the first report
  auto frames = r.unit.followMeFrames();
  assert(frames.size() == 2 && frames[1][5] == 90);
  r.run(181000);
  frames = r.unit.followMeFrames();
  assert(frames.size() == 3 && frames[2][5] == 90);
  assert(r.ac.getFollowMe());
  // The appliance kept Follow Me: no SET_STATUS was needed.
  assert(r.unit.setStatusFrames().empty());
}

static void testMinGap() {
  Rig r;
  r.ac.setFollowMeTemp(20);
  r.run(5000);
  r.ac.setFollowMeTemp(21);
  r.run(9000);  // 14 s after the first report
  assert(r.unit.followMeFrames().size() == 1);
  r.run(1500);
  const auto frames = r.unit.followMeFrames();
  assert(frames.size() == 2 && frames[1][5] == 92);
}

// The appliance drops Follow Me after taking it (remote, or its own timeout): the flag is set again
// at once with SET_STATUS, and the temperature follows.
static void testFlagReasserted() {
  Rig r;
  r.ac.setFollowMeTemp(23);
  r.run(2000);
  assert(r.ac.getFollowMe());
  r.unit.followMe = false;
  r.unit.indoorRaw = r.unit.ownSensorRaw;
  r.run(3000);
  const auto sets = r.unit.setStatusFrames();
  assert(sets.size() == 1 && (sets[0][8] & 0x80));
  const auto frames = r.unit.followMeFrames();
  assert(frames.size() == 2 && frames[1][5] == 96);
  assert(r.ac.getFollowMe() && r.ac.getIndoorTemp() == 23.0F);
}

// A unit that never keeps Follow Me gets the flag right after the first answered report, then only
// every interval.
static void testFlagRetryInterval() {
  Rig r;
  r.unit.ignoresFollowMe = true;
  r.ac.setFollowMeTemp(23);
  r.run(3000);
  assert(r.unit.setStatusFrames().size() == 1);
  r.run(170000);
  assert(r.unit.setStatusFrames().size() == 1);
  r.run(12000);
  assert(r.unit.setStatusFrames().size() == 2);
}

// No flag while the appliance is off.
static void testNoFlagWhileOff() {
  Rig r;
  r.unit.ignoresFollowMe = true;
  r.ac.setPowerState(false);
  r.run(2000);
  assert(!r.ac.getPowerState());
  const size_t before = r.unit.setStatusFrames().size();
  r.ac.setFollowMeTemp(23);
  r.run(200000);
  assert(r.unit.setStatusFrames().size() == before);
  assert(r.unit.followMeFrames().size() == 2);  // the reports go on
}

// NaN or infinity: no sensor. The reports stop and Follow Me is switched off.
static void testNanStops() {
  Rig r;
  r.ac.setFollowMeTemp(23);
  r.run(2000);
  assert(r.ac.getFollowMe());
  assert(!r.ac.setFollowMeTemp(NAN));
  r.run(2000);
  auto sets = r.unit.setStatusFrames();
  assert(sets.size() == 1 && !(sets[0][8] & 0x80));
  assert(!r.ac.getFollowMe() && r.ac.getIndoorTemp() == 20.0F);
  r.run(400000);
  assert(r.unit.followMeFrames().size() == 1 && r.unit.setStatusFrames().size() == 1);
  // A value again starts over.
  assert(r.ac.setFollowMeTemp(22));
  r.run(2000);
  assert(r.unit.followMeFrames().size() == 2 && r.ac.getFollowMe());
}

// setFollowMe(false) stops the reports too, or the next one would switch Follow Me on again.
static void testOffStopsReports() {
  Rig r;
  r.ac.setFollowMeTemp(23);
  r.run(2000);
  r.ac.setFollowMe(false);
  r.run(400000);
  assert(r.unit.followMeFrames().size() == 1);
  assert(r.unit.setStatusFrames().size() == 1 && !r.ac.getFollowMe());
}

static void testTimeoutRecovers() {
  Rig r;
  r.unit.mute = true;
  r.ac.setFollowMeTemp(25);
  r.run(10000);  // 3 attempts x 2 s, then onError
  const size_t attempts = r.unit.followMeFrames().size();
  assert(attempts == 3);
  r.unit.mute = false;
  r.ac.setFollowMeTemp(26);
  r.run(6000);  // the minimum gap since the first attempt
  const auto frames = r.unit.followMeFrames();
  assert(frames.size() == attempts + 1 && frames.back()[5] == 102);
  assert(r.ac.getFollowMe() && r.ac.getIndoorTemp() == 26.0F);
}

static void testRejectsBadValues() {
  Rig r;
  assert(!r.ac.setFollowMeTemp(NAN));
  assert(!r.ac.setFollowMeTemp(200));
  r.run(3000);
  assert(r.unit.followMeFrames().empty());
}

static void testControlKeepsAndClearsFlag() {
  Rig r;
  r.ac.setFollowMeTemp(23);
  r.run(2000);
  assert(r.ac.getFollowMe());
  // A normal control must keep the Follow Me flag the appliance reported.
  Control c;
  c.targetTemp = 22.0F;
  r.ac.control(c);
  r.run(2000);
  auto sets = r.unit.setStatusFrames();
  assert(sets.size() == 1 && (sets[0][8] & 0x80));
  assert(r.ac.getFollowMe());
  // Switching Follow Me off sends SET_STATUS with the flag cleared.
  r.ac.setFollowMe(false);
  r.run(2000);
  sets = r.unit.setStatusFrames();
  assert(sets.size() == 2 && !(sets[1][8] & 0x80));
  assert(!r.ac.getFollowMe() && r.ac.getIndoorTemp() == 20.0F);
  // Already off: nothing to send.
  r.ac.setFollowMe(false);
  r.run(2000);
  assert(r.unit.setStatusFrames().size() == 2);
}

// A control that does not change the setpoint must still carry it. At 16 °C byte 2 alone cannot
// hold it, and a Senville unit answered such a Freeze Protection request by moving to 17 °C and
// ignoring the preset.
static void testControlKeepsSetpoint() {
  Rig r;
  r.unit.modeTemp = (MODE_HEAT << 5) | 0;  // heat, 16 °C
  r.unit.newTemp = 16 - 12;
  r.run(2000);
  assert(r.ac.getTargetTemp() == 16.0F && r.ac.getMode() == MODE_HEAT);
  Control c;
  c.preset = PRESET_FREEZE_PROTECTION;
  r.ac.control(c);
  r.run(2000);
  auto sets = r.unit.setStatusFrames();
  assert(sets.size() == 1);
  assert(sets[0][21] & 0x80);            // Freeze Protection
  assert(sets[0][18] == 16 - 12);        // new-format setpoint: 16 °C
  assert((sets[0][2] & 15) == 1);        // byte 2 as setTargetTemp(16) writes it
  assert((sets[0][2] >> 5) == MODE_HEAT);
  // Same at a normal setpoint: a swing change keeps 24 °C in both fields.
  Rig r2;
  r2.run(2000);
  Control s;
  s.swingMode = SWING_VERTICAL;
  r2.ac.control(s);
  r2.run(2000);
  sets = r2.unit.setStatusFrames();
  assert(sets.size() == 1 && sets[0][18] == 24 - 12 && (sets[0][2] & 15) == 8);
}

// Display state from status byte 14 (dudanov/MideaUART#52).
static void testDisplayStatus() {
  Rig r;
  assert(r.ac.getDisplayOn());
  r.unit.display = 7;
  r.run(2000);
  assert(!r.ac.getDisplayOn());
  r.unit.display = 0;
  r.run(2000);
  assert(r.ac.getDisplayOn());
}

// 0xFF in the outdoor temperature byte is "no reading", not 102.5 °C.
static void testOutdoorTempMissing() {
  Rig r;
  r.run(2000);
  assert(std::isnan(r.ac.getOutdoorTemp()));
  r.unit.outdoorRaw = 0x35;  // (53 - 50) / 2 = 1.5 °C
  r.run(2000);
  assert(r.ac.getOutdoorTemp() == 1.5F);
  r.unit.outdoorRaw = 0xFF;
  r.run(2000);
  assert(std::isnan(r.ac.getOutdoorTemp()));
}

// Purifier flag through the normal control path (feature of dudanov/MideaUART#53).
static void testPurifier() {
  Rig r;
  assert(!r.ac.getPurifier());
  r.ac.setPurifier(true);
  r.run(2000);
  auto sets = r.unit.setStatusFrames();
  assert(sets.size() == 1 && (sets[0][9] & 0x20));
  assert(r.unit.purifier && r.ac.getPurifier());
  // Other controls keep the purifier on.
  Control s;
  s.swingMode = SWING_VERTICAL;
  r.ac.control(s);
  r.run(2000);
  sets = r.unit.setStatusFrames();
  assert(sets.size() == 2 && (sets[1][9] & 0x20));
  // Already on: nothing to send. Then off.
  r.ac.setPurifier(true);
  r.run(2000);
  assert(r.unit.setStatusFrames().size() == 2);
  r.ac.setPurifier(false);
  r.run(2000);
  sets = r.unit.setStatusFrames();
  assert(sets.size() == 3 && !(sets[2][9] & 0x20) && !r.ac.getPurifier());
}

// Fixed vane positions over 0xB0 (dudanov/MideaUART#42).
static void testVaneAngle() {
  Rig r;
  r.ac.setVaneAngle(false, VANE_POS_3);
  r.run(2000);
  r.ac.setVaneAngle(true, VANE_POS_5);
  r.run(2000);
  assert(r.unit.vaneFrames.size() == 2);
  const Bytes v = r.unit.vaneFrames[0], h = r.unit.vaneFrames[1];
  const Bytes vHead{0xB0, 0x02, 0x1A, 0x00, 0x01, 0x00, 0x09, 0x00, 0x01, 50};
  const Bytes hHead{0xB0, 0x02, 0x1A, 0x00, 0x01, 0x00, 0x0A, 0x00, 0x01, 100};
  assert(Bytes(v.begin(), v.begin() + 10) == vHead && v.size() == 12);
  assert(Bytes(h.begin(), h.begin() + 10) == hHead);
  // Answered on the first attempt: no resends.
  r.ac.setBeeper(true);
  r.ac.setVaneAngle(false, VANE_POS_1);
  r.run(2000);
  assert(r.unit.vaneFrames.size() == 3 && r.unit.vaneFrames[2][5] == 1 && r.unit.vaneFrames[2][9] == 1);
  // A status reply is not an answer: an unanswered request is resent, then dropped.
  r.unit.vaneMute = true;
  r.ac.setVaneAngle(false, VANE_POS_2);
  r.run(10000);
  assert(r.unit.vaneFrames.size() == 6);
}

int main() {
  testEncoding();
  testFrameLayout();
  testStatusFlag();
  testReportUpdatesState();
  testBeeper();
  testCoalescing();
  testSteadyValueRepeated();
  testMinGap();
  testFlagReasserted();
  testFlagRetryInterval();
  testNoFlagWhileOff();
  testNanStops();
  testOffStopsReports();
  testTimeoutRecovers();
  testRejectsBadValues();
  testControlKeepsAndClearsFlag();
  testControlKeepsSetpoint();
  testDisplayStatus();
  testOutdoorTempMissing();
  testPurifier();
  testVaneAngle();
  puts("PASS: Follow Me encoding, frame layout, status flag, state update, beeper, coalescing, repeat, min gap, flag reassert, flag retry, off, NaN stop, off stop, timeout, control flag, setpoint kept, display, outdoor temp missing, purifier, vane angle");
}
