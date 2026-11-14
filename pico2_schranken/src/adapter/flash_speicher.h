// Produktive Speicherung im Flash (LittleFS): offene Parkvorgänge, Archiv und Logbuch (TC-17)
#pragma once
#include <Arduino.h>
#include <LittleFS.h>
#include <vector>
#include "../logik/schnittstellen.h"
#include "pico_uhr.h"
#include "textfelder.h"

class FlashSpeicher : public Speicher {
 public:
  static const int MAX_ARCHIV = 30;

  void begin(bool fsOk) {
    fsOk_ = fsOk;
    archiv_.clear();
    if (!fsOk_) return;
    File f = LittleFS.open("/archiv.txt", "r");
    if (!f) return;
    while (f.available() && (int)archiv_.size() < MAX_ARCHIV) {
      String z = f.readStringUntil('\n');
      z.trim();
      if (z.length() == 0) continue;
      archiv_.push_back({std_(feld(z, 0)), (uint32_t)strtoul(feld(z, 1).c_str(), nullptr, 10),
                         (uint32_t)strtoul(feld(z, 2).c_str(), nullptr, 10),
                         (uint32_t)strtoul(feld(z, 3).c_str(), nullptr, 10), (int32_t)atol(feld(z, 4).c_str())});
    }
    f.close();
  }

  void offeneSpeichern(const std::vector<Parkvorgang>& offene) override {
    if (!fsOk_) return;
    File f = LittleFS.open("/offen.txt", "w");
    if (!f) return;
    for (const Parkvorgang& p : offene) {
      f.print(p.kz.c_str()); f.print('\t');
      f.print(p.einfahrt); f.print('\t');
      f.println(p.sync ? 1 : 0);
    }
    f.close();
  }

  std::vector<Parkvorgang> offeneLaden() override {
    std::vector<Parkvorgang> offene;
    if (!fsOk_) return offene;
    File f = LittleFS.open("/offen.txt", "r");
    if (!f) return offene;
    while (f.available()) {
      String z = f.readStringUntil('\n');
      z.trim();
      if (z.length() == 0) continue;
      offene.push_back({std_(feld(z, 0)), (uint32_t)strtoul(feld(z, 1).c_str(), nullptr, 10), feld(z, 2) == "1"});
    }
    f.close();
    return offene;
  }

  void archivieren(const ArchivEintrag& eintrag) override {
    if ((int)archiv_.size() >= MAX_ARCHIV) archiv_.erase(archiv_.begin());
    archiv_.push_back(eintrag);
    speichereArchiv();
  }

  void archivLoeschen() override {
    archiv_.clear();
    speichereArchiv();
  }

  const std::vector<ArchivEintrag>& archiv() const { return archiv_; }

 private:
  void speichereArchiv() {
    if (!fsOk_) return;
    File f = LittleFS.open("/archiv.txt", "w");
    if (!f) return;
    for (const ArchivEintrag& a : archiv_) {
      f.print(a.kz.c_str()); f.print('\t');
      f.print(a.einfahrt); f.print('\t');
      f.print(a.bezahlt); f.print('\t');
      f.print(a.ausfahrt); f.print('\t');
      f.println(a.rappen);
    }
    f.close();
  }

  bool fsOk_ = false;
  std::vector<ArchivEintrag> archiv_;
};

struct LogEintrag {
  uint32_t zeit;
  String benutzer;
  String text;
};

class FlashLogbuch : public Logbuch {
 public:
  static const int MAX_LOG = 50;

  explicit FlashLogbuch(PicoUhr& uhr) : uhr_(uhr) {}

  void begin(bool fsOk) {
    fsOk_ = fsOk;
    eintraege_.clear();
    if (!fsOk_) return;
    File f = LittleFS.open("/logbuch.txt", "r");
    if (!f) return;
    while (f.available() && (int)eintraege_.size() < MAX_LOG) {
      String z = f.readStringUntil('\n');
      z.trim();
      if (z.length() == 0) continue;
      eintraege_.push_back({(uint32_t)strtoul(feld(z, 0).c_str(), nullptr, 10), feld(z, 1), feld(z, 2)});
    }
    f.close();
  }

  void eintragen(const std::string& benutzer, const std::string& text) override {
    if ((int)eintraege_.size() >= MAX_LOG) eintraege_.erase(eintraege_.begin());
    eintraege_.push_back({uhr_.jetzt(), ard(benutzer), ard(text)});
    speichern();
    Serial.println("Logbuch: " + ard(benutzer) + " – " + ard(text));
  }

  void neuBeginnen() override {
    if (fsOk_) {
      LittleFS.remove("/logbuch_alt.txt");
      LittleFS.rename("/logbuch.txt", "/logbuch_alt.txt");
    }
    eintraege_.clear();
  }

  const std::vector<LogEintrag>& eintraege() const { return eintraege_; }

 private:
  void speichern() {
    if (!fsOk_) return;
    File f = LittleFS.open("/logbuch.txt", "w");
    if (!f) return;
    for (const LogEintrag& e : eintraege_) {
      f.print(e.zeit); f.print('\t');
      f.print(e.benutzer); f.print('\t');
      f.println(e.text);
    }
    f.close();
  }

  PicoUhr& uhr_;
  bool fsOk_ = false;
  std::vector<LogEintrag> eintraege_;
};
