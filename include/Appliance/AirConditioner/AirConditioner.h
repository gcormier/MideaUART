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
  /// setFollowMeTemp() turns it on by itself. false also stops the periodic reports.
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
  void m_loop() override { this->m_followMeService(); }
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
  /// Report an external room temperature in °C ("Follow Me"). The value is kept and reported again
  /// every FOLLOW_ME_INTERVAL_MS, without the beeper, since the appliance falls back to its own sensor about 7 minutes
  /// after the last report: a sensor that holds a steady value need not call this again. A changed
  /// value goes out at once, then at most every FOLLOW_ME_MIN_GAP_MS. If the appliance drops Follow Me
  /// while a value is kept, it is switched on again with SET_STATUS (at once if the appliance had
  /// taken it, else every FOLLOW_ME_INTERVAL_MS). NaN or infinity means no sensor: the reports stop
  /// and Follow Me is switched off. Returns false if the value cannot be encoded.
  bool setFollowMeTemp(float celsius);
  /// Period of the repeated Follow Me report and of the SET_STATUS retry on units that do not keep it.
  static constexpr uint32_t FOLLOW_ME_INTERVAL_MS = 180000;
  /// Minimum time between reports of a changed value.
  static constexpr uint32_t FOLLOW_ME_MIN_GAP_MS = 15000;
  /// Follow Me flag as last reported by the appliance.
  bool getFollowMe() const { return this->m_followMe; }
  /// Display (front panel) state from the status reply: false when the unit reports it off.
  bool getDisplayOn() const { return this->m_displayOn; }
  /// Air purifier (ionizer) flag as last reported by the appliance.
  bool getPurifier() const { return this->m_purifier; }
  /// Error code from the status reply (byte 16): 0 when no fault is reported.
  uint8_t getErrorCode() const { return this->m_errorCode; }
  /// Filter full (dust) flag from the status reply (byte 13, bit 5).
  bool getFilterFull() const { return this->m_filterFull; }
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
  /// Switch Follow Me on or off with a SET_STATUS request. Off also stops the periodic reports
  /// until the next setFollowMeTemp().
  void setFollowMe(bool state) {
    Control control;
    control.followMe = state;
    this->control(control);
  }
 protected:
  void m_getPowerUsage();
  void m_getTelemetry(size_t index);
  void m_telemetryMiss(size_t index);
  void m_getCapabilities();
  void m_getStatus();
  void m_setStatus(StatusData status);
  void m_processPendingControl();
  void m_displayToggle();
  void m_sendFollowMe(uint8_t encodedTemp, bool beeper);
  void m_followMeService();
  void m_stopFollowMe();
  ResponseStatus m_readStatus(FrameData data);
  Capabilities m_capabilities{};
  Timer m_powerUsageTimer;
  Timer m_telemetryTimer;
  Telemetry m_telemetry{};
  bool m_telemetryEnabled{};
  // Replies in a row that were missing or of another group, per TELEMETRY_GROUPS entry
  uint8_t m_telemetryMisses[sizeof(TELEMETRY_GROUPS)]{};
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
  uint8_t m_errorCode{};
  bool m_filterFull{};
  // A FOLLOW_ME request is queued or in flight
  bool m_followMeBusy{};
  // External temperature to report (encoded); empty when Follow Me is not wanted
  Optional<uint8_t> m_followMeTemp{};
  // Last reported value and when it was queued
  Optional<uint8_t> m_followMeSent{};
  TimerTick m_followMeSentAt{};
  // A report must go out at the next chance (right after the flag was set)
  bool m_followMeDue{};
  // A report was answered: the appliance status says whether it took Follow Me
  bool m_followMeAnswered{};
  // The appliance reported Follow Me on since the flag was last sent
  bool m_followMeConfirmed{};
  // The appliance dropped Follow Me after taking it: set the flag again at once
  bool m_followMeDropped{};
  // SET_STATUS with the flag was sent, and when
  bool m_followMeFlagSent{};
  TimerTick m_followMeFlagAt{};
};

}  // namespace ac
}  // namespace midea
}  // namespace dudanov
