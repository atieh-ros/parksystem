#include "kassen_client.h"
#include "json.h"
#include "kennzeichen.h"

static const long long MAX_UINT32 = 4294967295LL;
static const long long MAX_INT32 = 2147483647LL;

KassenAuskunft statusAuswerten(const HttpErgebnis& e, const std::string& kz) {
  const KassenAuskunft fehler = {Bezahlstatus::Fehler, 0, 0};
  if (e.code <= 0) return {Bezahlstatus::NichtErreichbar, 0, 0};

  JsonObjekt obj;
  bool istJson = json::lesen(e.body, obj);
  std::string erwartet = normalisiereKennzeichen(kz);
  std::string antwortKz;

  if (e.code == 404) {
    // Nur «Kennzeichen unbekannt» ist ein fachliches Ergebnis. Ein anderes 404 (z.B. falscher
    // Pfad, alte Firmware auf Pico 1) ist ein technischer Fehler.
    std::string f;
    if (!istJson || !obj.text("fehler", f) || f != "kennzeichen_unbekannt") return fehler;
    if (obj.text("kennzeichen", antwortKz) && antwortKz != erwartet) return fehler;
    return {Bezahlstatus::Unbekannt, 0, 0};
  }
  if (e.code != 200) return fehler;  // 400, 403, 405, 500, ...
  if (!istJson) return fehler;

  // Alle Felder müssen vorhanden sein und den richtigen Typ haben (Spezifikation 2.4)
  std::string status;
  bool bezahlt;
  long long bezahltUm, rappen;
  if (!obj.text("kennzeichen", antwortKz) || !obj.text("status", status) || !obj.wahrheitswert("bezahlt", bezahlt) ||
      !obj.zahl("bezahltUm", bezahltUm) || !obj.zahl("rappen", rappen)) {
    return fehler;
  }
  if (antwortKz != erwartet) return fehler;  // Antwort gehört zu einem anderen Fahrzeug
  if (bezahltUm < 0 || bezahltUm > MAX_UINT32 || rappen < 0 || rappen > MAX_INT32) return fehler;

  Bezahlstatus s;
  if (status == "bezahlt") s = Bezahlstatus::Bezahlt;
  else if (status == "offen") s = Bezahlstatus::Offen;
  else if (status == "abgelaufen") s = Bezahlstatus::Abgelaufen;
  else return fehler;  // unbekannter Statuswert

  // Widersprüchliche Antworten nicht raten, sondern als Fehler behandeln
  if (bezahlt != (s == Bezahlstatus::Bezahlt)) return fehler;
  if (s == Bezahlstatus::Bezahlt && bezahltUm == 0) return fehler;

  return {s, (uint32_t)bezahltUm, (int32_t)rappen};
}

bool bestaetigungAuswerten(const HttpErgebnis& e) {
  if (e.code != 200) return false;
  JsonObjekt obj;
  bool ok = false;
  return json::lesen(e.body, obj) && obj.wahrheitswert("ok", ok) && ok;
}

// ---------- KassenClient ----------

void KassenClient::gemeldet() {
  bekannt_ = true;
  kontakt_ = uhr_.millisekunden();
}

bool KassenClient::erreichbar() { return bekannt_ && uhr_.millisekunden() - kontakt_ < ONLINE_MS; }

void KassenClient::antwortErhalten(const HttpErgebnis& e) {
  if (e.code > 0) kontakt_ = uhr_.millisekunden();  // Pico 1 hat geantwortet, auch bei einem Fehlercode
}

HttpErgebnis KassenClient::get(const std::string& pfad) {
  if (!bekannt_) return {-1, ""};
  HttpErgebnis e = http_.get(pfad);
  antwortErhalten(e);
  return e;
}

HttpErgebnis KassenClient::post(const std::string& pfad, const std::string& body) {
  if (!bekannt_) return {-1, ""};
  HttpErgebnis e = http_.post(pfad + "?key=" + urlEncode(apiKey_), body);
  antwortErhalten(e);
  return e;
}

KassenAuskunft KassenClient::status(const std::string& kz) {
  if (!erreichbar()) return {Bezahlstatus::NichtErreichbar, 0, 0};
  HttpErgebnis e = get("/api/status?kz=" + urlEncode(kz) + "&key=" + urlEncode(apiKey_));
  return statusAuswerten(e, kz);
}

bool KassenClient::einfahrtMelden(const std::string& kz, uint32_t einfahrt) {
  std::string body = "{\"kennzeichen\":" + json::text(kz) + ",\"einfahrt\":" + json::zahl(einfahrt) + "}";
  return bestaetigungAuswerten(post("/api/einfahrt", body));
}

void KassenClient::ausfahrtMelden(const std::string& kz) {
  // Ergebnis egal: kennt die Kasse das Fahrzeug nicht mehr (404), ist das Ziel auch erreicht
  post("/api/ausfahrt", "{\"kennzeichen\":" + json::text(kz) + "}");
}

bool KassenClient::zuruecksetzen() { return bestaetigungAuswerten(post("/api/reset", "{}")); }

bool KassenClient::schrankeOeffnen() { return bestaetigungAuswerten(post("/api/schranke", "{}")); }

std::string KassenClient::urlEncode(const std::string& s) {
  static const char* hex = "0123456789ABCDEF";
  std::string r;
  for (char ch : s) {
    uint8_t c = (uint8_t)ch;
    bool frei = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                c == '.' || c == '~';
    if (frei) {
      r += (char)c;
    } else {
      r += '%';
      r += hex[c >> 4];
      r += hex[c & 15];
    }
  }
  return r;
}
