#include "platform/adc_sensor.h"

#include "platform/logger.h"

void AdcSensor::begin(uint8_t pin) {
  pin_ = pin;
  if (pin_ < 1 || pin_ > 10) {
    gLogger.warn("ntc: GPIO%u is not an ADC1 pin (use GPIO1..10)", static_cast<unsigned>(pin_));
  }
  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);
  delayMicroseconds(200);

  core::AdcSample prime;
  sample(prime);  // discard the first conversion after configuring the ADC
}

void AdcSensor::sample(core::AdcSample &out) const {
  out.millivolts = static_cast<float>(analogReadMilliVolts(pin_));
  out.raw = static_cast<uint16_t>(analogRead(pin_));
}
