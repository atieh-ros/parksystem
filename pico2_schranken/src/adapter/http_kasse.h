// Produktive Kasse: HTTP-Anfragen an Pico 1 über das Test-WLAN.
// KassenSchranke: die Ausfahrtsschranke, deren Servo an Pico 1 hängt.
#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include "../logik/schnittstellen.h"
#include "pico_uhr.h"
#include "textfelder.h"

class HttpKasse : public Kasse {
 public:
  static const uint32_t ONLINE_MS = 15000;  // Pico 1 gilt als erreichbar, wenn er sich so kürzlich gemeldet hat
  static const uint16_t TIMEOUT_MS = 2000;

  HttpKasse(const char* apiKey, PicoUhr& uhr) : apiKey_(apiKey), uhr_(uhr) {}

  // Pico 1 hat sich über /api/hello gemeldet
  void gemeldet(const IPAddress& ip) {
    ip_ = ip;
    bekannt_ = true;
    kontakt_ = millis();
  }
  bool bekannt() const { return bekannt_; }
  IPAddress ip() const { return ip_; }

  bool erreichbar() override { return bekannt_ && millis() - kontakt_ < ONLINE_MS; }

  KassenAuskunft status(const std::string& kz) override {
    String antwort;
    if (!erreichbar() || !anfrage("/api/status?kz=" + urlEncode(ard(kz)), antwort)) {
      return {Bezahlstatus::NichtErreichbar, 0, 0};
    }
    String s = wert(antwort, "status");
    Bezahlstatus st = Bezahlstatus::Unbekannt;
    if (s == "bezahlt") st = Bezahlstatus::Bezahlt;
    else if (s == "offen") st = Bezahlstatus::Offen;
    else if (s == "abgelaufen") st = Bezahlstatus::Abgelaufen;
    return {st, (uint32_t)strtoul(wert(antwort, "bezahlt").c_str(), nullptr, 10),
            (int32_t)atol(wert(antwort, "rappen").c_str())};
  }

  bool einfahrtMelden(const std::string& kz, uint32_t einfahrt) override {
    String antwort;
    return anfrage("/api/einfahrt?kz=" + urlEncode(ard(kz)) + "&einfahrt=" + String(einfahrt), antwort) &&
           antwort.startsWith("ok");
  }

  void ausfahrtMelden(const std::string& kz) override {
    String egal;
    anfrage("/api/ausfahrt?kz=" + urlEncode(ard(kz)), egal);
  }

  bool zuruecksetzen() override {
    String antwort;
    return anfrage("/api/reset", antwort);
  }

  // Servo der Ausfahrt an Pico 1 öffnen. true nur, wenn Pico 1 den Befehl bestätigt (F-003).
  bool schrankeOeffnen() {
    String antwort;
    bool ok = anfrage("/api/schranke", antwort) && antwort.startsWith("ok");
    if (!ok) Serial.println("Ausfahrtsschranke: Pico 1 hat den Befehl nicht bestätigt");
    return ok;
  }

  static String urlEncode(const String& s) {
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

 private:
  bool anfrage(const String& pfad, String& antwort) {
    if (!bekannt_) return false;
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(TIMEOUT_MS);
    String url = "http://" + ip_.toString() + pfad;
    url += (pfad.indexOf('?') < 0) ? "?" : "&";
    url += "key=" + String(apiKey_);
    if (uhr_.gueltig) url += "&t=" + String(uhr_.jetzt()) + "&tz=" + String(uhr_.tzMinuten);
    if (!http.begin(client, url)) return false;
    int code = http.GET();
    bool ok = (code == 200);
    if (ok) {
      antwort = http.getString();
      kontakt_ = millis();
    }
    http.end();
    return ok;
  }

  const char* apiKey_;
  PicoUhr& uhr_;
  IPAddress ip_;
  bool bekannt_ = false;
  uint32_t kontakt_ = 0;
};

// Ausfahrtsschranke, deren Servo an Pico 1 hängt (Aufbau laut README).
// Optional bewegt sie zusätzlich einen Servo an Pico 2 (GP9), wie in Firmware 1.1.0.
class KassenSchranke : public Schranke {
 public:
  KassenSchranke(HttpKasse& kasse, Schranke* lokal) : kasse_(kasse), lokal_(lokal) {}
  bool oeffnen() override {
    if (!kasse_.schrankeOeffnen()) return false;
    if (lokal_) lokal_->oeffnen();
    return true;
  }
  void schliessen() override {
    // Pico 1 schliesst seinen Servo nach 5 Sekunden selbst
    if (lokal_) lokal_->schliessen();
  }

 private:
  HttpKasse& kasse_;
  Schranke* lokal_;
};
