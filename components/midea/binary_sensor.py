import esphome.codegen as cg
from esphome.components import binary_sensor
import esphome.config_validation as cv
from esphome.const import DEVICE_CLASS_PROBLEM, ENTITY_CATEGORY_DIAGNOSTIC
import esphome.final_validate as fv

from . import CONF_DEFROST, CONF_DISPLAY, CONF_FILTER_ALERT, CONF_MIDEA_ID, DOMAIN
from .climate import AirConditioner

# key -> setter on the AirConditioner
SENSORS = {
    CONF_FILTER_ALERT: "set_filter_alert_sensor",
    CONF_DISPLAY: "set_display_sensor",
    CONF_DEFROST: "set_defrost_sensor",
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.Required(CONF_MIDEA_ID): cv.use_id(AirConditioner),
        cv.Optional(CONF_FILTER_ALERT): binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_PROBLEM,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:air-filter",
        ),
        cv.Optional(CONF_DISPLAY): binary_sensor.binary_sensor_schema(
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:monitor",
        ),
        cv.Optional(CONF_DEFROST): binary_sensor.binary_sensor_schema(
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:snowflake-melt",
        ),
    }
)


def _final_validate(config):
    full_config = fv.full_config.get()
    for key in SENSORS:
        if key in config:
            owners = full_config.data.setdefault(DOMAIN, {}).setdefault(key, set())
            if config[CONF_MIDEA_ID] in owners:
                raise cv.Invalid(
                    f"Only one {key} may reference a Midea climate",
                    path=[CONF_MIDEA_ID],
                )
            owners.add(config[CONF_MIDEA_ID])
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config):
    parent = await cg.get_variable(config[CONF_MIDEA_ID])
    for key, setter in SENSORS.items():
        if (conf := config.get(key)) is not None:
            sens = await binary_sensor.new_binary_sensor(conf)
            cg.add(getattr(parent, setter)(sens))
