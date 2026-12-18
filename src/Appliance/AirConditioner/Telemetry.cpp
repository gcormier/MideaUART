#include "Appliance/AirConditioner/Telemetry.h"

namespace dudanov {
namespace midea {
namespace ac {

// Offsets are into the group body, which starts after C1 21 01 <group>
static const size_t BODY = 4;

static float temp(uint8_t raw, int offset) {
  // 0xFF: no reading (sensor missing or the outdoor unit asleep)
  if (raw == 0xFF)
    return NAN;
  return (static_cast<int>(raw) - offset) * 0.5F;
}

// Days (2 bytes, big-endian), hours, minutes, seconds
static float hours(const uint8_t *p) {
  return static_cast<float>((p[0] << 8) | p[1]) * 24.0F + p[2] + p[3] / 60.0F + p[4] / 3600.0F;
}

// Body bytes a reply must have for its group to be decoded
static size_t minBody(uint8_t group) {
  switch (group) {
    case 0x00:
      return 15;
    case 0x05:
      return 7;
    case 0x07:
      return 8;
    case 0x0B:
      return 9;
    default:
      return 11;
  }
}

bool parseTelemetryGroup(const uint8_t *data, size_t size, Telemetry &out) {
  if (data == nullptr || size < BODY + 1 || data[0] != 0xC1 || data[1] != 0x21)
    return false;
  const uint8_t *b = data + BODY;
  const uint8_t group = data[3] & 0x0F;
  if (size < BODY + minBody(group))
    return false;
  switch (group) {
    case 0x00:
      out.poweredHours = hours(b);
      out.compressorTotalHours = hours(b + 5);
      out.compressorRunHours = hours(b + 10);
      return true;
    case 0x01:
      out.compressorFreq = b[0];
      out.compressorTargetFreq = b[1];
      out.compressorCurrent = b[3];
      out.supplyVoltage = b[4];
      out.indoorAirTemp = temp(b[6], 30);
      out.indoorCoilTemp = temp(b[7], 30);
      out.outdoorCoilTemp = temp(b[8], 50);
      out.outdoorAirTemp = temp(b[9], 50);
      out.dischargeTemp = b[10] == 0xFF ? NAN : b[10];
      return true;
    case 0x02:
      out.indoorFanTargetSpeed = b[0] * 8.0F;
      out.indoorFanSpeed = b[1] * 8.0F;
      out.waterPump = (b[4] & 0x10) ? 1.0F : 0.0F;
      return true;
    case 0x03:
      out.outdoorFanSpeed = b[6] * 8.0F;
      return true;
    case 0x05:
      out.outdoorFanTargetSpeed = b[4] * 8.0F;
      out.defrostPhase = b[6];
      return true;
    case 0x07:
      out.outdoorUnitPower = static_cast<float>(b[6] | (b[7] << 8));
      return true;
    case 0x0B:
      out.vaneAngleHorizontal = b[5];
      out.vaneAngleVertical = b[8];
      return true;
    default:
      return false;
  }
}

}  // namespace ac
}  // namespace midea
}  // namespace dudanov
