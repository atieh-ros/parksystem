// Automatisierte Tests der Logik von Pico 2 (Parkhaus), ohne Pico, Servo und WLAN.
// Start: pio test -e native   (im Ordner pico2_schranken)
// Die Namen beziehen sich auf die Testfälle im Testkonzept (TC-xx).
#include <unity.h>
#include "logik/parkhaus.h"
#include "logik/kennzeichen.h"
#include "../doubles/test_doubles.h"

static SchrankeMock* ein;
static SchrankeMock* aus;
static FakeUhr* uhr;
static FakeSpeicher* speicher;
static LogbuchMock* logbuch;
static KasseStub* kasse;
static Parkhaus* parkhaus;


void setUp() {
  ein = new SchrankeMock();
  aus = new SchrankeMock();
  uhr = new FakeUhr();
  speicher = new FakeSpeicher();
  logbuch = new LogbuchMock();
  kasse = new KasseStub();
  parkhaus = new Parkhaus(*ein, *aus, *kasse, *uhr, *speicher, *logbuch, 5);
  parkhaus->starten();
}

void tearDown() {
  delete parkhaus;
  delete kasse;
  delete logbuch;
  delete speicher;
  delete uhr;
  delete aus;
  delete ein;
}

static void fuelle(int anzahl) {
  const char* kz[] = {"SO 1001", "SO 1002", "SO 1003", "SO 1004", "SO 1005"};
  for (int i = 0; i < anzahl; i++) parkhaus->einfahrt(kz[i]);
}

// ---------- Kennzeichen (US 1) ----------

void test_kennzeichen_wird_normalisiert() {
  TEST_ASSERT_EQUAL_STRING("ZH 123456", normalisiereKennzeichen("  zh   123456 ").c_str());
  TEST_ASSERT_EQUAL_STRING("SG-ÄÖ 42", normalisiereKennzeichen("sg-ÄÖ 42").c_str());
  TEST_ASSERT_EQUAL_STRING("SG-ÄÖÜ 1", normalisiereKennzeichen("sg-äöü 1").c_str());  // F-004
}

void test_kennzeichen_gueltig_und_ungueltig() {
  TEST_ASSERT_TRUE(kennzeichenGueltig("ZH 123456"));
  TEST_ASSERT_TRUE(kennzeichenGueltig("GR 1"));
  TEST_ASSERT_TRUE(kennzeichenGueltig("SG-ÄÖ 42"));
  TEST_ASSERT_FALSE(kennzeichenGueltig(""));
  TEST_ASSERT_FALSE(kennzeichenGueltig("???"));
  TEST_ASSERT_FALSE(kennzeichenGueltig("ZH"));       // keine Ziffer
  TEST_ASSERT_FALSE(kennzeichenGueltig("123456"));   // kein Buchstabe
  TEST_ASSERT_FALSE(kennzeichenGueltig("ZH 12345678901234"));  // 17 Zeichen
  // F-004: Länge in Zeichen, nur Ä, Ö, Ü ausserhalb von ASCII
  TEST_ASSERT_TRUE(kennzeichenGueltig("ZH-ÄÖÜ 123456789"));    // 16 Zeichen, 19 Bytes
  TEST_ASSERT_FALSE(kennzeichenGueltig("ZH-ÄÖÜ 1234567890"));  // 17 Zeichen
  TEST_ASSERT_FALSE(kennzeichenGueltig("ZH 1€"));
  TEST_ASSERT_FALSE(kennzeichenGueltig("ZH 1😀"));
  TEST_ASSERT_FALSE(kennzeichenGueltig("ZH é1"));
  TEST_ASSERT_FALSE(kennzeichenGueltig("ZH ß1"));
  TEST_ASSERT_FALSE(kennzeichenGueltig("1€"));
}

// ---------- Einfahrt (US 1, US 4) ----------
// Die Kasse spielt bei der Einfahrt keine Rolle: eigener Aufbau mit KasseDummy.

void test_TC01_einfahrt_gueltig_oeffnet_und_speichert() {
  KasseDummy dummy;
  Parkhaus p(*ein, *aus, dummy, *uhr, *speicher, *logbuch, 5);

  Ergebnis e = p.einfahrt("ZH 123456");

  TEST_ASSERT_TRUE(e.geoeffnet);
  TEST_ASSERT_EQUAL_INT(1, ein->anzahlOeffnen);
  TEST_ASSERT_EQUAL_INT(0, aus->anzahlOeffnen);
  TEST_ASSERT_EQUAL_INT(1, (int)speicher->offene.size());
  TEST_ASSERT_EQUAL_STRING("ZH 123456", speicher->offene[0].kz.c_str());
  TEST_ASSERT_EQUAL_UINT32(uhr->jetzt(), speicher->offene[0].einfahrt);
  TEST_ASSERT_EQUAL_INT(4, p.freiePlaetze());
}

void test_TC02_einfahrt_leer_und_unlesbar_bleibt_zu() {
  KasseDummy dummy;
  Parkhaus p(*ein, *aus, dummy, *uhr, *speicher, *logbuch, 5);

  Ergebnis leer = p.einfahrt("");
  Ergebnis fragezeichen = p.einfahrt("???");

  TEST_ASSERT_FALSE(leer.geoeffnet);
  TEST_ASSERT_EQUAL_STRING(MSG_UNLESBAR, leer.meldung.c_str());
  TEST_ASSERT_EQUAL_STRING(MSG_UNLESBAR, fragezeichen.meldung.c_str());
  TEST_ASSERT_EQUAL_INT(0, ein->anzahlOeffnen);
  TEST_ASSERT_EQUAL_INT(5, p.freiePlaetze());
}

void test_TC08_parkhaus_voll_kein_sechstes_fahrzeug() {
  KasseDummy dummy;
  Parkhaus p(*ein, *aus, dummy, *uhr, *speicher, *logbuch, 5);
  const char* kz[] = {"SO 1001", "SO 1002", "SO 1003", "SO 1004", "SO 1005"};
  for (const char* k : kz) p.einfahrt(k);
  TEST_ASSERT_EQUAL_INT(0, p.freiePlaetze());

  Ergebnis e = p.einfahrt("TI 4567");

  TEST_ASSERT_FALSE(e.geoeffnet);
  TEST_ASSERT_EQUAL_STRING(MSG_BESETZT, e.meldung.c_str());
  TEST_ASSERT_EQUAL_INT(5, ein->anzahlOeffnen);  // nur die ersten fünf
  TEST_ASSERT_EQUAL_INT(5, (int)speicher->offene.size());
}

void test_TC11_kennzeichen_mit_sonderzeichen() {
  KasseDummy dummy;
  Parkhaus p(*ein, *aus, dummy, *uhr, *speicher, *logbuch, 5);

  Ergebnis e = p.einfahrt("sg-ÄÖ 42");

  TEST_ASSERT_TRUE(e.geoeffnet);
  TEST_ASSERT_EQUAL_STRING("SG-ÄÖ 42", speicher->offene[0].kz.c_str());
}

void test_doppelte_einfahrt_wird_abgelehnt() {
  parkhaus->einfahrt("ZH 123456");
  Ergebnis e = parkhaus->einfahrt("zh 123456");
  TEST_ASSERT_FALSE(e.geoeffnet);
  TEST_ASSERT_EQUAL_INT(1, ein->anzahlOeffnen);
  TEST_ASSERT_EQUAL_INT(4, parkhaus->freiePlaetze());
}

void test_einfahrt_ohne_uhrzeit_bleibt_zu() {
  uhr->sekunden = 0;  // Uhrzeit noch nicht vom Browser gesetzt
  Ergebnis e = parkhaus->einfahrt("ZH 123456");
  TEST_ASSERT_FALSE(e.geoeffnet);
  TEST_ASSERT_EQUAL_INT(0, ein->anzahlOeffnen);
}

// ---------- Ausfahrt (US 3) ----------

void test_TC04_ausfahrt_bezahlt_oeffnet_und_archiviert() {
  // Hier soll auch geprüft werden, dass die Ausfahrt an Pico 1 gemeldet wird: KasseMock
  KasseMock mock;
  Parkhaus p(*ein, *aus, mock, *uhr, *speicher, *logbuch, 5);
  p.einfahrt("ZH 123456");
  uint32_t einfahrt = uhr->jetzt();
  uhr->vorspulen(40 * 60);
  mock.antwort = {Bezahlstatus::Bezahlt, uhr->jetzt() - 60, 450};

  Ergebnis e = p.ausfahrt("ZH 123456");

  TEST_ASSERT_TRUE(e.geoeffnet);
  TEST_ASSERT_EQUAL_INT(1, aus->anzahlOeffnen);
  TEST_ASSERT_EQUAL_INT(0, (int)speicher->offene.size());
  TEST_ASSERT_EQUAL_INT(1, (int)speicher->archiv.size());
  TEST_ASSERT_EQUAL_STRING("ZH 123456", speicher->archiv[0].kz.c_str());
  TEST_ASSERT_EQUAL_UINT32(einfahrt, speicher->archiv[0].einfahrt);
  TEST_ASSERT_EQUAL_UINT32(uhr->jetzt() - 60, speicher->archiv[0].bezahlt);
  TEST_ASSERT_EQUAL_UINT32(uhr->jetzt(), speicher->archiv[0].ausfahrt);
  TEST_ASSERT_EQUAL_INT32(450, speicher->archiv[0].rappen);
  TEST_ASSERT_EQUAL_INT(5, p.freiePlaetze());
  TEST_ASSERT_EQUAL_INT(1, (int)mock.gemeldeteAusfahrten.size());
  TEST_ASSERT_EQUAL_STRING("ZH 123456", mock.gemeldeteAusfahrten[0].c_str());
}

void test_TC05_ausfahrt_ohne_bezahlung_bleibt_zu() {
  parkhaus->einfahrt("BE 55789");
  kasse->antwort = {Bezahlstatus::Offen, 0, 0};

  Ergebnis e = parkhaus->ausfahrt("BE 55789");

  TEST_ASSERT_FALSE(e.geoeffnet);
  TEST_ASSERT_EQUAL_STRING(MSG_NICHT_BEZAHLT, e.meldung.c_str());
  TEST_ASSERT_EQUAL_INT(0, aus->anzahlOeffnen);
  TEST_ASSERT_EQUAL_INT(1, (int)parkhaus->offene().size());  // Parkvorgang bleibt offen
}

void test_TC06_ausfahrt_karenzzeit_abgelaufen_bleibt_zu() {
  parkhaus->einfahrt("AG 987654");
  kasse->antwort = {Bezahlstatus::Abgelaufen, uhr->jetzt(), 150};

  Ergebnis e = parkhaus->ausfahrt("AG 987654");

  TEST_ASSERT_FALSE(e.geoeffnet);
  TEST_ASSERT_EQUAL_STRING(MSG_NICHT_BEZAHLT, e.meldung.c_str());
  TEST_ASSERT_EQUAL_INT(0, aus->anzahlOeffnen);
  TEST_ASSERT_EQUAL_INT(0, (int)speicher->archiv.size());
}

void test_TC07_fallback_stufe1_leer_dann_von_hand() {
  parkhaus->einfahrt("ZH 123456");

  Ergebnis leer = parkhaus->ausfahrt("");
  TEST_ASSERT_FALSE(leer.geoeffnet);
  TEST_ASSERT_EQUAL_STRING(MSG_UNLESBAR, leer.meldung.c_str());
  TEST_ASSERT_EQUAL_INT(0, aus->anzahlOeffnen);

  Ergebnis vonHand = parkhaus->ausfahrt("ZH 123456");
  TEST_ASSERT_TRUE(vonHand.geoeffnet);
  TEST_ASSERT_EQUAL_INT(1, aus->anzahlOeffnen);
}

void test_TC07_fallback_stufe2_manuelle_oeffnung_mit_logbuch() {
  Ergebnis e = parkhaus->ausfahrt("LU 999999");  // nie eingefahren
  TEST_ASSERT_FALSE(e.geoeffnet);
  TEST_ASSERT_EQUAL_STRING(MSG_UNLESBAR, e.meldung.c_str());

  TEST_ASSERT_TRUE(parkhaus->ausfahrtManuellOeffnen("betreiber1"));

  TEST_ASSERT_EQUAL_INT(1, aus->anzahlOeffnen);
  TEST_ASSERT_TRUE(parkhaus->ausfahrtOffen());
  TEST_ASSERT_EQUAL_INT(1, (int)logbuch->eintraege.size());
  TEST_ASSERT_EQUAL_STRING("betreiber1", logbuch->eintraege[0].benutzer.c_str());
  TEST_ASSERT_EQUAL_STRING("manuelle Öffnung Ausfahrt", logbuch->eintraege[0].text.c_str());
}

void test_TC09_notfall_oeffnung_einfahrt_bei_besetzt() {
  fuelle(5);
  TEST_ASSERT_EQUAL_INT(0, parkhaus->freiePlaetze());

  TEST_ASSERT_TRUE(parkhaus->einfahrtManuellOeffnen("betreiber1"));

  TEST_ASSERT_EQUAL_INT(6, ein->anzahlOeffnen);  // 5 Einfahrten + Notfall
  TEST_ASSERT_EQUAL_STRING("manuelle Öffnung Einfahrt", logbuch->eintraege.back().text.c_str());
  TEST_ASSERT_EQUAL_STRING("betreiber1", logbuch->eintraege.back().benutzer.c_str());
  TEST_ASSERT_EQUAL_INT(0, parkhaus->freiePlaetze());  // Rettungsfahrzeug zählt nicht
}

void test_TC12_ausfahrt_und_einfahrt_kurz_hintereinander() {
  parkhaus->einfahrt("ZH 123456");
  int freiVorher = parkhaus->freiePlaetze();

  Ergebnis raus = parkhaus->ausfahrt("ZH 123456");
  Ergebnis rein = parkhaus->einfahrt("BE 55789");

  TEST_ASSERT_TRUE(raus.geoeffnet);
  TEST_ASSERT_TRUE(rein.geoeffnet);
  TEST_ASSERT_EQUAL_STRING("ZH 123456", speicher->archiv[0].kz.c_str());
  TEST_ASSERT_EQUAL_STRING("BE 55789", parkhaus->offene()[0].kz.c_str());
  TEST_ASSERT_EQUAL_INT(freiVorher, parkhaus->freiePlaetze());
}

void test_TC13_kasse_nicht_erreichbar_bleibt_zu_danach_wieder_ok() {
  parkhaus->einfahrt("AG 987654");
  kasse->online = false;

  Ergebnis waehrend = parkhaus->ausfahrt("AG 987654");
  TEST_ASSERT_FALSE(waehrend.geoeffnet);
  TEST_ASSERT_EQUAL_STRING(MSG_SYSTEM_AUS, waehrend.meldung.c_str());
  TEST_ASSERT_EQUAL_INT(0, aus->anzahlOeffnen);
  TEST_ASSERT_EQUAL_INT(1, (int)parkhaus->offene().size());

  kasse->online = true;
  Ergebnis danach = parkhaus->ausfahrt("AG 987654");
  TEST_ASSERT_TRUE(danach.geoeffnet);
}

void test_TC16_freie_plaetze_werden_gezaehlt() {
  parkhaus->einfahrt("SO 1001");
  TEST_ASSERT_EQUAL_INT(4, parkhaus->freiePlaetze());
  parkhaus->einfahrt("SO 1002");
  TEST_ASSERT_EQUAL_INT(3, parkhaus->freiePlaetze());
  parkhaus->einfahrt("SO 1003");
  TEST_ASSERT_EQUAL_INT(2, parkhaus->freiePlaetze());

  kasse->antwort = {Bezahlstatus::Bezahlt, uhr->jetzt(), 150};
  parkhaus->ausfahrt("SO 1001");
  TEST_ASSERT_EQUAL_INT(3, parkhaus->freiePlaetze());

  kasse->antwort = {Bezahlstatus::Offen, 0, 0};
  parkhaus->ausfahrt("SO 1002");
  TEST_ASSERT_EQUAL_INT(3, parkhaus->freiePlaetze());
}

void test_TC17_offene_parkvorgaenge_ueberstehen_neustart() {
  parkhaus->einfahrt("BE 55789");
  parkhaus->einfahrt("TI 4567");

  // Neustart nachstellen: neues Parkhaus-Objekt, gleicher (Fake-)Speicher
  SchrankeMock ein2, aus2;
  Parkhaus nachNeustart(ein2, aus2, *kasse, *uhr, *speicher, *logbuch, 5);
  nachNeustart.starten();

  TEST_ASSERT_EQUAL_INT(2, (int)nachNeustart.offene().size());
  TEST_ASSERT_EQUAL_STRING("BE 55789", nachNeustart.offene()[0].kz.c_str());
  TEST_ASSERT_EQUAL_INT(3, nachNeustart.freiePlaetze());
  TEST_ASSERT_TRUE(nachNeustart.ausfahrt("BE 55789").geoeffnet);
}

void test_TC19_ausfahrt_manuell_kasse_aus_meldet_keine_oeffnung() {
  aus->bestaetigt = false;  // Pico 1 ohne Strom: Befehl wird nicht bestätigt

  bool ok = parkhaus->ausfahrtManuellOeffnen("betreiber1");

  TEST_ASSERT_FALSE(ok);
  TEST_ASSERT_FALSE(parkhaus->ausfahrtOffen());
  TEST_ASSERT_EQUAL_STRING("manuelle Öffnung Ausfahrt fehlgeschlagen (Kasse nicht erreichbar)",
                           logbuch->eintraege.back().text.c_str());
}

void test_F003_bezahlt_aber_schranke_nicht_bestaetigt_bleibt_offen() {
  parkhaus->einfahrt("ZH 123456");
  aus->bestaetigt = false;

  Ergebnis e = parkhaus->ausfahrt("ZH 123456");

  TEST_ASSERT_FALSE(e.geoeffnet);
  TEST_ASSERT_EQUAL_STRING(MSG_SYSTEM_AUS, e.meldung.c_str());
  TEST_ASSERT_EQUAL_INT(1, (int)parkhaus->offene().size());  // nicht archiviert
  TEST_ASSERT_EQUAL_INT(0, (int)speicher->archiv.size());
}

// ---------- Schranken schliessen automatisch (US 1, US 3) ----------

void test_schranken_schliessen_nach_5_sekunden() {
  parkhaus->einfahrt("ZH 123456");
  TEST_ASSERT_TRUE(parkhaus->einfahrtOffen());

  uhr->vorspulenMs(4999);
  parkhaus->aktualisieren();
  TEST_ASSERT_EQUAL_INT(0, ein->anzahlSchliessen);
  TEST_ASSERT_TRUE(parkhaus->einfahrtOffen());

  uhr->vorspulenMs(1);
  parkhaus->aktualisieren();
  TEST_ASSERT_EQUAL_INT(1, ein->anzahlSchliessen);
  TEST_ASSERT_FALSE(parkhaus->einfahrtOffen());

  parkhaus->aktualisieren();
  TEST_ASSERT_EQUAL_INT(1, ein->anzahlSchliessen);  // nicht ein zweites Mal
}

// ---------- Schnittstelle zu Pico 1 ----------

void test_einfahrt_wird_an_kasse_gemeldet() {
  KasseMock mock;
  Parkhaus p(*ein, *aus, mock, *uhr, *speicher, *logbuch, 5);
  p.einfahrt("ZH 123456");
  p.aktualisieren();

  TEST_ASSERT_EQUAL_INT(1, (int)mock.gemeldeteEinfahrten.size());
  TEST_ASSERT_EQUAL_STRING("ZH 123456", mock.gemeldeteEinfahrten[0].c_str());
  TEST_ASSERT_TRUE(p.offene()[0].sync);
}

void test_einfahrt_wird_nach_wlan_unterbruch_nachgeliefert() {
  KasseMock mock;
  Parkhaus p(*ein, *aus, mock, *uhr, *speicher, *logbuch, 5);
  mock.online = false;
  p.einfahrt("ZH 123456");
  p.aktualisieren();
  TEST_ASSERT_EQUAL_INT(0, (int)mock.gemeldeteEinfahrten.size());
  TEST_ASSERT_FALSE(p.offene()[0].sync);

  mock.online = true;
  uhr->vorspulenMs(Parkhaus::SYNC_INTERVALL_MS);
  p.aktualisieren();
  TEST_ASSERT_EQUAL_INT(1, (int)mock.gemeldeteEinfahrten.size());
  TEST_ASSERT_TRUE(p.offene()[0].sync);
}

void test_reset_leert_alles_und_meldet_kasse() {
  fuelle(3);
  bool kasseOk = parkhaus->zuruecksetzen("betreiber1");
  TEST_ASSERT_TRUE(kasseOk);
  TEST_ASSERT_EQUAL_INT(5, parkhaus->freiePlaetze());
  TEST_ASSERT_EQUAL_INT(0, (int)speicher->offene.size());
  TEST_ASSERT_EQUAL_STRING("System zurückgesetzt", logbuch->eintraege.back().text.c_str());
}

void test_hilfeknopf_wird_protokolliert() {
  parkhaus->hilfeknopf(true);
  TEST_ASSERT_EQUAL_STRING("Gast", logbuch->eintraege[0].benutzer.c_str());
  TEST_ASSERT_EQUAL_STRING("Hilfeknopf gedrückt (Einfahrt)", logbuch->eintraege[0].text.c_str());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_kennzeichen_wird_normalisiert);
  RUN_TEST(test_kennzeichen_gueltig_und_ungueltig);
  RUN_TEST(test_TC01_einfahrt_gueltig_oeffnet_und_speichert);
  RUN_TEST(test_TC02_einfahrt_leer_und_unlesbar_bleibt_zu);
  RUN_TEST(test_TC08_parkhaus_voll_kein_sechstes_fahrzeug);
  RUN_TEST(test_TC11_kennzeichen_mit_sonderzeichen);
  RUN_TEST(test_doppelte_einfahrt_wird_abgelehnt);
  RUN_TEST(test_einfahrt_ohne_uhrzeit_bleibt_zu);
  RUN_TEST(test_TC04_ausfahrt_bezahlt_oeffnet_und_archiviert);
  RUN_TEST(test_TC05_ausfahrt_ohne_bezahlung_bleibt_zu);
  RUN_TEST(test_TC06_ausfahrt_karenzzeit_abgelaufen_bleibt_zu);
  RUN_TEST(test_TC07_fallback_stufe1_leer_dann_von_hand);
  RUN_TEST(test_TC07_fallback_stufe2_manuelle_oeffnung_mit_logbuch);
  RUN_TEST(test_TC09_notfall_oeffnung_einfahrt_bei_besetzt);
  RUN_TEST(test_TC12_ausfahrt_und_einfahrt_kurz_hintereinander);
  RUN_TEST(test_TC13_kasse_nicht_erreichbar_bleibt_zu_danach_wieder_ok);
  RUN_TEST(test_TC16_freie_plaetze_werden_gezaehlt);
  RUN_TEST(test_TC17_offene_parkvorgaenge_ueberstehen_neustart);
  RUN_TEST(test_TC19_ausfahrt_manuell_kasse_aus_meldet_keine_oeffnung);
  RUN_TEST(test_F003_bezahlt_aber_schranke_nicht_bestaetigt_bleibt_offen);
  RUN_TEST(test_schranken_schliessen_nach_5_sekunden);
  RUN_TEST(test_einfahrt_wird_an_kasse_gemeldet);
  RUN_TEST(test_einfahrt_wird_nach_wlan_unterbruch_nachgeliefert);
  RUN_TEST(test_reset_leert_alles_und_meldet_kasse);
  RUN_TEST(test_hilfeknopf_wird_protokolliert);
  return UNITY_END();
}
