#include "kassenlogik.h"
#include "kennzeichen.h"
#include "tarif.h"

Kassenlogik::Kassenlogik(Uhr& uhr, VorgangSpeicher& speicher, Schranke& ausfahrt)
    : uhr_(uhr), speicher_(speicher), ausfahrt_(ausfahrt) {}

void Kassenlogik::starten() {
  vorgaenge_ = speicher_.laden();
  if ((int)vorgaenge_.size() > MAX_VORGAENGE) vorgaenge_.resize(MAX_VORGAENGE);
}

int Kassenlogik::index(const std::string& kz) const {
  for (size_t i = 0; i < vorgaenge_.size(); i++) {
    if (vorgaenge_[i].kz == kz) return (int)i;
  }
  return -1;
}

const Vorgang* Kassenlogik::finde(const std::string& kennzeichenRoh) const {
  int i = index(normalisiereKennzeichen(kennzeichenRoh));
  return i < 0 ? nullptr : &vorgaenge_[i];
}

bool Kassenlogik::einfahrtMelden(const std::string& kennzeichenRoh, uint32_t einfahrt) {
  std::string kz = normalisiereKennzeichen(kennzeichenRoh);
  if (!kennzeichenGueltig(kz) || einfahrt == 0) return false;
  int i = index(kz);
  if (i < 0) {
    if ((int)vorgaenge_.size() >= MAX_VORGAENGE) vorgaenge_.erase(vorgaenge_.begin());  // ältesten verwerfen
    vorgaenge_.push_back({kz, einfahrt, 0, 0, ""});
  } else if (vorgaenge_[i].einfahrt == einfahrt) {
    // Dieselbe Einfahrt noch einmal (Pico 2 liefert nach, weil die Antwort verloren ging):
    // nichts ändern, damit eine Zahlung nicht verloren geht (F-006)
    return true;
  } else {
    vorgaenge_[i] = {kz, einfahrt, 0, 0, ""};  // neue Einfahrt mit demselben Kennzeichen
  }
  speicher_.speichern(vorgaenge_);
  return true;
}

bool Kassenlogik::ausfahrtMelden(const std::string& kennzeichenRoh) {
  int i = index(normalisiereKennzeichen(kennzeichenRoh));
  if (i < 0) return false;
  vorgaenge_.erase(vorgaenge_.begin() + i);
  speicher_.speichern(vorgaenge_);
  return true;
}

void Kassenlogik::zuruecksetzen() {
  vorgaenge_.clear();
  speicher_.speichern(vorgaenge_);
}

Status Kassenlogik::status(const std::string& kennzeichenRoh) const {
  const Vorgang* v = finde(kennzeichenRoh);
  if (!v) return Status::Unbekannt;
  if (v->bezahltUm == 0) return Status::Offen;
  uint32_t jetzt = uhr_.jetzt();
  if (jetzt != 0 && tarif::inKarenz(v->bezahltUm, jetzt)) return Status::Bezahlt;
  return Status::Abgelaufen;
}

int32_t Kassenlogik::offenerBetrag(const std::string& kennzeichenRoh) const {
  const Vorgang* v = finde(kennzeichenRoh);
  uint32_t jetzt = uhr_.jetzt();
  if (!v || jetzt == 0) return -1;
  return tarif::offenerBetrag(v->einfahrt, v->bezahltUm, v->bezahltRappen, jetzt);
}

Zahlung Kassenlogik::bezahlen(const std::string& kennzeichenRoh, int32_t angezeigterBetrag,
                              const std::string& zahlart) {
  int i = index(normalisiereKennzeichen(kennzeichenRoh));
  if (i < 0) return Zahlung::Unbekannt;
  uint32_t jetzt = uhr_.jetzt();
  if (jetzt == 0) return Zahlung::UhrNichtGesetzt;
  Vorgang& v = vorgaenge_[i];
  int32_t offen = tarif::offenerBetrag(v.einfahrt, v.bezahltUm, v.bezahltRappen, jetzt);
  if (offen == 0) return Zahlung::BereitsBezahlt;
  if (angezeigterBetrag != offen) return Zahlung::BetragGeaendert;

  std::string art = zahlart;
  bool zahlartUngueltig = art.empty() || art.length() > MAX_ZAHLART_LAENGE || art.find('\t') != std::string::npos;
  if (zahlartUngueltig) art = STANDARD_ZAHLART;
  v.bezahltRappen += offen;
  v.bezahltUm = jetzt;
  v.zahlart = art;
  speicher_.speichern(vorgaenge_);
  return Zahlung::Ok;
}

void Kassenlogik::schrankeOeffnen() {
  ausfahrt_.oeffnen();
  schrankeOffen_ = true;
  schrankeSeit_ = uhr_.millisekunden();
}

void Kassenlogik::aktualisieren() {
  if (schrankeOffen_ && uhr_.millisekunden() - schrankeSeit_ >= OFFEN_DAUER_MS) {
    ausfahrt_.schliessen();
    schrankeOffen_ = false;
  }
}
