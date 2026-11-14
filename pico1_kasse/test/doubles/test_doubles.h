// Test Doubles für die Logik von Pico 1 (Begriffe nach Unterlage T03-02 und Martin Fowler)
#pragma once
#include <unity.h>
#include <vector>
#include "logik/schnittstellen.h"

// ---------- Fake: Uhr ----------
// Vereinfachte Uhr, die der Test selbst stellt. Statt 40 Minuten zu warten, wird vorgespult.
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

// ---------- Fake: Speicher ----------
// Speichert im Arbeitsspeicher statt im Flash. Ein neues Kassenlogik-Objekt mit demselben
// FakeSpeicher stellt einen Neustart nach.
class FakeSpeicher : public VorgangSpeicher {
 public:
  std::vector<Vorgang> daten;
  int anzahlSpeichern = 0;

  void speichern(const std::vector<Vorgang>& v) override {
    daten = v;
    anzahlSpeichern++;
  }
  std::vector<Vorgang> laden() override { return daten; }
};

// ---------- Mock: Schranke ----------
// Merkt sich, wie oft der Servo geöffnet und geschlossen worden wäre.
class SchrankeMock : public Schranke {
 public:
  int anzahlOeffnen = 0;
  int anzahlSchliessen = 0;

  bool oeffnen() override {
    anzahlOeffnen++;
    return true;
  }
  void schliessen() override { anzahlSchliessen++; }
};

// ---------- Dummy: Schranke ----------
// Für Tarif- und Zahlungstests braucht die Kassenlogik zwar eine Schranke, benutzt sie aber nicht.
class SchrankeDummy : public Schranke {
 public:
  bool oeffnen() override {
    TEST_FAIL_MESSAGE("SchrankeDummy darf nicht benutzt werden");
    return false;
  }
  void schliessen() override { TEST_FAIL_MESSAGE("SchrankeDummy darf nicht benutzt werden"); }
};
