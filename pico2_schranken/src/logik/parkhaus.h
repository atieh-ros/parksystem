// Logik von Pico 2: Einfahrt, Ausfahrt, freie Plätze, manuelle Öffnung (US 1, US 3, US 4, US 5).
// Die Klasse ruft keine Hardware-Funktionen auf. Alle Abhängigkeiten werden im Konstruktor
// übergeben (Dependency Injection).
#pragma once
#include <stdint.h>
#include <string>
#include <vector>
#include "schnittstellen.h"

extern const char* const MSG_UNLESBAR;
extern const char* const MSG_NICHT_BEZAHLT;
extern const char* const MSG_BESETZT;
extern const char* const MSG_SYSTEM_AUS;
extern const char* const MSG_HILFE;

// Ergebnis einer Ein- oder Ausfahrt für das Display
struct Ergebnis {
  bool geoeffnet;       // true = Schranke wurde geöffnet
  std::string meldung;  // Text für das Display
  bool fehler;          // true = Meldung rot anzeigen
};

class Parkhaus {
 public:
  static constexpr uint32_t OFFEN_DAUER_MS = 5000;    // Schranke schliesst nach der Durchfahrt automatisch
  static constexpr uint32_t SYNC_INTERVALL_MS = 2000;  // Einfahrten an Pico 1 nachliefern

  Parkhaus(Schranke& einfahrt, Schranke& ausfahrt, Kasse& kasse, Uhr& uhr, Speicher& speicher, Logbuch& logbuch,
           int kapazitaet);

  // Offene Parkvorgänge aus dem Speicher laden (nach einem Neustart, TC-17)
  void starten();

  Ergebnis einfahrt(const std::string& kennzeichenRoh);
  Ergebnis ausfahrt(const std::string& kennzeichenRoh);

  // Admin-Panel (US 5). Rückgabe true = Schranke ist offen.
  bool einfahrtManuellOeffnen(const std::string& benutzer);
  bool ausfahrtManuellOeffnen(const std::string& benutzer);
  void hilfeknopf(bool einfahrtSpur);
  // Rückgabe false = die Kasse war nicht erreichbar und wurde nicht zurückgesetzt
  bool zuruecksetzen(const std::string& benutzer);

  // Im loop() aufrufen: schliesst offene Schranken nach OFFEN_DAUER_MS und
  // liefert Einfahrten nach, die Pico 1 noch nicht kennt.
  void aktualisieren();
  // Nächste Einfahrt sofort an Pico 1 melden, nicht erst nach SYNC_INTERVALL_MS
  void sofortSynchronisieren();

  int kapazitaet() const { return kapazitaet_; }
  int freiePlaetze() const;
  bool einfahrtOffen() const { return einfahrtOffen_; }
  bool ausfahrtOffen() const { return ausfahrtOffen_; }
  const std::vector<Parkvorgang>& offene() const { return offene_; }

 private:
  int finde(const std::string& kz) const;
  void oeffneEinfahrt();
  bool oeffneAusfahrt();
  void synchronisieren();

  Schranke& schrankeEin_;
  Schranke& schrankeAus_;
  Kasse& kasse_;
  Uhr& uhr_;
  Speicher& speicher_;
  Logbuch& logbuch_;
  int kapazitaet_;

  std::vector<Parkvorgang> offene_;
  bool einfahrtOffen_ = false;
  bool ausfahrtOffen_ = false;
  uint32_t einfahrtSeit_ = 0;
  uint32_t ausfahrtSeit_ = 0;
  uint32_t letzterSync_ = 0;
  bool syncSofort_ = false;
};
