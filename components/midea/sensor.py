import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv
from esphome.const import (
    CONF_UPDATE_INTERVAL,
    DEVICE_CLASS_CURRENT,
    DEVICE_CLASS_FREQUENCY,
    DEVICE_CLASS_HUMIDITY,
    DEVICE_CLASS_TEMPERATURE,
    DEVICE_CLASS_VOLTAGE,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    UNIT_AMPERE,
    UNIT_CELSIUS,
    UNIT_HERTZ,
    UNIT_PERCENT,
    UNIT_REVOLUTIONS_PER_MINUTE,
    UNIT_VOLT,
)
from esphome.core import TimePeriod
import esphome.final_validate as fv

from . import CONF_ERROR_CODE, CONF_MIDEA_ID, DOMAIN
from .climate import AirConditioner

CONF_GROUPS = "groups"  # only used as the key of the owners set


def _group_sensor(**kwargs):
    return sensor.sensor_schema(
        state_class=STATE_CLASS_MEASUREMENT,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        **kwargs,
    )


# key -> (setter on the AirConditioner, schema)
GROUP_SENSORS = {
    "compressor_frequency": (
        "set_compressor_frequency_sensor",
        _group_sensor(
            unit_of_measurement=UNIT_HERTZ,
            device_class=DEVICE_CLASS_FREQUENCY,
            accuracy_decimals=0,
            icon="mdi:sine-wave",
        ),
    ),
    "target_compressor_frequency": (
        "set_target_compressor_frequency_sensor",
        _group_sensor(
            unit_of_measurement=UNIT_HERTZ,
            device_class=DEVICE_CLASS_FREQUENCY,
            accuracy_decimals=0,
            icon="mdi:sine-wave",
        ),
    ),
    "compressor_current": (
        "set_compressor_current_sensor",
        _group_sensor(
            unit_of_measurement=UNIT_AMPERE,
            device_class=DEVICE_CLASS_CURRENT,
            accuracy_decimals=0,
        ),
    ),
    "compressor_voltage": (
        "set_compressor_voltage_sensor",
        _group_sensor(
            unit_of_measurement=UNIT_VOLT,
            device_class=DEVICE_CLASS_VOLTAGE,
            accuracy_decimals=0,
        ),
    ),
    "indoor_coil_temperature": (
        "set_indoor_coil_temperature_sensor",
        _group_sensor(
            unit_of_measurement=UNIT_CELSIUS,
            device_class=DEVICE_CLASS_TEMPERATURE,
            accuracy_decimals=1,
        ),
    ),
    "outdoor_coil_temperature": (
        "set_outdoor_coil_temperature_sensor",
        _group_sensor(
            unit_of_measurement=UNIT_CELSIUS,
            device_class=DEVICE_CLASS_TEMPERATURE,
            accuracy_decimals=1,
        ),
    ),
    "discharge_pipe_temperature": (
        "set_discharge_pipe_temperature_sensor",
        _group_sensor(
            unit_of_measurement=UNIT_CELSIUS,
            device_class=DEVICE_CLASS_TEMPERATURE,
            accuracy_decimals=0,
        ),
    ),
    "target_indoor_fan_speed": (
        "set_target_indoor_fan_speed_sensor",
        _group_sensor(
            unit_of_measurement=UNIT_REVOLUTIONS_PER_MINUTE,
            accuracy_decimals=0,
            icon="mdi:fan",
        ),
    ),
    "indoor_fan_speed": (
        "set_indoor_fan_speed_sensor",
        _group_sensor(
            unit_of_measurement=UNIT_REVOLUTIONS_PER_MINUTE,
            accuracy_decimals=0,
            icon="mdi:fan",
        ),
    ),
    "outdoor_fan_speed": (
        "set_outdoor_fan_speed_sensor",
        _group_sensor(
            unit_of_measurement=UNIT_REVOLUTIONS_PER_MINUTE,
            accuracy_decimals=0,
            icon="mdi:fan",
        ),
    ),
    "indoor_humidity": (
        "set_indoor_humidity_sensor",
        _group_sensor(
            unit_of_measurement=UNIT_PERCENT,
            device_class=DEVICE_CLASS_HUMIDITY,
            accuracy_decimals=0,
        ),
    ),
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.Required(CONF_MIDEA_ID): cv.use_id(AirConditioner),
        cv.Optional(CONF_ERROR_CODE): sensor.sensor_schema(
            accuracy_decimals=0,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:alert-circle-outline",
        ),
        cv.Optional(CONF_UPDATE_INTERVAL): cv.All(
            cv.positive_time_period_milliseconds,
            cv.Range(min=TimePeriod(seconds=30)),
        ),
        **{cv.Optional(key): schema for key, (_, schema) in GROUP_SENSORS.items()},
    }
)


def _final_validate(config):
    full_config = fv.full_config.get()
    owners = full_config.data.setdefault(DOMAIN, {})
    if CONF_ERROR_CODE in config:
        error_owners = owners.setdefault(CONF_ERROR_CODE, set())
        if config[CONF_MIDEA_ID] in error_owners:
            raise cv.Invalid(
                "Only one error_code may reference a Midea climate",
                path=[CONF_MIDEA_ID],
            )
        error_owners.add(config[CONF_MIDEA_ID])
    has_group_sensor = any(key in config for key in GROUP_SENSORS)
    if CONF_UPDATE_INTERVAL in config and not has_group_sensor:
        raise cv.Invalid(
            "update_interval needs at least one group sensor in the same sensor entry",
            path=[CONF_UPDATE_INTERVAL],
        )
    if has_group_sensor:
        group_owners = owners.setdefault(CONF_GROUPS, set())
        if config[CONF_MIDEA_ID] in group_owners:
            raise cv.Invalid(
                "Only one sensor entry with group sensors may reference a Midea climate",
                path=[CONF_MIDEA_ID],
            )
        group_owners.add(config[CONF_MIDEA_ID])
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config):
    parent = await cg.get_variable(config[CONF_MIDEA_ID])
    if (conf := config.get(CONF_ERROR_CODE)) is not None:
        sens = await sensor.new_sensor(conf)
        cg.add(parent.set_error_code_sensor(sens))
    has_groups = False
    for key, (setter, _) in GROUP_SENSORS.items():
        if (conf := config.get(key)) is not None:
            has_groups = True
            sens = await sensor.new_sensor(conf)
            cg.add(getattr(parent, setter)(sens))
    if has_groups and CONF_UPDATE_INTERVAL in config:
        cg.add(parent.set_group_interval(config[CONF_UPDATE_INTERVAL].total_milliseconds))
