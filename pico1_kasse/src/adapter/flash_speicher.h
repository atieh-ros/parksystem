// Produktive Speicherung der Parkvorgänge im Flash (LittleFS), damit nach einem Neustart nichts verloren geht
#pragma once
#include <Arduino.h>
#include <LittleFS.h>
#include <vector>
#include "../logik/schnittstellen.h"
#include "textfelder.h"

class FlashSpeicher : public VorgangSpeicher {
 public:
  void begin(bool fsOk) { fsOk_ = fsOk; }

  void speichern(const std::vector<Vorgang>& vorgaenge) override {
    if (!fsOk_) return;
    File f = LittleFS.open("/vorgaenge.txt", "w");
    if (!f) return;
    for (const Vorgang& v : vorgaenge) {
      f.print(v.kz.c_str()); f.print('\t');
      f.print(v.einfahrt); f.print('\t');
      f.print(v.bezahltUm); f.print('\t');
      f.print(v.bezahltRappen); f.print('\t');
      f.println(v.zahlart.c_str());
    }
    f.close();
  }

  std::vector<Vorgang> laden() override {
    std::vector<Vorgang> vorgaenge;
    if (!fsOk_) return vorgaenge;
    File f = LittleFS.open("/vorgaenge.txt", "r");
    if (!f) return vorgaenge;
    while (f.available()) {
      String z = f.readStringUntil('\n');
      z.trim();
      if (z.length() == 0) continue;
      vorgaenge.push_back({std_(feld(z, 0)), (uint32_t)strtoul(feld(z, 1).c_str(), nullptr, 10),
                           (uint32_t)strtoul(feld(z, 2).c_str(), nullptr, 10), (int32_t)atol(feld(z, 3).c_str()),
                           std_(feld(z, 4))});
    }
    f.close();
    return vorgaenge;
  }

 private:
  bool fsOk_ = false;
};
