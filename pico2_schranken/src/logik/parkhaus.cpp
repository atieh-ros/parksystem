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
    : schrankeEin_(einfahrt),
      schrankeAus_(ausfahrt),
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

void Parkhaus::oeffneEinfahrt() {
  schrankeEin_.oeffnen();
  einfahrtOffen_ = true;
  einfahrtSeit_ = uhr_.millisekunden();
}

// false = Pico 1 hat den Öffnungsbefehl nicht bestätigt, die Schranke ist zu (F-003)
bool Parkhaus::oeffneAusfahrt() {
  if (!schrankeAus_.oeffnen()) return false;
  ausfahrtOffen_ = true;
  ausfahrtSeit_ = uhr_.millisekunden();
  return true;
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
  oeffneEinfahrt();
  syncSofort_ = true;  // sofort an Pico 1 melden
  return {true, "Willkommen " + kz + ". Schranke offen.", false};
}

Ergebnis Parkhaus::ausfahrt(const std::string& kennzeichenRoh) {
  std::string kz = normalisiereKennzeichen(kennzeichenRoh);
  int i = kennzeichenGueltig(kz) ? finde(kz) : -1;
  if (i < 0) return {false, MSG_UNLESBAR, true};

  if (!kasse_.erreichbar()) return {false, MSG_SYSTEM_AUS, true};  // TC-13
  KassenAuskunft auskunft = kasse_.status(kz);
  if (auskunft.status == Bezahlstatus::NichtErreichbar) return {false, MSG_SYSTEM_AUS, true};
  if (auskunft.status != Bezahlstatus::Bezahlt) return {false, MSG_NICHT_BEZAHLT, true};

  // Zuerst öffnen, erst danach archivieren: geht der Befehl verloren, bleibt der Parkvorgang offen
  if (!oeffneAusfahrt()) return {false, MSG_SYSTEM_AUS, true};

  Parkvorgang p = offene_[i];
  offene_.erase(offene_.begin() + i);
  speicher_.offeneSpeichern(offene_);
  speicher_.archivieren({p.kz, p.einfahrt, auskunft.bezahltUm, uhr_.jetzt(), auskunft.rappen});
  kasse_.ausfahrtMelden(kz);
  return {true, "Gute Fahrt! Schranke offen.", false};
}

bool Parkhaus::einfahrtManuellOeffnen(const std::string& benutzer) {
  oeffneEinfahrt();  // auch bei «Besetzt», z.B. für Rettungsfahrzeuge (TC-09)
  logbuch_.eintragen(benutzer, "manuelle Öffnung Einfahrt");
  return true;
}

bool Parkhaus::ausfahrtManuellOeffnen(const std::string& benutzer) {
  if (oeffneAusfahrt()) {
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
  uint32_t ms = uhr_.millisekunden();
  if (einfahrtOffen_ && ms - einfahrtSeit_ >= OFFEN_DAUER_MS) {
    schrankeEin_.schliessen();
    einfahrtOffen_ = false;
  }
  if (ausfahrtOffen_ && ms - ausfahrtSeit_ >= OFFEN_DAUER_MS) {
    schrankeAus_.schliessen();
    ausfahrtOffen_ = false;
  }
  synchronisieren();
}

// Einfahrten, die Pico 1 noch nicht kennt, nachliefern (z.B. nach WLAN-Unterbruch)
void Parkhaus::synchronisieren() {
  uint32_t ms = uhr_.millisekunden();
  if (!syncSofort_ && ms - letzterSync_ < SYNC_INTERVALL_MS) return;
  if (!kasse_.erreichbar()) return;
  syncSofort_ = false;
  letzterSync_ = ms;
  for (Parkvorgang& p : offene_) {
    if (p.sync) continue;
    if (kasse_.einfahrtMelden(p.kz, p.einfahrt)) {
      p.sync = true;
      speicher_.offeneSpeichern(offene_);
    }
    return;  // höchstens eine Anfrage pro Durchlauf, damit die Weboberfläche flüssig bleibt
  }
}
