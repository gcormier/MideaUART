#pragma once
#include "Helpers/Platform.h"
#include "Appliance/ApplianceBase.h"
#include "Appliance/AirConditioner/Capabilities.h"
#include "Appliance/AirConditioner/StatusData.h"
#include "Appliance/AirConditioner/Telemetry.h"
#include "Helpers/Helpers.h"

namespace dudanov {
namespace midea {
namespace ac {

// Air conditioner control command
struct Control {
  Optional<float> targetTemp{};
  Optional<Mode> mode{};
  Optional<Preset> preset{};
  Optional<FanMode> fanMode{};
  Optional<SwingMode> swingMode{};
  /// Follow Me flag in SET_STATUS. Normally only used to switch Follow Me off early:
  /// setFollowMeTemp() turns it on by itself.
  Optional<bool> followMe{};
  /// Air purifier (ionizer) flag in SET_STATUS. Units without one ignore it.
  Optional<bool> purifier{};
};

/// Fixed vane positions for setVaneAngle(), as the 0xB0 property values (midea-msmart SwingAngle).
enum VaneAngle : uint8_t {
  VANE_POS_1 = 1,
  VANE_POS_2 = 25,
  VANE_POS_3 = 50,
  VANE_POS_4 = 75,
  VANE_POS_5 = 100,
};

class AirConditioner : public ApplianceBase {
 public:
  AirConditioner() : ApplianceBase(AIR_CONDITIONER) {}
  void m_setup() override;
  void m_onIdle() override { this->m_getStatus(); }
  void control(const Control &control);
  void setPowerState(bool state);
  bool getPowerState() const { return this->m_mode != Mode::MODE_OFF; }
  void togglePowerState() { this->setPowerState(this->m_mode == Mode::MODE_OFF); }
  float getTargetTemp() const { return this->m_targetTemp; }
  float getIndoorTemp() const { return this->m_indoorTemp; }
  float getOutdoorTemp() const { return this->m_outdoorTemp; }
  float getIndoorHum() const { return this->m_indoorHumidity; }
  float getPowerUsage() const { return this->m_powerUsage; }
  void setPowerFormat(PowerFormat format) { this->m_powerFormat = format; }
  PowerFormat getPowerFormat() const { return this->m_powerFormat; }
  Mode getMode() const { return this->m_mode; }
  SwingMode getSwingMode() const { return this->m_swingMode; }
  FanMode getFanMode() const { return this->m_fanMode; }
  Preset getPreset() const { return this->m_preset; }
  const Capabilities &getCapabilities() const { return this->m_capabilities; }
  void displayToggle() { this->m_displayToggle(); }
  /// Report an external room temperature in °C ("Follow Me"). The appliance falls back to its own
  /// sensor about 7 minutes after the last report, so call this periodically (every minute or so).
  /// Returns false if the value cannot be encoded. While a report is in flight, newer values replace
  /// the pending one, so calling it often does not grow the request queue.
  bool setFollowMeTemp(float celsius);
  /// Follow Me flag as last reported by the appliance.
  bool getFollowMe() const { return this->m_followMe; }
  /// Display (front panel) state from the status reply: false when the unit reports it off.
  bool getDisplayOn() const { return this->m_displayOn; }
  /// Air purifier (ionizer) flag as last reported by the appliance.
  bool getPurifier() const { return this->m_purifier; }
  /// Switch the air purifier on or off with a SET_STATUS request.
  void setPurifier(bool state) {
    Control control;
    control.purifier = state;
    this->control(control);
  }
  /// Move the vertical (up/down) or horizontal (left/right) vane to a fixed position with an 0xB0
  /// property request. Only units with step-positioned vanes support it. Swing on that axis stops.
  void setVaneAngle(bool horizontal, VaneAngle angle);
  /// Query run data (compressor, coil and discharge temperatures, fan speeds) every 30 s with
  /// 0xC1 group requests. Off by default: call before setup().
  void setTelemetryEnabled(bool enabled) { this->m_telemetryEnabled = enabled; }
  /// Latest run data. Fields stay NAN until the unit answers.
  const Telemetry &getTelemetry() const { return this->m_telemetry; }
  /// Switch Follow Me on or off with a SET_STATUS request.
  void setFollowMe(bool state) {
    Control control;
    control.followMe = state;
    this->control(control);
  }
 protected:
  void m_getPowerUsage();
  void m_getTelemetry(uint8_t group);
  void m_getCapabilities();
  void m_getStatus();
  void m_setStatus(StatusData status);
  void m_processPendingControl();
  void m_displayToggle();
  void m_sendFollowMe(uint8_t encodedTemp);
  ResponseStatus m_readStatus(FrameData data);
  Capabilities m_capabilities{};
  Timer m_powerUsageTimer;
  Timer m_telemetryTimer;
  Telemetry m_telemetry{};
  bool m_telemetryEnabled{};
  float m_indoorHumidity{};
  float m_indoorTemp{};
  float m_outdoorTemp{};
  float m_targetTemp{};
  float m_powerUsage{};
  PowerFormat m_powerFormat{POWER_FORMAT_BCD};
  Mode m_mode{Mode::MODE_OFF};
  Preset m_preset{Preset::PRESET_NONE};
  FanMode m_fanMode{FanMode::FAN_AUTO};
  SwingMode m_swingMode{SwingMode::SWING_OFF};
  Preset m_lastPreset{Preset::PRESET_NONE};
  StatusData m_status{};
  bool m_sendControl{};
  // Control received while a SET_STATUS request was in flight
  Control m_pendingControl{};
  bool m_hasPendingControl{};
  bool m_followMe{};
  bool m_displayOn{true};
  bool m_purifier{};
  // A FOLLOW_ME request is queued or in flight
  bool m_followMeBusy{};
  // Latest value received while a FOLLOW_ME request was busy
  Optional<uint8_t> m_followMePending{};
};

}  // namespace ac
}  // namespace midea
}  // namespace dudanov
