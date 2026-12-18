// 0xC1 group telemetry: query layout and reply decoding, with replies captured from a
// Senville Elite 18000 BTU unit. Run from the repository root: bash test/ac/run.sh
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
#include "Appliance/AirConditioner/StatusData.h"
#include "Appliance/AirConditioner/Telemetry.h"

using namespace dudanov::midea::ac;
using Bytes = std::vector<uint8_t>;

static bool near(float a, float b) { return std::fabs(a - b) < 0.01F; }

static void testQueryLayout() {
  QueryGroupData q(0x42);
  const uint8_t *d = q.data();
  assert(q.size() == 24);
  assert(d[0] == 0x41 && d[1] == 0x21 && d[2] == 0x01 && d[3] == 0x42);
  assert(d[21] == 0x04);
}

static void testHeating() {
  // Heating at about 1.3 kW
  const Bytes g41{0xC1, 0x21, 0x01, 0x41, 0x25, 0x25, 0x00, 0x05, 0xED, 0x03, 0x47, 0x76, 0x31, 0x33, 0x4B,
                  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
  const Bytes g42{0xC1, 0x21, 0x01, 0x42, 0x53, 0x53, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x50, 0x01,
                  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
  // Group 0x43 comes back as 0x03
  const Bytes g43{0xC1, 0x21, 0x01, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x71, 0x0C, 0x72, 0xB2, 0x7F,
                  0x00, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
  Telemetry t;
  assert(std::isnan(t.compressorFreq) && std::isnan(t.outdoorFanSpeed));
  assert(parseTelemetryGroup(g41.data(), g41.size(), t));
  assert(near(t.compressorFreq, 37) && near(t.compressorTargetFreq, 37));
  assert(near(t.supplyVoltage, 237));
  assert(near(t.indoorCoilTemp, 44.0F));
  assert(near(t.outdoorCoilTemp, -0.5F));
  assert(near(t.dischargeTemp, 75));
  assert(near(t.compressorCurrent, 5));
  assert(near(t.indoorAirTemp, 20.5F));
  assert(near(t.outdoorAirTemp, 0.5F));
  assert(std::isnan(t.indoorFanSpeed));
  assert(parseTelemetryGroup(g42.data(), g42.size(), t));
  assert(near(t.indoorFanSpeed, 664));
  assert(near(t.indoorFanTargetSpeed, 664));
  assert(near(t.waterPump, 0));
  assert(parseTelemetryGroup(g43.data(), g43.size(), t));
  assert(near(t.outdoorFanSpeed, 904));
  assert(near(t.compressorFreq, 37));  // other groups leave group 0x41 fields alone
}

static void testIdle() {
  // Idle in heat mode: compressor and fans stopped, outdoor unit powered
  const Bytes g41{0xC1, 0x21, 0x01, 0x41, 0x00, 0x00, 0x01, 0x02, 0xF3, 0x03, 0x3F, 0x34, 0x37, 0x35, 0x19,
                  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00};
  const Bytes g43{0xC1, 0x21, 0x01, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x00, 0x1B, 0x72, 0xB8, 0x72,
                  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
  Telemetry t;
  assert(parseTelemetryGroup(g41.data(), g41.size(), t));
  assert(near(t.compressorFreq, 0) && near(t.compressorTargetFreq, 0));
  assert(near(t.supplyVoltage, 243));
  assert(near(t.indoorCoilTemp, 11.0F));
  assert(near(t.outdoorCoilTemp, 2.5F));
  assert(near(t.dischargeTemp, 25));
  assert(parseTelemetryGroup(g43.data(), g43.size(), t));
  assert(near(t.outdoorFanSpeed, 0));
}

static void testRejects() {
  Telemetry t;
  // Power (0x44) and stray groups are not decoded here
  const Bytes g44{0xC1, 0x21, 0x01, 0x44, 0x00, 0x00, 0x60, 0xBB, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
  const Bytes g46{0xC1, 0x21, 0x01, 0x46, 0x00, 0xFE, 0x04, 0x00, 0x00, 0x00, 0x72, 0x00, 0x00, 0x00, 0x00};
  const Bytes status{0xC0, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E};
  const Bytes shortFrame{0xC1, 0x21, 0x01, 0x41, 0x25};
  assert(!parseTelemetryGroup(g44.data(), g44.size(), t));
  assert(!parseTelemetryGroup(g46.data(), g46.size(), t));
  assert(!parseTelemetryGroup(status.data(), status.size(), t));
  assert(!parseTelemetryGroup(shortFrame.data(), shortFrame.size(), t));
  assert(!parseTelemetryGroup(nullptr, 0, t));
  assert(std::isnan(t.compressorFreq));
  // 0xFF temperatures read as NAN
  const Bytes asleep{0xC1, 0x21, 0x01, 0x41, 0x00, 0x00, 0x00, 0x00, 0xF0, 0x00, 0x30, 0xFF, 0xFF, 0xFF, 0xFF};
  assert(parseTelemetryGroup(asleep.data(), asleep.size(), t));
  assert(std::isnan(t.indoorCoilTemp) && std::isnan(t.outdoorCoilTemp) && std::isnan(t.dischargeTemp));
}

static void testDefrost() {
  // Group 0x45: body byte 6 (payload byte 10) is the defrost state, 0 when not defrosting
  const Bytes idle{0xC1, 0x21, 0x01, 0x45, 0x00, 0x00, 0x00, 0x00, 0x71, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
  const Bytes active{0xC1, 0x21, 0x01, 0x45, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00};
  // Answered as 0x05 and only 11 bytes long: still decoded
  const Bytes shortReply{0xC1, 0x21, 0x01, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01};
  const Bytes tooShort{0xC1, 0x21, 0x01, 0x45, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
  Telemetry t;
  assert(std::isnan(t.defrostPhase));
  assert(!parseTelemetryGroup(tooShort.data(), tooShort.size(), t));
  assert(std::isnan(t.defrostPhase));
  assert(parseTelemetryGroup(idle.data(), idle.size(), t));
  assert(near(t.defrostPhase, 0));
  assert(parseTelemetryGroup(active.data(), active.size(), t));
  assert(near(t.defrostPhase, 2));
  assert(parseTelemetryGroup(shortReply.data(), shortReply.size(), t));
  assert(near(t.defrostPhase, 1));
  assert(std::isnan(t.compressorFreq));  // group 0x45 leaves the other fields alone
  // The short length is only accepted for group 0x45
  const Bytes shortG41{0xC1, 0x21, 0x01, 0x41, 0x25, 0x25, 0x00, 0x05, 0xED, 0x03, 0x47};
  assert(!parseTelemetryGroup(shortG41.data(), shortG41.size(), t));
  assert(std::isnan(t.compressorFreq));
}

static void testExtraGroups() {
  Telemetry t;
  // Group 0x40: powered, total compressor and current run time as days (BE), h, min, s
  const Bytes g40{0xC1, 0x21, 0x01, 0x40, 0x01, 0x2C, 0x05, 0x1E, 0x00, 0x00, 0x64, 0x02, 0x00, 0x00,
                  0x00, 0x00, 0x01, 0x1E, 0x00, 0x00};
  assert(parseTelemetryGroup(g40.data(), g40.size(), t));
  assert(near(t.poweredHours, 300 * 24 + 5.5F));
  assert(near(t.compressorTotalHours, 100 * 24 + 2));
  assert(near(t.compressorRunHours, 1.5F));
  const Bytes shortG40{0xC1, 0x21, 0x01, 0x40, 0x01, 0x2C, 0x05, 0x1E, 0x00, 0x00, 0x64, 0x02, 0x00, 0x00};
  Telemetry u;
  assert(!parseTelemetryGroup(shortG40.data(), shortG40.size(), u));
  // Group 0x47: outdoor unit power, little-endian at body bytes 6..7 (captured from the Senville unit)
  const Bytes g47{0xC1, 0x21, 0x01, 0x47, 0x00, 0xFE, 0x04, 0x00, 0x00, 0x00, 0x72, 0x00, 0x00, 0x00, 0x00};
  assert(parseTelemetryGroup(g47.data(), g47.size(), t));
  assert(near(t.outdoorUnitPower, 114));
  const Bytes g47High{0xC1, 0x21, 0x01, 0x47, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x34, 0x05};
  assert(parseTelemetryGroup(g47High.data(), g47High.size(), t));
  assert(near(t.outdoorUnitPower, 0x0534));
  // Group 0x4B: horizontal and vertical vane angles
  const Bytes g4B{0xC1, 0x21, 0x01, 0x4B, 0x00, 0x00, 0x00, 0x00, 0x00, 0x32, 0x00, 0x00, 0x19};
  assert(parseTelemetryGroup(g4B.data(), g4B.size(), t));
  assert(near(t.vaneAngleHorizontal, 50) && near(t.vaneAngleVertical, 25));
  // Group 0x42 condensate pump bit, group 0x45 outdoor fan target
  const Bytes g42Pump{0xC1, 0x21, 0x01, 0x42, 0x40, 0x41, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
  assert(parseTelemetryGroup(g42Pump.data(), g42Pump.size(), t));
  assert(near(t.waterPump, 1) && near(t.indoorFanTargetSpeed, 512) && near(t.indoorFanSpeed, 520));
  const Bytes g45{0xC1, 0x21, 0x01, 0x45, 0x00, 0x00, 0x00, 0x00, 0x71, 0x00, 0x00};
  assert(parseTelemetryGroup(g45.data(), g45.size(), t));
  assert(near(t.outdoorFanTargetSpeed, 904) && near(t.defrostPhase, 0));
  assert(near(t.poweredHours, 300 * 24 + 5.5F));  // other groups leave group 0x40 fields alone
}

int main() {
  testQueryLayout();
  testHeating();
  testIdle();
  testRejects();
  testDefrost();
  testExtraGroups();
  puts("PASS: telemetry query layout, heating, idle, rejects, defrost, extra groups");
}
