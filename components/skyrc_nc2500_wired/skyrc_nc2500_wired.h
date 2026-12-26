#pragma once

// SkyRC NC2500 NiMH charger, wired straight to its processor: the serial line that normally goes to the charger's
// plug-in Bluetooth board, which must be unplugged (both would drive the same wire). 38400 baud, 8N1, 3.3 V.
// docs/protocol.md describes the messages.

#include "esphome/core/component.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/components/uart/uart.h"

#include <array>
#include <string>
#include <vector>

namespace esphome {
namespace skyrc_nc2500_wired {

static const uint8_t NUM_SLOTS = 4;
static const uint8_t SLOT_RECORD_LEN = 17;

class SkyrcNC2500Wired : public Component, public uart::UARTDevice {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  // Configuration (from __init__.py)
  void set_poll_interval(uint32_t ms) { this->poll_interval_ms_ = ms; }
  void set_log_frames(bool b) { this->log_frames_ = b; }

  void set_connected_sensor(binary_sensor::BinarySensor *s) { this->connected_ = s; }
  void set_voltage_sensor(uint8_t i, sensor::Sensor *s) { this->slots_[i].voltage = s; }
  void set_current_sensor(uint8_t i, sensor::Sensor *s) { this->slots_[i].current = s; }
  void set_capacity_sensor(uint8_t i, sensor::Sensor *s) { this->slots_[i].capacity = s; }
  void set_temperature_sensor(uint8_t i, sensor::Sensor *s) { this->slots_[i].temperature = s; }
  void set_run_time_sensor(uint8_t i, sensor::Sensor *s) { this->slots_[i].run_time = s; }
  void set_resistance_sensor(uint8_t i, sensor::Sensor *s) { this->slots_[i].resistance = s; }
  void set_cycles_sensor(uint8_t i, sensor::Sensor *s) { this->slots_[i].cycles = s; }
  void set_mode_sensor(uint8_t i, text_sensor::TextSensor *s) { this->slots_[i].mode = s; }
  void set_state_sensor(uint8_t i, text_sensor::TextSensor *s) { this->slots_[i].state = s; }
  void set_summary_sensor(uint8_t i, text_sensor::TextSensor *s) { this->slots_[i].summary = s; }
  void set_present_sensor(uint8_t i, binary_sensor::BinarySensor *s) { this->slots_[i].present = s; }

  // The charger's system settings (read-only)
  void set_delta_v_sensor(sensor::Sensor *s) { this->delta_v_ = s; }
  void set_discharge_cutoff_sensor(sensor::Sensor *s) { this->discharge_cutoff_ = s; }
  void set_temperature_limit_sensor(sensor::Sensor *s) { this->temperature_limit_ = s; }
  void set_charge_cutoff_sensor(sensor::Sensor *s) { this->charge_cutoff_ = s; }
  void set_trickle_current_sensor(sensor::Sensor *s) { this->trickle_current_ = s; }

  // Configure a slot and start it, like the vendor app's "Send" button. slot is 0-3.
  // mode: Charge, Refresh, Break-In, Discharge or Cycle. charge_a / discharge_a in amps, capacity_mah in mAh,
  // cycles as a count. Values are clamped to the charger's own limits and only the ones the mode uses are sent.
  bool apply_slot(uint8_t slot, const std::string &mode, float charge_a, float discharge_a, float capacity_mah,
                  float cycles);

  // End a slot's program. The vendor app has no stop command; a set-slot with mode 5 (Done) does it. slot is 0-3.
  bool stop_slot(uint8_t slot);

  // Ask for the charger's system settings. They are only ever read, never changed.
  void request_settings();

 protected:
  struct Slot {
    sensor::Sensor *voltage{nullptr}, *current{nullptr}, *capacity{nullptr}, *temperature{nullptr};
    sensor::Sensor *run_time{nullptr}, *resistance{nullptr}, *cycles{nullptr};
    text_sensor::TextSensor *mode{nullptr}, *state{nullptr}, *summary{nullptr};
    binary_sensor::BinarySensor *present{nullptr};
  };

  // Entities
  void publish_connected_(bool c);
  void mark_offline_();

  // Charger messages (docs/protocol.md)
  void send_message_(const std::vector<uint8_t> &data);
  void on_status_();
  void feed_frames_(const uint8_t *data, size_t len);
  void handle_frame_(const uint8_t *f, size_t n);
  void parse_settings_(const uint8_t *f, size_t n);
  void parse_status_(const uint8_t *f);
  static bool frame_valid_(const uint8_t *f, size_t n);
  void send_query_status_();
  void send_query_version_();
  bool check_slot_command_(uint8_t slot, const char *action);
  void send_set_slot_(uint8_t *packet);

  std::string hex_(const uint8_t *d, size_t n) const;

  // Configuration
  uint32_t poll_interval_ms_{15000};
  bool log_frames_{false};

  binary_sensor::BinarySensor *connected_{nullptr};
  std::array<Slot, NUM_SLOTS> slots_{};
  sensor::Sensor *delta_v_{nullptr}, *discharge_cutoff_{nullptr}, *temperature_limit_{nullptr};
  sensor::Sensor *charge_cutoff_{nullptr}, *trickle_current_{nullptr};
  bool slot_present_[NUM_SLOTS]{};

  bool online_{false};
  uint8_t settings_requests_{0};
  uint32_t last_status_{0};
  uint32_t last_rx_ms_{0};
  uint32_t last_tx_{0};
  uint32_t last_poll_{0};
  bool settings_received_{false};

  // What has been published or logged, so each is said once
  bool published_connected_{false};
  bool offline_published_{false};  // entities already show "disconnected"

  std::vector<std::vector<uint8_t>> tx_queue_;
  std::vector<uint8_t> rx_buffer_;
};

}  // namespace skyrc_nc2500_wired
}  // namespace esphome
