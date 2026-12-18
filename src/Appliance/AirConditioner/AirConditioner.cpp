#include <cmath>
#include <cstdio>
#include <cstring>
#include "Appliance/AirConditioner/AirConditioner.h"
#include <cmath>
#include "Helpers/Timer.h"
#include "Helpers/Log.h"

namespace dudanov {
namespace midea {
namespace ac {

static const char *TAG = "AirConditioner";

void AirConditioner::m_setup() {
  if (this->m_autoconfStatus != AUTOCONF_DISABLED)
    this->m_getCapabilities();
  this->m_timerManager.registerTimer(this->m_powerUsageTimer);
  this->m_powerUsageTimer.setCallback([this](Timer *timer) {
    timer->reset();
    this->m_getPowerUsage();
  });
  this->m_powerUsageTimer.start(30000);
  if (!this->m_telemetryEnabled)
    return;
  this->m_timerManager.registerTimer(this->m_telemetryTimer);
  this->m_telemetryTimer.setCallback([this](Timer *timer) {
    timer->reset();
    for (size_t i = 0; i < sizeof(TELEMETRY_GROUPS); ++i)
      if (i < TELEMETRY_CORE_GROUPS || this->m_telemetryMisses[i] < TELEMETRY_MAX_MISSES)
        this->m_getTelemetry(i);
  });
  this->m_telemetryTimer.start(30000);
}

static bool checkConstraints(const Mode &mode, const Preset &preset) {
  if (mode == Mode::MODE_OFF)
    return preset == Preset::PRESET_NONE;
  switch (preset) {
    case Preset::PRESET_NONE:
      return true;
    case Preset::PRESET_ECO:
      return mode == Mode::MODE_COOL;
    case Preset::PRESET_TURBO:
      return mode == Mode::MODE_COOL || mode == Mode::MODE_HEAT;
    case Preset::PRESET_SLEEP:
      return mode != Mode::MODE_DRY && mode != Mode::MODE_FAN_ONLY;
    case Preset::PRESET_FREEZE_PROTECTION:
      return mode == Mode::MODE_HEAT;
    default:
      return false;
  }
}

template<typename T>
static void mergeOptional(Optional<T> &dst, const Optional<T> &src) {
  if (src.hasValue())
    dst = src;
}

void AirConditioner::control(const Control &control) {
  // Switching Follow Me off ends the periodic reports, or they would switch it on again.
  if (control.followMe.hasValue() && !control.followMe.value())
    this->m_stopFollowMe();
  if (this->m_sendControl) {
    // A SET_STATUS request is in flight: defer this control until it completes.
    // Newer field values override older pending ones.
    mergeOptional(this->m_pendingControl.targetTemp, control.targetTemp);
    mergeOptional(this->m_pendingControl.mode, control.mode);
    mergeOptional(this->m_pendingControl.preset, control.preset);
    mergeOptional(this->m_pendingControl.fanMode, control.fanMode);
    mergeOptional(this->m_pendingControl.swingMode, control.swingMode);
    mergeOptional(this->m_pendingControl.followMe, control.followMe);
    mergeOptional(this->m_pendingControl.purifier, control.purifier);
    this->m_hasPendingControl = true;
    LOG_D(TAG, "SET_STATUS(0x40) request in progress. Control deferred...");
    return;
  }
  StatusData status = this->m_status;
  Mode mode = this->m_mode;
  Preset preset = this->m_preset;
  bool hasUpdate = false;
  bool isModeChanged = false;
  if (control.mode.hasUpdate(mode)) {
    hasUpdate = true;
    isModeChanged = true;
    mode = control.mode.value();
    if (this->m_mode == Mode::MODE_OFF)
      preset = this->m_lastPreset;
    else if (!checkConstraints(mode, preset))
      preset = Preset::PRESET_NONE;
  }
  if (control.preset.hasUpdate(preset) && checkConstraints(mode, control.preset.value())) {
    hasUpdate = true;
    preset = control.preset.value();
  }
  if (mode != Mode::MODE_OFF) {
    if (mode == Mode::MODE_AUTO || preset != Preset::PRESET_NONE) {
      if (this->m_fanMode != FanMode::FAN_AUTO) {
        hasUpdate = true;
        status.setFanMode(FanMode::FAN_AUTO);
      }
    } else if (control.fanMode.hasUpdate(this->m_fanMode)) {
      hasUpdate = true;
      status.setFanMode(control.fanMode.value());
    }
    if (control.swingMode.hasUpdate(this->m_swingMode)) {
      hasUpdate = true;
      status.setSwingMode(control.swingMode.value());
    }
  }
  if (control.followMe.hasUpdate(this->m_followMe)) {
    hasUpdate = true;
    status.setFollowMe(control.followMe.value());
  }
  if (control.purifier.hasUpdate(this->m_purifier)) {
    hasUpdate = true;
    status.setPurifier(control.purifier.value());
  }
  if (control.targetTemp.hasUpdate(this->m_targetTemp)) {
    hasUpdate = true;
    status.setTargetTemp(control.targetTemp.value());
  } else if (hasUpdate && this->m_targetTemp >= 16.0F) {
    // Re-encode the current setpoint. The copied status refreshes bytes 1..10 only, so byte 18
    // would go out empty with byte 2 alone holding the setpoint, and byte 2 cannot say 16 °C
    // (setTargetTemp() never sends that). At 16 °C units move to 17 °C and ignore the command.
    status.setTargetTemp(this->m_targetTemp);
  }
  if (hasUpdate) {
    this->m_sendControl = true;
    status.setMode(mode);
    status.setPreset(preset);
    if (this->m_preset == Preset::PRESET_SLEEP && control.preset == Preset::PRESET_NONE) {
      status.clearPowerSaving();
    }
    status.setBeeper(this->m_beeper);
    status.appendCRC();
    if (isModeChanged && preset != Preset::PRESET_NONE && preset != Preset::PRESET_SLEEP) {
      // Last command with preset
      this->m_setStatus(status);
      status.setPreset(Preset::PRESET_NONE);
      status.setBeeper(false);
      status.updateCRC();
      // First command without preset
      this->m_queueRequestPriority(FrameType::DEVICE_CONTROL, std::move(status),
        // onData
        std::bind(&AirConditioner::m_readStatus, this, std::placeholders::_1)
      );
    } else {
      this->m_setStatus(std::move(status));
    }
  }
}

void AirConditioner::m_setStatus(StatusData status) {
  LOG_D(TAG, "Enqueuing a priority SET_STATUS(0x40) request...");
  this->m_queueRequestPriority(FrameType::DEVICE_CONTROL, std::move(status),
    // onData
    std::bind(&AirConditioner::m_readStatus, this, std::placeholders::_1),
    // onSuccess
    [this]() {
      this->m_sendControl = false;
      this->m_processPendingControl();
    },
    // onError
    [this]() {
      LOG_W(TAG, "SET_STATUS(0x40) request failed...");
      this->m_sendControl = false;
      this->m_processPendingControl();
    }
  );
}

void AirConditioner::m_processPendingControl() {
  if (!this->m_hasPendingControl)
    return;
  const Control control = std::move(this->m_pendingControl);
  this->m_pendingControl = Control{};
  this->m_hasPendingControl = false;
  LOG_D(TAG, "Applying deferred control...");
  this->control(control);
}

void AirConditioner::setPowerState(bool state) {
  if (state != this->getPowerState()) {
    Control control;
    control.mode = state ? this->m_status.getRawMode() : Mode::MODE_OFF;
    this->control(control);
  }
}

void AirConditioner::m_getPowerUsage() {
  QueryPowerData data{};
  LOG_D(TAG, "Enqueuing a GET_POWERUSAGE(0x41) request...");
  this->m_queueRequest(FrameType::DEVICE_QUERY, std::move(data),
    // onData
    [this](FrameData data) -> ResponseStatus {
      const auto status = data.to<StatusData>();
      if (!status.hasPowerUsage())
        return ResponseStatus::RESPONSE_WRONG;
      // In BCD mode, reject non-BCD digits: they would decode as a power spike. Units that
      // report binary power fail this check on every reply, so it is skipped for them. The
      // integrity byte is not checked: on some units it is not a CRC8 or additive checksum.
      if (this->m_powerFormat == POWER_FORMAT_BCD && !status.hasValidPowerDigits()) {
        LOG_W(TAG, "Non-BCD GET_POWERUSAGE reply ignored. The unit may report binary power.");
        return ResponseStatus::RESPONSE_WRONG;
      }
      const float usage = status.getPowerUsage(this->m_powerFormat);
      if (this->m_powerUsage != usage) {
        this->m_powerUsage = usage;
        this->sendUpdate();
      }
      return ResponseStatus::RESPONSE_OK;
    }
  );
}

static bool sameFloat(float a, float b) { return a == b || (std::isnan(a) && std::isnan(b)); }

static bool sameTelemetry(const Telemetry &a, const Telemetry &b) {
  const float Telemetry::*fields[] = {
      &Telemetry::poweredHours,         &Telemetry::compressorTotalHours, &Telemetry::compressorRunHours,
      &Telemetry::compressorFreq,       &Telemetry::compressorTargetFreq, &Telemetry::compressorCurrent,
      &Telemetry::supplyVoltage,        &Telemetry::indoorAirTemp,        &Telemetry::indoorCoilTemp,
      &Telemetry::outdoorCoilTemp,      &Telemetry::outdoorAirTemp,       &Telemetry::dischargeTemp,
      &Telemetry::indoorFanTargetSpeed, &Telemetry::indoorFanSpeed,       &Telemetry::waterPump,
      &Telemetry::outdoorFanSpeed,      &Telemetry::outdoorFanTargetSpeed, &Telemetry::outdoorUnitPower,
      &Telemetry::vaneAngleHorizontal,  &Telemetry::vaneAngleVertical,    &Telemetry::defrostPhase,
  };
  static_assert(sizeof(fields) / sizeof(fields[0]) == sizeof(Telemetry) / sizeof(float),
                "sameTelemetry must compare every Telemetry field");
  for (auto field : fields)
    if (!sameFloat(a.*field, b.*field))
      return false;
  return true;
}

// Logs a group 0x45 reply in hex when it differs from the last one, so the defrost byte can be
// checked against what the unit does (its other bytes are not decoded yet).
static void logGroup5(const FrameData &data) {
  static uint8_t last[32];
  static size_t lastSize = 0;
  const size_t n = data.size() < sizeof(last) ? data.size() : sizeof(last);
  if (n == lastSize && memcmp(last, data.data(), n) == 0)
    return;
  memcpy(last, data.data(), n);
  lastSize = n;
  char hex[3 * sizeof(last) + 1] = {0};
  for (size_t i = 0; i < n; ++i)
    snprintf(hex + 3 * i, 4, "%02X ", data.data()[i]);
  LOG_I(TAG, "Group 0x45 reply (%u bytes): %s", (unsigned) data.size(), hex);
}

void AirConditioner::m_telemetryMiss(size_t index) {
  if (index < TELEMETRY_CORE_GROUPS || this->m_telemetryMisses[index] >= TELEMETRY_MAX_MISSES)
    return;
  if (++this->m_telemetryMisses[index] == TELEMETRY_MAX_MISSES)
    LOG_I(TAG, "Group 0x%02X is not answered, no longer queried.", TELEMETRY_GROUPS[index]);
}

void AirConditioner::m_getTelemetry(size_t index) {
  const uint8_t group = TELEMETRY_GROUPS[index];
  QueryGroupData data(group);
  LOG_D(TAG, "Enqueuing a GET_TELEMETRY(0x41) request for group 0x%02X...", group);
  this->m_queueRequest(FrameType::DEVICE_QUERY, std::move(data),
    // onData: any 0xC1 group reply ends the request. Units sometimes answer with another group,
    // so the reply is decoded by its own group byte, not by the one asked for.
    [this, index, group](FrameData data) -> ResponseStatus {
      if (data.size() < 4 || data.data()[0] != 0xC1 || data.data()[1] != 0x21)
        return ResponseStatus::RESPONSE_WRONG;
      const uint8_t replyGroup = data.data()[3] & 0x0F;
      if (replyGroup == 0x05)
        logGroup5(data);
      if (replyGroup == (group & 0x0F))
        this->m_telemetryMisses[index] = 0;
      else
        this->m_telemetryMiss(index);
      Telemetry telemetry = this->m_telemetry;
      if (parseTelemetryGroup(data.data(), data.size(), telemetry) && !sameTelemetry(telemetry, this->m_telemetry)) {
        this->m_telemetry = telemetry;
        this->sendUpdate();
      }
      return ResponseStatus::RESPONSE_OK;
    },
    nullptr,
    // onError: no reply
    [this, index]() { this->m_telemetryMiss(index); }
  );
}

void AirConditioner::m_getCapabilities() {
  GetCapabilitiesData data{};
  this->m_autoconfStatus = AUTOCONF_PROGRESS;
  LOG_D(TAG, "Enqueuing a priority GET_CAPABILITIES(0xB5) request...");
  this->m_queueRequest(FrameType::DEVICE_QUERY, std::move(data),
    // onData
    [this](FrameData data) -> ResponseStatus {
      if (!data.hasID(0xB5))
        return ResponseStatus::RESPONSE_WRONG;
      if (this->m_capabilities.read(data)) {
        GetCapabilitiesSecondData data{};
        this->m_sendFrame(FrameType::DEVICE_QUERY, data);
        return ResponseStatus::RESPONSE_PARTIAL;
      }
      return ResponseStatus::RESPONSE_OK;
    },
    // onSuccess
    [this]() {
      this->m_autoconfStatus = AUTOCONF_OK;
    },
    // onError
    [this]() {
      LOG_W(TAG, "Failed to get 0xB5 capabilities report.");
      this->m_autoconfStatus = AUTOCONF_ERROR;
    }
  );
}

void AirConditioner::m_getStatus() {
  QueryStateData data{};
  LOG_D(TAG, "Enqueuing a GET_STATUS(0x41) request...");
  this->m_queueRequest(FrameType::DEVICE_QUERY, std::move(data),
    // onData
    std::bind(&AirConditioner::m_readStatus, this, std::placeholders::_1)
  );
}

void AirConditioner::setVaneAngle(bool horizontal, VaneAngle angle) {
  SetVaneAngleData data(horizontal, angle, this->m_beeper);
  LOG_D(TAG, "Enqueuing a priority %s VANE_ANGLE(0xB0) request: %u...", horizontal ? "horizontal" : "vertical", angle);
  this->m_queueRequestPriority(FrameType::DEVICE_CONTROL, std::move(data),
    // onData: the reply lists each property as <id lo> <id hi> <result> <length> <value...>
    [](FrameData data) -> ResponseStatus {
      if (!data.hasID(0xB0) || data.size() < 2)
        return ResponseStatus::RESPONSE_WRONG;
      const uint8_t *p = data.data();
      size_t pos = 2;
      for (uint8_t n = 0; n < p[1] && pos + 4 <= data.size(); ++n) {
        const uint16_t id = p[pos] | (p[pos + 1] << 8);
        const uint8_t result = p[pos + 2];
        const uint8_t len = p[pos + 3];
        if (pos + 4 + len > data.size())
          break;
        const uint8_t value = len ? p[pos + 4] : 0;
        if (result)
          LOG_W(TAG, "VANE_ANGLE: property 0x%04X rejected (result %u).", id, result);
        else
          LOG_D(TAG, "VANE_ANGLE: property 0x%04X = %u.", id, value);
        pos += 4 + len;
      }
      return ResponseStatus::RESPONSE_OK;
    }
  );
}

void AirConditioner::m_displayToggle() {
  DisplayToggleData data{};
  LOG_D(TAG, "Enqueuing a priority TOGGLE_LIGHT(0x41) request...");
  this->m_queueRequest(FrameType::DEVICE_QUERY, std::move(data),
    // onData
    std::bind(&AirConditioner::m_readStatus, this, std::placeholders::_1)
  );
}

bool AirConditioner::setFollowMeTemp(float celsius) {
  if (!std::isfinite(celsius)) {
    // No sensor value: stop rather than keep reporting a stale one.
    if (this->m_followMeTemp.hasValue())
      LOG_I(TAG, "Follow Me temperature unavailable. Follow Me stopped.");
    this->m_stopFollowMe();
    if (this->m_followMe) {
      Control control;
      control.followMe = false;
      this->control(control);
    }
    return false;
  }
  uint8_t encoded;
  if (!FollowMeData::encodeTemp(celsius, encoded)) {
    LOG_W(TAG, "Follow Me temperature cannot be encoded, not sent.");
    return false;
  }
  this->m_followMeTemp = encoded;
  this->m_followMeService();
  return true;
}

void AirConditioner::m_stopFollowMe() {
  this->m_followMeTemp.clear();
  this->m_followMeSent.clear();
  this->m_followMeDue = false;
  this->m_followMeAnswered = false;
  this->m_followMeConfirmed = false;
  this->m_followMeDropped = false;
  this->m_followMeFlagSent = false;
}

static bool passed(TimerTick now, TimerTick since, uint32_t ms) { return now - since >= ms; }

void AirConditioner::m_followMeService() {
  if (!this->m_followMeTemp.hasValue() || this->m_followMeBusy)
    return;
  const TimerTick now = TimerManager::ms();
  // The flag: once the appliance answered a report without taking Follow Me, at once when it
  // dropped Follow Me after taking it, else every interval, so a unit that never keeps it is
  // not sent SET_STATUS over and over. Not while the appliance is off: units may clear the flag then.
  if (this->m_followMeAnswered && !this->m_followMe && !this->m_sendControl && this->m_mode != Mode::MODE_OFF &&
      (!this->m_followMeFlagSent || this->m_followMeDropped ||
       passed(now, this->m_followMeFlagAt, FOLLOW_ME_INTERVAL_MS))) {
    LOG_D(TAG, "Appliance has Follow Me off. Setting the flag...");
    this->m_followMeFlagSent = true;
    this->m_followMeFlagAt = now;
    this->m_followMeDropped = false;
    this->m_followMeConfirmed = false;
    this->m_followMeDue = true;
    Control control;
    control.followMe = true;
    this->control(control);
  }
  const uint8_t value = this->m_followMeTemp.value();
  const bool first = !this->m_followMeSent.hasValue();
  const bool changed = !first && value != this->m_followMeSent.value() &&
                       passed(now, this->m_followMeSentAt, FOLLOW_ME_MIN_GAP_MS);
  if (!this->m_followMeDue && !first && !changed &&
      !passed(now, this->m_followMeSentAt, FOLLOW_ME_INTERVAL_MS))
    return;
  // A repeat of an unchanged value is never heard: only new values follow the beeper setting.
  const bool beeper = this->m_beeper && (first || changed || this->m_followMeDue);
  this->m_followMeDue = false;
  this->m_followMeSent = value;
  this->m_followMeSentAt = now;
  this->m_sendFollowMe(value, beeper);
}

void AirConditioner::m_sendFollowMe(uint8_t encodedTemp, bool beeper) {
  this->m_followMeBusy = true;
  LOG_D(TAG, "Enqueuing a FOLLOW_ME(0x41) request...");
  this->m_queueRequest(FrameType::DEVICE_QUERY, FollowMeData(encodedTemp, beeper),
    // onData
    std::bind(&AirConditioner::m_readStatus, this, std::placeholders::_1),
    // onSuccess
    [this]() {
      this->m_followMeBusy = false;
      if (this->m_followMeTemp.hasValue())
        this->m_followMeAnswered = true;
    },
    // onError
    [this]() {
      LOG_W(TAG, "FOLLOW_ME(0x41) request failed...");
      this->m_followMeBusy = false;
    }
  );
}

template<typename T>
void setProperty(T &property, const T &value, bool &update) {
  if (property != value) {
    property = value;
    update = true;
  }
}

// NAN means "no reading": two NANs are equal here, so a missing value is not an update every time.
void setProperty(float &property, const float &value, bool &update) {
  if (std::isnan(property) && std::isnan(value))
    return;
  if (property != value) {
    property = value;
    update = true;
  }
}

ResponseStatus AirConditioner::m_readStatus(FrameData data) {
  // hasStatus() checks the ID, a minimum length and the payload integrity byte.
  if (!data.hasStatus())
    return ResponseStatus::RESPONSE_WRONG;
  // The integrity byte must not be decoded as an optional status field.
  StatusData newStatus(FrameData(data.data(), data.size() - 1));
  const uint8_t rxSize = newStatus.size();
  if (newStatus.padStatusFields())
    LOG_D(TAG, "Short status frame (%u bytes). Missing fields read as zero.", rxSize);
  (void) rxSize;
  LOG_D(TAG, "New status data received. Parsing...");
  bool hasUpdate = false;
  this->m_status.copyStatus(newStatus);
  if (this->m_mode != newStatus.getMode()) {
    hasUpdate = true;
    this->m_mode = newStatus.getMode();
    if (newStatus.getMode() == Mode::MODE_OFF)
      this->m_lastPreset = this->m_preset;
  }
  setProperty(this->m_preset, newStatus.getPreset(), hasUpdate);
  setProperty(this->m_fanMode, newStatus.getFanMode(), hasUpdate);
  setProperty(this->m_swingMode, newStatus.getSwingMode(), hasUpdate);
  setProperty(this->m_targetTemp, newStatus.getTargetTemp(), hasUpdate);
  setProperty(this->m_indoorTemp, newStatus.getIndoorTemp(), hasUpdate);
  setProperty(this->m_outdoorTemp, newStatus.getOutdoorTemp(), hasUpdate);
  setProperty(this->m_followMe, newStatus.getFollowMe(), hasUpdate);
  if (this->m_followMeTemp.hasValue()) {
    if (this->m_followMe) {
      this->m_followMeConfirmed = true;
    } else if (this->m_followMeConfirmed) {
      LOG_W(TAG, "Appliance dropped Follow Me.");
      this->m_followMeConfirmed = false;
      this->m_followMeDropped = true;
    }
  }
  setProperty(this->m_displayOn, newStatus.getDisplayOn(), hasUpdate);
  setProperty(this->m_purifier, newStatus.getPurifier(), hasUpdate);
  setProperty(this->m_errorCode, newStatus.getErrorCode(), hasUpdate);
  setProperty(this->m_filterFull, newStatus.getFilterFull(), hasUpdate);
  setProperty(this->m_indoorHumidity, newStatus.getHumiditySetpoint(), hasUpdate);
  if (hasUpdate)
    this->sendUpdate();
  return ResponseStatus::RESPONSE_OK;
}

}  // namespace ac
}  // namespace midea
}  // namespace dudanov
