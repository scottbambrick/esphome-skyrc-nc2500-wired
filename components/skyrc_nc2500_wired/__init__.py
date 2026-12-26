"""SkyRC NC2500 charger, wired to its processor in place of the charger's Bluetooth board.

The C++ side is in skyrc_nc2500_wired.h/.cpp; docs/protocol.md describes the messages.
"""

import esphome.codegen as cg
from esphome.components import binary_sensor, sensor, text_sensor, uart
import esphome.config_validation as cv
from esphome.const import (
    CONF_CURRENT,
    CONF_ID,
    CONF_TEMPERATURE,
    CONF_VOLTAGE,
    DEVICE_CLASS_BATTERY,
    DEVICE_CLASS_CONNECTIVITY,
    DEVICE_CLASS_CURRENT,
    DEVICE_CLASS_DURATION,
    DEVICE_CLASS_TEMPERATURE,
    DEVICE_CLASS_VOLTAGE,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    STATE_CLASS_TOTAL_INCREASING,
    UNIT_AMPERE,
    UNIT_CELSIUS,
    UNIT_MINUTE,
    UNIT_VOLT,
)

CODEOWNERS = ["@scottbambrick"]
DEPENDENCIES = ["uart"]
AUTO_LOAD = ["sensor", "text_sensor", "binary_sensor"]

skyrc_ns = cg.esphome_ns.namespace("skyrc_nc2500_wired")
SkyrcNC2500Wired = skyrc_ns.class_("SkyrcNC2500Wired", cg.Component, uart.UARTDevice)

CONF_CAPACITY = "capacity"
CONF_CHARGE_CUTOFF = "charge_cutoff"
CONF_CONNECTED = "connected"
CONF_CYCLES = "cycles"
CONF_DELTA_V = "delta_v"
CONF_DISCHARGE_CUTOFF = "discharge_cutoff"
CONF_LOG_FRAMES = "log_frames"
CONF_MODE = "mode"
CONF_POLL_INTERVAL = "poll_interval"
CONF_PRESENT = "present"
CONF_RESISTANCE = "resistance"
CONF_RUN_TIME = "run_time"
CONF_SETTINGS = "settings"
CONF_SLOTS = "slots"
CONF_STATE = "state"
CONF_SUMMARY = "summary"
CONF_TEMPERATURE_LIMIT = "temperature_limit"
CONF_TRICKLE_CURRENT = "trickle_current"

# Per-slot entities, all optional. The setter names match SkyrcNC2500Wired in skyrc_nc2500_wired.h.
SLOT_SENSORS = {
    CONF_VOLTAGE: "set_voltage_sensor",
    CONF_CURRENT: "set_current_sensor",
    CONF_CAPACITY: "set_capacity_sensor",
    CONF_TEMPERATURE: "set_temperature_sensor",
    CONF_RUN_TIME: "set_run_time_sensor",
    CONF_RESISTANCE: "set_resistance_sensor",
    CONF_CYCLES: "set_cycles_sensor",
}
SLOT_TEXT_SENSORS = {
    CONF_MODE: "set_mode_sensor",
    CONF_STATE: "set_state_sensor",
    CONF_SUMMARY: "set_summary_sensor",
}

SLOT_SCHEMA = cv.Schema(
    {
        cv.Optional(CONF_VOLTAGE): sensor.sensor_schema(
            unit_of_measurement=UNIT_VOLT,
            accuracy_decimals=3,
            device_class=DEVICE_CLASS_VOLTAGE,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_CURRENT): sensor.sensor_schema(
            unit_of_measurement=UNIT_AMPERE,
            accuracy_decimals=3,
            device_class=DEVICE_CLASS_CURRENT,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        # mAh charged or discharged in the current phase
        cv.Optional(CONF_CAPACITY): sensor.sensor_schema(
            unit_of_measurement="mAh",
            accuracy_decimals=0,
            icon="mdi:battery-charging",
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_TEMPERATURE): sensor.sensor_schema(
            unit_of_measurement=UNIT_CELSIUS,
            accuracy_decimals=0,
            device_class=DEVICE_CLASS_TEMPERATURE,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        # Restarts at 0 in every phase of a multi-phase program
        cv.Optional(CONF_RUN_TIME): sensor.sensor_schema(
            unit_of_measurement=UNIT_MINUTE,
            accuracy_decimals=0,
            device_class=DEVICE_CLASS_DURATION,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_RESISTANCE): sensor.sensor_schema(
            unit_of_measurement="mΩ",
            accuracy_decimals=0,
            icon="mdi:omega",
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_CYCLES): sensor.sensor_schema(
            accuracy_decimals=0,
            icon="mdi:counter",
            state_class=STATE_CLASS_TOTAL_INCREASING,
        ),
        cv.Optional(CONF_MODE): text_sensor.text_sensor_schema(icon="mdi:cog"),
        cv.Optional(CONF_STATE): text_sensor.text_sensor_schema(
            icon="mdi:battery-sync"
        ),
        # One line for dashboards, e.g. "Charging 1.35 V 0.20 A 148 mAh"
        cv.Optional(CONF_SUMMARY): text_sensor.text_sensor_schema(
            icon="mdi:battery-charging-outline"
        ),
        cv.Optional(CONF_PRESENT): binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_BATTERY, icon="mdi:battery"
        ),
    }
)


def _setting_schema(unit, decimals, icon):
    return sensor.sensor_schema(
        unit_of_measurement=unit,
        accuracy_decimals=decimals,
        icon=icon,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    )


# The charger's own system settings, read once per connection. Read-only.
SETTINGS_SCHEMA = cv.Schema(
    {
        # Voltage drop that counts as "full"
        cv.Optional(CONF_DELTA_V): _setting_schema("mV", 0, "mdi:delta"),
        cv.Optional(CONF_DISCHARGE_CUTOFF): _setting_schema(
            UNIT_VOLT, 2, "mdi:battery-arrow-down-outline"
        ),
        cv.Optional(CONF_TEMPERATURE_LIMIT): _setting_schema(
            UNIT_CELSIUS, 0, "mdi:thermometer-alert"
        ),
        cv.Optional(CONF_CHARGE_CUTOFF): _setting_schema(
            UNIT_VOLT, 2, "mdi:battery-arrow-up-outline"
        ),
        cv.Optional(CONF_TRICKLE_CURRENT): _setting_schema(
            "mA", 0, "mdi:battery-heart-outline"
        ),
    }
)

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(SkyrcNC2500Wired),
            cv.Optional(
                CONF_POLL_INTERVAL, default="15s"
            ): cv.positive_time_period_milliseconds,
            # Log every message (for debugging)
            cv.Optional(CONF_LOG_FRAMES, default=False): cv.boolean,
            cv.Optional(CONF_CONNECTED): binary_sensor.binary_sensor_schema(
                device_class=DEVICE_CLASS_CONNECTIVITY,
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            ),
            cv.Optional(CONF_SETTINGS): SETTINGS_SCHEMA,
            cv.Optional(CONF_SLOTS): cv.All(
                cv.ensure_list(SLOT_SCHEMA), cv.Length(max=4)
            ),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(uart.UART_DEVICE_SCHEMA)
)

FINAL_VALIDATE_SCHEMA = uart.final_validate_device_schema(
    "skyrc_nc2500_wired",
    baud_rate=38400,
    require_tx=True,
    require_rx=True,
    data_bits=8,
    parity="NONE",
    stop_bits=1,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await uart.register_uart_device(var, config)
    cg.add(var.set_poll_interval(config[CONF_POLL_INTERVAL]))
    cg.add(var.set_log_frames(config[CONF_LOG_FRAMES]))

    for key, conf in config.get(CONF_SETTINGS, {}).items():
        s = await sensor.new_sensor(conf)
        cg.add(getattr(var, f"set_{key}_sensor")(s))

    if CONF_CONNECTED in config:
        b = await binary_sensor.new_binary_sensor(config[CONF_CONNECTED])
        cg.add(var.set_connected_sensor(b))

    for idx, slot in enumerate(config.get(CONF_SLOTS, [])):
        for key, setter in SLOT_SENSORS.items():
            if key in slot:
                s = await sensor.new_sensor(slot[key])
                cg.add(getattr(var, setter)(idx, s))
        for key, setter in SLOT_TEXT_SENSORS.items():
            if key in slot:
                t = await text_sensor.new_text_sensor(slot[key])
                cg.add(getattr(var, setter)(idx, t))
        if CONF_PRESENT in slot:
            b = await binary_sensor.new_binary_sensor(slot[CONF_PRESENT])
            cg.add(var.set_present_sensor(idx, b))
