#pragma once
#include "Helpers/Platform.h"
#include "Frame/FrameData.h"

namespace dudanov {
namespace midea {
namespace ac {

/// Enum for all modes a Midea device can be in.
enum Mode : uint8_t {
  ///
  MODE_OFF,
  /// The Midea device is set to automatically change the heating/cooling cycle
  MODE_AUTO,
  /// The Midea device is manually set to cool mode (not in auto mode!)
  MODE_COOL,
  /// The Midea device is manually set to dry mode
  MODE_DRY,
  /// The Midea device is manually set to heat mode (not in auto mode!)
  MODE_HEAT,
  /// The Midea device is manually set to fan only mode
  MODE_FAN_ONLY,
};

/// Enum for all modes a Midea fan can be in
enum FanMode : uint8_t {
  /// The fan mode is set to Auto
  FAN_AUTO = 102,
  /// The fan mode is set to Silent
  FAN_SILENT = 20,
  /// The fan mode is set to Low
  FAN_LOW = 40,
  /// The fan mode is set to Medium
  FAN_MEDIUM = 60,
  /// The fan mode is set to High
  FAN_HIGH = 80,
  /// The fan mode is set to Turbo
  FAN_TURBO = 100,
};

/// Enum for all modes a Midea swing can be in
enum SwingMode : uint8_t {
  /// The sing mode is set to Off
  SWING_OFF = 0b0000,
  /// The fan mode is set to Both
  SWING_BOTH = 0b1111,
  /// The fan mode is set to Vertical
  SWING_VERTICAL = 0b1100,
  /// The fan mode is set to Horizontal
  SWING_HORIZONTAL = 0b0011,
};

/// Enum for all presets a Midea can be in
enum Preset : uint8_t {
  /// None preset
  PRESET_NONE,
  /// The SLEEP preset
  PRESET_SLEEP,
  /// The TURBO preset
  PRESET_TURBO,
  /// The ECO preset
  PRESET_ECO,
  /// The FREEZE_PROTECTION preset
  PRESET_FREEZE_PROTECTION,
};

/// How the unit encodes the power value (bytes 16..18 of the 0xC1 group 0x44 reply)
enum PowerFormat : uint8_t {
  /// Binary-coded decimal (original behaviour, default)
  POWER_FORMAT_BCD,
  /// Plain big-endian binary
  POWER_FORMAT_BINARY,
};

class StatusData : public FrameData {
 public:
  StatusData() : FrameData({0x40, 0x00, 0x00, 0x00, 0x7F, 0x7F, 0x00, 0x00, 0x00, 0x00,
                            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                            0x00, 0x00, 0x00, 0x00}) {}
  StatusData(const FrameData &data) : FrameData(data) {}

  // Minimum size of a status payload (without the integrity byte): getters read up to byte 21.
  static const uint8_t MIN_STATUS_SIZE = 22;
  // Zero-pads a short status frame so getters never read past the buffer. Returns true if padding was added.
  bool padStatusFields() {
    if (this->m_data.size() >= MIN_STATUS_SIZE)
      return false;
    this->m_data.resize(MIN_STATUS_SIZE, 0);
    return true;
  }
  /// Copy status from another StatusData
  void copyStatus(const StatusData &p) {
    if (p.size() < 11 || this->m_data.size() < 11)
      return;
    memcpy(this->m_data.data() + 1, p.data() + 1, 10);
  }

  /* TARGET TEMPERATURE */
  float getTargetTemp() const;
  void setTargetTemp(float temp);

  /* MODE */
  Mode getRawMode() const { return static_cast<Mode>(this->m_getValue(2, 7, 5)); }
  Mode getMode() const;
  void setMode(Mode mode);

  /* FAN SPEED */
  FanMode getFanMode() const;
  void setFanMode(FanMode mode) { this->m_setValue(3, mode); };

  /* SWING MODE */
  SwingMode getSwingMode() const { return static_cast<SwingMode>(this->m_getValue(7, 15)); }
  void setSwingMode(SwingMode mode) { this->m_setValue(7, 0x30 | mode); }

  /* INDOOR TEMPERATURE */
  float getIndoorTemp() const;

  /* OUTDOOR TEMPERATURE */
  float getOutdoorTemp() const;

  /* HUMIDITY SETPOINT */
  float getHumiditySetpoint() const;

  /* PRESET */
  Preset getPreset() const;
  void setPreset(Preset preset);
  void clearPowerSaving() { this->m_setMask(8, false, 0x08); }

  /* POWER USAGE */
  bool hasPowerUsage() const;
  /// True if the power bytes 16..18 are valid BCD digits.
  bool hasValidPowerDigits() const;
  float getPowerUsage(PowerFormat format = POWER_FORMAT_BCD) const;

  void setBeeper(bool state) {
    this->m_setMask(1, true, 2);
    this->m_setMask(1, state, 64);
  }

  /* FOLLOW ME */
  /// Follow Me flag (byte 8, bit 7). Set by the appliance while it uses a reported room temperature.
  bool getFollowMe() const { return this->m_getValue(8, 0x80); }
  void setFollowMe(bool state) { this->m_setMask(8, state, 0x80); }

  /* DISPLAY */
  /// Display state (byte 14, bits 4..6): 7 means off, other values are on (some units report a
  /// brightness level). Based on dudanov/MideaUART#52.
  bool getDisplayOn() const { return this->m_getValue(14, 7, 4) != 7; }

  /* PURIFIER */
  /// Air purifier (ionizer) flag: byte 9, bit 5, the same bit in SET_STATUS and in the status reply.
  bool getPurifier() const { return this->m_getValue(9, 0x20); }
  void setPurifier(bool state) { this->m_setMask(9, state, 0x20); }

  /// Error code (byte 16): 0 when no fault is reported. Byte from midea-lan/midea-local XC0MessageBody.
  uint8_t getErrorCode() const { return this->m_getValue(16); }
  /// Filter full (dust) flag: byte 13, bit 5 (midea-lan/midea-local full_dust).
  bool getFilterFull() const { return this->m_getValue(13, 0x20); }

  bool isFahrenheits() const { return this->m_getValue(10, 4); }
  void setFahrenheits(bool state) { this->m_setMask(10, state, 4); }

 protected:
  /* POWER */
  bool m_getPower() const { return this->m_getValue(1, 1); }
  void m_setPower(bool state) { this->m_setMask(1, state, 1); }
  /* ECO MODE */
  bool m_getEco() const { return this->m_getValue(9, 16); }
  void m_setEco(bool state) { this->m_setMask(9, state, 128); }
  /* TURBO MODE */
  bool m_getTurbo() const { return this->m_getValue(8, 32) || this->m_getValue(10, 2); }
  void m_setTurbo(bool state) {
    this->m_setMask(8, state, 32);
    this->m_setMask(10, state, 2);
  }
  /* FREEZE PROTECTION */
  bool m_getFreezeProtection() const { return this->m_getValue(21, 128); }
  void m_setFreezeProtection(bool state) { this->m_setMask(21, state, 128); }
  /* SLEEP MODE */
  bool m_getSleep() const { return this->m_getValue(10, 1); }
  void m_setSleep(bool state) { this->m_setMask(10, state, 1); }
};


class QueryStateData : public FrameData {
 public:
  QueryStateData() : FrameData({0x41, 0x81, 0x00, 0xFF, 0x03, 0xFF, 0x00, 0x02, 0x00, 0x00,
                                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                0x03, FrameData::m_getID()}) { this->appendCRC(); }
};

class QueryPowerData : public FrameData {
 public:
  QueryPowerData() : FrameData({0x41, 0x21, 0x01, 0x44, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                0x00, 0x04, FrameData::m_getID()}) { this->appendCRC(); }
};

/// 0xC1 group query: 41 21 01 <group>, the same layout as QueryPowerData (group 0x44).
class QueryGroupData : public FrameData {
 public:
  explicit QueryGroupData(uint8_t group)
      : FrameData({0x41, 0x21, 0x01, group, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                   0x00, 0x04, FrameData::m_getID()}) { this->appendCRC(); }
};

/// Sets two 0xB0 properties: the prompt tone (0x001A) and a vane angle, vertical (0x0009) or
/// horizontal (0x000A). Each property is <id lo> <id hi> <length> <value>.
/// Layout from dudanov/MideaUART#42; property ids as in midea-msmart and midea_ac_lan.
///   B0 02 1A 00 01 <beep> <09|0A> 00 01 <angle> <random> <crc>
class SetVaneAngleData : public FrameData {
 public:
  SetVaneAngleData(bool horizontal, uint8_t angle, bool beeper)
      : FrameData({0xB0, 0x02, 0x1A, 0x00, 0x01, static_cast<uint8_t>(beeper ? 1 : 0),
                   static_cast<uint8_t>(horizontal ? 0x0A : 0x09), 0x00, 0x01, angle,
                   FrameData::m_getRandom()}) { this->appendCRC(); }
};

class DisplayToggleData : public FrameData {
 public:
  DisplayToggleData() : FrameData({0x41, 0x61, 0x00, 0xFF, 0x02, 0x00, 0x02, 0x00, 0x00, 0x00,
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                   0x00, FrameData::m_getRandom()}) { this->appendCRC(); }
};

/// Reports an external room temperature ("Follow Me") over UART, like the remote's I Feel/Follow Me.
/// Layout from mill1000/midea-msmart (SetFollowMeTemperatureCommand) and dudanov/MideaUART#60:
///   41 <flags> 00 FF 01 <temp> 00 .. 00 <id> <crc>
/// flags: 0x21, plus 0x40 for the beeper. temp: celsius * 2 + 50 (0.5 °C steps); 0xFF is not a value.
/// The appliance replies with a regular 0xC0 status frame, enables Follow Me by itself and falls back
/// to its own sensor after about 7 minutes without a new report, so the report must be repeated.
class FollowMeData : public FrameData {
 public:
  FollowMeData(uint8_t encodedTemp, bool beeper)
      : FrameData({0x41, static_cast<uint8_t>(beeper ? 0x61 : 0x21), 0x00, 0xFF, 0x01, encodedTemp, 0x00, 0x00,
                   0x00, 0x00, 0x00, 0x00, 0x00, FrameData::m_getID()}) {
    this->appendCRC();
  }
  /// Encodes celsius as celsius * 2 + 50, rounded to the nearest 0.5 °C.
  /// Returns false for non-finite values and values outside the byte range (0xFF is reserved).
  static bool encodeTemp(float celsius, uint8_t &encoded);
  static float decodeTemp(uint8_t encoded) { return (static_cast<float>(encoded) - 50.0F) * 0.5F; }
};

class GetCapabilitiesData : public FrameData {
 public:
  GetCapabilitiesData() : FrameData({0xB5, 0x01, 0x11}) { this->appendCRC(); }
};

class GetCapabilitiesSecondData : public FrameData {
 public:
  GetCapabilitiesSecondData() : FrameData({0xB5, 0x01, 0x01, 0x00}) { this->appendCRC(); }
};

}  // namespace ac
}  // namespace midea
}  // namespace dudanov
