#include "parkhaus.h"
#include "kennzeichen.h"

// Feste Texte aus dem Testkonzept 2.5
const char* const MSG_UNLESBAR = "Kennzeichen nicht erkannt. Bitte Hilfeknopf drücken.";
const char* const MSG_NICHT_BEZAHLT = "Parkgebühr nicht bezahlt. Bitte zum Automaten.";
const char* const MSG_BESETZT = "Besetzt";
const char* const MSG_SYSTEM_AUS = "System nicht verfügbar. Bitte Hilfeknopf drücken.";
const char* const MSG_HILFE = "Hilfe wurde gerufen. Bitte warten.";

Parkhaus::Parkhaus(Schranke& einfahrt, Schranke& ausfahrt, Kasse& kasse, Uhr& uhr, Speicher& speicher,
                   Logbuch& logbuch, int kapazitaet)
    : einfahrt_(einfahrt, uhr),
      ausfahrt_(ausfahrt, uhr),
      kasse_(kasse),
      uhr_(uhr),
      speicher_(speicher),
      logbuch_(logbuch),
      kapazitaet_(kapazitaet) {}

void Parkhaus::starten() {
  offene_ = speicher_.offeneLaden();
  if ((int)offene_.size() > kapazitaet_) offene_.resize(kapazitaet_);
}

int Parkhaus::freiePlaetze() const {
  int frei = kapazitaet_ - (int)offene_.size();
  return frei < 0 ? 0 : frei;
}

int Parkhaus::finde(const std::string& kz) const {
  for (size_t i = 0; i < offene_.size(); i++) {
    if (offene_[i].kz == kz) return (int)i;
  }
  return -1;
}

Ergebnis Parkhaus::einfahrt(const std::string& kennzeichenRoh) {
  std::string kz = normalisiereKennzeichen(kennzeichenRoh);
  if (!kennzeichenGueltig(kz)) return {false, MSG_UNLESBAR, true};
  if (freiePlaetze() == 0) return {false, MSG_BESETZT, true};
  if (finde(kz) >= 0) return {false, "Fahrzeug " + kz + " ist bereits im Parkhaus.", true};
  uint32_t jetzt = uhr_.jetzt();
  if (jetzt == 0) return {false, "Uhrzeit nicht gesetzt. Bitte Seite neu laden.", true};

  offene_.push_back({kz, jetzt, false});
  speicher_.offeneSpeichern(offene_);  // erst speichern, dann öffnen (US 1)
  einfahrt_.oeffnen();
  syncSofort_ = true;  // sofort an Pico 1 melden
  return {true, "Willkommen " + kz + ". Schranke offen.", false};
}

Ergebnis Parkhaus::ausfahrt(const std::string& kennzeichenRoh) {
  std::string kz = normalisiereKennzeichen(kennzeichenRoh);
  int i = kennzeichenGueltig(kz) ? finde(kz) : -1;
  if (i < 0) return {false, MSG_UNLESBAR, true};

  if (!kasse_.erreichbar()) return {false, MSG_SYSTEM_AUS, true};  // TC-13
  // Verhalten der Schranke je nach Antwort der Kasse: Spezifikation A07-01, Kapitel 2.6.
  // In allen Fällen ausser «bezahlt» bleibt die Schranke zu. Die Anfrage wird nicht
  // wiederholt: der Gast kann die Ausfahrt erneut auslösen oder den Hilfeknopf drücken.
  KassenAuskunft auskunft = kasse_.status(kz);
  switch (auskunft.status) {
    case Bezahlstatus::Bezahlt:
      break;
    case Bezahlstatus::Offen:
    case Bezahlstatus::Abgelaufen:
      return {false, MSG_NICHT_BEZAHLT, true};
    case Bezahlstatus::Unbekannt:
      // Die Kasse kennt das Fahrzeug nicht (z.B. Daten von Pico 1 verloren). Einfahrt erneut
      // melden, damit der Gast an der Kasse bezahlen kann.
      offene_[i].sync = false;
      speicher_.offeneSpeichern(offene_);
      syncSofort_ = true;
      return {false, MSG_NICHT_BEZAHLT, true};
    case Bezahlstatus::NichtErreichbar:
    case Bezahlstatus::Fehler:
    default:
      return {false, MSG_SYSTEM_AUS, true};
  }

  // Zuerst öffnen, erst danach archivieren: geht der Befehl verloren, bleibt der Parkvorgang offen
  if (!ausfahrt_.oeffnen()) return {false, MSG_SYSTEM_AUS, true};

  Parkvorgang p = offene_[i];
  offene_.erase(offene_.begin() + i);
  speicher_.offeneSpeichern(offene_);
  speicher_.archivieren({p.kz, p.einfahrt, auskunft.bezahltUm, uhr_.jetzt(), auskunft.rappen});
  kasse_.ausfahrtMelden(kz);
  return {true, "Gute Fahrt! Schranke offen.", false};
}

bool Parkhaus::einfahrtManuellOeffnen(const std::string& benutzer) {
  einfahrt_.oeffnen();  // auch bei «Besetzt», z.B. für Rettungsfahrzeuge (TC-09)
  logbuch_.eintragen(benutzer, "manuelle Öffnung Einfahrt");
  return true;
}

bool Parkhaus::ausfahrtManuellOeffnen(const std::string& benutzer) {
  if (ausfahrt_.oeffnen()) {
    logbuch_.eintragen(benutzer, "manuelle Öffnung Ausfahrt");
    return true;
  }
  logbuch_.eintragen(benutzer, "manuelle Öffnung Ausfahrt fehlgeschlagen (Kasse nicht erreichbar)");
  return false;
}

void Parkhaus::hilfeknopf(bool einfahrtSpur) {
  logbuch_.eintragen("Gast", einfahrtSpur ? "Hilfeknopf gedrückt (Einfahrt)" : "Hilfeknopf gedrückt (Ausfahrt)");
}

bool Parkhaus::zuruecksetzen(const std::string& benutzer) {
  offene_.clear();
  speicher_.offeneSpeichern(offene_);
  speicher_.archivLoeschen();
  logbuch_.neuBeginnen();
  logbuch_.eintragen(benutzer, "System zurückgesetzt");
  return kasse_.zuruecksetzen();
}

void Parkhaus::sofortSynchronisieren() { syncSofort_ = true; }

void Parkhaus::aktualisieren() {
  einfahrt_.schliessenWennZeitAbgelaufen();
  ausfahrt_.schliessenWennZeitAbgelaufen();
  synchronisieren();
}

// Einfahrten, die Pico 1 noch nicht kennt, nachliefern (z.B. nach WLAN-Unterbruch).
// Reihum: Lehnt die Kasse eine Einfahrt ab, kommt beim nächsten Mal die nächste dran,
// damit eine abgelehnte Einfahrt die anderen nicht blockiert (F-007).
void Parkhaus::synchronisieren() {
  uint32_t ms = uhr_.millisekunden();
  if (!syncSofort_ && ms - letzterSync_ < SYNC_INTERVALL_MS) return;
  if (!kasse_.erreichbar()) return;
  syncSofort_ = false;
  letzterSync_ = ms;
  size_t n = offene_.size();
  for (size_t k = 0; k < n; k++) {
    size_t i = (syncStart_ + k) % n;
    Parkvorgang& p = offene_[i];
    if (p.sync) continue;
    syncStart_ = (i + 1) % n;
    if (kasse_.einfahrtMelden(p.kz, p.einfahrt)) {
      p.sync = true;
      speicher_.offeneSpeichern(offene_);
    }
    return;  // höchstens eine Anfrage pro Durchlauf, damit die Weboberfläche flüssig bleibt
  }
}
