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

bool parseTelemetryGroup(const uint8_t *data, size_t size, Telemetry &out) {
  if (data == nullptr || size < BODY + 7 || data[0] != 0xC1 || data[1] != 0x21)
    return false;
  const uint8_t *b = data + BODY;
  const uint8_t group = data[3] & 0x0F;
  // Group 0x45 replies can be short; the other groups need 11 body bytes
  if (group != 0x05 && size < BODY + 11)
    return false;
  switch (group) {
    case 0x01:
      out.compressorFreq = b[0];
      out.compressorTargetFreq = b[1];
      out.supplyVoltage = b[4];
      out.indoorCoilTemp = temp(b[7], 30);
      out.outdoorCoilTemp = temp(b[8], 50);
      out.dischargeTemp = b[10] == 0xFF ? NAN : b[10];
      return true;
    case 0x02:
      out.indoorFanSpeed = b[1] * 8.0F;
      return true;
    case 0x03:
      out.outdoorFanSpeed = b[6] * 8.0F;
      return true;
    case 0x05:
      out.defrostPhase = b[6];
      return true;
    default:
      return false;
  }
}

}  // namespace ac
}  // namespace midea
}  // namespace dudanov
