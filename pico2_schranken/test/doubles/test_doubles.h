// Test Doubles für die Logik von Pico 2 (Begriffe nach Unterlage T03-02 und Martin Fowler)
#pragma once
#include <unity.h>
#include <string>
#include <vector>
#include "logik/schnittstellen.h"

// ---------- Mock: Schranke ----------
// Merkt sich, wie oft oeffnen() und schliessen() aufgerufen wurden. Damit prüft der Test,
// ob die Logik den Servo wirklich bewegt hätte, ohne Servo und ohne hinzuschauen.
class SchrankeMock : public Schranke {
 public:
  int anzahlOeffnen = 0;
  int anzahlSchliessen = 0;
  bool bestaetigt = true;  // false = Pico 1 bestätigt den Öffnungsbefehl nicht (TC-19)

  bool oeffnen() override {
    anzahlOeffnen++;
    return bestaetigt;
  }
  void schliessen() override { anzahlSchliessen++; }
};

// ---------- Fake: Uhr ----------
// Vereinfachte Uhr, die der Test selbst stellt. Statt 15 Minuten zu warten, wird die Zeit vorgespult.
class FakeUhr : public Uhr {
 public:
  uint32_t sekunden = 1794200000UL;  // 14.11.2026, ein fester Startpunkt
  uint32_t ms = 0;

  uint32_t jetzt() const override { return sekunden; }
  uint32_t millisekunden() const override { return ms; }

  void vorspulen(uint32_t s) {
    sekunden += s;
    ms += s * 1000;
  }
  void vorspulenMs(uint32_t m) { ms += m; }
};

// ---------- Stub: Kasse ----------
// Liefert für jedes Kennzeichen dieselbe, im Test fest eingestellte Antwort. Keine Logik,
// die Parameter werden ignoriert.
class KasseStub : public Kasse {
 public:
  bool online = true;
  KassenAuskunft antwort = {Bezahlstatus::Bezahlt, 1794200000UL, 450};

  bool erreichbar() override { return online; }
  KassenAuskunft status(const std::string&) override {
    if (!online) return {Bezahlstatus::NichtErreichbar, 0, 0};
    return antwort;
  }
  bool einfahrtMelden(const std::string&, uint32_t) override { return online; }
  void ausfahrtMelden(const std::string&) override {}
  bool zuruecksetzen() override { return online; }
};

// ---------- Mock: Kasse ----------
// Wie der Stub, merkt sich aber, welche Einfahrten und Ausfahrten gemeldet wurden.
class KasseMock : public KasseStub {
 public:
  std::vector<std::string> gemeldeteEinfahrten;
  std::vector<std::string> gemeldeteAusfahrten;

  bool einfahrtMelden(const std::string& kz, uint32_t) override {
    if (!online) return false;
    gemeldeteEinfahrten.push_back(kz);
    return true;
  }
  void ausfahrtMelden(const std::string& kz) override { gemeldeteAusfahrten.push_back(kz); }
};

// ---------- Dummy: Kasse ----------
// Platzhalter für Tests, in denen die Kasse keine Rolle spielt (nur Einfahrt).
// Wird er trotzdem benutzt, schlägt der Test fehl.
class KasseDummy : public Kasse {
 public:
  bool erreichbar() override { return false; }  // Synchronisation im loop() findet nicht statt
  KassenAuskunft status(const std::string&) override {
    TEST_FAIL_MESSAGE("KasseDummy darf nicht abgefragt werden");
    return {Bezahlstatus::Unbekannt, 0, 0};
  }
  bool einfahrtMelden(const std::string&, uint32_t) override {
    TEST_FAIL_MESSAGE("KasseDummy darf nicht benutzt werden");
    return false;
  }
  void ausfahrtMelden(const std::string&) override { TEST_FAIL_MESSAGE("KasseDummy darf nicht benutzt werden"); }
  bool zuruecksetzen() override { return true; }
};

// ---------- Fake: Speicher ----------
// Speichert im Arbeitsspeicher statt im Flash (LittleFS). Weil die Daten im Objekt bleiben,
// kann der Test einen Neustart nachstellen: neues Parkhaus mit demselben FakeSpeicher (TC-17).
class FakeSpeicher : public Speicher {
 public:
  std::vector<Parkvorgang> offene;
  std::vector<ArchivEintrag> archiv;
  int anzahlSpeichern = 0;

  void offeneSpeichern(const std::vector<Parkvorgang>& o) override {
    offene = o;
    anzahlSpeichern++;
  }
  std::vector<Parkvorgang> offeneLaden() override { return offene; }
  void archivieren(const ArchivEintrag& e) override { archiv.push_back(e); }
  void archivLoeschen() override { archiv.clear(); }
};

// ---------- Mock: Logbuch ----------
// Merkt sich alle Einträge, damit der Test Benutzer und Text prüfen kann (TC-07, TC-09, TC-19).
class LogbuchMock : public Logbuch {
 public:
  struct Eintrag {
    std::string benutzer;
    std::string text;
  };
  std::vector<Eintrag> eintraege;

  void eintragen(const std::string& benutzer, const std::string& text) override {
    eintraege.push_back({benutzer, text});
  }
  void neuBeginnen() override { eintraege.clear(); }
};
