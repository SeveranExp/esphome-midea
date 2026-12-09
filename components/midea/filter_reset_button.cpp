#include "esphome/core/defines.h"

#ifdef USE_ARDUINO
#include "filter_reset_button.h"
#include "air_conditioner.h"

namespace esphome::midea::ac {

void FilterResetButton::press_action() {
  if (this->parent_ != nullptr)
    this->parent_->reset_filter_timer();
}

}  // namespace esphome::midea::ac
#endif  // USE_ARDUINO
