import esphome.codegen as cg
from esphome.components import button
import esphome.config_validation as cv
import esphome.final_validate as fv
from esphome.const import ENTITY_CATEGORY_CONFIG

from . import CONF_FILTER_RESET, CONF_MIDEA_ID, DOMAIN
from .climate import AirConditioner

CONFIG_SCHEMA = cv.Schema(
    {
        cv.Required(CONF_MIDEA_ID): cv.use_id(AirConditioner),
        cv.Optional(CONF_FILTER_RESET): button.button_schema(
            entity_category=ENTITY_CATEGORY_CONFIG,
            icon="mdi:air-filter-remove",
        ),
    }
)


def _final_validate(config):
    full_config = fv.full_config.get()
    if CONF_FILTER_RESET in config:
        owners = full_config.data.setdefault(DOMAIN, {}).setdefault(CONF_FILTER_RESET, set())
        if config[CONF_MIDEA_ID] in owners:
            raise cv.Invalid(
                "Only one filter_reset may reference a Midea climate",
                path=[CONF_MIDEA_ID],
            )
        owners.add(config[CONF_MIDEA_ID])
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config):
    parent = await cg.get_variable(config[CONF_MIDEA_ID])
    if (conf := config.get(CONF_FILTER_RESET)) is not None:
        btn = await button.new_button(conf)
        cg.add(parent.set_filter_reset_button(btn))
        cg.add(btn.set_parent(parent))
