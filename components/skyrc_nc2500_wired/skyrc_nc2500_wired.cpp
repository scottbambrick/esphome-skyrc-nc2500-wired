#include "skyrc_nc2500_wired.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#include <algorithm>
#include <cmath>

namespace esphome {
namespace skyrc_nc2500_wired {

static const char *const TAG = "skyrc_nc2500_wired";

static const char *const MODE_NAMES[] = {"Charge", "Refresh", "Break-In", "Discharge",
                                         "Cycle",  "Done",    "Wait",     "Error"};
static const char *const STATE_NAMES[] = {"Not working", "Charging", "Resting", "Discharging",
                                          "Resting",     "Done",     "Done"};

static const uint8_t CMD_GET_SETTINGS = 0x0B;
static const size_t SETTINGS_REPLY_LEN = 13;
static const uint8_t CMD_VERSION = 0x57;
static const uint8_t MODE_DONE = 5;

static const uint32_t STATUS_AFTER_COMMAND = 2000;

static const uint32_t SEARCH_INTERVAL = 2000;       // how often to ask while the charger isn't answering
static const uint32_t MIN_SILENCE_TIMEOUT = 15000;  // no status for this long (or 3 polls) means it is gone
static const uint32_t BYTE_GAP = 200;               // a message that stops this long half way through is abandoned
static const uint32_t TX_SPACING = 100;             // gap between messages, so replies don't overlap requests
static const size_t MAX_TX_MESSAGES = 8;
static const uint8_t MAX_SETTINGS_REQUESTS = 3;

// ---------------------------------------------------------------------------------------------
// Connection
// ---------------------------------------------------------------------------------------------

void SkyrcNC2500Wired::setup() { this->last_status_ = millis(); }

void SkyrcNC2500Wired::dump_config() {
  ESP_LOGCONFIG(TAG, "SkyRC NC2500 (wired)");
  ESP_LOGCONFIG(TAG, "  Poll interval: %ums", (unsigned) this->poll_interval_ms_);
  ESP_LOGCONFIG(TAG, "  Log frames: %s", YESNO(this->log_frames_));
  LOG_BINARY_SENSOR("  ", "Connected", this->connected_);
  this->check_uart_settings(38400);
}

void SkyrcNC2500Wired::send_message_(const std::vector<uint8_t> &data) {
  if (this->tx_queue_.size() < MAX_TX_MESSAGES)
    this->tx_queue_.push_back(data);
}

void SkyrcNC2500Wired::on_status_() {
  this->last_status_ = millis();
  // Read the system settings once per connection (they can't change without the phone app)
  if (!this->online_) {
    this->settings_received_ = false;
    this->settings_requests_ = 0;
  }
  if (!this->settings_received_ && this->settings_requests_ < MAX_SETTINGS_REQUESTS) {
    this->settings_requests_++;
    this->request_settings();
  }
  if (this->online_)
    return;
  ESP_LOGI(TAG, "Charger connected");
  this->online_ = true;
  this->offline_published_ = false;
  this->publish_connected_(true);
  this->send_query_version_();
}

void SkyrcNC2500Wired::loop() {
  uint8_t buf[64];
  size_t waiting;
  while ((waiting = this->available()) > 0) {
    const size_t n = std::min(waiting, sizeof(buf));
    if (!this->read_array(buf, n))
      break;
    this->last_rx_ms_ = millis();
    this->feed_frames_(buf, n);
  }

  const uint32_t now = millis();
  if (!this->rx_buffer_.empty() && now - this->last_rx_ms_ > BYTE_GAP)
    this->rx_buffer_.clear();

  if (now - this->last_status_ > std::max(this->poll_interval_ms_ * 3, MIN_SILENCE_TIMEOUT)) {
    if (!this->offline_published_)
      ESP_LOGW(TAG, "The charger is not answering. Check the wiring, and that its Bluetooth board is unplugged.");
    this->online_ = false;
    this->mark_offline_();
  }

  if (now - this->last_poll_ >= (this->online_ ? this->poll_interval_ms_ : SEARCH_INTERVAL)) {
    this->send_query_status_();
    this->last_poll_ = now;
  }

  if (!this->tx_queue_.empty() && now - this->last_tx_ >= TX_SPACING) {
    const auto &message = this->tx_queue_.front();
    if (this->log_frames_)
      ESP_LOGI(TAG, "TX %s", this->hex_(message.data(), message.size()).c_str());
    this->write_array(message);
    this->tx_queue_.erase(this->tx_queue_.begin());
    this->last_tx_ = now;
  }
}

// ---------------------------------------------------------------------------------------------
// Entities
// ---------------------------------------------------------------------------------------------

void SkyrcNC2500Wired::publish_connected_(bool c) {
  if (this->connected_ != nullptr && (!this->published_connected_ || this->connected_->state != c))
    this->connected_->publish_state(c);
  this->published_connected_ = true;
}

// Every entity shows "not connected" (once per outage, not on every retry).
void SkyrcNC2500Wired::mark_offline_() {
  if (this->offline_published_)
    return;
  this->offline_published_ = true;
  this->publish_connected_(false);
  auto clear = [](sensor::Sensor *s) {
    if (s != nullptr)
      s->publish_state(NAN);
  };
  auto text = [](text_sensor::TextSensor *s, const char *v) {
    if (s != nullptr)
      s->publish_state(v);
  };
  for (auto &s : this->slots_) {
    clear(s.voltage);
    clear(s.current);
    clear(s.capacity);
    clear(s.temperature);
    clear(s.run_time);
    clear(s.resistance);
    clear(s.cycles);
    text(s.mode, "Disconnected");
    text(s.state, "Disconnected");
    text(s.summary, "Not connected");
    if (s.present != nullptr)
      s.present->publish_state(false);
  }
}

std::string SkyrcNC2500Wired::hex_(const uint8_t *d, size_t n) const {
  std::string s;
  char b[4];
  for (size_t i = 0; i < n; i++) {
    snprintf(b, sizeof(b), "%02X ", d[i]);
    s += b;
  }
  return s;
}

// ---------------------------------------------------------------------------------------------
// Charger messages: 0F | len | cmd | ... | checksum | FF FF. The checksum is the sum of the bytes from cmd up to it.
// ---------------------------------------------------------------------------------------------

// Whole message, with a correct checksum and trailer?
bool SkyrcNC2500Wired::frame_valid_(const uint8_t *f, size_t n) {
  uint8_t sum = 0;
  for (size_t i = 2; i < n - 3; i++)
    sum += f[i];
  return f[n - 3] == sum && f[n - 2] == 0xFF && f[n - 1] == 0xFF;
}

void SkyrcNC2500Wired::send_query_status_() { this->send_message_({0x0F, 0x03, 0x55, 0x00, 0x55, 0xFF, 0xFF}); }
void SkyrcNC2500Wired::send_query_version_() { this->send_message_({0x0F, 0x03, 0x57, 0x00, 0x57, 0xFF, 0xFF}); }

void SkyrcNC2500Wired::request_settings() {
  this->send_message_({0x0F, 0x03, CMD_GET_SETTINGS, 0x00, CMD_GET_SETTINGS, 0xFF, 0xFF});
}

void SkyrcNC2500Wired::feed_frames_(const uint8_t *data, size_t len) {
  this->rx_buffer_.insert(this->rx_buffer_.end(), data, data + len);
  if (this->rx_buffer_.size() > 512)
    this->rx_buffer_.clear();
  while (!this->rx_buffer_.empty()) {
    // The version reply starts with F0, everything else with 0F
    if (this->rx_buffer_[0] != 0x0F && this->rx_buffer_[0] != 0xF0) {
      this->rx_buffer_.erase(this->rx_buffer_.begin());
      continue;
    }
    if (this->rx_buffer_.size() < 2)
      return;
    const size_t total = (size_t) this->rx_buffer_[1] + 4;
    if (total < 5 || total > 200) {
      this->rx_buffer_.erase(this->rx_buffer_.begin());
      continue;
    }
    if (this->rx_buffer_.size() < total)
      return;
    // Skip damaged messages, and look for the next start one byte further on.
    if (!frame_valid_(this->rx_buffer_.data(), total)) {
      ESP_LOGD(TAG, "Damaged message skipped: %s", this->hex_(this->rx_buffer_.data(), total).c_str());
      this->rx_buffer_.erase(this->rx_buffer_.begin());
      continue;
    }
    this->handle_frame_(this->rx_buffer_.data(), total);
    this->rx_buffer_.erase(this->rx_buffer_.begin(), this->rx_buffer_.begin() + total);
  }
}

void SkyrcNC2500Wired::handle_frame_(const uint8_t *f, size_t n) {
  if (this->log_frames_)
    ESP_LOGI(TAG, "Charger frame (%u bytes): %s", (unsigned) n, this->hex_(f, n).c_str());
  if (n == 4 + NUM_SLOTS * SLOT_RECORD_LEN + 3) {
    this->on_status_();
    this->parse_status_(f);
  } else if (f[2] == CMD_VERSION) {
    ESP_LOGI(TAG, "Charger identity: %s", this->hex_(f + 2, n - 2).c_str());
  } else if (f[2] == CMD_GET_SETTINGS) {
    this->parse_settings_(f, n);
  } else {
    ESP_LOGD(TAG, "Other reply: %s", this->hex_(f, n).c_str());
  }
}

// Settings reply layout: docs/protocol.md, "System settings"
void SkyrcNC2500Wired::parse_settings_(const uint8_t *f, size_t n) {
  if (n != SETTINGS_REPLY_LEN) {
    ESP_LOGW(TAG, "System settings in an unknown layout: %s", this->hex_(f, n).c_str());
    this->settings_received_ = true;  // asking again won't help
    return;
  }
  const float delta_mv = f[4];
  const float discharge_v = ((f[5] << 8) | f[6]) / 1000.0f;
  const float limit_c = f[7];
  const float charge_v = f[8] / 100.0f;
  const float trickle_ma = f[9];
  ESP_LOGI(TAG, "Settings: delta-V %.0f mV, discharge to %.2f V, limit %.0f C, charge to %.2f V, trickle %.0f mA",
           delta_mv, discharge_v, limit_c, charge_v, trickle_ma);
  auto publish = [](sensor::Sensor *sensor, float v) {
    if (sensor != nullptr)
      sensor->publish_state(v);
  };
  publish(this->delta_v_, delta_mv);
  publish(this->discharge_cutoff_, discharge_v);
  publish(this->temperature_limit_, limit_c);
  publish(this->charge_cutoff_, charge_v);
  publish(this->trickle_current_, trickle_ma);
  this->settings_received_ = true;
}

void SkyrcNC2500Wired::parse_status_(const uint8_t *f) {
  for (uint8_t i = 0; i < NUM_SLOTS; i++) {
    // Slot record layout: docs/protocol.md, "Status reply"
    const uint8_t *r = f + 4 + i * SLOT_RECORD_LEN;
    const uint8_t mode = r[0];
    const bool present = r[1] != 0;
    const float mah = (r[2] << 8) | r[3];
    const float secs = (r[4] << 8) | r[5];
    const float volts = ((r[6] << 8) | r[7]) / 1000.0f;
    const float amps = ((r[8] << 8) | r[9]) / 1000.0f;
    const uint8_t doing = r[10];
    const float temp = (float) r[11] - 40.0f;
    const float cycles = r[12];
    const float milliohm = (r[13] << 8) | r[14];

    const char *mode_s = mode < sizeof(MODE_NAMES) / sizeof(MODE_NAMES[0]) ? MODE_NAMES[mode] : "Unknown";
    const char *state_s = doing < sizeof(STATE_NAMES) / sizeof(STATE_NAMES[0]) ? STATE_NAMES[doing] : "Unknown";
    // After a stop (set-slot with mode 5) the mode reads Done, but the state byte keeps saying what it was doing
    const bool stopped = present && mode == MODE_DONE && doing >= 1 && doing <= 4;
    if (stopped)
      state_s = "Stopped";
    if (!present) {
      mode_s = "Empty";
      state_s = "Empty";
    }
    if (this->log_frames_)
      ESP_LOGI(TAG, "Slot %u: %s, mode %s, state %s, %.3f V, %.3f A, %.0f mAh, %.0f s, %.0f C, cycle %.0f, %.0f mOhm",
               i + 1, present ? "battery" : "empty", mode_s, state_s, volts, amps, mah, secs, temp, cycles, milliohm);

    this->slot_present_[i] = present;
    auto &s = this->slots_[i];
    auto value = [present](sensor::Sensor *sensor, float v) {
      if (sensor != nullptr)
        sensor->publish_state(present ? v : NAN);
    };
    if (s.present != nullptr)
      s.present->publish_state(present);
    if (s.mode != nullptr)
      s.mode->publish_state(mode_s);
    if (s.state != nullptr)
      s.state->publish_state(state_s);
    if (s.summary != nullptr) {
      // One short line for dashboards, e.g. "Charging 1.35 V 0.20 A 148 mAh"
      char line[64];
      if (!present)
        snprintf(line, sizeof(line), "Empty");
      else if ((doing == 1 || doing == 3) && !stopped)
        snprintf(line, sizeof(line), "%s %.2f V %.2f A %.0f mAh", state_s, volts, amps, mah);
      else
        snprintf(line, sizeof(line), "%s %.2f V %.0f mAh", state_s, volts, mah);
      s.summary->publish_state(line);
    }
    value(s.voltage, volts);
    value(s.current, amps);
    value(s.capacity, mah);
    value(s.temperature, temp);
    value(s.run_time, secs / 60.0f);
    value(s.resistance, milliohm);
    value(s.cycles, cycles);
  }
}

// ---------------------------------------------------------------------------------------------
// Slot commands. Set-slot: 0F 0D 05 <slot> <mode> <charge mA (2)> <discharge mA (2)> <capacity mAh (2)> <cycles>
// 00 00 <checksum> FF FF. Limits and steps are the ones the vendor app enforces.
// ---------------------------------------------------------------------------------------------

static float clamp_step(float v, float lo, float hi, float step) {
  if (std::isnan(v))
    v = lo;
  v = std::min(std::max(v, lo), hi);
  return std::round(v / step) * step;
}

bool SkyrcNC2500Wired::check_slot_command_(uint8_t slot, const char *action) {
  if (slot >= NUM_SLOTS)
    return false;
  if (!this->online_) {
    ESP_LOGW(TAG, "Slot %u: not %s - the charger is not connected", slot + 1, action);
    return false;
  }
  if (!this->slot_present_[slot]) {
    ESP_LOGW(TAG, "Slot %u: not %s - there is no battery in it", slot + 1, action);
    return false;
  }
  return true;
}

// Fill in the checksum and trailer of a 17-byte set-slot packet and send it.
void SkyrcNC2500Wired::send_set_slot_(uint8_t *p) {
  uint8_t sum = 0;
  for (int i = 2; i < 14; i++)
    sum += p[i];
  p[14] = sum;
  p[15] = 0xFF;
  p[16] = 0xFF;
  this->send_message_(std::vector<uint8_t>(p, p + 17));
  // Ask for the new state shortly afterwards instead of waiting for the next poll.
  this->last_poll_ = millis() - this->poll_interval_ms_ + STATUS_AFTER_COMMAND;
}

bool SkyrcNC2500Wired::apply_slot(uint8_t slot, const std::string &mode, float charge_a, float discharge_a,
                                  float capacity_mah, float cycles) {
  if (!this->check_slot_command_(slot, "applied"))
    return false;
  uint8_t mode_id;
  if (mode == "Charge") {
    mode_id = 0;
  } else if (mode == "Refresh") {
    mode_id = 1;
  } else if (mode == "Break-In") {
    mode_id = 2;
  } else if (mode == "Discharge") {
    mode_id = 3;
  } else if (mode == "Cycle") {
    mode_id = 4;
  } else {
    ESP_LOGW(TAG, "Slot %u: not applied - unknown mode '%s'", slot + 1, mode.c_str());
    return false;
  }

  const uint16_t chg = (uint16_t) clamp_step(charge_a * 1000.0f, 200, 2500, 100);
  const uint16_t dis = (uint16_t) clamp_step(discharge_a * 1000.0f, 100, 1000, 100);
  const uint16_t cap = (uint16_t) clamp_step(capacity_mah, 500, 3500, 100);
  const uint8_t cyc = (uint8_t) clamp_step(cycles, 1, 12, 1);
  const bool uses_charge = mode_id == 0 || mode_id == 1 || mode_id == 4;     // Charge, Refresh, Cycle
  const bool uses_discharge = mode_id == 1 || mode_id == 3 || mode_id == 4;  // Refresh, Discharge, Cycle
  const bool uses_capacity = mode_id == 2;                                   // Break-In
  const bool uses_cycles = mode_id == 4;                                     // Cycle

  uint8_t p[17] = {0x0F, 0x0D, 0x05, slot, mode_id};
  if (uses_charge) {
    p[5] = chg >> 8;
    p[6] = chg & 0xFF;
  }
  if (uses_discharge) {
    p[7] = dis >> 8;
    p[8] = dis & 0xFF;
  }
  if (uses_capacity) {
    p[9] = cap >> 8;
    p[10] = cap & 0xFF;
  }
  if (uses_cycles)
    p[11] = cyc;

  ESP_LOGI(TAG, "Slot %u: starting %s (charge %u mA, discharge %u mA, capacity %u mAh, cycles %u)", slot + 1,
           mode.c_str(), uses_charge ? chg : 0, uses_discharge ? dis : 0, uses_capacity ? cap : 0,
           uses_cycles ? cyc : 0);
  this->send_set_slot_(p);
  return true;
}

bool SkyrcNC2500Wired::stop_slot(uint8_t slot) {
  if (!this->check_slot_command_(slot, "stopped"))
    return false;
  // Mode 5 (Done) with no values ends the slot's program.
  uint8_t p[17] = {0x0F, 0x0D, 0x05, slot, MODE_DONE};
  ESP_LOGI(TAG, "Slot %u: stopping", slot + 1);
  this->send_set_slot_(p);
  return true;
}

}  // namespace skyrc_nc2500_wired
}  // namespace esphome
