// Native Tests der Kassen-Schnittstelle (A07-01, Server-Seite) ohne Pico und ohne WLAN.
// KassenApi bekommt die Anfrage so, wie sie der WebServer liefert, und gibt Statuscode und JSON
// zurück. Die gleichen Fälle prüfen die Black-Box-Tests (schnittstellentest/) am echten Pico 1.
// Start: pio test -e native   (im Ordner pico1_kasse)
#include <unity.h>
#include "logik/json.h"
#include "logik/kassen_api.h"
#include "../doubles/test_doubles.h"

static const char* KEY = "m450-parksystem";

static FakeUhr* uhr;
static FakeSpeicher* speicher;
static SchrankeMock* schranke;
static Kassenlogik* kasse;
static KassenApi* api;
static std::string gestellteZeit;

void setUp() {
  uhr = new FakeUhr();
  speicher = new FakeSpeicher();
  schranke = new SchrankeMock();
  kasse = new Kassenlogik(*uhr, *speicher, *schranke);
  gestellteZeit.clear();
  api = new KassenApi(*kasse, KEY, [](const std::string& t, const std::string&) { gestellteZeit = t; });
}

void tearDown() {
  delete api;
  delete kasse;
  delete schranke;
  delete speicher;
  delete uhr;
}

static ApiAntwort get(const std::string& pfad, const char* kz, const char* key = KEY) {
  ApiAnfrage a;
  a.methode = "GET";
  a.pfad = pfad;
  a.key = key;
  if (kz) {
    a.kzVorhanden = true;
    a.kz = kz;
  }
  return api->bearbeiten(a);
}

static ApiAntwort post(const std::string& pfad, const char* body, const char* key = KEY) {
  ApiAnfrage a;
  a.methode = "POST";
  a.pfad = pfad;
  a.key = key;
  if (body) {
    a.bodyVorhanden = true;
    a.body = body;
  }
  return api->bearbeiten(a);
}

static JsonObjekt lies(const ApiAntwort& r) {
  JsonObjekt o;
  TEST_ASSERT_TRUE_MESSAGE(json::lesen(r.body, o), r.body.c_str());  // jede Antwort ist JSON
  return o;
}

static std::string text(const JsonObjekt& o, const char* feld) {
  std::string t;
  TEST_ASSERT_TRUE_MESSAGE(o.text(feld, t), feld);
  return t;
}

static void einfahrt(const char* kz) {
  std::string body = std::string("{\"kennzeichen\":\"") + kz + "\",\"einfahrt\":" + json::zahl(uhr->jetzt()) + "}";
  TEST_ASSERT_EQUAL_INT(200, post("/api/einfahrt", body.c_str()).code);
}

void test_status_offen_mit_allen_feldern_und_typen() {
  einfahrt("ZH 123456");
  ApiAntwort r = get("/api/status", "ZH 123456");
  TEST_ASSERT_EQUAL_INT(200, r.code);
  JsonObjekt o = lies(r);
  bool bezahlt = true;
  long long um = -1, rappen = -1;
  TEST_ASSERT_EQUAL_STRING("ZH 123456", text(o, "kennzeichen").c_str());
  TEST_ASSERT_EQUAL_STRING("offen", text(o, "status").c_str());
  TEST_ASSERT_TRUE(o.wahrheitswert("bezahlt", bezahlt));
  TEST_ASSERT_FALSE(bezahlt);
  TEST_ASSERT_TRUE(o.zahl("bezahltUm", um));
  TEST_ASSERT_TRUE(o.zahl("rappen", rappen));
  TEST_ASSERT_EQUAL_INT(0, (int)um);
  TEST_ASSERT_EQUAL_INT(0, (int)rappen);
}

void test_status_bezahlt_und_abgelaufen() {
  einfahrt("ZH 123456");
  uhr->vorspulen(40 * 60);
  TEST_ASSERT_TRUE(kasse->bezahlen("ZH 123456", 450, "Karte (simuliert)") == Zahlung::Ok);
  JsonObjekt o = lies(get("/api/status", "zh 123456"));  // Kleinschreibung wird normalisiert
  bool bezahlt = false;
  long long rappen = 0;
  TEST_ASSERT_EQUAL_STRING("bezahlt", text(o, "status").c_str());
  TEST_ASSERT_TRUE(o.wahrheitswert("bezahlt", bezahlt));
  TEST_ASSERT_TRUE(bezahlt);
  TEST_ASSERT_TRUE(o.zahl("rappen", rappen));
  TEST_ASSERT_EQUAL_INT(450, (int)rappen);
  uhr->vorspulen(15 * 60 + 1);
  o = lies(get("/api/status", "ZH 123456"));
  TEST_ASSERT_EQUAL_STRING("abgelaufen", text(o, "status").c_str());
  TEST_ASSERT_TRUE(o.wahrheitswert("bezahlt", bezahlt));
  TEST_ASSERT_FALSE(bezahlt);
}

void test_status_unbekannt_404() {
  ApiAntwort r = get("/api/status", "ZH 999999");
  TEST_ASSERT_EQUAL_INT(404, r.code);
  JsonObjekt o = lies(r);
  TEST_ASSERT_EQUAL_STRING("kennzeichen_unbekannt", text(o, "fehler").c_str());
  TEST_ASSERT_EQUAL_STRING("ZH 999999", text(o, "kennzeichen").c_str());
}

void test_status_parameter_fehlt_leer_ungueltig_400() {
  const char* falsch[] = {nullptr, "", "   ", "ZH", "ZH 12345678901234567", "ZH_123", "123456"};
  for (const char* kz : falsch) {
    ApiAntwort r = get("/api/status", kz);
    TEST_ASSERT_EQUAL_INT_MESSAGE(400, r.code, kz ? kz : "(fehlt)");
    TEST_ASSERT_EQUAL_STRING("parameter", text(lies(r), "fehler").c_str());
  }
}

void test_key_falsch_oder_fehlt_403_und_uhr_bleibt() {
  ApiAnfrage a;
  a.methode = "GET";
  a.pfad = "/api/status";
  a.kzVorhanden = true;
  a.kz = "ZH 1";
  a.t = "1794300000";
  a.key = "falsch";
  ApiAntwort r = api->bearbeiten(a);
  TEST_ASSERT_EQUAL_INT(403, r.code);
  TEST_ASSERT_EQUAL_STRING("key", text(lies(r), "fehler").c_str());
  TEST_ASSERT_TRUE(gestellteZeit.empty());  // ohne gültigen Key wird die Uhr nicht gestellt
  a.key = KEY;
  api->bearbeiten(a);
  TEST_ASSERT_EQUAL_STRING("1794300000", gestellteZeit.c_str());
}

void test_falsche_methode_405_mit_allow() {
  ApiAntwort r = post("/api/status", "{}");
  TEST_ASSERT_EQUAL_INT(405, r.code);
  TEST_ASSERT_EQUAL_STRING("GET", r.erlaubt.c_str());
  r = get("/api/einfahrt", "ZH 1");
  TEST_ASSERT_EQUAL_INT(405, r.code);
  TEST_ASSERT_EQUAL_STRING("POST", r.erlaubt.c_str());
  TEST_ASSERT_EQUAL_STRING("methode", text(lies(r), "fehler").c_str());
}

void test_unbekannter_pfad_404() {
  ApiAntwort r = get("/api/gibtsnicht", nullptr);
  TEST_ASSERT_EQUAL_INT(404, r.code);
  TEST_ASSERT_EQUAL_STRING("nicht_gefunden", text(lies(r), "fehler").c_str());
  TEST_ASSERT_TRUE(KassenApi::zustaendig("/api/gibtsnicht"));
  TEST_ASSERT_FALSE(KassenApi::zustaendig("/api/settime"));
  TEST_ASSERT_FALSE(KassenApi::zustaendig("/betrag"));
}

void test_einfahrt_ungueltiges_json_und_felder_400() {
  const char* falsch[] = {"kz=ZH 1&einfahrt=1794200000", "{\"kennzeichen\":\"ZH 1\"", "",
                          "{\"einfahrt\":1794200000}", "{\"kennzeichen\":123,\"einfahrt\":1794200000}",
                          "{\"kennzeichen\":\"ZH 1\"}", "{\"kennzeichen\":\"ZH 1\",\"einfahrt\":\"1794200000\"}",
                          "{\"kennzeichen\":\"ZH 1\",\"einfahrt\":0}", "{\"kennzeichen\":\"ZH 1\",\"einfahrt\":99999999999}",
                          "{\"kennzeichen\":\"<script>\",\"einfahrt\":1794200000}"};
  for (const char* b : falsch) {
    ApiAntwort r = post("/api/einfahrt", b);
    TEST_ASSERT_EQUAL_INT_MESSAGE(400, r.code, b);
  }
  TEST_ASSERT_EQUAL_INT(400, post("/api/einfahrt", nullptr).code);  // Body fehlt
  TEST_ASSERT_EQUAL_INT(0, (int)kasse->vorgaenge().size());       // nichts gespeichert
}

void test_einfahrt_zu_grosser_body_413() {
  std::string lang = "{\"kennzeichen\":\"" + std::string(600, 'A') + "\",\"einfahrt\":1794200000}";
  TEST_ASSERT_EQUAL_INT(413, post("/api/einfahrt", lang.c_str()).code);
}

void test_einfahrt_umlaute_und_escape() {
  TEST_ASSERT_EQUAL_INT(200, post("/api/einfahrt", "{\"kennzeichen\":\"sg-\\u00c4\\u00d6 42\",\"einfahrt\":1794200000}").code);
  TEST_ASSERT_NOT_NULL(kasse->finde("SG-ÄÖ 42"));
  JsonObjekt o = lies(get("/api/status", "SG-ÄÖ 42"));
  TEST_ASSERT_EQUAL_STRING("SG-ÄÖ 42", text(o, "kennzeichen").c_str());
}

void test_F004_kennzeichen_nur_erlaubte_zeichen_und_kleine_umlaute() {
  const char* falsch[] = {"ZH 1€", "ZH 1😀", "ZH é1", "ZH ß1", "1€"};
  for (const char* kz : falsch) {
    std::string b = std::string("{\"kennzeichen\":\"") + kz + "\",\"einfahrt\":1794200000}";
    TEST_ASSERT_EQUAL_INT_MESSAGE(400, post("/api/einfahrt", b.c_str()).code, kz);
  }
  TEST_ASSERT_EQUAL_INT(200, post("/api/einfahrt", "{\"kennzeichen\":\"sg-ü 1\",\"einfahrt\":1794200000}").code);
  TEST_ASSERT_EQUAL_INT(200, get("/api/status", "SG-Ü 1").code);
  TEST_ASSERT_EQUAL_INT(200, post("/api/einfahrt", "{\"kennzeichen\":\"ZH-ÄÖÜ 123456789\",\"einfahrt\":1794200000}").code);
}

void test_grosse_zahlen_bei_einfahrt() {
  // 2.2: höchstens 15 Ziffern, sonst ungültiges JSON; 4294967296 ist gültiges JSON, aber ausserhalb des Bereichs
  ApiAntwort r = post("/api/einfahrt", "{\"kennzeichen\":\"ZH 1\",\"einfahrt\":1234567890123456}");
  TEST_ASSERT_EQUAL_INT(400, r.code);
  TEST_ASSERT_EQUAL_STRING("json", text(lies(r), "fehler").c_str());
  r = post("/api/einfahrt", "{\"kennzeichen\":\"ZH 1\",\"einfahrt\":4294967296}");
  TEST_ASSERT_EQUAL_INT(400, r.code);
  TEST_ASSERT_EQUAL_STRING("parameter", text(lies(r), "fehler").c_str());
}

void test_ausfahrt_reset_schranke() {
  einfahrt("ZH 123456");
  TEST_ASSERT_EQUAL_INT(200, post("/api/ausfahrt", "{\"kennzeichen\":\"ZH 123456\"}").code);
  TEST_ASSERT_EQUAL_INT(404, post("/api/ausfahrt", "{\"kennzeichen\":\"ZH 123456\"}").code);  // schon weg
  einfahrt("GR 1");
  TEST_ASSERT_EQUAL_INT(200, post("/api/reset", nullptr).code);
  TEST_ASSERT_EQUAL_INT(0, (int)kasse->vorgaenge().size());
  ApiAntwort r = post("/api/schranke", nullptr);
  TEST_ASSERT_EQUAL_INT(200, r.code);
  bool ok = false;
  TEST_ASSERT_TRUE(lies(r).wahrheitswert("ok", ok));
  TEST_ASSERT_TRUE(ok);
  TEST_ASSERT_EQUAL_INT(1, schranke->anzahlOeffnen);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_status_offen_mit_allen_feldern_und_typen);
  RUN_TEST(test_status_bezahlt_und_abgelaufen);
  RUN_TEST(test_status_unbekannt_404);
  RUN_TEST(test_status_parameter_fehlt_leer_ungueltig_400);
  RUN_TEST(test_key_falsch_oder_fehlt_403_und_uhr_bleibt);
  RUN_TEST(test_falsche_methode_405_mit_allow);
  RUN_TEST(test_unbekannter_pfad_404);
  RUN_TEST(test_einfahrt_ungueltiges_json_und_felder_400);
  RUN_TEST(test_einfahrt_zu_grosser_body_413);
  RUN_TEST(test_einfahrt_umlaute_und_escape);
  RUN_TEST(test_F004_kennzeichen_nur_erlaubte_zeichen_und_kleine_umlaute);
  RUN_TEST(test_grosse_zahlen_bei_einfahrt);
  RUN_TEST(test_ausfahrt_reset_schranke);
  return UNITY_END();
}
