// Automatisierte Tests der Logik von Pico 1 (Kasse, Tarif, Karenzzeit), ohne Pico, Servo und WLAN.
// Start: pio test -e native   (im Ordner pico1_kasse)
// Die Namen beziehen sich auf die Testfälle im Testkonzept (TC-xx).
#include <unity.h>
#include "logik/kassenlogik.h"
#include "logik/tarif.h"
#include "../doubles/test_doubles.h"

static const uint32_t MIN = 60;

static FakeUhr* uhr;
static FakeSpeicher* speicher;
static SchrankeDummy* schranke;
static Kassenlogik* kasse;

void setUp() {
  uhr = new FakeUhr();
  speicher = new FakeSpeicher();
  schranke = new SchrankeDummy();
  kasse = new Kassenlogik(*uhr, *speicher, *schranke);
  kasse->starten();
}

void tearDown() {
  delete kasse;
  delete schranke;
  delete speicher;
  delete uhr;
}

// Einfahrt melden (wie Pico 2) und danach die Uhr vorspulen
static void parkiere(const char* kz, uint32_t sekunden) {
  kasse->einfahrtMelden(kz, uhr->jetzt());
  uhr->vorspulen(sekunden);
}

// ---------- Tarif (Testkonzept 2.5) ----------

void test_tarif_angebrochene_viertelstunden() {
  TEST_ASSERT_EQUAL_INT32(1, tarif::einheiten(0));
  TEST_ASSERT_EQUAL_INT32(1, tarif::einheiten(1));
  TEST_ASSERT_EQUAL_INT32(1, tarif::einheiten(15 * MIN));
  TEST_ASSERT_EQUAL_INT32(2, tarif::einheiten(15 * MIN + 1));
  TEST_ASSERT_EQUAL_INT32(3, tarif::einheiten(40 * MIN));
}

void test_tarif_ausfahrt_bis_ist_15_minuten_nach_zahlung() {
  uint32_t bezahlt = 1794200000UL;
  TEST_ASSERT_EQUAL_UINT32(bezahlt + 15 * MIN, tarif::ausfahrtBis(bezahlt));
  TEST_ASSERT_TRUE(tarif::inKarenz(bezahlt, tarif::ausfahrtBis(bezahlt)));
  TEST_ASSERT_FALSE(tarif::inKarenz(bezahlt, tarif::ausfahrtBis(bezahlt) + 1));
}

void test_tarif_karenzzeit_grenze() {
  uint32_t bezahlt = 1794200000UL;
  TEST_ASSERT_TRUE(tarif::inKarenz(bezahlt, bezahlt + 15 * MIN));       // 15:00 gilt noch
  TEST_ASSERT_FALSE(tarif::inKarenz(bezahlt, bezahlt + 15 * MIN + 1));  // 15:01 nicht mehr
  TEST_ASSERT_FALSE(tarif::inKarenz(0, bezahlt));                       // nie bezahlt
}

// ---------- Bezahlung (US 2) ----------

void test_TC03_40_minuten_kosten_chf_4_50_und_status_bezahlt() {
  parkiere("ZH 123456", 40 * MIN);

  TEST_ASSERT_EQUAL_INT32(450, kasse->offenerBetrag("ZH 123456"));
  TEST_ASSERT_TRUE(kasse->bezahlen("ZH 123456", 450, "Karte (simuliert)") == Zahlung::Ok);

  const Vorgang* v = kasse->finde("ZH 123456");
  TEST_ASSERT_EQUAL_UINT32(uhr->jetzt(), v->bezahltUm);
  TEST_ASSERT_EQUAL_INT32(450, v->bezahltRappen);
  TEST_ASSERT_TRUE(kasse->status("ZH 123456") == Status::Bezahlt);
  TEST_ASSERT_EQUAL_INT32(0, kasse->offenerBetrag("ZH 123456"));
}

void test_TC10_25_minuten_kosten_chf_3_00_quittungsdaten() {
  parkiere("GR 1", 25 * MIN);

  TEST_ASSERT_EQUAL_INT32(300, kasse->offenerBetrag("GR 1"));
  TEST_ASSERT_TRUE(kasse->bezahlen("GR 1", 300, "TWINT (simuliert)") == Zahlung::Ok);

  // Diese Werte zeigt die Quittung an
  const Vorgang* v = kasse->finde("GR 1");
  TEST_ASSERT_EQUAL_STRING("GR 1", v->kz.c_str());
  TEST_ASSERT_EQUAL_INT32(300, v->bezahltRappen);
  TEST_ASSERT_EQUAL_STRING("TWINT (simuliert)", v->zahlart.c_str());
  TEST_ASSERT_EQUAL_UINT32(uhr->jetzt(), v->bezahltUm);
}

void test_status_offen_vor_der_zahlung() {
  parkiere("BE 55789", 5 * MIN);
  TEST_ASSERT_TRUE(kasse->status("BE 55789") == Status::Offen);
}

void test_status_unbekannt() {
  TEST_ASSERT_TRUE(kasse->status("LU 999999") == Status::Unbekannt);
  TEST_ASSERT_EQUAL_INT32(-1, kasse->offenerBetrag("LU 999999"));
  TEST_ASSERT_TRUE(kasse->bezahlen("LU 999999", 150, "") == Zahlung::Unbekannt);
}

// ---------- Karenzzeit (US 2 / US 3) ----------

void test_TC06_nach_16_minuten_abgelaufen_und_nachzahlung() {
  parkiere("AG 987654", 10 * MIN);
  kasse->bezahlen("AG 987654", 150, "Karte (simuliert)");

  uhr->vorspulen(16 * MIN);

  TEST_ASSERT_TRUE(kasse->status("AG 987654") == Status::Abgelaufen);
  TEST_ASSERT_TRUE(kasse->offenerBetrag("AG 987654") > 0);  // Kasse verlangt wieder einen Betrag
}

void test_TC14_karenzzeit_14_30_gilt_noch() {
  parkiere("ZH 700001", 1 * MIN);
  kasse->bezahlen("ZH 700001", 150, "Karte (simuliert)");
  uhr->vorspulen(14 * MIN + 30);
  TEST_ASSERT_TRUE(kasse->status("ZH 700001") == Status::Bezahlt);
}

void test_TC14_karenzzeit_14_55_gilt_noch() {
  parkiere("ZH 700002", 1 * MIN);
  kasse->bezahlen("ZH 700002", 150, "Karte (simuliert)");
  uhr->vorspulen(14 * MIN + 55);
  TEST_ASSERT_TRUE(kasse->status("ZH 700002") == Status::Bezahlt);
}

void test_TC14_karenzzeit_genau_15_00_gilt_noch() {
  // Mit der Stoppuhr nicht prüfbar, automatisch schon: «bis und mit 15:00»
  parkiere("ZH 700001", 1 * MIN);
  kasse->bezahlen("ZH 700001", 150, "Karte (simuliert)");
  uhr->vorspulen(15 * MIN);
  TEST_ASSERT_TRUE(kasse->status("ZH 700001") == Status::Bezahlt);
  uhr->vorspulen(1);  // 15:01
  TEST_ASSERT_TRUE(kasse->status("ZH 700001") == Status::Abgelaufen);
}

void test_TC14_karenzzeit_15_10_abgelaufen() {
  parkiere("ZH 700003", 1 * MIN);
  kasse->bezahlen("ZH 700003", 150, "Karte (simuliert)");
  uhr->vorspulen(15 * MIN + 10);
  TEST_ASSERT_TRUE(kasse->status("ZH 700003") == Status::Abgelaufen);
}

void test_TC18_betrag_aendert_sich_an_der_15_minuten_grenze() {
  parkiere("SO 2001", 14 * MIN + 40);
  int32_t angezeigt = kasse->offenerBetrag("SO 2001");
  TEST_ASSERT_EQUAL_INT32(150, angezeigt);

  uhr->vorspulen(21);  // Seite offen gelassen, jetzt 15:01 seit der Einfahrt

  TEST_ASSERT_TRUE(kasse->bezahlen("SO 2001", angezeigt, "Karte (simuliert)") == Zahlung::BetragGeaendert);
  TEST_ASSERT_EQUAL_UINT32(0, kasse->finde("SO 2001")->bezahltUm);  // nichts gebucht
  TEST_ASSERT_EQUAL_INT32(300, kasse->offenerBetrag("SO 2001"));
  TEST_ASSERT_TRUE(kasse->bezahlen("SO 2001", 300, "Karte (simuliert)") == Zahlung::Ok);
}

void test_zweite_zahlung_waehrend_karenzzeit_bucht_nichts() {
  parkiere("ZH 123456", 40 * MIN);
  kasse->bezahlen("ZH 123456", 450, "Karte (simuliert)");
  TEST_ASSERT_TRUE(kasse->bezahlen("ZH 123456", 450, "Karte (simuliert)") == Zahlung::BereitsBezahlt);
  TEST_ASSERT_EQUAL_INT32(450, kasse->finde("ZH 123456")->bezahltRappen);
}

void test_ohne_uhrzeit_keine_zahlung() {
  kasse->einfahrtMelden("ZH 123456", uhr->jetzt());
  uhr->sekunden = 0;  // Uhrzeit noch nicht synchronisiert
  TEST_ASSERT_TRUE(kasse->bezahlen("ZH 123456", 150, "") == Zahlung::UhrNichtGesetzt);
  TEST_ASSERT_EQUAL_INT32(-1, kasse->offenerBetrag("ZH 123456"));
}

// ---------- Daten von Pico 2 (Schnittstelle) ----------

void test_TC11_kennzeichen_mit_sonderzeichen_wird_gefunden() {
  kasse->einfahrtMelden("sg-ÄÖ 42", uhr->jetzt());
  const Vorgang* v = kasse->finde("SG-ÄÖ 42");
  TEST_ASSERT_NOT_NULL(v);
  TEST_ASSERT_EQUAL_STRING("SG-ÄÖ 42", v->kz.c_str());
}

void test_einfahrt_mit_falschen_parametern_wird_abgelehnt() {
  TEST_ASSERT_FALSE(kasse->einfahrtMelden("", uhr->jetzt()));
  TEST_ASSERT_FALSE(kasse->einfahrtMelden("ZH 123456", 0));
  TEST_ASSERT_EQUAL_INT(0, (int)kasse->vorgaenge().size());
}

void test_ausfahrt_entfernt_parkvorgang() {
  parkiere("ZH 123456", 40 * MIN);
  kasse->ausfahrtMelden("ZH 123456");
  TEST_ASSERT_NULL(kasse->finde("ZH 123456"));
  TEST_ASSERT_EQUAL_INT(0, (int)speicher->daten.size());
}

void test_TC17_zahlungen_ueberstehen_neustart() {
  parkiere("BE 55789", 20 * MIN);
  kasse->bezahlen("BE 55789", 300, "Karte (simuliert)");

  // Neustart nachstellen: neue Kassenlogik, gleicher (Fake-)Speicher
  Kassenlogik nachNeustart(*uhr, *speicher, *schranke);
  nachNeustart.starten();

  TEST_ASSERT_TRUE(nachNeustart.status("BE 55789") == Status::Bezahlt);
  TEST_ASSERT_EQUAL_INT32(300, nachNeustart.finde("BE 55789")->bezahltRappen);
}

void test_reset_loescht_alle_parkvorgaenge() {
  parkiere("ZH 123456", MIN);
  parkiere("GR 1", MIN);
  kasse->zuruecksetzen();
  TEST_ASSERT_EQUAL_INT(0, (int)kasse->vorgaenge().size());
  TEST_ASSERT_EQUAL_INT(0, (int)speicher->daten.size());
}

void test_hoechstens_30_parkvorgaenge_aeltester_faellt_weg() {
  char kz[16];
  for (int i = 1; i <= 31; i++) {
    snprintf(kz, sizeof(kz), "ZH %d", i);
    kasse->einfahrtMelden(kz, uhr->jetzt());
  }
  TEST_ASSERT_EQUAL_INT(30, (int)kasse->vorgaenge().size());
  TEST_ASSERT_NULL(kasse->finde("ZH 1"));
  TEST_ASSERT_NOT_NULL(kasse->finde("ZH 31"));
}

// ---------- Ausfahrtsschranke an Pico 1 (US 3) ----------
// Hier ist die Schranke wichtig: eigener Aufbau mit SchrankeMock statt Dummy.

void test_ausfahrtsschranke_oeffnet_und_schliesst_nach_5_sekunden() {
  SchrankeMock mock;
  Kassenlogik k(*uhr, *speicher, mock);

  k.schrankeOeffnen();
  TEST_ASSERT_EQUAL_INT(1, mock.anzahlOeffnen);
  TEST_ASSERT_TRUE(k.schrankeOffen());

  uhr->vorspulenMs(4999);
  k.aktualisieren();
  TEST_ASSERT_EQUAL_INT(0, mock.anzahlSchliessen);

  uhr->vorspulenMs(1);
  k.aktualisieren();
  TEST_ASSERT_EQUAL_INT(1, mock.anzahlSchliessen);
  TEST_ASSERT_FALSE(k.schrankeOffen());
}


// F-006 (A07-01): Pico 2 liefert eine schon gespeicherte Einfahrt nach -> Zahlung bleibt
void test_F006_gleiche_einfahrt_nochmals_behaelt_zahlung() {
  uint32_t einfahrt = uhr->jetzt();
  kasse->einfahrtMelden("ZH 123456", einfahrt);
  uhr->vorspulen(10 * MIN);
  TEST_ASSERT_TRUE(kasse->bezahlen("ZH 123456", 150, "Karte (simuliert)") == Zahlung::Ok);
  TEST_ASSERT_TRUE(kasse->einfahrtMelden("ZH 123456", einfahrt));  // gleiche Einfahrtszeit
  TEST_ASSERT_TRUE(kasse->status("ZH 123456") == Status::Bezahlt);
  TEST_ASSERT_EQUAL_INT32(150, kasse->finde("ZH 123456")->bezahltRappen);
  TEST_ASSERT_TRUE(kasse->einfahrtMelden("ZH 123456", einfahrt + 60));  // neue Einfahrt
  TEST_ASSERT_TRUE(kasse->status("ZH 123456") == Status::Offen);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_tarif_angebrochene_viertelstunden);
  RUN_TEST(test_tarif_karenzzeit_grenze);
  RUN_TEST(test_tarif_ausfahrt_bis_ist_15_minuten_nach_zahlung);
  RUN_TEST(test_TC03_40_minuten_kosten_chf_4_50_und_status_bezahlt);
  RUN_TEST(test_TC10_25_minuten_kosten_chf_3_00_quittungsdaten);
  RUN_TEST(test_status_offen_vor_der_zahlung);
  RUN_TEST(test_status_unbekannt);
  RUN_TEST(test_TC06_nach_16_minuten_abgelaufen_und_nachzahlung);
  RUN_TEST(test_TC14_karenzzeit_14_30_gilt_noch);
  RUN_TEST(test_TC14_karenzzeit_14_55_gilt_noch);
  RUN_TEST(test_TC14_karenzzeit_genau_15_00_gilt_noch);
  RUN_TEST(test_TC14_karenzzeit_15_10_abgelaufen);
  RUN_TEST(test_TC18_betrag_aendert_sich_an_der_15_minuten_grenze);
  RUN_TEST(test_zweite_zahlung_waehrend_karenzzeit_bucht_nichts);
  RUN_TEST(test_ohne_uhrzeit_keine_zahlung);
  RUN_TEST(test_TC11_kennzeichen_mit_sonderzeichen_wird_gefunden);
  RUN_TEST(test_einfahrt_mit_falschen_parametern_wird_abgelehnt);
  RUN_TEST(test_ausfahrt_entfernt_parkvorgang);
  RUN_TEST(test_TC17_zahlungen_ueberstehen_neustart);
  RUN_TEST(test_reset_loescht_alle_parkvorgaenge);
  RUN_TEST(test_hoechstens_30_parkvorgaenge_aeltester_faellt_weg);
  RUN_TEST(test_ausfahrtsschranke_oeffnet_und_schliesst_nach_5_sekunden);
  RUN_TEST(test_F006_gleiche_einfahrt_nochmals_behaelt_zahlung);
  return UNITY_END();
}
