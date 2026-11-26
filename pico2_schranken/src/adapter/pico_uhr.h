// Produktive Uhr: millis() und die abgeglichene Uhrzeit (Browser bzw. Pico 1)
#pragma once
#include <Arduino.h>
#include "../logik/schnittstellen.h"

class PicoUhr : public Uhr {
 public:
  bool gueltig = false;
  uint32_t basisEpoch = 0;
  uint32_t basisMillis = 0;
  int32_t tzMinuten = 0;

  uint32_t jetzt() const override {
    if (!gueltig) return 0;
    return basisEpoch + (millis() - basisMillis) / 1000;
  }
  uint32_t millisekunden() const override { return millis(); }

  bool setzen(uint32_t epoch, int32_t tz) {
    if (epoch < 1700000000UL || tz < -840 || tz > 840) return false;
    basisEpoch = epoch;
    basisMillis = millis();
    tzMinuten = tz;
    gueltig = true;
    return true;
  }

  // Uhrzeit aus Text übernehmen, z.B. aus den Parametern t und tz einer Anfrage
  bool setzen(const String& epochText, const String& tzText) {
    return setzen(strtoul(epochText.c_str(), nullptr, 10), atol(tzText.c_str()));
  }
};
