#pragma once

#include <Arduino.h>

struct CommandReply {
  bool ok = true;
  String text;
};
