// Logik von Pico 1: Parkvorgänge, Betrag, Zahlung, Status für die Ausfahrt (US 2, US 3).
// Keine Hardware-Aufrufe. Uhr, Speicher und Ausfahrtsschranke kommen über den Konstruktor.
#pragma once
#include <stdint.h>
#include <string>
#include <vector>
#include "schnittstellen.h"

enum class Status { Unbekannt, Offen, Bezahlt, Abgelaufen };

enum class Zahlung {
  Ok,               // bezahlt, Karenzzeit läuft
  BereitsBezahlt,   // nichts offen, nichts gebucht
  BetragGeaendert,  // inzwischen hat eine neue Viertelstunde begonnen (TC-18)
  Unbekannt,        // kein Parkvorgang für dieses Kennzeichen
  UhrNichtGesetzt
};

class Kassenlogik {
 public:
  static const int MAX_VORGAENGE = 30;
  static constexpr uint32_t OFFEN_DAUER_MS = 5000;
  // Zahlart wird mit Tabulatoren im Flash gespeichert, deshalb kurz und ohne Tabulator
  static constexpr size_t MAX_ZAHLART_LAENGE = 30;
  static constexpr const char* STANDARD_ZAHLART = "Karte (simuliert)";

  Kassenlogik(Uhr& uhr, VorgangSpeicher& speicher, Schranke& ausfahrt);

  // Gespeicherte Parkvorgänge laden (nach einem Neustart)
  void starten();

  // Pico 2 meldet eine Einfahrt. false = ungültiges Kennzeichen oder Einfahrtszeit 0.
  // Gleiches Kennzeichen mit gleicher Einfahrtszeit: keine Änderung (F-006), sonst neuer Parkvorgang.
  bool einfahrtMelden(const std::string& kennzeichenRoh, uint32_t einfahrt);
  // Pico 2 meldet die Ausfahrt: Parkvorgang entfernen. false = Kennzeichen war nicht bekannt.
  bool ausfahrtMelden(const std::string& kennzeichenRoh);
  void zuruecksetzen();

  // nullptr = kein Parkvorgang für dieses Kennzeichen
  const Vorgang* finde(const std::string& kennzeichenRoh) const;
  Status status(const std::string& kennzeichenRoh) const;
  // Noch zu bezahlen in Rappen. 0 = bezahlt und Karenzzeit läuft. -1 = unbekannt oder Uhr nicht gesetzt.
  int32_t offenerBetrag(const std::string& kennzeichenRoh) const;
  // angezeigterBetrag = Betrag, den der Gast auf der Seite gesehen hat
  Zahlung bezahlen(const std::string& kennzeichenRoh, int32_t angezeigterBetrag, const std::string& zahlart);

  // Ausfahrtsschranke auf Befehl von Pico 2 öffnen, nach OFFEN_DAUER_MS schliesst sie wieder
  void schrankeOeffnen();
  void aktualisieren();
  bool schrankeOffen() const { return schrankeOffen_; }

  const std::vector<Vorgang>& vorgaenge() const { return vorgaenge_; }

 private:
  int index(const std::string& kz) const;

  Uhr& uhr_;
  VorgangSpeicher& speicher_;
  Schranke& ausfahrt_;
  std::vector<Vorgang> vorgaenge_;
  bool schrankeOffen_ = false;
  uint32_t schrankeSeit_ = 0;
};
