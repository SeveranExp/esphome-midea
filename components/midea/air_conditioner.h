#pragma once

#ifdef USE_ARDUINO

// MideaUART
#include <Appliance/AirConditioner/AirConditioner.h>

#include "appliance_base.h"
#include "esphome/components/sensor/sensor.h"
#include "purifier_switch.h"
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif

namespace esphome::midea::ac {

using sensor::Sensor;
using climate::ClimateCall;
using climate::ClimatePreset;
using climate::ClimateTraits;
using climate::ClimateMode;
using climate::ClimateSwingMode;
using climate::ClimateFanMode;
using climate::ClimateModeMask;
using climate::ClimateSwingModeMask;
using climate::ClimatePresetMask;

class AirConditioner final : public ApplianceBase<dudanov::midea::ac::AirConditioner>, public climate::Climate {
 public:
  void dump_config() override;
  void set_outdoor_temperature_sensor(Sensor *sensor) { this->outdoor_sensor_ = sensor; }
  void set_humidity_setpoint_sensor(Sensor *sensor) { this->humidity_sensor_ = sensor; }
  void set_power_sensor(Sensor *sensor) { this->power_sensor_ = sensor; }
  void set_error_code_sensor(Sensor *sensor) { this->error_code_sensor_ = sensor; }
  // Opt-in diagnostic sensors, polled from the AC groups 1, 2 and 5.
  void setup() override;
  void set_group_interval(uint32_t interval_ms) { this->group_interval_ms_ = interval_ms; }
  void set_compressor_frequency_sensor(Sensor *sensor) { this->compressor_frequency_sensor_ = sensor; }
  void set_target_compressor_frequency_sensor(Sensor *sensor) { this->target_compressor_frequency_sensor_ = sensor; }
  void set_compressor_current_sensor(Sensor *sensor) { this->compressor_current_sensor_ = sensor; }
  void set_compressor_voltage_sensor(Sensor *sensor) { this->compressor_voltage_sensor_ = sensor; }
  void set_indoor_coil_temperature_sensor(Sensor *sensor) { this->indoor_coil_temperature_sensor_ = sensor; }
  void set_outdoor_coil_temperature_sensor(Sensor *sensor) { this->outdoor_coil_temperature_sensor_ = sensor; }
  void set_discharge_pipe_temperature_sensor(Sensor *sensor) { this->discharge_pipe_temperature_sensor_ = sensor; }
  void set_target_indoor_fan_speed_sensor(Sensor *sensor) { this->target_indoor_fan_speed_sensor_ = sensor; }
  void set_indoor_fan_speed_sensor(Sensor *sensor) { this->indoor_fan_speed_sensor_ = sensor; }
  void set_outdoor_fan_speed_sensor(Sensor *sensor) { this->outdoor_fan_speed_sensor_ = sensor; }
  void set_indoor_humidity_sensor(Sensor *sensor) { this->indoor_humidity_sensor_ = sensor; }
#ifdef USE_BINARY_SENSOR
  void set_filter_alert_sensor(binary_sensor::BinarySensor *sensor) { this->filter_alert_sensor_ = sensor; }
  void set_display_sensor(binary_sensor::BinarySensor *sensor) { this->display_sensor_ = sensor; }
  void set_defrost_sensor(binary_sensor::BinarySensor *sensor) { this->defrost_sensor_ = sensor; }
#endif
  void on_status_change() override;
#ifdef USE_MIDEA_PURIFIER
  void set_purifier_switch(PurifierSwitch *purifier);
  // True means queued, not confirmed. The library checks freshness and busy controls.
  bool set_purifier(bool state, uint32_t status_max_age) { return this->base_.setPurifier(state, status_max_age); }
#endif

  /* ############### */
  /* ### ACTIONS ### */
  /* ############### */

  void do_follow_me(float temperature, bool use_fahrenheit, bool beeper = false);
  void do_display_toggle();
  void do_swing_step();
  void do_beeper_on() { this->set_beeper_feedback(true); }
  void do_beeper_off() { this->set_beeper_feedback(false); }
  void do_power_on() { this->base_.setPowerState(true); }
  void do_power_off() { this->base_.setPowerState(false); }
  void do_power_toggle() { this->base_.setPowerState(this->mode == ClimateMode::CLIMATE_MODE_OFF); }
  void set_supported_modes(ClimateModeMask modes) { this->supported_modes_ = modes; }
  void set_supported_swing_modes(ClimateSwingModeMask modes) { this->supported_swing_modes_ = modes; }
  void set_supported_presets(ClimatePresetMask presets) { this->supported_presets_ = presets; }
  void set_custom_presets(std::initializer_list<const char *> presets) { this->set_supported_custom_presets(presets); }
  void set_custom_fan_modes(std::initializer_list<const char *> modes) { this->set_supported_custom_fan_modes(modes); }

 protected:
  void control(const ClimateCall &call) override;
  ClimateTraits traits() override;
  ClimateModeMask supported_modes_{};
  ClimateSwingModeMask supported_swing_modes_{};
  ClimatePresetMask supported_presets_{};
  bool frost_protection_set_{false};
  Sensor *outdoor_sensor_{nullptr};
  Sensor *humidity_sensor_{nullptr};
  Sensor *power_sensor_{nullptr};
  Sensor *error_code_sensor_{nullptr};
  bool has_group1_sensors_() const;
  bool has_group2_sensors_() const;
  bool has_group5_sensors_() const;
  void poll_groups_();
  void on_group1_(const dudanov::midea::ac::Group1Data &data);
  void on_group2_(const dudanov::midea::ac::Group2Data &data);
  void on_group5_(const dudanov::midea::ac::Group5Data &data);
  void clear_compressor_sensors_();
  void on_group_failure_(uint8_t group);
  void invalidate_group_(uint8_t group);
  uint32_t group_interval_ms_{60000};
  uint32_t group_round_{0};
  uint8_t group_failures_[3]{};  // consecutive failures of groups 1, 2 and 5
  Sensor *compressor_frequency_sensor_{nullptr};
  Sensor *target_compressor_frequency_sensor_{nullptr};
  Sensor *compressor_current_sensor_{nullptr};
  Sensor *compressor_voltage_sensor_{nullptr};
  Sensor *indoor_coil_temperature_sensor_{nullptr};
  Sensor *outdoor_coil_temperature_sensor_{nullptr};
  Sensor *discharge_pipe_temperature_sensor_{nullptr};
  Sensor *target_indoor_fan_speed_sensor_{nullptr};
  Sensor *indoor_fan_speed_sensor_{nullptr};
  Sensor *outdoor_fan_speed_sensor_{nullptr};
  Sensor *indoor_humidity_sensor_{nullptr};
#ifdef USE_BINARY_SENSOR
  binary_sensor::BinarySensor *filter_alert_sensor_{nullptr};
  binary_sensor::BinarySensor *display_sensor_{nullptr};
  binary_sensor::BinarySensor *defrost_sensor_{nullptr};
#endif
#ifdef USE_MIDEA_PURIFIER
  PurifierSwitch *purifier_switch_{nullptr};
#endif
};

}  // namespace esphome::midea::ac

#endif  // USE_ARDUINO
