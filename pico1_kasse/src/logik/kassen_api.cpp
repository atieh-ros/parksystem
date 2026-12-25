#include "kassen_api.h"
#include "json.h"
#include "kennzeichen.h"

namespace {

const long long MIN_EPOCH = 1700000000LL;  // 14.11.2023, früher kann keine Einfahrt sein
const long long MAX_EPOCH = 4294967295LL;  // grösster Wert in uint32_t

struct Endpunkt {
  const char* pfad;
  const char* methode;
};

const Endpunkt ENDPUNKTE[] = {
    {"/api/status", "GET"},     {"/api/einfahrt", "POST"}, {"/api/ausfahrt", "POST"},
    {"/api/reset", "POST"},     {"/api/schranke", "POST"},
};

const Endpunkt* finde(const std::string& pfad) {
  for (const Endpunkt& e : ENDPUNKTE) {
    if (pfad == e.pfad) return &e;
  }
  return nullptr;
}

const char* statusText(Status s) {
  switch (s) {
    case Status::Offen: return "offen";
    case Status::Bezahlt: return "bezahlt";
    case Status::Abgelaufen: return "abgelaufen";
    default: return "unbekannt";
  }
}

}  // namespace

bool KassenApi::zustaendig(const std::string& pfad) {
  // /api/settime gehört nicht zur Schnittstelle zwischen den Picos (Browser-Fallback)
  return pfad.compare(0, 5, "/api/") == 0 && pfad != "/api/settime";
}

ApiAntwort KassenApi::fehler(int code, const std::string& fehler, const std::string& meldung,
                             const std::string& feld) {
  std::string b = "{\"fehler\":" + json::text(fehler);
  if (!feld.empty()) b += ",\"feld\":" + json::text(feld);
  b += ",\"meldung\":" + json::text(meldung) + "}";
  return {code, b, ""};
}

ApiAntwort KassenApi::bearbeiten(const ApiAnfrage& a) {
  // Reihenfolge der Prüfungen laut Spezifikation 2.3: Pfad, Methode, Key, Parameter
  const Endpunkt* e = finde(a.pfad);
  if (!e) return fehler(404, "nicht_gefunden", "Unbekannter Endpunkt");
  if (a.methode != e->methode) {
    ApiAntwort r = fehler(405, "methode", std::string("Erlaubt ist nur ") + e->methode);
    r.erlaubt = e->methode;
    return r;
  }
  if (a.key != apiKey_) return fehler(403, "key", "API-Key fehlt oder ist falsch");

  // Pico 2 ist die Referenzuhr und schickt seine Uhrzeit mit
  if (!a.t.empty() && uhrStellen_) uhrStellen_(a.t, a.tz);

  if (a.pfad == "/api/status") return status(a);
  if (a.pfad == "/api/einfahrt") return einfahrt(a);
  if (a.pfad == "/api/ausfahrt") return ausfahrt(a);
  if (a.pfad == "/api/reset") return reset();
  return schranke();
}

ApiAntwort KassenApi::status(const ApiAnfrage& a) {
  std::string kz = normalisiereKennzeichen(a.kz);
  if (!a.kzVorhanden || kz.empty()) return fehler(400, "parameter", "Parameter kz fehlt oder ist leer", "kz");
  if (!kennzeichenGueltig(kz)) return fehler(400, "parameter", "Kennzeichen ist ungültig", "kz");

  const Vorgang* v = kasse_.finde(kz);
  if (!v) {
    ApiAntwort r = fehler(404, "kennzeichen_unbekannt", "Kein Parkvorgang für dieses Kennzeichen");
    // Kennzeichen zusätzlich zurückgeben, damit Pico 2 die Antwort zuordnen kann
    r.body.insert(r.body.size() - 1, ",\"kennzeichen\":" + json::text(kz));
    return r;
  }
  Status s = kasse_.status(kz);
  std::string b = "{\"kennzeichen\":" + json::text(v->kz);
  b += ",\"status\":" + json::text(statusText(s));
  b += ",\"bezahlt\":" + json::wahrheitswert(s == Status::Bezahlt);
  b += ",\"bezahltUm\":" + json::zahl(v->bezahltUm);
  b += ",\"rappen\":" + json::zahl(v->bezahltRappen);
  b += "}";
  return {200, b, ""};
}

// Gemeinsame Prüfung für die POST-Endpunkte mit Kennzeichen im Body
static bool kennzeichenAusBody(const ApiAnfrage& a, JsonObjekt& obj, std::string& kz, ApiAntwort& fehlerAntwort) {
  if (!a.bodyVorhanden || a.body.empty()) {
    fehlerAntwort = KassenApi::fehler(400, "json", "Request-Body fehlt (Content-Type application/json)");
    return false;
  }
  if (a.body.size() > KassenApi::MAX_BODY) {
    fehlerAntwort = KassenApi::fehler(413, "zu_gross", "Request-Body ist zu gross");
    return false;
  }
  if (!json::lesen(a.body, obj)) {
    fehlerAntwort = KassenApi::fehler(400, "json", "Request-Body ist kein gültiges JSON-Objekt");
    return false;
  }
  std::string roh;
  if (!obj.text("kennzeichen", roh)) {
    fehlerAntwort = KassenApi::fehler(400, "parameter", "Feld kennzeichen fehlt oder ist kein Text", "kennzeichen");
    return false;
  }
  kz = normalisiereKennzeichen(roh);
  if (!kennzeichenGueltig(kz)) {
    fehlerAntwort = KassenApi::fehler(400, "parameter", "Kennzeichen ist ungültig", "kennzeichen");
    return false;
  }
  return true;
}

ApiAntwort KassenApi::einfahrt(const ApiAnfrage& a) {
  JsonObjekt obj;
  std::string kz;
  ApiAntwort f{0, "", ""};
  if (!kennzeichenAusBody(a, obj, kz, f)) return f;
  long long zeit;
  if (!obj.zahl("einfahrt", zeit)) {
    return fehler(400, "parameter", "Feld einfahrt fehlt oder ist keine ganze Zahl", "einfahrt");
  }
  if (zeit < MIN_EPOCH || zeit > MAX_EPOCH) {
    return fehler(400, "parameter", "Einfahrtszeit ausserhalb des erlaubten Bereichs", "einfahrt");
  }
  kasse_.einfahrtMelden(kz, (uint32_t)zeit);
  return {200, "{\"ok\":true,\"kennzeichen\":" + json::text(kz) + "}", ""};
}

ApiAntwort KassenApi::ausfahrt(const ApiAnfrage& a) {
  JsonObjekt obj;
  std::string kz;
  ApiAntwort f{0, "", ""};
  if (!kennzeichenAusBody(a, obj, kz, f)) return f;
  if (!kasse_.ausfahrtMelden(kz)) {
    ApiAntwort r = fehler(404, "kennzeichen_unbekannt", "Kein Parkvorgang für dieses Kennzeichen");
    r.body.insert(r.body.size() - 1, ",\"kennzeichen\":" + json::text(kz));
    return r;
  }
  return {200, "{\"ok\":true,\"kennzeichen\":" + json::text(kz) + "}", ""};
}

ApiAntwort KassenApi::reset() {
  kasse_.zuruecksetzen();
  return {200, "{\"ok\":true}", ""};
}

ApiAntwort KassenApi::schranke() {
  kasse_.schrankeOeffnen();
  return {200, "{\"ok\":true,\"offen\":true}", ""};
}
