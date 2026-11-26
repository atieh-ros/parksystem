/*
  Parksystem M450 – Pico 1 (Kasse)
  Atieh Rostamian & Sabina Lazri

  Aufgaben (US 2):
    - Kassen-Weboberfläche: Kennzeichen eingeben, Betrag anzeigen, bezahlen (simuliert)
    - Tarif CHF 1.50 pro angebrochene 15 Minuten, Karenzzeit 15 Minuten
    - Quittung optional
  Schnittstelle zu Pico 2 (Schranken):
    - Pico 2 meldet jede Einfahrt        GET /api/einfahrt?kz=..&einfahrt=..
    - Pico 2 fragt bei der Ausfahrt      GET /api/status?kz=..
    - Pico 2 meldet die Ausfahrt         GET /api/ausfahrt?kz=..
    - Reset aus dem Admin-Panel          GET /api/reset
    - Ausfahrtsschranke öffnen           GET /api/schranke
  Der Servo der Ausfahrtsschranke hängt an Pico 1 (Signal GP8 = Pin 11).
  Pico 1 entscheidet nicht selbst, wann er öffnet: das macht Pico 2.
  Pico 1 verbindet sich mit dem WLAN, das Pico 2 aufspannt, und meldet sich
  alle 5 Sekunden bei Pico 2 (/api/hello). Dabei wird die Uhrzeit abgeglichen.

  Aufbau (Branch testdoubles):
    src/logik/    Logik ohne Hardware (Kassenlogik, Tarif, Kennzeichen, Schnittstellen), automatisch getestet
    src/adapter/  produktive Implementierungen der Schnittstellen (Servo, LittleFS, millis)
    dieser Sketch Weboberfläche, WLAN und Verdrahtung der Objekte (Dependency Injection)
*/

#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <time.h>
#include "src/logik/kassenlogik.h"
#include "src/logik/kennzeichen.h"
#include "src/logik/tarif.h"
#include "src/adapter/pico_uhr.h"
#include "src/adapter/servo_schranke.h"
#include "src/adapter/flash_speicher.h"
#include "src/adapter/textfelder.h"

// ---------- Konfiguration ----------
const char* WLAN_SSID = "Parksystem-TEST";
const char* WLAN_PASSWORT = "parken2026";
const char* API_KEY = "m450-parksystem";
const char* PICO2_ADRESSE = "192.168.42.1";  // Standard-IP des Access Points von Pico 2
// Feste IP für die Kasse (F-001, Testkonzept 3.1: feste IP-Adressen im Test-WLAN)
const IPAddress KASSE_IP(192, 168, 42, 2);
const IPAddress GATEWAY_IP(192, 168, 42, 1);
const IPAddress SUBNETZ(255, 255, 255, 0);
const char* FIRMWARE_VERSION = "1.2.0";
const uint32_t HELLO_INTERVALL_MS = 5000;
const uint32_t WLAN_NEUVERSUCH_MS = 10000;
const uint16_t HTTP_TIMEOUT_MS = 1500;
const int PIN_SERVO_AUSFAHRT = 8;  // GP8 = Pin 11
// Schranke zu = 90° (Mitte), offen = 0°. Dreht sie falsch herum, WINKEL_OFFEN auf 180 setzen.
const int WINKEL_ZU = 90;
const int WINKEL_OFFEN = 0;

// ---------- Objekte (Dependency Injection) ----------
// Die Logik (Kassenlogik) bekommt hier die echten Implementierungen. In den Tests bekommt sie Test Doubles.
WebServer server(80);
PicoUhr uhr;
ServoSchranke servoAusfahrt("Ausfahrt", PIN_SERVO_AUSFAHRT, WINKEL_ZU, WINKEL_OFFEN);
FlashSpeicher speicher;
Kassenlogik kasse(uhr, speicher, servoAusfahrt);

bool fsOk = false;
bool pico2Online = false;
uint32_t letzterHello = 0;
bool helloGesendet = false;
uint32_t letzterWlanVersuch = 0;
bool wlanWarVerbunden = false;

const char* CSS =
  "body{font-family:system-ui,Segoe UI,sans-serif;background:#f3f4f6;color:#111;margin:0}"
  "main{max-width:640px;margin:0 auto;padding:16px}"
  "h1{font-size:1.5rem;margin:.2em 0}"
  ".karte{background:#fff;border-radius:10px;padding:16px;margin:12px 0;box-shadow:0 1px 3px #0003}"
  "input,button{font-size:1.1rem;padding:10px;border-radius:6px;border:1px solid #bbb}"
  "input{width:60%}"
  "button,.knopf{background:#1d4ed8;color:#fff;border:0;cursor:pointer;text-decoration:none;display:inline-block;padding:10px 16px;border-radius:6px;margin:4px 4px 4px 0}"
  ".grau{background:#6b7280}.gruen{background:#047857}"
  ".betrag{font-size:2rem;font-weight:bold}"
  ".msg{padding:10px;border-radius:6px;background:#dbeafe}.fehler{background:#fee2e2}.ok{background:#d1fae5}"
  "table{border-collapse:collapse;width:100%}td{padding:4px 0}td:first-child{color:#555;width:45%}"
  ".quittung{font-family:monospace;border:1px dashed #555;padding:16px;background:#fffef5}"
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

String urlEncode(const String& s) {
  const char* hex = "0123456789ABCDEF";
  String r;
  for (unsigned int i = 0; i < s.length(); i++) {
    uint8_t c = (uint8_t)s[i];
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      r += (char)c;
    } else {
      r += '%';
      r += hex[c >> 4];
      r += hex[c & 15];
    }
  }
  return r;
}

// Unix-Zeit in die lokale Uhrzeit des Browsers umrechnen
struct tm lokaleZeit(uint32_t epoch) {
  time_t t = (time_t)epoch + (time_t)uhr.tzMinuten * 60;
  struct tm z;
  gmtime_r(&t, &z);
  return z;
}

// z.B. 14.11.2026 21:55:03
String datumUhrzeitText(uint32_t epoch) {
  if (epoch == 0) return "-";
  struct tm z = lokaleZeit(epoch);
  char buf[32];
  snprintf(buf, sizeof(buf), "%02d.%02d.%04d %02d:%02d:%02d", z.tm_mday, z.tm_mon + 1, z.tm_year + 1900,
           z.tm_hour, z.tm_min, z.tm_sec);
  return String(buf);
}

// z.B. 21:55:03
String uhrzeitText(uint32_t epoch) {
  if (epoch == 0) return "-";
  struct tm z = lokaleZeit(epoch);
  char buf[16];
  snprintf(buf, sizeof(buf), "%02d:%02d:%02d", z.tm_hour, z.tm_min, z.tm_sec);
  return String(buf);
}

// z.B. 14.11.2026
String datumText(uint32_t epoch) {
  if (epoch == 0) return "-";
  struct tm z = lokaleZeit(epoch);
  char buf[16];
  snprintf(buf, sizeof(buf), "%02d.%02d.%04d", z.tm_mday, z.tm_mon + 1, z.tm_year + 1900);
  return String(buf);
}

String dauerText(uint32_t sekunden) {
  char buf[24];
  snprintf(buf, sizeof(buf), "%lu Min. %02lu Sek.", (unsigned long)(sekunden / 60), (unsigned long)(sekunden % 60));
  return String(buf);
}

String geld(int32_t rappen) {
  char buf[24];
  snprintf(buf, sizeof(buf), "CHF %ld.%02ld", (long)(rappen / 100), (long)(rappen % 100));
  return String(buf);
}

// Kennzeichen aus der Anfrage, normalisiert
std::string kzArg() { return normalisiereKennzeichen(std_(server.arg("kz"))); }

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

String fuss() {
  String h = "<footer>Pico 1 – Kasse · Firmware ";
  h += FIRMWARE_VERSION;
  h += " · Uhrzeit ";
  h += uhr.gueltig ? datumUhrzeitText(uhr.jetzt()) : String("nicht gesetzt");
  h += " · Pico 2: ";
  h += pico2Online ? "verbunden" : "nicht erreichbar";
  h += "</footer>";
  if (!uhr.gueltig) {
    // Ohne Internet hat der Pico keine Uhrzeit. Fallback: Uhrzeit vom Browser übernehmen.
    h += "<script>fetch('/api/settime?t='+Math.floor(Date.now()/1000)+'&tz='+(-new Date().getTimezoneOffset()))"
         ".then(function(r){return r.text()}).then(function(t){if(t=='ok')location.reload()});</script>";
  }
  h += "</main></body></html>";
  return h;
}

void sendeSeite(const String& h) {
  server.send(200, "text/html; charset=utf-8", h);
}

void weiterleiten(const String& ziel) {
  server.sendHeader("Location", ziel);
  server.send(303, "text/plain", "");
}

String fehlerSeite(const String& text) {
  String h = kopf("Kasse");
  h += "<h1>Kassenautomat</h1><div class='karte'><p class='msg fehler'>";
  h += html(text);
  h += "</p><a class='knopf grau' href='/'>Zurück</a></div>";
  h += fuss();
  return h;
}

String nichtGefunden(const std::string& kz) {
  return fehlerSeite("Kein Parkvorgang für das Kennzeichen «" + ard(kz) + "» gefunden.");
}

const char* UHR_FEHLT = "Die Uhrzeit ist noch nicht synchronisiert. Bitte Seite neu laden.";

// ---------- Seiten der Kasse ----------
void seiteStart() {
  String h = kopf("Kasse");
  h += "<h1>Kassenautomat</h1>";
  if (server.arg("msg") == "danke") {
    h += "<p class='msg ok'>Vielen Dank! Gute Fahrt.</p>";
  }
  h += "<div class='karte'><form method='get' action='/betrag' accept-charset='UTF-8'>"
       "<p><label for='kz'>Bitte Kennzeichen eingeben:</label></p>"
       "<input id='kz' name='kz' placeholder='z.B. ZH 123456' autocomplete='off' autofocus> "
       "<button>Weiter</button></form></div>";
  h += fuss();
  sendeSeite(h);
}

void seiteBetrag() {
  std::string kz = kzArg();
  if (kz.empty()) {
    weiterleiten("/");
    return;
  }
  const Vorgang* v = kasse.finde(kz);
  if (!v) {
    sendeSeite(nichtGefunden(kz));
    return;
  }
  if (!uhr.gueltig) {
    sendeSeite(fehlerSeite(UHR_FEHLT));
    return;
  }
  uint32_t jetzt = uhr.jetzt();
  int32_t offen = kasse.offenerBetrag(kz);
  String kzText = ard(v->kz);

  String h = kopf("Kasse");
  h += "<h1>Kassenautomat</h1><div class='karte'><table>";
  h += "<tr><td>Kennzeichen</td><td><b>" + html(kzText) + "</b></td></tr>";
  h += "<tr><td>Einfahrt</td><td>" + datumUhrzeitText(v->einfahrt) + "</td></tr>";
  h += "<tr><td>Parkdauer</td><td>" + dauerText(jetzt >= v->einfahrt ? jetzt - v->einfahrt : 0) + "</td></tr>";
  h += "</table>";

  if (offen == 0) {
    h += "<p class='msg ok'>Bezahlt, Ausfahrt bis " + uhrzeitText(tarif::ausfahrtBis(v->bezahltUm)) + "</p>";
    h += "<p>Bezahlt um " + uhrzeitText(v->bezahltUm) + "</p>";
    h += "<a class='knopf' href='/quittung?kz=" + urlEncode(kzText) + "'>Quittung anzeigen</a>";
    h += "<a class='knopf grau' href='/'>Fertig</a></div>";
    h += fuss();
    sendeSeite(h);
    return;
  }

  if (server.arg("neu") == "1") {
    h += "<p class='msg fehler'>Der Betrag hat sich inzwischen geändert. Bitte neuen Betrag prüfen.</p>";
  }
  if (v->bezahltUm != 0) {
    h += "<p class='msg fehler'>Die Karenzzeit von 15 Minuten ist abgelaufen. Bitte Nachzahlung leisten.</p>";
  }
  h += "<p>Zu bezahlen:</p><p class='betrag'>" + geld(offen) + "</p>";
  h += "<p style='color:#555'>Tarif: CHF 1.50 pro angebrochene 15 Minuten</p>";
  h += "<form method='post' action='/bezahlen' accept-charset='UTF-8'>";
  h += "<input type='hidden' name='kz' value='" + html(kzText) + "'>";
  h += "<input type='hidden' name='betrag' value='" + String(offen) + "'>";
  h += "<p>Zahlungsmittel wählen:</p>";
  h += "<button name='zahlart' value='Karte (simuliert)'>Karte (simuliert)</button>";
  h += "<button name='zahlart' value='TWINT (simuliert)'>TWINT (simuliert)</button>";
  h += "<button name='zahlart' value='Bargeld (simuliert)'>Bargeld (simuliert)</button>";
  h += "</form><a class='knopf grau' href='/'>Abbrechen</a></div>";
  h += fuss();
  sendeSeite(h);
}

void aktionBezahlen() {
  std::string kz = kzArg();
  String kzUrl = urlEncode(ard(kz));
  int32_t betrag = server.arg("betrag").length() > 0 ? (int32_t)atol(server.arg("betrag").c_str()) : -1;
  switch (kasse.bezahlen(kz, betrag, std_(server.arg("zahlart")))) {
    case Zahlung::Unbekannt:
      sendeSeite(nichtGefunden(kz));
      return;
    case Zahlung::UhrNichtGesetzt:
      sendeSeite(fehlerSeite(UHR_FEHLT));
      return;
    case Zahlung::BetragGeaendert:
      // Inzwischen hat eine neue Viertelstunde begonnen: Betrag neu anzeigen
      weiterleiten("/betrag?neu=1&kz=" + kzUrl);
      return;
    case Zahlung::Ok: {
      const Vorgang* v = kasse.finde(kz);
      Serial.printf("Zahlung: %s %s um %s\n", v->kz.c_str(), geld(v->bezahltRappen).c_str(),
                    datumUhrzeitText(v->bezahltUm).c_str());
      weiterleiten("/bezahlt?kz=" + kzUrl);
      return;
    }
    case Zahlung::BereitsBezahlt:
      weiterleiten("/bezahlt?kz=" + kzUrl);
      return;
  }
}

void seiteBezahlt() {
  const Vorgang* v = kasse.finde(kzArg());
  if (!v || v->bezahltUm == 0) {
    weiterleiten("/");
    return;
  }
  String h = kopf("Kasse");
  h += "<h1>Kassenautomat</h1><div class='karte'>";
  h += "<p class='msg ok'>Bezahlt, Ausfahrt bis " + uhrzeitText(tarif::ausfahrtBis(v->bezahltUm)) + "</p>";
  h += "<p>Bezahlt um " + uhrzeitText(v->bezahltUm) + "</p>";
  h += "<p>Quittung drucken?</p>";
  h += "<a class='knopf' href='/quittung?kz=" + urlEncode(ard(v->kz)) + "'>Ja</a>";
  h += "<a class='knopf grau' href='/?msg=danke'>Nein</a></div>";
  h += fuss();
  sendeSeite(h);
}

void seiteQuittung() {
  const Vorgang* v = kasse.finde(kzArg());
  if (!v || v->bezahltUm == 0) {
    sendeSeite(fehlerSeite("Für dieses Kennzeichen gibt es keine Zahlung."));
    return;
  }
  String h = kopf("Quittung");
  h += "<h1>Quittung</h1><div class='karte quittung'><table>";
  h += "<tr><td colspan='2'><b>Parkhaus M450</b></td></tr>";
  h += "<tr><td>Kennzeichen</td><td>" + html(ard(v->kz)) + "</td></tr>";
  h += "<tr><td>Datum</td><td>" + datumText(v->bezahltUm) + "</td></tr>";
  h += "<tr><td>Uhrzeit Zahlung</td><td>" + uhrzeitText(v->bezahltUm) + "</td></tr>";
  h += "<tr><td>Einfahrt</td><td>" + datumUhrzeitText(v->einfahrt) + "</td></tr>";
  h += "<tr><td>Zahlungsmittel</td><td>" + html(ard(v->zahlart)) + "</td></tr>";
  h += "<tr><td>Betrag</td><td><b>" + geld(v->bezahltRappen) + "</b></td></tr>";
  h += "<tr><td>Ausfahrt bis</td><td>" + uhrzeitText(tarif::ausfahrtBis(v->bezahltUm)) + "</td></tr>";
  h += "</table></div>";
  h += "<button onclick='window.print()'>Drucken</button><a class='knopf grau' href='/?msg=danke'>Fertig</a>";
  h += fuss();
  sendeSeite(h);
}

// ---------- Schnittstelle zu Pico 2 ----------
bool apiErlaubt() {
  if (server.arg("key") != API_KEY) {
    server.send(403, "text/plain", "fehler=key\n");
    return false;
  }
  // Pico 2 schickt seine Uhrzeit mit. Pico 2 ist die Referenzuhr.
  if (server.arg("t").length() > 0) {
    uhr.setzen(strtoul(server.arg("t").c_str(), nullptr, 10), atol(server.arg("tz").c_str()));
  }
  return true;
}

void apiEinfahrt() {
  if (!apiErlaubt()) return;
  std::string kz = kzArg();
  uint32_t einfahrt = strtoul(server.arg("einfahrt").c_str(), nullptr, 10);
  if (!kasse.einfahrtMelden(kz, einfahrt)) {
    server.send(400, "text/plain", "fehler=parameter\n");
    return;
  }
  Serial.printf("Einfahrt gemeldet: %s\n", kz.c_str());
  server.send(200, "text/plain", "ok\n");
}

void apiStatus() {
  if (!apiErlaubt()) return;
  std::string kz = kzArg();
  const Vorgang* v = kasse.finde(kz);
  String a;
  switch (kasse.status(kz)) {
    case Status::Unbekannt: a = "status=unbekannt\n"; break;
    case Status::Offen: a = "status=offen\n"; break;
    case Status::Bezahlt: a = "status=bezahlt\n"; break;
    case Status::Abgelaufen: a = "status=abgelaufen\n"; break;
  }
  if (v) {
    a += "bezahlt=" + String(v->bezahltUm) + "\n";
    a += "rappen=" + String(v->bezahltRappen) + "\n";
  }
  server.send(200, "text/plain", a);
}

void apiAusfahrt() {
  if (!apiErlaubt()) return;
  kasse.ausfahrtMelden(kzArg());
  server.send(200, "text/plain", "ok\n");
}

void apiReset() {
  if (!apiErlaubt()) return;
  kasse.zuruecksetzen();
  Serial.println("Reset durch Pico 2");
  server.send(200, "text/plain", "ok\n");
}

void apiSchranke() {
  if (!apiErlaubt()) return;
  kasse.schrankeOeffnen();
  server.send(200, "text/plain", "ok\n");
}

void apiSetTime() {
  // Nur als Fallback, wenn Pico 2 noch keine Zeit geliefert hat
  if (uhr.gueltig) {
    server.send(200, "text/plain", "bereits");
    return;
  }
  bool ok = uhr.setzen(strtoul(server.arg("t").c_str(), nullptr, 10), atol(server.arg("tz").c_str()));
  server.send(200, "text/plain", ok ? "ok" : "ungueltig");
}

// Meldet sich bei Pico 2, damit Pico 2 die IP von Pico 1 kennt, und gleicht die Uhrzeit ab.
void hello() {
  if (WiFi.status() != WL_CONNECTED) {
    pico2Online = false;
    return;
  }
  if (helloGesendet && millis() - letzterHello < HELLO_INTERVALL_MS) return;
  helloGesendet = true;
  letzterHello = millis();

  WiFiClient client;
  HTTPClient http;
  http.setTimeout(HTTP_TIMEOUT_MS);
  String url = String("http://") + PICO2_ADRESSE + "/api/hello?key=" + API_KEY + "&t=" + String(uhr.jetzt()) +
               "&tz=" + String(uhr.tzMinuten) + "&ok=" + (uhr.gueltig ? "1" : "0");
  if (!http.begin(client, url)) {
    pico2Online = false;
    return;
  }
  int code = http.GET();
  if (code == 200) {
    String antwort = http.getString();
    if (wert(antwort, "ok") == "1") {
      uhr.setzen(strtoul(wert(antwort, "t").c_str(), nullptr, 10), atol(wert(antwort, "tz").c_str()));
    }
    pico2Online = true;
  } else {
    pico2Online = false;
  }
  http.end();
}

void wlanPruefen() {
  if (WiFi.status() == WL_CONNECTED) {
    if (!wlanWarVerbunden) {
      wlanWarVerbunden = true;
      helloGesendet = false;
      Serial.print("WLAN verbunden, Kasse unter http://");
      Serial.println(WiFi.localIP());
    }
    return;
  }
  wlanWarVerbunden = false;
  if (millis() - letzterWlanVersuch < WLAN_NEUVERSUCH_MS) return;
  letzterWlanVersuch = millis();
  Serial.println("Verbinde mit WLAN " + String(WLAN_SSID) + " ...");
  WiFi.config(KASSE_IP, GATEWAY_IP, GATEWAY_IP, SUBNETZ);
  WiFi.begin(WLAN_SSID, WLAN_PASSWORT);
}

// ---------- Setup und Loop ----------
void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("Parksystem Pico 1 (Kasse) startet");

  servoAusfahrt.begin();

  fsOk = LittleFS.begin();
  if (!fsOk) Serial.println("WARNUNG: LittleFS nicht verfügbar (Flash Size mit FS wählen). Daten nur im RAM.");
  speicher.begin(fsOk);
  kasse.starten();
  Serial.printf("%d gespeicherte Parkvorgänge geladen\n", (int)kasse.vorgaenge().size());

  server.on("/", seiteStart);
  server.on("/betrag", seiteBetrag);
  server.on("/bezahlen", HTTP_POST, aktionBezahlen);
  server.on("/bezahlt", seiteBezahlt);
  server.on("/quittung", seiteQuittung);
  server.on("/api/einfahrt", apiEinfahrt);
  server.on("/api/status", apiStatus);
  server.on("/api/ausfahrt", apiAusfahrt);
  server.on("/api/reset", apiReset);
  server.on("/api/schranke", apiSchranke);
  server.on("/api/settime", apiSetTime);
  server.onNotFound([]() { server.send(404, "text/plain", "Nicht gefunden"); });

  letzterWlanVersuch = millis();
  WiFi.config(KASSE_IP, GATEWAY_IP, GATEWAY_IP, SUBNETZ);
  WiFi.begin(WLAN_SSID, WLAN_PASSWORT);
  server.begin();
}

void loop() {
  wlanPruefen();
  server.handleClient();
  kasse.aktualisieren();
  hello();
}
