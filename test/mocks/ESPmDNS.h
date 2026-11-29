// Host shadow for <ESPmDNS.h>. begin() results and call counts are
// settable; addService/addServiceTxt are accepted and dropped.
#pragma once

#include <stdint.h>

#include <Arduino.h>

inline bool g_mockMdnsBeginOk = true;
inline uint32_t g_mockMdnsBegins = 0;
inline uint32_t g_mockMdnsEnds = 0;
inline const char *g_mockMdnsHostname = "";

class MDNSClass {
 public:
  bool begin(const char *hostname) {
    ++g_mockMdnsBegins;
    g_mockMdnsHostname = hostname;
    return g_mockMdnsBeginOk;
  }
  void addService(const char *, const char *, uint16_t) {}
  void addServiceTxt(const char *, const char *, const char *, const char *) {}
  void end() { ++g_mockMdnsEnds; }
};

inline MDNSClass MDNS;
