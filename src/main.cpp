#include "app/app.h"

void setup() {
  gApp.begin();
}

void loop() {
  vTaskDelay(pdMS_TO_TICKS(1000));
}
