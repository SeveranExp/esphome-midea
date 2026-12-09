#ifdef USE_ARDUINO

#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"
#include "esphome/core/preferences.h"
#include "air_conditioner.h"
#include "ac_adapter.h"
#include "filter_reset_button.h"
#include <cmath>
#include <cstdint>

namespace esphome::midea::ac {

static void set_sensor(Sensor *sensor, float value) {
  if (sensor != nullptr && (!sensor->has_state() || sensor->get_raw_state() != value))
    sensor->publish_state(value);
}

#ifdef USE_BINARY_SENSOR
static void set_binary_sensor(binary_sensor::BinarySensor *sensor, bool value) {
  if (sensor != nullptr && (!sensor->has_state() || sensor->state != value))
    sensor->publish_state(value);
}
#endif

template<typename T> void update_property(T &property, const T &value, bool &flag) {
  if (property != value) {
    property = value;
    flag = true;
  }
}

void AirConditioner::on_status_change() {
  // Add frost protection custom preset once when autoconf completes
  if (this->base_.getAutoconfStatus() == dudanov::midea::AUTOCONF_OK &&
      this->base_.getCapabilities().supportFrostProtectionPreset() && !this->frost_protection_set_) {
    // Read existing presets (set by codegen), append frost protection, write back
    auto traits = this->get_traits();
    const auto &existing = traits.get_supported_custom_presets();
    bool found = false;
    for (const char *p : existing) {
      if (strcmp(p, Constants::FREEZE_PROTECTION) == 0) {
        found = true;
        break;
      }
    }
    if (!found) {
      std::vector<const char *> merged(existing.begin(), existing.end());
      merged.push_back(Constants::FREEZE_PROTECTION);
      this->set_supported_custom_presets(merged);
    }
    this->frost_protection_set_ = true;
  }
  bool need_publish = false;
  update_property(this->target_temperature, this->base_.getTargetTemp(), need_publish);
  update_property(this->current_temperature, this->base_.getIndoorTemp(), need_publish);
  auto mode = Converters::to_climate_mode(this->base_.getMode());
  update_property(this->mode, mode, need_publish);
  auto swing_mode = Converters::to_climate_swing_mode(this->base_.getSwingMode());
  update_property(this->swing_mode, swing_mode, need_publish);
  // Preset
  auto preset = this->base_.getPreset();
  if (Converters::is_custom_midea_preset(preset)) {
    if (this->set_custom_preset_(Converters::to_custom_climate_preset(preset)))
      need_publish = true;
  } else if (this->set_preset_(Converters::to_climate_preset(preset))) {
    need_publish = true;
  }
  // Fan mode
  auto fan_mode = this->base_.getFanMode();
  if (Converters::is_custom_midea_fan_mode(fan_mode)) {
    if (this->set_custom_fan_mode_(Converters::to_custom_climate_fan_mode(fan_mode)))
      need_publish = true;
  } else if (this->set_fan_mode_(Converters::to_climate_fan_mode(fan_mode))) {
    need_publish = true;
  }
  if (need_publish)
    this->publish_state();
  set_sensor(this->outdoor_sensor_, this->base_.getOutdoorTemp());
  set_sensor(this->power_sensor_, this->base_.getPowerUsage());
  set_sensor(this->humidity_sensor_, this->base_.getIndoorHum());
  set_sensor(this->error_code_sensor_, this->base_.getErrorCode());
  // With the AC off the outdoor unit keeps reporting its last compressor values: show 0 right away.
  if (!this->base_.getPowerState() && this->group_failures_[0] < 3)
    this->clear_compressor_sensors_();
#ifdef USE_BINARY_SENSOR
  this->publish_filter_alert_();
  set_binary_sensor(this->display_sensor_, this->base_.getLight() != dudanov::midea::ac::DISPLAY_OFF);
#endif
}

void AirConditioner::setup() {
  ApplianceBase::setup();
  // Local filter tracking: restore accumulated runtime from flash so reboots and OTAs do not reset it.
  this->pref_runtime_ = global_preferences->make_preference<uint32_t>(0x6D1EAF17u);
  this->pref_runtime_.load(&this->saved_runtime_s_);
  this->filter_runtime_ms_ = static_cast<uint64_t>(this->saved_runtime_s_) * 1000;
  this->last_filter_tick_ms_ = millis();
  this->filter_alert_active_ = this->saved_runtime_s_ >= this->filter_alert_hours_ * 3600ull;
  if (!this->has_group1_sensors_() && !this->has_group2_sensors_() && !this->has_group5_sensors_())
    return;
  this->set_interval("midea_groups", this->group_interval_ms_, [this]() { this->poll_groups_(); });
}

void AirConditioner::loop() {
  ApplianceBase::loop();
  this->track_filter_runtime_();
}

// Counts runtime while the AC is powered on and raises the local filter alert once filter_alert_hours_
// of runtime have accumulated. Persisted to flash every 10 minutes of runtime.
void AirConditioner::track_filter_runtime_() {
  const uint32_t now = millis();
  const uint32_t delta = now - this->last_filter_tick_ms_;
  this->last_filter_tick_ms_ = now;
  if (this->base_.getPowerState())
    this->filter_runtime_ms_ += delta;
  const uint32_t runtime_s = static_cast<uint32_t>(this->filter_runtime_ms_ / 1000);
  if (runtime_s - this->saved_runtime_s_ >= 600) {
    this->saved_runtime_s_ = runtime_s;
    this->pref_runtime_.save(&this->saved_runtime_s_);
  }
  const bool alert = runtime_s >= this->filter_alert_hours_ * 3600ull;
  if (alert != this->filter_alert_active_) {
    this->filter_alert_active_ = alert;
    ESP_LOGI(Constants::TAG, "Filter runtime %" PRIu32 "h reached the %" PRIu32 "h limit: alert %s", runtime_s / 3600,
             this->filter_alert_hours_, alert ? "ON" : "OFF");
    this->publish_filter_alert_();
  }
}

void AirConditioner::publish_filter_alert_() {
#ifdef USE_BINARY_SENSOR
  set_binary_sensor(this->filter_alert_sensor_, this->base_.getFilterAlert() || this->filter_alert_active_);
#endif
}

void AirConditioner::reset_filter_timer() {
  this->filter_runtime_ms_ = 0;
  this->saved_runtime_s_ = 0;
  this->pref_runtime_.save(&this->saved_runtime_s_);
  if (this->filter_alert_active_) {
    this->filter_alert_active_ = false;
    this->publish_filter_alert_();
  }
  ESP_LOGI(Constants::TAG, "Filter runtime timer reset");
}

bool AirConditioner::has_group1_sensors_() const {
  return this->compressor_frequency_sensor_ != nullptr || this->target_compressor_frequency_sensor_ != nullptr ||
         this->compressor_current_sensor_ != nullptr || this->compressor_voltage_sensor_ != nullptr ||
         this->indoor_coil_temperature_sensor_ != nullptr || this->outdoor_coil_temperature_sensor_ != nullptr ||
         this->discharge_pipe_temperature_sensor_ != nullptr;
}

bool AirConditioner::has_group2_sensors_() const {
  return this->target_indoor_fan_speed_sensor_ != nullptr || this->indoor_fan_speed_sensor_ != nullptr;
}

bool AirConditioner::has_group5_sensors_() const {
  bool wanted = this->outdoor_fan_speed_sensor_ != nullptr || this->indoor_humidity_sensor_ != nullptr;
#ifdef USE_BINARY_SENSOR
  wanted = wanted || this->defrost_sensor_ != nullptr;
#endif
  return wanted;
}

// Each wanted group is one request on the normal queue; a group that is still pending is skipped.
void AirConditioner::poll_groups_() {
  // A group that failed 3 times in a row is only retried every 10th round, so an AC that does not answer it
  // does not keep the single request queue busy for the whole response timeout every round.
  const bool retry_all = (this->group_round_++ % 10) == 0;
  if (this->has_group1_sensors_() && (retry_all || this->group_failures_[0] < 3))
    this->base_.requestGroup1([this](const dudanov::midea::ac::Group1Data &data) { this->on_group1_(data); },
                              [this]() { this->on_group_failure_(1); });
  if (this->has_group2_sensors_() && (retry_all || this->group_failures_[1] < 3))
    this->base_.requestGroup2([this](const dudanov::midea::ac::Group2Data &data) { this->on_group2_(data); },
                              [this]() { this->on_group_failure_(2); });
  if (this->has_group5_sensors_() && (retry_all || this->group_failures_[2] < 3))
    this->base_.requestGroup5([this](const dudanov::midea::ac::Group5Data &data) { this->on_group5_(data); },
                              [this]() { this->on_group_failure_(5); });
}

void AirConditioner::on_group1_(const dudanov::midea::ac::Group1Data &data) {
  this->group_failures_[0] = 0;
  if (this->base_.getPowerState()) {
    set_sensor(this->compressor_frequency_sensor_, data.getCompressorFrequency());
    set_sensor(this->target_compressor_frequency_sensor_, data.getTargetCompressorFrequency());
    set_sensor(this->compressor_current_sensor_, data.getCompressorCurrent());
  } else {
    this->clear_compressor_sensors_();
  }
  set_sensor(this->compressor_voltage_sensor_, data.getCompressorVoltage());
  set_sensor(this->indoor_coil_temperature_sensor_, data.getIndoorCoilTemp());
  set_sensor(this->outdoor_coil_temperature_sensor_, data.getOutdoorCoilTemp());
  set_sensor(this->discharge_pipe_temperature_sensor_, data.getDischargePipeTemp());
}

void AirConditioner::clear_compressor_sensors_() {
  set_sensor(this->compressor_frequency_sensor_, 0);
  set_sensor(this->target_compressor_frequency_sensor_, 0);
  set_sensor(this->compressor_current_sensor_, 0);
}

void AirConditioner::on_group2_(const dudanov::midea::ac::Group2Data &data) {
  this->group_failures_[1] = 0;
  set_sensor(this->target_indoor_fan_speed_sensor_, data.getTargetIndoorFanSpeed());
  set_sensor(this->indoor_fan_speed_sensor_, data.getIndoorFanSpeed());
}

void AirConditioner::on_group5_(const dudanov::midea::ac::Group5Data &data) {
  this->group_failures_[2] = 0;
  set_sensor(this->outdoor_fan_speed_sensor_, data.getOutdoorFanSpeed());
  // Zero means unknown: do not publish a false 0 %.
  if (data.getHumidity() > 0)
    set_sensor(this->indoor_humidity_sensor_, data.getHumidity());
#ifdef USE_BINARY_SENSOR
  set_binary_sensor(this->defrost_sensor_, data.isDefrosting());
#endif
}

void AirConditioner::on_group_failure_(uint8_t group) {
  uint8_t &failures = this->group_failures_[group == 1 ? 0 : (group == 2 ? 1 : 2)];
  if (failures < 255)
    failures++;
  if (failures == 3) {
    ESP_LOGW(Constants::TAG, "Group %u: no valid reply %u times in a row; the AC may not support it",
             static_cast<unsigned>(group), static_cast<unsigned>(failures));
    this->invalidate_group_(group);
  } else
    ESP_LOGD(Constants::TAG, "Group %u: no valid reply (%u in a row)", static_cast<unsigned>(group),
             static_cast<unsigned>(failures));
}

// No valid data any more: publish NaN (no value) instead of keeping a stale reading in Home Assistant.
void AirConditioner::invalidate_group_(uint8_t group) {
  if (group == 1) {
    set_sensor(this->compressor_frequency_sensor_, NAN);
    set_sensor(this->target_compressor_frequency_sensor_, NAN);
    set_sensor(this->compressor_current_sensor_, NAN);
    set_sensor(this->compressor_voltage_sensor_, NAN);
    set_sensor(this->indoor_coil_temperature_sensor_, NAN);
    set_sensor(this->outdoor_coil_temperature_sensor_, NAN);
    set_sensor(this->discharge_pipe_temperature_sensor_, NAN);
  } else if (group == 2) {
    set_sensor(this->target_indoor_fan_speed_sensor_, NAN);
    set_sensor(this->indoor_fan_speed_sensor_, NAN);
  } else {
    set_sensor(this->outdoor_fan_speed_sensor_, NAN);
    set_sensor(this->indoor_humidity_sensor_, NAN);
#ifdef USE_BINARY_SENSOR
    if (this->defrost_sensor_ != nullptr)
      this->defrost_sensor_->invalidate_state();
#endif
  }
}

#ifdef USE_MIDEA_PURIFIER
void AirConditioner::set_purifier_switch(PurifierSwitch *purifier) {
  this->purifier_switch_ = purifier;
  this->base_.addOnPurifierStatusCallback([purifier](bool state) { purifier->publish_state(state); });
}
#endif

void AirConditioner::control(const ClimateCall &call) {
  dudanov::midea::ac::Control ctrl{};
  auto target_temp_val = call.get_target_temperature();
  if (target_temp_val.has_value())
    ctrl.targetTemp = *target_temp_val;
  auto swing_mode_val = call.get_swing_mode();
  if (swing_mode_val.has_value())
    ctrl.swingMode = Converters::to_midea_swing_mode(*swing_mode_val);
  auto mode_val = call.get_mode();
  if (mode_val.has_value())
    ctrl.mode = Converters::to_midea_mode(*mode_val);
  auto preset_val = call.get_preset();
  if (preset_val.has_value()) {
    ctrl.preset = Converters::to_midea_preset(*preset_val);
  } else if (call.has_custom_preset()) {
    // get_custom_preset() returns StringRef pointing to null-terminated string literals from codegen
    ctrl.preset = Converters::to_midea_preset(call.get_custom_preset().c_str());
  }
  auto fan_mode_val = call.get_fan_mode();
  if (fan_mode_val.has_value()) {
    ctrl.fanMode = Converters::to_midea_fan_mode(*fan_mode_val);
  } else if (call.has_custom_fan_mode()) {
    // get_custom_fan_mode() returns StringRef pointing to null-terminated string literals from codegen
    ctrl.fanMode = Converters::to_midea_fan_mode(call.get_custom_fan_mode().c_str());
  }
  this->base_.control(ctrl);
}

ClimateTraits AirConditioner::traits() {
  auto traits = ClimateTraits();
  traits.add_feature_flags(climate::CLIMATE_SUPPORTS_CURRENT_TEMPERATURE);
  traits.set_visual_min_temperature(17);
  traits.set_visual_max_temperature(30);
  traits.set_visual_temperature_step(0.5);
  traits.set_supported_modes(this->supported_modes_);
  traits.set_supported_swing_modes(this->supported_swing_modes_);
  traits.set_supported_presets(this->supported_presets_);
  // Custom fan modes and presets are stored on Climate base class and wired via get_traits()
  /* + MINIMAL SET OF CAPABILITIES */
  traits.add_supported_fan_mode(ClimateFanMode::CLIMATE_FAN_AUTO);
  traits.add_supported_fan_mode(ClimateFanMode::CLIMATE_FAN_LOW);
  traits.add_supported_fan_mode(ClimateFanMode::CLIMATE_FAN_MEDIUM);
  traits.add_supported_fan_mode(ClimateFanMode::CLIMATE_FAN_HIGH);
  if (this->base_.getAutoconfStatus() == dudanov::midea::AUTOCONF_OK) {
    Converters::to_climate_traits(traits, this->base_.getCapabilities());
  }
  if (!traits.get_supported_modes().empty())
    traits.add_supported_mode(ClimateMode::CLIMATE_MODE_OFF);
  if (!traits.get_supported_swing_modes().empty())
    traits.add_supported_swing_mode(ClimateSwingMode::CLIMATE_SWING_OFF);
  if (!traits.get_supported_presets().empty())
    traits.add_supported_preset(ClimatePreset::CLIMATE_PRESET_NONE);
  return traits;
}

void AirConditioner::dump_config() {
  ESP_LOGCONFIG(Constants::TAG,
                "MideaDongle:\n"
                "  [x] Period: %" PRIu32 "ms\n"
                "  [x] Response timeout: %" PRIu32 "ms\n"
                "  [x] Request attempts: %d",
                this->base_.getPeriod(), this->base_.getTimeout(), this->base_.getNumAttempts());
#ifdef USE_REMOTE_TRANSMITTER
  ESP_LOGCONFIG(Constants::TAG, "  [x] Using RemoteTransmitter");
#endif
  ESP_LOGCONFIG(Constants::TAG, "  [x] Filter alert after %" PRIu32 " h of runtime (locally tracked)",
                this->filter_alert_hours_);
  if (this->base_.getAutoconfStatus() == dudanov::midea::AUTOCONF_OK) {
    this->base_.getCapabilities().dump();
  } else if (this->base_.getAutoconfStatus() == dudanov::midea::AUTOCONF_ERROR) {
    ESP_LOGW(Constants::TAG,
             "Failed to get 0xB5 capabilities report. Suggest to disable it in config and manually set your "
             "appliance options.");
  }
#ifdef USE_MIDEA_PURIFIER
  if (this->purifier_switch_ != nullptr)
    this->purifier_switch_->dump_config();
#endif
  // LOG_SENSOR / LOG_BINARY_SENSOR expand to a bare TAG identifier
  static const char *const TAG = Constants::TAG;
  LOG_SENSOR("  ", "Error code", this->error_code_sensor_);
  LOG_SENSOR("  ", "Compressor frequency", this->compressor_frequency_sensor_);
  LOG_SENSOR("  ", "Target compressor frequency", this->target_compressor_frequency_sensor_);
  LOG_SENSOR("  ", "Compressor current", this->compressor_current_sensor_);
  LOG_SENSOR("  ", "Compressor voltage", this->compressor_voltage_sensor_);
  LOG_SENSOR("  ", "Indoor coil temperature", this->indoor_coil_temperature_sensor_);
  LOG_SENSOR("  ", "Outdoor coil temperature", this->outdoor_coil_temperature_sensor_);
  LOG_SENSOR("  ", "Discharge pipe temperature", this->discharge_pipe_temperature_sensor_);
  LOG_SENSOR("  ", "Target indoor fan speed", this->target_indoor_fan_speed_sensor_);
  LOG_SENSOR("  ", "Indoor fan speed", this->indoor_fan_speed_sensor_);
  LOG_SENSOR("  ", "Outdoor fan speed", this->outdoor_fan_speed_sensor_);
  LOG_SENSOR("  ", "Indoor humidity", this->indoor_humidity_sensor_);
#ifdef USE_BINARY_SENSOR
  LOG_BINARY_SENSOR("  ", "Filter alert", this->filter_alert_sensor_);
  LOG_BINARY_SENSOR("  ", "Display", this->display_sensor_);
  LOG_BINARY_SENSOR("  ", "Defrost", this->defrost_sensor_);
#endif
  this->dump_traits_(Constants::TAG);
}

/* ACTIONS */

void AirConditioner::do_follow_me(float temperature, bool use_fahrenheit, bool beeper) {
#ifdef USE_REMOTE_TRANSMITTER
  // Check if temperature is finite (not NaN or infinite)
  if (!std::isfinite(temperature)) {
    ESP_LOGW(Constants::TAG, "Follow me action requires a finite temperature, got: %f", temperature);
    return;
  }

  // Round and convert temperature to long, then clamp and convert it to uint8_t
  uint8_t temp_uint8 =
      static_cast<uint8_t>(esphome::clamp<long>(std::lroundf(temperature), 0L, static_cast<long>(UINT8_MAX)));

  char temp_symbol = use_fahrenheit ? 'F' : 'C';
  ESP_LOGD(Constants::TAG, "Follow me action called with temperature: %.5f °%c, rounded to: %u °%c", temperature,
           temp_symbol, temp_uint8, temp_symbol);

  // Create and transmit the data
  IrFollowMeData data(temp_uint8, use_fahrenheit, beeper);
  this->transmitter_.transmit(data);
#else
  ESP_LOGW(Constants::TAG, "Action needs remote_transmitter component");
#endif
}

void AirConditioner::do_swing_step() {
#ifdef USE_REMOTE_TRANSMITTER
  IrSpecialData data(0x01);
  this->transmitter_.transmit(data);
#else
  ESP_LOGW(Constants::TAG, "Action needs remote_transmitter component");
#endif
}

void AirConditioner::do_display_toggle() {
  if (this->base_.getCapabilities().supportLightControl()) {
    this->base_.displayToggle();
  } else {
#ifdef USE_REMOTE_TRANSMITTER
    IrSpecialData data(0x08);
    this->transmitter_.transmit(data);
#else
    ESP_LOGW(Constants::TAG, "Action needs remote_transmitter component");
#endif
  }
}

}  // namespace esphome::midea::ac

#endif  // USE_ARDUINO
