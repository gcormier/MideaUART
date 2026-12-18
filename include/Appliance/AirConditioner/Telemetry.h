#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace dudanov {
namespace midea {
namespace ac {

/// Run data from the 0xC1 group replies (queried with 41 21 01 <group>). NAN until read.
/// Layout from midea-lan/midea-local (MIT), devices/ac/message.py XC141/XC142/XC143MessageBody,
/// checked against a Senville Elite 18000 BTU unit (heating, idle and off). Groups 0x40, 0x45, 0x47
/// and 0x4B from mteutelink/midea-msmarthome-ac-euosk105 (GetTelemetryCommand).
struct Telemetry {
  float poweredHours{NAN};          // h since the unit was first powered, group 0x40
  float compressorTotalHours{NAN};  // h of compressor run time in total, group 0x40
  float compressorRunHours{NAN};    // h of the current compressor run, group 0x40
  float compressorFreq{NAN};        // Hz, group 0x41
  float compressorTargetFreq{NAN};  // Hz, group 0x41
  float compressorCurrent{NAN};     // A, group 0x41
  float supplyVoltage{NAN};         // V, group 0x41
  float indoorAirTemp{NAN};         // T1, °C, group 0x41
  float indoorCoilTemp{NAN};        // T2, °C, group 0x41
  float outdoorCoilTemp{NAN};       // T3, °C, group 0x41
  float outdoorAirTemp{NAN};        // T4, °C, group 0x41
  float dischargeTemp{NAN};         // Tp, °C, group 0x41
  float indoorFanTargetSpeed{NAN};  // rpm, group 0x42
  float indoorFanSpeed{NAN};        // rpm, group 0x42
  float waterPump{NAN};             // 1 while the condensate pump runs, group 0x42
  float outdoorFanSpeed{NAN};       // rpm, group 0x43
  float outdoorFanTargetSpeed{NAN};  // rpm, group 0x45
  float outdoorUnitPower{NAN};      // W, group 0x47
  float vaneAngleHorizontal{NAN};   // raw angle, group 0x4B
  float vaneAngleVertical{NAN};     // raw angle, group 0x4B
  /// Defrost state, group 0x45 body byte 6: 0 when not defrosting. Some units report a phase
  /// (1 starting, 2 active, 3 ending); others only nonzero. Layout from
  /// mteutelink/midea-msmarthome-ac-euosk105 (GetSensorStateCommand) and wuwentao/midea_ac_lan.
  float defrostPhase{NAN};
};

/// Groups that parseTelemetryGroup() decodes, in query order.
static const uint8_t TELEMETRY_GROUPS[] = {0x41, 0x42, 0x43, 0x45, 0x40, 0x47, 0x4B};
/// The first TELEMETRY_CORE_GROUPS groups are always queried. The others are not answered by every
/// unit and are dropped after TELEMETRY_MAX_MISSES replies in a row that are missing or of another group.
static const size_t TELEMETRY_CORE_GROUPS = 3;
static const uint8_t TELEMETRY_MAX_MISSES = 5;

/// Decodes one 0xC1 group reply (the frame payload, starting at the 0xC1 byte) into `out`.
/// The group is read from the reply itself (byte 3, low nibble): units answer 0x43 as 0x03 and
/// sometimes answer a query with a different group. Returns false for frames it does not decode.
bool parseTelemetryGroup(const uint8_t *data, size_t size, Telemetry &out);

}  // namespace ac
}  // namespace midea
}  // namespace dudanov
