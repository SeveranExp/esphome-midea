#pragma once

#include "esphome/core/defines.h"

#ifdef USE_ARDUINO
#include "esphome/components/button/button.h"

namespace esphome::midea::ac {

class AirConditioner;

class FilterResetButton final : public button::Button {
 public:
  void set_parent(AirConditioner *parent) { this->parent_ = parent; }

 protected:
  void press_action() override;
  AirConditioner *parent_{nullptr};
};

}  // namespace esphome::midea::ac
#endif  // USE_ARDUINO
