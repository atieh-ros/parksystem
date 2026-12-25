// Schnittstellentests Client-Seite (A07-01): Wie reagiert Pico 2 (Schranke) auf die Antworten
// der Kasse? Ohne WLAN und ohne Pico 1: die HTTP-Verbindung wird durch HttpStub / HttpMock
// ersetzt, alles andere (KassenClient, Auswertung, Parkhaus) ist der echte Code.
// Start: pio test -e native   (im Ordner pico2_schranken)
// Die Nummern C-xx beziehen sich auf die Testfälle im Dokument «Schnittstellen testen», Kapitel 4.
#include <unity.h>
#include "logik/json.h"
#include "logik/kassen_client.h"
#include "logik/parkhaus.h"
#include "../doubles/test_doubles.h"

static const char* KEY = "m450-parksystem";
static const uint32_t BEZAHLT_UM = 1794199900UL;

static HttpMock* http;
static FakeUhr* uhr;
static KassenClient* client;
static SchrankeMock* ein;
static KassenSchranke* ausfahrt;
static FakeSpeicher* speicher;
static LogbuchMock* logbuch;
static Parkhaus* parkhaus;

void setUp() {
  http = new HttpMock();
  uhr = new FakeUhr();
  client = new KassenClient(*http, *uhr, KEY);
  client->gemeldet();  // Pico 1 hat sich über /api/hello gemeldet
  ein = new SchrankeMock();
  ausfahrt = new KassenSchranke(*client, nullptr);
  speicher = new FakeSpeicher();
  logbuch = new LogbuchMock();
  parkhaus = new Parkhaus(*ein, *ausfahrt, *client, *uhr, *speicher, *logbuch, 5);
  parkhaus->starten();
}

void tearDown() {
  delete parkhaus;
  delete logbuch;
  delete speicher;
  delete ausfahrt;
  delete ein;
  delete client;
  delete uhr;
  delete http;
}

static std::string statusJson(const char* kz, const char* status, bool bezahlt, uint32_t um, int rappen) {
  return std::string("{\"kennzeichen\":\"") + kz + "\",\"status\":\"" + status + "\",\"bezahlt\":" +
         (bezahlt ? "true" : "false") + ",\"bezahltUm\":" + json::zahl(um) + ",\"rappen\":" + json::zahl(rappen) + "}";
}

// ---------- Tatsächliches Ergebnis für das Testprotokoll ----------
// Jeder Test schreibt mit TEST_MESSAGE, was wirklich herausgekommen ist («Ist: ...»).
// Mit «pio test -e native -v» erscheinen diese Zeilen in der Ausgabe (INFO).
static const char* name(Bezahlstatus s) {
  switch (s) {
    case Bezahlstatus::Bezahlt: return "Bezahlt";
    case Bezahlstatus::Offen: return "Offen";
    case Bezahlstatus::Abgelaufen: return "Abgelaufen";
    case Bezahlstatus::Unbekannt: return "Unbekannt";
    case Bezahlstatus::NichtErreichbar: return "NichtErreichbar";
    default: return "Fehler";
  }
}

static void ist(const std::string& text) { TEST_MESSAGE(("Ist: " + text).c_str()); }

static std::string kurz(const std::string& body) {
  std::string b;
  for (char c : body) b += (c == '\n') ? std::string("\\n") : std::string(1, c);
  if (b.empty()) b = "(leer)";
  return b.size() > 220 ? b.substr(0, 217) + "..." : b;
}

// Antwort, die der HttpStub für einen Endpunkt gerade liefert (für das Protokoll)
static std::string antwortText(const std::string& endpunkt) {
  auto it = http->antworten.find(endpunkt);
  HttpErgebnis e = it == http->antworten.end() ? http->standard : it->second;
  return std::to_string(e.code) + " " + kurz(e.body);
}

static Bezahlstatus auswerten(int code, const std::string& body, const char* kz = "ZH 123456") {
  Bezahlstatus s = statusAuswerten({code, body}, kz).status;
  ist(std::to_string(code) + " " + kurz(body) + " -> " + name(s));
  return s;
}

static Ergebnis ausfahren(const char* kz) {
  size_t vorher = http->anfragen.size();
  Ergebnis r = parkhaus->ausfahrt(kz);
  std::string anfragen;
  for (size_t i = vorher; i < http->anfragen.size(); i++) {
    const std::string& p = http->anfragen[i].pfad;
    anfragen += (anfragen.empty() ? "" : ", ") + http->anfragen[i].methode + " " + p.substr(0, p.find('?'));
  }
  std::string antwort;
  if (anfragen.find("/api/status") != std::string::npos) antwort += "Kasse antwortet /api/status: " + antwortText("/api/status");
  if (anfragen.find("/api/schranke") != std::string::npos) antwort += "; /api/schranke: " + antwortText("/api/schranke");
  if (anfragen.find("/api/ausfahrt") != std::string::npos) antwort += "; /api/ausfahrt: " + antwortText("/api/ausfahrt");
  ist((antwort.empty() ? std::string("") : antwort + " -> ") + "Ausfahrt " + (r.geoeffnet ? "geöffnet" : "zu") + " «" +
      r.meldung + "», Anfragen: " + (anfragen.empty() ? "keine" : anfragen));
  return r;
}

// Fahrzeug einfahren lassen und die Einfahrt an die Kasse melden lassen
static void eingefahren(const char* kz) {
  TEST_ASSERT_TRUE(parkhaus->einfahrt(kz).geoeffnet);
  parkhaus->aktualisieren();  // meldet die Einfahrt an die Kasse (POST /api/einfahrt)
  http->anfragen.clear();
}

// ---------- JSON-Hilfsmodul ----------

void test_J01_json_lesen_gueltig_und_typen() {
  JsonObjekt o;
  TEST_ASSERT_TRUE(json::lesen(" {\"a\":\"Text\", \"b\":42, \"c\":true, \"d\":false, \"e\":null, \"f\":-1} ", o));
  std::string t;
  long long n;
  bool w;
  TEST_ASSERT_TRUE(o.text("a", t));
  TEST_ASSERT_EQUAL_STRING("Text", t.c_str());
  TEST_ASSERT_TRUE(o.zahl("b", n));
  TEST_ASSERT_EQUAL_INT(42, (int)n);
  TEST_ASSERT_TRUE(o.wahrheitswert("c", w));
  TEST_ASSERT_TRUE(w);
  TEST_ASSERT_FALSE(o.text("b", t));           // 42 ist kein Text
  TEST_ASSERT_FALSE(o.wahrheitswert("a", w));  // "Text" ist kein Wahrheitswert
  TEST_ASSERT_TRUE(json::lesen("{}", o));
  ist("a=\"" + t + "\" (Text), b=" + json::zahl(n) + " (Zahl), c=" + (w ? "true" : "false") +
      " (Wahrheitswert), e=null, {} gültig; 42 als Text und \"Text\" als Wahrheitswert abgelehnt");
}

void test_J02_json_lesen_ungueltig() {
  JsonObjekt o;
  const char* falsch[] = {"",           "status=bezahlt",     "{",           "{\"a\":1",       "{\"a\":1,}",
                          "{a:1}",      "{\"a\":01}",         "{\"a\":1.5}", "{\"a\":[1]}",    "{\"a\":{\"b\":1}}",
                          "{\"a\":1}x", "{\"a\":\"ohne Ende}", "[1,2]",      "{\"a\":tru}",    "{\"a\":\"\\x\"}"};
  int abgelehnt = 0;
  for (const char* f : falsch) {
    TEST_ASSERT_FALSE_MESSAGE(json::lesen(f, o), f);
    abgelehnt++;
  }
  ist(std::to_string(abgelehnt) + " von 15 ungültigen Eingaben abgelehnt");
}

void test_J03_json_text_escape_und_umlaute() {
  TEST_ASSERT_EQUAL_STRING("\"ZH 123\"", json::text("ZH 123").c_str());
  TEST_ASSERT_EQUAL_STRING("\"a\\\"b\\\\c\\n\"", json::text("a\"b\\c\n").c_str());
  JsonObjekt o;
  std::string t;
  // \u00dc = Ü, wird als UTF-8 gespeichert, genau wie ein direkt geschriebenes Ü
  TEST_ASSERT_TRUE(json::lesen("{\"kz\":\"SG-\\u00dc 1\"}", o));
  TEST_ASSERT_TRUE(o.text("kz", t));
  TEST_ASSERT_EQUAL_STRING("SG-Ü 1", t.c_str());
  ist("geschrieben: " + json::text("a\"b\\c\n") + "; gelesen \\u00dc als \"" + t + "\"");
}

// ---------- Auswertung der Status-Antwort (Spezifikation 2.4 / 2.6) ----------

void test_C01_antwort_bezahlt() {
  KassenAuskunft a = statusAuswerten({200, statusJson("ZH 123456", "bezahlt", true, BEZAHLT_UM, 450)}, "ZH 123456");
  TEST_ASSERT_TRUE(a.status == Bezahlstatus::Bezahlt);
  TEST_ASSERT_EQUAL_UINT32(BEZAHLT_UM, a.bezahltUm);
  TEST_ASSERT_EQUAL_INT32(450, a.rappen);
  ist(std::string("200 -> ") + name(a.status) + ", bezahltUm " + std::to_string(a.bezahltUm) + ", rappen " +
      std::to_string(a.rappen));
}

void test_C02_antwort_offen_und_abgelaufen() {
  TEST_ASSERT_TRUE(auswerten(200, statusJson("ZH 123456", "offen", false, 0, 0)) == Bezahlstatus::Offen);
  TEST_ASSERT_TRUE(auswerten(200, statusJson("ZH 123456", "abgelaufen", false, BEZAHLT_UM, 150)) ==
                   Bezahlstatus::Abgelaufen);
}

void test_C03_404_kennzeichen_unbekannt() {
  TEST_ASSERT_TRUE(auswerten(404, "{\"fehler\":\"kennzeichen_unbekannt\",\"meldung\":\"x\",\"kennzeichen\":\"ZH 123456\"}") ==
                   Bezahlstatus::Unbekannt);
  // anderer 404 (z.B. Pfad gibt es nicht, falsche Firmware auf Pico 1) ist ein technischer Fehler
  TEST_ASSERT_TRUE(auswerten(404, "{\"fehler\":\"nicht_gefunden\",\"meldung\":\"x\"}") == Bezahlstatus::Fehler);
  TEST_ASSERT_TRUE(auswerten(404, "Nicht gefunden") == Bezahlstatus::Fehler);
}

void test_C04_fehlercodes_400_403_500() {
  TEST_ASSERT_TRUE(auswerten(400, "{\"fehler\":\"parameter\",\"feld\":\"kz\",\"meldung\":\"x\"}") == Bezahlstatus::Fehler);
  TEST_ASSERT_TRUE(auswerten(403, "{\"fehler\":\"key\",\"meldung\":\"x\"}") == Bezahlstatus::Fehler);
  TEST_ASSERT_TRUE(auswerten(500, "") == Bezahlstatus::Fehler);
  TEST_ASSERT_TRUE(auswerten(503, "Service Unavailable") == Bezahlstatus::Fehler);
  // auch ein 500 mit einem Body, der nach «bezahlt» aussieht, öffnet nicht
  TEST_ASSERT_TRUE(auswerten(500, statusJson("ZH 123456", "bezahlt", true, BEZAHLT_UM, 450)) == Bezahlstatus::Fehler);
}

void test_C05_kein_gueltiges_json() {
  TEST_ASSERT_TRUE(auswerten(200, "status=bezahlt\nbezahlt=1794199900\nrappen=450\n") == Bezahlstatus::Fehler);  // altes Format 1.2.x
  TEST_ASSERT_TRUE(auswerten(200, "<html>bezahlt</html>") == Bezahlstatus::Fehler);
  TEST_ASSERT_TRUE(auswerten(200, "") == Bezahlstatus::Fehler);
  TEST_ASSERT_TRUE(auswerten(200, "{\"kennzeichen\":\"ZH 123456\",\"status\":\"bezahlt\",\"bez") == Bezahlstatus::Fehler);  // abgeschnitten
}

void test_C06_feld_fehlt() {
  TEST_ASSERT_TRUE(auswerten(200, "{\"kennzeichen\":\"ZH 123456\",\"status\":\"bezahlt\",\"bezahltUm\":1794199900,\"rappen\":450}") ==
                   Bezahlstatus::Fehler);  // bezahlt fehlt
  TEST_ASSERT_TRUE(auswerten(200, "{\"status\":\"bezahlt\",\"bezahlt\":true,\"bezahltUm\":1794199900,\"rappen\":450}") ==
                   Bezahlstatus::Fehler);  // kennzeichen fehlt
  TEST_ASSERT_TRUE(auswerten(200, "{\"kennzeichen\":\"ZH 123456\",\"status\":\"bezahlt\",\"bezahlt\":true,\"rappen\":450}") ==
                   Bezahlstatus::Fehler);  // bezahltUm fehlt
  TEST_ASSERT_TRUE(auswerten(200, "{\"kennzeichen\":\"ZH 123456\",\"bezahlt\":true,\"bezahltUm\":1794199900,\"rappen\":450}") ==
                   Bezahlstatus::Fehler);  // status fehlt
  TEST_ASSERT_TRUE(auswerten(200, "{\"kennzeichen\":\"ZH 123456\",\"status\":\"bezahlt\",\"bezahlt\":true,\"bezahltUm\":1794199900}") ==
                   Bezahlstatus::Fehler);  // rappen fehlt
}

void test_C07_falscher_datentyp() {
  TEST_ASSERT_TRUE(auswerten(200, "{\"kennzeichen\":\"ZH 123456\",\"status\":\"bezahlt\",\"bezahlt\":\"true\",\"bezahltUm\":1794199900,\"rappen\":450}") ==
                   Bezahlstatus::Fehler);  // "true" statt true
  TEST_ASSERT_TRUE(auswerten(200, "{\"kennzeichen\":\"ZH 123456\",\"status\":\"bezahlt\",\"bezahlt\":true,\"bezahltUm\":\"1794199900\",\"rappen\":450}") ==
                   Bezahlstatus::Fehler);  // Zahl als Text
  TEST_ASSERT_TRUE(auswerten(200, "{\"kennzeichen\":\"ZH 123456\",\"status\":\"bezahlt\",\"bezahlt\":1,\"bezahltUm\":1794199900,\"rappen\":450}") ==
                   Bezahlstatus::Fehler);  // 1 statt true
  TEST_ASSERT_TRUE(auswerten(200, statusJson("ZH 123456", "bezahlt", true, BEZAHLT_UM, -5)) == Bezahlstatus::Fehler);
}

void test_C08_widerspruechliche_oder_unbekannte_werte() {
  TEST_ASSERT_TRUE(auswerten(200, statusJson("ZH 123456", "bezahlt", false, BEZAHLT_UM, 450)) == Bezahlstatus::Fehler);
  TEST_ASSERT_TRUE(auswerten(200, statusJson("ZH 123456", "offen", true, BEZAHLT_UM, 450)) == Bezahlstatus::Fehler);
  TEST_ASSERT_TRUE(auswerten(200, statusJson("ZH 123456", "bezahlt", true, 0, 450)) == Bezahlstatus::Fehler);
  TEST_ASSERT_TRUE(auswerten(200, statusJson("ZH 123456", "vielleicht", false, 0, 0)) == Bezahlstatus::Fehler);
  TEST_ASSERT_TRUE(auswerten(200, statusJson("ZH 123456", "BEZAHLT", true, BEZAHLT_UM, 450)) == Bezahlstatus::Fehler);
}

void test_C09_antwort_fuer_anderes_kennzeichen() {
  TEST_ASSERT_TRUE(auswerten(200, statusJson("ZH 999999", "bezahlt", true, BEZAHLT_UM, 450)) == Bezahlstatus::Fehler);
  // gleiches Kennzeichen in anderer Schreibweise ist dasselbe Fahrzeug
  TEST_ASSERT_TRUE(auswerten(200, statusJson("ZH 123456", "bezahlt", true, BEZAHLT_UM, 450), "zh  123456 ") ==
                   Bezahlstatus::Bezahlt);
}

void test_C10_zusaetzliche_felder_werden_ignoriert() {
  std::string body = "{\"kennzeichen\":\"ZH 123456\",\"status\":\"bezahlt\",\"bezahlt\":true,\"bezahltUm\":1794199900,"
                     "\"rappen\":450,\"zahlart\":\"TWINT\",\"version\":\"1.4.0\"}";
  TEST_ASSERT_TRUE(auswerten(200, body) == Bezahlstatus::Bezahlt);
}

void test_C11_keine_antwort_timeout() {
  TEST_ASSERT_TRUE(auswerten(-1, "") == Bezahlstatus::NichtErreichbar);   // Verbindung abgelehnt
  TEST_ASSERT_TRUE(auswerten(-11, "") == Bezahlstatus::NichtErreichbar);  // Timeout (HTTPC_ERROR_READ_TIMEOUT)
}

static bool bestaetigt(int code, const std::string& body) {
  bool ok = bestaetigungAuswerten({code, body});
  ist(std::to_string(code) + " " + kurz(body) + " -> " + (ok ? "bestätigt" : "nicht bestätigt"));
  return ok;
}

void test_C12_bestaetigung_schranke() {
  TEST_ASSERT_TRUE(bestaetigt(200, "{\"ok\":true,\"offen\":true}"));
  TEST_ASSERT_FALSE(bestaetigt(200, "{\"ok\":false}"));
  TEST_ASSERT_FALSE(bestaetigt(200, "ok\n"));  // altes Format 1.2.x
  TEST_ASSERT_FALSE(bestaetigt(200, "{\"ok\":\"true\"}"));
  TEST_ASSERT_FALSE(bestaetigt(500, "{\"ok\":true}"));
  TEST_ASSERT_FALSE(bestaetigt(-11, ""));
}

// ---------- Anfragen von Pico 2 entsprechen der Spezifikation (2.4, 2.5) ----------

void test_C13_status_anfrage_laut_spezifikation() {
  http->antwort("/api/status", 200, statusJson("SG-Ü 1", "offen", false, 0, 0));
  client->status("SG-Ü 1");
  TEST_ASSERT_EQUAL_INT(1, (int)http->anfragen.size());
  TEST_ASSERT_EQUAL_STRING("GET", http->anfragen[0].methode.c_str());
  // Leerzeichen und Umlaute URL-kodiert (UTF-8), Key als Query-Parameter
  TEST_ASSERT_EQUAL_STRING("/api/status?kz=SG-%C3%9C%201&key=m450-parksystem", http->anfragen[0].pfad.c_str());
  ist(http->anfragen[0].methode + " " + http->anfragen[0].pfad);
}

void test_C14_einfahrt_anfrage_mit_json_body() {
  TEST_ASSERT_TRUE(client->einfahrtMelden("ZH \"1\"", 1794200000UL));
  TEST_ASSERT_EQUAL_STRING("POST", http->anfragen[0].methode.c_str());
  TEST_ASSERT_EQUAL_STRING("/api/einfahrt?key=m450-parksystem", http->anfragen[0].pfad.c_str());
  JsonObjekt body;
  TEST_ASSERT_TRUE(json::lesen(http->anfragen[0].body, body));  // gültiges JSON, auch mit Anführungszeichen im Kennzeichen
  std::string kz;
  long long zeit;
  TEST_ASSERT_TRUE(body.text("kennzeichen", kz));
  TEST_ASSERT_EQUAL_STRING("ZH \"1\"", kz.c_str());
  TEST_ASSERT_TRUE(body.zahl("einfahrt", zeit));
  TEST_ASSERT_EQUAL_UINT32(1794200000UL, (uint32_t)zeit);
  ist(http->anfragen[0].methode + " " + http->anfragen[0].pfad + " Body " + http->anfragen[0].body);
}

void test_C15_einfahrt_ohne_bestaetigung_wird_spaeter_nachgeliefert() {
  http->antwort("/api/einfahrt", 500, "");
  bool offen = parkhaus->einfahrt("ZH 123456").geoeffnet;
  TEST_ASSERT_TRUE(offen);  // Einfahrt öffnet trotzdem (US 1)
  parkhaus->aktualisieren();
  bool sync1 = parkhaus->offene()[0].sync;
  int n1 = http->anzahl("POST", "/api/einfahrt");
  TEST_ASSERT_FALSE(sync1);
  http->antwort("/api/einfahrt", 200, "{\"ok\":true,\"kennzeichen\":\"ZH 123456\"}");
  uhr->vorspulenMs(Parkhaus::SYNC_INTERVALL_MS);
  parkhaus->aktualisieren();
  bool sync2 = parkhaus->offene()[0].sync;
  int n2 = http->anzahl("POST", "/api/einfahrt");
  TEST_ASSERT_TRUE(sync2);
  TEST_ASSERT_EQUAL_INT(2, n2);
  ist(std::string("Einfahrt ") + (offen ? "geöffnet" : "zu") + "; nach 1. Meldung (500): " + std::to_string(n1) +
      " POST /api/einfahrt, übermittelt=" + (sync1 ? "ja" : "nein") + "; nach 2 s (200): " + std::to_string(n2) +
      " POST /api/einfahrt, übermittelt=" + (sync2 ? "ja" : "nein"));
}

// ---------- Verhalten der Schranke (Spezifikation 2.6), echter Parkhaus-Code ----------

void test_C16_bezahlt_schranke_oeffnet_und_ausfahrt_wird_gemeldet() {
  eingefahren("ZH 123456");
  http->antwort("/api/status", 200, statusJson("ZH 123456", "bezahlt", true, BEZAHLT_UM, 450));
  Ergebnis r = ausfahren("ZH 123456");
  TEST_ASSERT_TRUE(r.geoeffnet);
  TEST_ASSERT_EQUAL_INT(1, http->anzahl("POST", "/api/schranke"));
  TEST_ASSERT_EQUAL_INT(1, http->anzahl("POST", "/api/ausfahrt"));
  TEST_ASSERT_EQUAL_INT(0, (int)parkhaus->offene().size());
  TEST_ASSERT_EQUAL_UINT32(BEZAHLT_UM, speicher->archiv[0].bezahlt);
  TEST_ASSERT_EQUAL_INT32(450, speicher->archiv[0].rappen);
}

void test_C17_nicht_bezahlt_bleibt_zu_ohne_wiederholung() {
  eingefahren("ZH 123456");
  http->antwort("/api/status", 200, statusJson("ZH 123456", "offen", false, 0, 0));
  Ergebnis r = ausfahren("ZH 123456");
  TEST_ASSERT_FALSE(r.geoeffnet);
  TEST_ASSERT_EQUAL_STRING(MSG_NICHT_BEZAHLT, r.meldung.c_str());
  TEST_ASSERT_EQUAL_INT(1, http->anzahl("GET", "/api/status"));  // genau eine Anfrage
  http->antwort("/api/status", 200, statusJson("ZH 123456", "abgelaufen", false, BEZAHLT_UM, 150));
  r = ausfahren("ZH 123456");
  TEST_ASSERT_FALSE(r.geoeffnet);
  TEST_ASSERT_EQUAL_STRING(MSG_NICHT_BEZAHLT, r.meldung.c_str());
  TEST_ASSERT_EQUAL_INT(2, http->anzahl("GET", "/api/status"));
  TEST_ASSERT_EQUAL_INT(0, http->anzahl("POST", "/api/schranke"));
  TEST_ASSERT_EQUAL_INT(1, (int)parkhaus->offene().size());
}

void test_C18_fehlercode_der_kasse_bleibt_zu_mit_systemmeldung() {
  const int codes[] = {400, 403, 404, 405, 500};
  eingefahren("ZH 123456");
  for (int code : codes) {
    http->antwort("/api/status", code, "{\"fehler\":\"x\",\"meldung\":\"x\"}");
    Ergebnis r = ausfahren("ZH 123456");
    TEST_ASSERT_FALSE(r.geoeffnet);
    TEST_ASSERT_EQUAL_STRING(MSG_SYSTEM_AUS, r.meldung.c_str());
  }
  TEST_ASSERT_EQUAL_INT(0, http->anzahl("POST", "/api/schranke"));
  TEST_ASSERT_EQUAL_INT(1, (int)parkhaus->offene().size());
}

void test_C19_ungueltige_antwort_bleibt_zu_mit_systemmeldung() {
  eingefahren("ZH 123456");
  const char* bodies[] = {"status=bezahlt\n", "{\"bezahlt\":true}", "{\"kennzeichen\":\"ZH 123456\",\"status\":\"bezahlt\","
                                                                     "\"bezahlt\":\"true\",\"bezahltUm\":1,\"rappen\":1}"};
  for (const char* b : bodies) {
    http->antwort("/api/status", 200, b);
    Ergebnis r = ausfahren("ZH 123456");
    TEST_ASSERT_FALSE(r.geoeffnet);
    TEST_ASSERT_EQUAL_STRING(MSG_SYSTEM_AUS, r.meldung.c_str());
  }
  TEST_ASSERT_EQUAL_INT(1, (int)parkhaus->offene().size());
}

void test_C20_timeout_bleibt_zu_danach_wieder_normal() {
  eingefahren("ZH 123456");
  http->antwort("/api/status", -11, "");  // Pico 1 antwortet nicht innerhalb von 2 s
  Ergebnis r = ausfahren("ZH 123456");
  TEST_ASSERT_FALSE(r.geoeffnet);
  TEST_ASSERT_EQUAL_STRING(MSG_SYSTEM_AUS, r.meldung.c_str());
  // Kasse antwortet wieder: der nächste Versuch klappt
  http->antwort("/api/status", 200, statusJson("ZH 123456", "bezahlt", true, BEZAHLT_UM, 450));
  TEST_ASSERT_TRUE(ausfahren("ZH 123456").geoeffnet);
}

void test_C21_pico1_nicht_gemeldet_keine_anfrage() {
  eingefahren("ZH 123456");
  uhr->vorspulenMs(KassenClient::ONLINE_MS);  // seit 15 s kein /api/hello mehr
  Ergebnis r = ausfahren("ZH 123456");
  TEST_ASSERT_FALSE(r.geoeffnet);
  TEST_ASSERT_EQUAL_STRING(MSG_SYSTEM_AUS, r.meldung.c_str());
  TEST_ASSERT_EQUAL_INT(0, (int)http->anfragen.size());  // gar nicht erst gefragt
}

void test_C22_kasse_kennt_fahrzeug_nicht_einfahrt_wird_nachgeliefert() {
  eingefahren("ZH 123456");
  http->antwort("/api/status", 404, "{\"fehler\":\"kennzeichen_unbekannt\",\"meldung\":\"x\",\"kennzeichen\":\"ZH 123456\"}");
  Ergebnis r = ausfahren("ZH 123456");
  TEST_ASSERT_FALSE(r.geoeffnet);
  TEST_ASSERT_EQUAL_STRING(MSG_NICHT_BEZAHLT, r.meldung.c_str());
  parkhaus->aktualisieren();  // Einfahrt wird mit der ursprünglichen Einfahrtszeit erneut gemeldet
  TEST_ASSERT_EQUAL_INT(1, http->anzahl("POST", "/api/einfahrt"));
  const HttpMock::Anfrage& a = http->anfragen.back();
  TEST_ASSERT_NOT_EQUAL(std::string::npos, a.body.find(json::zahl(parkhaus->offene()[0].einfahrt)));
  ist("danach: " + a.methode + " " + a.pfad.substr(0, a.pfad.find('?')) + " Body " + a.body + " (Einfahrtszeit " +
      json::zahl(parkhaus->offene()[0].einfahrt) + " = ursprüngliche)");
}

void test_C23_bezahlt_aber_schranke_nicht_bestaetigt_bleibt_offen() {
  eingefahren("ZH 123456");
  http->antwort("/api/status", 200, statusJson("ZH 123456", "bezahlt", true, BEZAHLT_UM, 450));
  const HttpErgebnis antworten[] = {{500, ""}, {200, "{\"ok\":false}"}, {200, "ok\n"}, {-11, ""}};
  for (const HttpErgebnis& a : antworten) {
    http->antworten["/api/schranke"] = a;
    Ergebnis r = ausfahren("ZH 123456");
    TEST_ASSERT_FALSE(r.geoeffnet);
    TEST_ASSERT_EQUAL_STRING(MSG_SYSTEM_AUS, r.meldung.c_str());
  }
  TEST_ASSERT_EQUAL_INT(1, (int)parkhaus->offene().size());  // Parkvorgang bleibt offen (F-003)
  TEST_ASSERT_EQUAL_INT(0, http->anzahl("POST", "/api/ausfahrt"));
}

void test_C24_ausfahrt_meldung_laut_spezifikation_auch_ohne_antwort() {
  eingefahren("ZH 123456");
  http->antwort("/api/status", 200, statusJson("ZH 123456", "bezahlt", true, BEZAHLT_UM, 450));
  http->antwort("/api/ausfahrt", -11, "");  // Pico 1 bestätigt die Ausfahrt-Meldung nicht
  Ergebnis r = ausfahren("ZH 123456");
  TEST_ASSERT_TRUE(r.geoeffnet);  // Schranke ist schon offen, das Ergebnis der Meldung wird ignoriert (2.6)
  TEST_ASSERT_EQUAL_INT(0, (int)parkhaus->offene().size());
  const HttpMock::Anfrage& a = http->anfragen.back();
  TEST_ASSERT_EQUAL_STRING("POST", a.methode.c_str());
  TEST_ASSERT_EQUAL_STRING("/api/ausfahrt?key=m450-parksystem", a.pfad.c_str());
  JsonObjekt body;
  std::string kz;
  TEST_ASSERT_TRUE(json::lesen(a.body, body));
  TEST_ASSERT_TRUE(body.text("kennzeichen", kz));
  TEST_ASSERT_EQUAL_STRING("ZH 123456", kz.c_str());
  ist(a.methode + " " + a.pfad + " Body " + a.body + ", keine Antwort -> Ausfahrt trotzdem abgeschlossen");
}

void test_C25_reset_nur_bei_bestaetigung_erfolgreich() {
  TEST_ASSERT_TRUE(parkhaus->zuruecksetzen("betreiber1"));
  TEST_ASSERT_EQUAL_STRING("POST", http->anfragen.back().methode.c_str());
  TEST_ASSERT_EQUAL_STRING("/api/reset?key=m450-parksystem", http->anfragen.back().pfad.c_str());
  std::string text = "200 {\"ok\":true} -> Reset ok";
  const HttpErgebnis falsch[] = {{500, ""}, {200, "ok\n"}, {-11, ""}};
  for (const HttpErgebnis& f : falsch) {
    http->antworten["/api/reset"] = f;
    TEST_ASSERT_FALSE(parkhaus->zuruecksetzen("betreiber1"));  // Admin-Panel meldet «Kasse nicht erreichbar»
    text += "; " + std::to_string(f.code) + " " + kurz(f.body) + " -> nicht bestätigt";
  }
  ist(text);
}

void test_C26_abgelehnte_einfahrt_blockiert_andere_nicht() {
  // Kasse lehnt die Einfahrt von SO 1001 immer ab (400), SO 1002 nimmt sie an (F-007)
  http->ablehnenWennBodyEnthaelt = "SO 1001";
  TEST_ASSERT_TRUE(parkhaus->einfahrt("SO 1001").geoeffnet);
  TEST_ASSERT_TRUE(parkhaus->einfahrt("SO 1002").geoeffnet);
  for (int i = 0; i < 4; i++) {
    parkhaus->aktualisieren();
    uhr->vorspulenMs(Parkhaus::SYNC_INTERVALL_MS);
  }
  TEST_ASSERT_FALSE(parkhaus->offene()[0].sync);  // SO 1001 weiterhin nicht übermittelt
  TEST_ASSERT_TRUE(parkhaus->offene()[1].sync);   // SO 1002 trotzdem übermittelt
  std::string reihenfolge;
  for (const HttpMock::Anfrage& a : http->anfragen) {
    if (a.pfad.find("/api/einfahrt") == 0) {
      JsonObjekt b;
      std::string kz;
      json::lesen(a.body, b);
      b.text("kennzeichen", kz);
      reihenfolge += (reihenfolge.empty() ? "" : ", ") + kz;
    }
  }
  ist("POST /api/einfahrt nacheinander für: " + reihenfolge + "; SO 1001 übermittelt=nein, SO 1002 übermittelt=ja");
}

void test_C27_http_antwort_verlaengert_erreichbarkeit() {
  // 2.5: Auch eine HTTP-Antwort von Pico 1 (hier ein Fehlercode) startet die 15 s neu, nicht nur hello
  eingefahren("ZH 123456");                       // Antwort auf POST /api/einfahrt bei 0 ms
  uhr->vorspulenMs(10000);
  http->antwort("/api/status", 500, "");
  ausfahren("ZH 123456");                         // Antwort 500 bei 10 s
  uhr->vorspulenMs(10000);                        // 20 s nach dem letzten hello, 10 s nach der letzten Antwort
  bool erreichbar20 = client->erreichbar();
  TEST_ASSERT_TRUE(erreichbar20);
  uhr->vorspulenMs(5000);                         // 15 s nach der letzten Antwort
  bool erreichbar25 = client->erreichbar();
  TEST_ASSERT_FALSE(erreichbar25);
  ist(std::string("letzte Antwort bei 10 s: erreichbar bei 20 s = ") + (erreichbar20 ? "ja" : "nein") +
      ", bei 25 s = " + (erreichbar25 ? "ja" : "nein"));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_J01_json_lesen_gueltig_und_typen);
  RUN_TEST(test_J02_json_lesen_ungueltig);
  RUN_TEST(test_J03_json_text_escape_und_umlaute);
  RUN_TEST(test_C01_antwort_bezahlt);
  RUN_TEST(test_C02_antwort_offen_und_abgelaufen);
  RUN_TEST(test_C03_404_kennzeichen_unbekannt);
  RUN_TEST(test_C04_fehlercodes_400_403_500);
  RUN_TEST(test_C05_kein_gueltiges_json);
  RUN_TEST(test_C06_feld_fehlt);
  RUN_TEST(test_C07_falscher_datentyp);
  RUN_TEST(test_C08_widerspruechliche_oder_unbekannte_werte);
  RUN_TEST(test_C09_antwort_fuer_anderes_kennzeichen);
  RUN_TEST(test_C10_zusaetzliche_felder_werden_ignoriert);
  RUN_TEST(test_C11_keine_antwort_timeout);
  RUN_TEST(test_C12_bestaetigung_schranke);
  RUN_TEST(test_C13_status_anfrage_laut_spezifikation);
  RUN_TEST(test_C14_einfahrt_anfrage_mit_json_body);
  RUN_TEST(test_C15_einfahrt_ohne_bestaetigung_wird_spaeter_nachgeliefert);
  RUN_TEST(test_C16_bezahlt_schranke_oeffnet_und_ausfahrt_wird_gemeldet);
  RUN_TEST(test_C17_nicht_bezahlt_bleibt_zu_ohne_wiederholung);
  RUN_TEST(test_C18_fehlercode_der_kasse_bleibt_zu_mit_systemmeldung);
  RUN_TEST(test_C19_ungueltige_antwort_bleibt_zu_mit_systemmeldung);
  RUN_TEST(test_C20_timeout_bleibt_zu_danach_wieder_normal);
  RUN_TEST(test_C21_pico1_nicht_gemeldet_keine_anfrage);
  RUN_TEST(test_C22_kasse_kennt_fahrzeug_nicht_einfahrt_wird_nachgeliefert);
  RUN_TEST(test_C23_bezahlt_aber_schranke_nicht_bestaetigt_bleibt_offen);
  RUN_TEST(test_C24_ausfahrt_meldung_laut_spezifikation_auch_ohne_antwort);
  RUN_TEST(test_C25_reset_nur_bei_bestaetigung_erfolgreich);
  RUN_TEST(test_C26_abgelehnte_einfahrt_blockiert_andere_nicht);
  RUN_TEST(test_C27_http_antwort_verlaengert_erreichbarkeit);
  return UNITY_END();
}
