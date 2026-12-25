/*
  Parksystem M450 – Pico 2 (Schranken)
  Atieh Rostamian & Sabina Lazri

  Aufgaben:
    - US 1  Einfahrt: Kamera-Simulation (Kennzeichen eintippen), speichern, Schranke öffnen
    - US 3  Ausfahrt: Bezahlstatus bei Pico 1 abfragen, Schranke öffnen oder zu lassen, archivieren
    - US 4  Anzeige freie Plätze / «Besetzt»
    - US 5  Admin-Panel: Login, Schranken manuell öffnen, Logbuch, Reset
  Pico 2 spannt das Test-WLAN auf (Access Point, IP 192.168.42.1).
  Pico 1 (Kasse) verbindet sich damit und meldet sich regelmässig über /api/hello.

  Aufbau:
    src/logik/    Logik ohne Hardware (Parkhaus, KassenClient, JSON, Kennzeichen), automatisch getestet
    src/adapter/  produktive Implementierungen der Schnittstellen (Servo, HTTP, LittleFS, millis)
    dieser Sketch Weboberfläche und Verdrahtung der Objekte (Dependency Injection)

  Verdrahtung (siehe README):
    Servo Einfahrt  Signal -> GP8 (Pin 11), VCC -> VBUS (Pin 40), GND -> GND (Pin 8)
    Servo Ausfahrt  hängt an Pico 1 (GP8). Alternativ an Pico 2, Signal -> GP9 (Pin 12).
*/

#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>
#include <time.h>
#include "src/logik/parkhaus.h"
#include "src/adapter/pico_uhr.h"
#include "src/adapter/servo_schranke.h"
#include "src/logik/kassen_client.h"
#include "src/logik/json.h"
#include "src/adapter/pico_http.h"
#include "src/adapter/flash_speicher.h"
#include "src/adapter/textfelder.h"

// ---------- Konfiguration (Testwerte aus Testkonzept 2.5) ----------
const char* WLAN_SSID = "Parksystem-TEST";
const char* WLAN_PASSWORT = "parken2026";
const char* API_KEY = "m450-parksystem";
const char* FIRMWARE_VERSION = "1.3.2";
const int KAPAZITAET = 5;
const char* ADMIN_BENUTZER = "betreiber1";
const char* ADMIN_PASSWORT = "Park2026!";

const int PIN_SERVO_EINFAHRT = 8;  // GP8 = Pin 11
const int PIN_SERVO_AUSFAHRT = 9;  // GP9 = Pin 12
// true = der Ausfahrts-Servo hängt an Pico 1 (Aufbau laut README). Dann gilt die Ausfahrt nur als
// offen, wenn Pico 1 den Befehl bestätigt hat (F-003).
const bool AUSFAHRT_SERVO_AN_PICO1 = true;
// Schranke zu = 90° (Mitte), offen = 0°. Dreht sie falsch herum, WINKEL_OFFEN auf 180 setzen.
const int WINKEL_ZU = 90;
const int WINKEL_OFFEN = 0;
// Feste Adresse des Access Points. Je nach Version des Pico-Cores wäre der Standard 192.168.4.1 oder 192.168.42.1.
const IPAddress AP_IP(192, 168, 42, 1);
const IPAddress AP_SUBNETZ(255, 255, 255, 0);
const char* KAMERA_URL = "http://192.168.42.1/";
const uint32_t MELDUNG_DAUER_MS = 15000;  // so lange bleibt eine Meldung auf dem Display
const int MAX_SITZUNGEN = 4;
const unsigned int MIN_TOKEN_LAENGE = 16;  // kürzere Cookies können nicht von uns stammen

// ---------- Objekte (Dependency Injection) ----------
// Die Logik (Parkhaus) bekommt hier die echten Implementierungen. In den Tests bekommt sie Test Doubles.
WebServer server(80);
PicoUhr uhr;
ServoSchranke servoEinfahrt("Einfahrt", PIN_SERVO_EINFAHRT, WINKEL_ZU, WINKEL_OFFEN);
ServoSchranke servoAusfahrt("Ausfahrt", PIN_SERVO_AUSFAHRT, WINKEL_ZU, WINKEL_OFFEN);
PicoHttp http(uhr);
KassenClient kasse(http, uhr, API_KEY);
KassenSchranke kassenSchranke(kasse, &servoAusfahrt);
FlashSpeicher speicher;
FlashLogbuch logbuch(uhr);
Parkhaus parkhaus(servoEinfahrt, AUSFAHRT_SERVO_AN_PICO1 ? (Schranke&)kassenSchranke : (Schranke&)servoAusfahrt,
                  kasse, uhr, speicher, logbuch, KAPAZITAET);

// ---------- Display (Weboberfläche) ----------
struct Display {
  String text;
  String klasse;
  uint32_t seit;
  bool aktiv;
};

Display displayEin = {"", "", 0, false};
Display displayAus = {"", "", 0, false};
String sitzungen[MAX_SITZUNGEN];
int naechsteSitzung = 0;
bool fsOk = false;

const char* CSS =
  "body{font-family:system-ui,Segoe UI,sans-serif;background:#f3f4f6;color:#111;margin:0}"
  "main{max-width:760px;margin:0 auto;padding:16px}"
  "h1{font-size:1.5rem;margin:.2em 0}h2{font-size:1.15rem;margin:.2em 0 .5em}"
  "nav a{margin-right:14px}"
  ".karte{background:#fff;border-radius:10px;padding:16px;margin:12px 0;box-shadow:0 1px 3px #0003}"
  "input,button{font-size:1.05rem;padding:9px;border-radius:6px;border:1px solid #bbb}"
  "button{background:#1d4ed8;color:#fff;border:0;cursor:pointer;margin:4px 4px 4px 0}"
  ".grau{background:#6b7280}.rot{background:#b91c1c}"
  ".display{font-family:monospace;font-size:1.1rem;padding:12px;border-radius:6px;background:#111;color:#e5e7eb;margin:8px 0;min-height:1.4em}"
  ".display.ok{color:#4ade80}.display.err{color:#f87171}"
  ".anzeige{font-size:1.7rem;font-weight:bold;text-align:center;padding:14px;border-radius:8px;background:#047857;color:#fff}"
  ".anzeige.voll{background:#b91c1c}.gross{font-size:4rem;padding:40px}"
  ".offen{color:#047857}.zu{color:#b91c1c}"
  ".msg{padding:10px;border-radius:6px;background:#dbeafe}.fehler{background:#fee2e2}"
  "table{border-collapse:collapse;width:100%;font-size:.9rem}th,td{border-bottom:1px solid #ddd;padding:5px;text-align:left}"
  "footer{color:#666;font-size:.8rem;margin-top:24px}";

// ---------- Hilfsfunktionen ----------
String html(const String& s) {
  String r;
  for (unsigned int i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '&') r += "&amp;";
    else if (c == '<') r += "&lt;";
    else if (c == '>') r += "&gt;";
    else if (c == '"') r += "&quot;";
    else if (c == '\'') r += "&#39;";
    else r += c;
  }
  return r;
}

String zeitText(uint32_t epoch) {
  if (epoch == 0) return "-";
  time_t t = (time_t)epoch + (time_t)uhr.tzMinuten * 60;
  struct tm z;
  gmtime_r(&t, &z);
  char buf[32];
  snprintf(buf, sizeof(buf), "%02d.%02d.%04d %02d:%02d:%02d", z.tm_mday, z.tm_mon + 1, z.tm_year + 1900,
           z.tm_hour, z.tm_min, z.tm_sec);
  return String(buf);
}

String geld(int32_t rappen) {
  char buf[24];
  snprintf(buf, sizeof(buf), "CHF %ld.%02ld", (long)(rappen / 100), (long)(rappen % 100));
  return String(buf);
}

String anzeigeText() {
  if (parkhaus.freiePlaetze() == 0) return MSG_BESETZT;
  return "Freie Plätze: " + String(parkhaus.freiePlaetze());
}

// CSS-Klasse der Anzeige freie Plätze: rot, wenn das Parkhaus voll ist
String anzeigeKlasse(bool gross) {
  String klasse = gross ? "anzeige gross" : "anzeige";
  if (parkhaus.freiePlaetze() == 0) klasse += " voll";
  return klasse;
}

String aktuelleUhrzeitText() {
  return uhr.gueltig ? zeitText(uhr.jetzt()) : String("nicht gesetzt");
}

// ---------- Display ----------
void zeige(Display& d, const String& text, const char* klasse) {
  d.text = text;
  d.klasse = klasse;
  d.seit = millis();
  d.aktiv = true;
}

void zeige(Display& d, const Ergebnis& e) { zeige(d, ard(e.meldung), e.fehler ? "err" : "ok"); }

bool meldungAktiv(const Display& d) {
  return d.aktiv && millis() - d.seit < MELDUNG_DAUER_MS;
}

String displayText(const Display& d, bool istEinfahrt) {
  if (meldungAktiv(d)) return d.text;
  if (istEinfahrt && parkhaus.freiePlaetze() == 0) return MSG_BESETZT;
  if (istEinfahrt) return "Bitte vorfahren. Kennzeichen wird erfasst.";
  return "Bitte vorfahren. Gute Fahrt!";
}

String displayKlasse(const Display& d, bool istEinfahrt) {
  if (meldungAktiv(d)) return d.klasse;
  if (istEinfahrt && parkhaus.freiePlaetze() == 0) return "err";
  return "";
}

String schrankenText(bool offen) {
  if (offen) return "Schranke offen";
  return "Schranke geschlossen";
}

// z.B. <b id='schEin' class='offen'>Schranke offen</b>, wird von STATUS_SKRIPT jede Sekunde aktualisiert
String schrankenStatusHtml(const char* id, bool offen) {
  return "<b id='" + String(id) + "' class='" + (offen ? "offen" : "zu") + "'>" + schrankenText(offen) + "</b>";
}

// LED nur bei Änderung schalten (beim Pico W läuft die LED über den WLAN-Chip)
void ledAktualisieren() {
  static bool ledAn = false;
  bool sollAn = parkhaus.einfahrtOffen() || parkhaus.ausfahrtOffen();
  if (sollAn != ledAn) {
    digitalWrite(LED_BUILTIN, sollAn ? HIGH : LOW);
    ledAn = sollAn;
  }
}

// ---------- Admin-Login ----------
bool eingeloggt() {
  String cookie = server.header("Cookie");
  int p = cookie.indexOf("sid=");
  if (p < 0) return false;
  String token = cookie.substring(p + 4);
  int ende = token.indexOf(';');
  if (ende >= 0) token = token.substring(0, ende);
  token.trim();
  if (token.length() < MIN_TOKEN_LAENGE) return false;
  for (int i = 0; i < MAX_SITZUNGEN; i++) {
    if (sitzungen[i] == token) return true;
  }
  return false;
}

bool loginNoetig() {
  if (eingeloggt()) return false;
  server.sendHeader("Location", "/admin/login");
  server.send(302, "text/plain", "");
  return true;
}

// ---------- HTML-Bausteine ----------
String kopf(const String& titel) {
  String h = "<!DOCTYPE html><html lang='de'><head><meta charset='utf-8'>"
             "<meta name='viewport' content='width=device-width,initial-scale=1'><title>";
  h += titel;
  h += "</title><style>";
  h += CSS;
  h += "</style></head><body><main>";
  return h;
}

String navigation() {
  String h = "<nav><a href='/'>Kamera-Simulation</a><a href='/anzeige'>Anzeige</a><a href='/admin'>Admin-Panel</a>";
  if (kasse.bekannt()) {
    h += "<a href='http://" + http.ip().toString() + "/'>Kasse (Pico 1)</a>";
  }
  h += "</nav>";
  return h;
}

String fuss() {
  String h = "<footer>Pico 2 – Schranken · Firmware ";
  h += FIRMWARE_VERSION;
  h += " · Uhrzeit ";
  h += aktuelleUhrzeitText();
  h += " · Pico 1: ";
  if (kasse.erreichbar()) h += "verbunden (" + http.ip().toString() + ")";
  else h += "nicht erreichbar";
  h += "</footer>";
  if (!uhr.gueltig) {
    // Ohne Internet hat der Pico keine Uhrzeit: die Uhrzeit des Browsers übernehmen
    h += "<script>fetch('/api/settime?t='+Math.floor(Date.now()/1000)+'&tz='+(-new Date().getTimezoneOffset()))"
         ".then(function(r){return r.text()}).then(function(t){if(t=='ok')location.reload()});</script>";
  }
  h += "</main></body></html>";
  return h;
}

// Aktualisiert Anzeige, Displays und Schrankenstatus jede Sekunde
// (normale Stringliterale statt Raw-String: der .ino-Konverter hält "function" sonst für C++)
const char* STATUS_SKRIPT =
  "<script>"
  "var setze=function(id,text,klasse){var e=document.getElementById(id);if(!e)return;e.textContent=text;"
  "if(klasse!==undefined)e.className=klasse;};"
  "var aktualisiere=function(){fetch('/api/state').then(function(r){return r.json()}).then(function(s){"
  "setze('anzeige',s.voll?'Besetzt':'Freie Plätze: '+s.frei,'anzeige'+(s.voll?' voll':'')+(document.body.dataset.gross?' gross':''));"
  "setze('dispEin',s.dispEin,'display '+s.klEin);"
  "setze('dispAus',s.dispAus,'display '+s.klAus);"
  "setze('schEin',s.ein?'Schranke offen':'Schranke geschlossen',s.ein?'offen':'zu');"
  "setze('schAus',s.aus?'Schranke offen':'Schranke geschlossen',s.aus?'offen':'zu');"
  "}).catch(function(){});};"
  "setInterval(aktualisiere,1000);"
  "</script>";

void sendeSeite(const String& h) {
  server.send(200, "text/html; charset=utf-8", h);
}

void weiterleiten(const String& ziel) {
  server.sendHeader("Location", ziel);
  server.send(303, "text/plain", "");
}

String spurHtml(const char* titel, const char* aktion, const char* spur, const char* dispId, const char* schId,
                const Display& d, bool offen, bool istEinfahrt) {
  String h = "<section class='karte'><h2>";
  h += titel;
  h += "</h2><div id='";
  h += dispId;
  h += "' class='display " + displayKlasse(d, istEinfahrt) + "'>" + html(displayText(d, istEinfahrt)) + "</div>";
  h += "<p>" + schrankenStatusHtml(schId, offen) + "</p>";
  h += "<form method='post' action='";
  h += aktion;
  h += "' accept-charset='UTF-8'><input name='kz' placeholder='z.B. ZH 123456' autocomplete='off'> "
       "<button>Bestätigen</button></form>";
  h += "<form method='post' action='/hilfe?spur=";
  h += spur;
  h += "'><button class='grau'>Hilfeknopf</button></form></section>";
  return h;
}

// ---------- Seiten ----------
void seiteKamera() {
  String h = kopf("Kamera-Simulation");
  h += "<h1>Parkhaus – Kamera-Simulation</h1>";
  h += navigation();
  h += "<div class='karte'><div id='anzeige' class='" + anzeigeKlasse(false) + "'>" + anzeigeText() + "</div></div>";
  h += spurHtml("Einfahrt", "/einfahrt", "einfahrt", "dispEin", "schEin", displayEin, parkhaus.einfahrtOffen(), true);
  h += spurHtml("Ausfahrt", "/ausfahrt", "ausfahrt", "dispAus", "schAus", displayAus, parkhaus.ausfahrtOffen(), false);
  h += STATUS_SKRIPT;
  h += fuss();
  sendeSeite(h);
}

void seiteAnzeige() {
  String h = kopf("Anzeige");
  h += "<script>document.body.dataset.gross='1'</script>";
  h += navigation();
  h += "<div class='karte'><div id='anzeige' class='" + anzeigeKlasse(true) + "'>" + anzeigeText() + "</div></div>";
  h += STATUS_SKRIPT;
  h += fuss();
  sendeSeite(h);
}

void aktionEinfahrt() {
  zeige(displayEin, parkhaus.einfahrt(std_(server.arg("kz"))));
  weiterleiten("/");
}

void aktionAusfahrt() {
  zeige(displayAus, parkhaus.ausfahrt(std_(server.arg("kz"))));
  weiterleiten("/");
}

void aktionHilfe() {
  bool einfahrtSpur = server.arg("spur") == "einfahrt";
  parkhaus.hilfeknopf(einfahrtSpur);
  zeige(einfahrtSpur ? displayEin : displayAus, MSG_HILFE, "");
  weiterleiten("/");
}

// ---------- Admin-Panel ----------
void seiteLogin(const String& meldung) {
  String h = kopf("Admin-Login");
  h += "<h1>Admin-Panel – Anmeldung</h1>";
  h += navigation();
  h += "<div class='karte'>";
  if (meldung.length() > 0) h += "<p class='msg fehler'>" + html(meldung) + "</p>";
  h += "<form method='post' action='/admin/login'>"
       "<p><label>Benutzer<br><input name='benutzer' autocomplete='username'></label></p>"
       "<p><label>Passwort<br><input name='passwort' type='password' autocomplete='current-password'></label></p>"
       "<button>Anmelden</button></form></div>";
  h += fuss();
  sendeSeite(h);
}

void aktionLogin() {
  if (server.method() != HTTP_POST) {
    if (eingeloggt()) weiterleiten("/admin");
    else seiteLogin("");
    return;
  }
  if (server.arg("benutzer") == ADMIN_BENUTZER && server.arg("passwort") == ADMIN_PASSWORT) {
    String token = String(rp2040.hwrand32(), HEX) + String(rp2040.hwrand32(), HEX) + String(rp2040.hwrand32(), HEX);
    sitzungen[naechsteSitzung] = token;
    naechsteSitzung = (naechsteSitzung + 1) % MAX_SITZUNGEN;
    server.sendHeader("Set-Cookie", "sid=" + token + "; Path=/; HttpOnly; SameSite=Strict");
    weiterleiten("/admin");
    return;
  }
  Serial.println("Anmeldung fehlgeschlagen");
  seiteLogin("Anmeldung fehlgeschlagen");
}

void aktionLogout() {
  String cookie = server.header("Cookie");
  for (int i = 0; i < MAX_SITZUNGEN; i++) {
    if (sitzungen[i].length() > 0 && cookie.indexOf(sitzungen[i]) >= 0) sitzungen[i] = "";
  }
  server.sendHeader("Set-Cookie", "sid=; Path=/; Max-Age=0");
  weiterleiten("/admin/login");
}

// Rückmeldung nach einer Aktion im Admin-Panel (Parameter msg)
String adminMeldung() {
  String h;
  String msg = server.arg("msg");
  if (msg == "einfahrt") h += "<p class='msg'>Einfahrtsschranke manuell geöffnet.</p>";
  else if (msg == "ausfahrt") h += "<p class='msg'>Ausfahrtsschranke manuell geöffnet.</p>";
  else if (msg == "ausfahrt-fehler")
    h += "<p class='msg fehler'>Ausfahrtsschranke NICHT geöffnet: Die Kasse (Pico 1) antwortet nicht. "
         "Schranke vor Ort von Hand öffnen.</p>";
  else if (msg == "reset") h += "<p class='msg'>System zurückgesetzt.</p>";
  else if (msg == "reset-teilweise")
    h += "<p class='msg fehler'>System zurückgesetzt, aber die Kasse (Pico 1) war nicht erreichbar.</p>";
  return h;
}

// Freie Plätze, angemeldeter Benutzer, Uhrzeit und Verbindung zu Pico 1
String adminStatus() {
  String h;
  h += "<section class='karte'><h2>Status</h2><div id='anzeige' class='" + anzeigeKlasse(false) + "'>" + anzeigeText() + "</div>";
  h += "<p>Angemeldet als <b>" + String(ADMIN_BENUTZER) + "</b> · <a href='/admin/logout'>Abmelden</a></p>";
  h += "<p>Uhrzeit: " + aktuelleUhrzeitText() + "<br>Kasse (Pico 1): ";
  if (kasse.erreichbar()) h += "verbunden, " + http.ip().toString();
  else h += "nicht erreichbar";
  h += "</p></section>";
  return h;
}

// Knöpfe für die manuelle Öffnung (US 5)
String adminSchranken() {
  String h;
  h += "<section class='karte'><h2>Schranken manuell steuern</h2>";
  h += "<p>Einfahrt: " + schrankenStatusHtml("schEin", parkhaus.einfahrtOffen()) +
       " · Ausfahrt: " + schrankenStatusHtml("schAus", parkhaus.ausfahrtOffen()) + "</p>";
  h += "<form method='post' action='/admin/oeffnen?schranke=einfahrt' style='display:inline'>"
       "<button>Einfahrt manuell öffnen</button></form>";
  h += "<form method='post' action='/admin/oeffnen?schranke=ausfahrt' style='display:inline'>"
       "<button>Ausfahrt manuell öffnen</button></form></section>";
  return h;
}

// Tabelle der Fahrzeuge, die im Parkhaus sind
String adminOffeneParkvorgaenge() {
  String h;
  const std::vector<Parkvorgang>& offene = parkhaus.offene();
  h += "<section class='karte'><h2>Offene Parkvorgänge (" + String((int)offene.size()) + ")</h2><table>"
       "<tr><th>Kennzeichen</th><th>Einfahrt</th><th>An Kasse übermittelt</th></tr>";
  for (const Parkvorgang& p : offene) {
    h += "<tr><td>" + html(ard(p.kz)) + "</td><td>" + zeitText(p.einfahrt) + "</td><td>";
    h += p.sync ? "ja" : "nein";
    h += "</td></tr>";
  }
  h += "</table></section>";
  return h;
}

// Tabelle der abgeschlossenen Parkvorgänge, neueste zuerst
String adminArchiv() {
  String h;
  const std::vector<ArchivEintrag>& archiv = speicher.archiv();
  h += "<section class='karte'><h2>Archiv</h2><table>"
       "<tr><th>Kennzeichen</th><th>Einfahrt</th><th>Zahlung</th><th>Ausfahrt</th><th>Betrag</th></tr>";
  for (int i = (int)archiv.size() - 1; i >= 0; i--) {
    const ArchivEintrag& a = archiv[i];
    h += "<tr><td>" + html(ard(a.kz)) + "</td><td>" + zeitText(a.einfahrt) + "</td><td>" + zeitText(a.bezahlt) +
         "</td><td>" + zeitText(a.ausfahrt) + "</td><td>" + geld(a.rappen) + "</td></tr>";
  }
  h += "</table></section>";
  return h;
}

// Tabelle des Logbuchs, neueste Einträge zuerst
String adminLogbuch() {
  String h;
  const std::vector<LogEintrag>& log = logbuch.eintraege();
  h += "<section class='karte'><h2>Logbuch</h2><table><tr><th>Uhrzeit</th><th>Benutzer</th><th>Ereignis</th></tr>";
  for (int i = (int)log.size() - 1; i >= 0; i--) {
    h += "<tr><td>" + zeitText(log[i].zeit) + "</td><td>" + html(log[i].benutzer) + "</td><td>" + html(log[i].text) +
         "</td></tr>";
  }
  h += "</table></section>";
  return h;
}

// Knopf «System zurücksetzen» für die Tests
String adminReset() {
  String h;
  h += "<section class='karte'><h2>System zurücksetzen</h2>"
       "<p>Löscht alle offenen Parkvorgänge und das Archiv, setzt die Anzeige auf " + String(KAPAZITAET) +
       " freie Plätze und archiviert das Logbuch.</p>"
       "<form method='post' action='/admin/reset' onsubmit=\"return confirm('System wirklich zurücksetzen?')\">"
       "<button class='rot'>System zurücksetzen</button></form></section>";
  return h;
}

void seiteAdmin() {
  if (loginNoetig()) return;
  String h = kopf("Admin-Panel");
  h += "<h1>Admin-Panel</h1>";
  h += navigation();
  h += adminMeldung();
  h += adminStatus();
  h += adminSchranken();
  h += adminOffeneParkvorgaenge();
  h += adminArchiv();
  h += adminLogbuch();
  h += adminReset();
  h += STATUS_SKRIPT;
  h += fuss();
  sendeSeite(h);
}

void aktionManuellOeffnen() {
  if (loginNoetig()) return;
  String schranke = server.arg("schranke");
  if (schranke == "einfahrt") {
    parkhaus.einfahrtManuellOeffnen(ADMIN_BENUTZER);  // auch bei «Besetzt» (TC-09)
    weiterleiten("/admin?msg=einfahrt");
  } else if (schranke == "ausfahrt") {
    bool ok = parkhaus.ausfahrtManuellOeffnen(ADMIN_BENUTZER);
    weiterleiten(ok ? "/admin?msg=ausfahrt" : "/admin?msg=ausfahrt-fehler");
  } else {
    weiterleiten("/admin");
  }
}

void aktionReset() {
  if (loginNoetig()) return;
  if (server.method() != HTTP_POST) {
    weiterleiten("/admin");
    return;
  }
  displayEin.aktiv = false;
  displayAus.aktiv = false;
  bool kasseOk = parkhaus.zuruecksetzen(ADMIN_BENUTZER);
  weiterleiten(kasseOk ? "/admin?msg=reset" : "/admin?msg=reset-teilweise");
}

// ---------- API ----------
void apiState() {
  int frei = parkhaus.freiePlaetze();
  String j = "{\"frei\":" + String(frei);
  j += ",\"voll\":";
  j += frei == 0 ? "true" : "false";
  j += ",\"ein\":";
  j += parkhaus.einfahrtOffen() ? "true" : "false";
  j += ",\"aus\":";
  j += parkhaus.ausfahrtOffen() ? "true" : "false";
  j += ",\"dispEin\":" + ard(json::text(std_(displayText(displayEin, true))));
  j += ",\"klEin\":\"" + displayKlasse(displayEin, true) + "\"";
  j += ",\"dispAus\":" + ard(json::text(std_(displayText(displayAus, false))));
  j += ",\"klAus\":\"" + displayKlasse(displayAus, false) + "\"}";
  server.send(200, "application/json; charset=utf-8", j);
}

void apiSetTime() {
  if (uhr.gueltig) {
    server.send(200, "text/plain", "bereits");
    return;
  }
  bool ok = uhr.setzen(server.arg("t"), server.arg("tz"));
  if (ok) Serial.println("Uhrzeit vom Browser übernommen: " + zeitText(uhr.jetzt()));
  server.send(200, "text/plain", ok ? "ok" : "ungueltig");
}

// Pico 1 meldet sich: IP merken und Uhrzeit abgleichen
void apiHello() {
  if (server.method() != HTTP_GET) {
    server.sendHeader("Allow", "GET");
    server.send(405, "application/json; charset=utf-8",
                "{\"fehler\":\"methode\",\"meldung\":\"Erlaubt ist nur GET\"}");
    return;
  }
  if (server.arg("key") != API_KEY) {
    server.send(403, "application/json; charset=utf-8",
                "{\"fehler\":\"key\",\"meldung\":\"API-Key fehlt oder ist falsch\"}");
    return;
  }
  IPAddress ip = server.client().remoteIP();
  if (!kasse.bekannt() || ip != http.ip()) {
    Serial.println("Pico 1 (Kasse) gefunden: " + ip.toString());
  }
  http.setzeIp(ip);
  kasse.gemeldet();
  // Nach einem Neustart von Pico 2 die Uhrzeit von Pico 1 zurückholen
  if (!uhr.gueltig && server.arg("ok") == "1") {
    uhr.setzen(server.arg("t"), server.arg("tz"));
  }
  // Spezifikation 2.5: {"ok":true,"uhrGueltig":true,"t":1794200000,"tz":60}
  std::string a = "{\"ok\":true,\"uhrGueltig\":" + json::wahrheitswert(uhr.gueltig) +
                  ",\"t\":" + json::zahl(uhr.jetzt()) + ",\"tz\":" + json::zahl(uhr.tzMinuten) + "}";
  server.send(200, "application/json; charset=utf-8", ard(a));
}

// ---------- Setup und Loop ----------
void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("Parksystem Pico 2 (Schranken) startet");

  pinMode(LED_BUILTIN, OUTPUT);
  servoEinfahrt.begin();
  servoAusfahrt.begin();

  fsOk = LittleFS.begin();
  if (!fsOk) Serial.println("WARNUNG: LittleFS nicht verfügbar (Flash Size mit FS wählen). Daten nur im RAM.");
  speicher.begin(fsOk);
  logbuch.begin(fsOk);
  parkhaus.starten();
  Serial.printf("%d offene Parkvorgänge geladen\n", (int)parkhaus.offene().size());

  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(AP_IP, AP_IP, AP_SUBNETZ);
  WiFi.beginAP(WLAN_SSID, WLAN_PASSWORT);
  Serial.print("Access Point ");
  Serial.print(WLAN_SSID);
  Serial.println(" bereit, Kamera-Simulation unter " + String(KAMERA_URL));

  server.collectHeaders("Cookie");

  server.on("/", seiteKamera);
  server.on("/anzeige", seiteAnzeige);
  server.on("/einfahrt", HTTP_POST, aktionEinfahrt);
  server.on("/ausfahrt", HTTP_POST, aktionAusfahrt);
  server.on("/hilfe", HTTP_POST, aktionHilfe);
  server.on("/admin", seiteAdmin);
  server.on("/admin/login", aktionLogin);
  server.on("/admin/logout", aktionLogout);
  server.on("/admin/oeffnen", aktionManuellOeffnen);
  server.on("/admin/reset", aktionReset);
  server.on("/api/state", apiState);
  server.on("/api/settime", apiSetTime);
  server.on("/api/hello", apiHello);
  server.onNotFound([]() { server.send(404, "text/plain", "Nicht gefunden"); });
  server.begin();
}

// Status ausgeben, sobald ein serieller Monitor verbunden wird (die Startmeldungen sind dann schon weg)
void seriellerStatus() {
  static bool warVerbunden = false;
  bool verbunden = (bool)Serial;
  if (verbunden && !warVerbunden) {
    Serial.println("Parksystem Pico 2 (Schranken), Firmware " + String(FIRMWARE_VERSION));
    Serial.println("WLAN " + String(WLAN_SSID) + ", Kamera-Simulation unter " + String(KAMERA_URL));
    Serial.println("LittleFS: " + String(fsOk ? "ok" : "nicht verfügbar") + ", " + anzeigeText() +
                   ", Uhrzeit: " + aktuelleUhrzeitText() +
                   ", Pico 1: " + (kasse.erreichbar() ? http.ip().toString() : String("nicht erreichbar")));
  }
  warVerbunden = verbunden;
}

void loop() {
  seriellerStatus();
  server.handleClient();
  parkhaus.aktualisieren();
  ledAktualisieren();
}
