// HTTP-Verbindung zu Pico 1 über das Test-WLAN (nur der Aufruf, ohne Auswertung).
// Die Auswertung der Antworten macht KassenClient (src/logik/kassen_client.h), native getestet.
#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include "../logik/kassen_client.h"
#include "pico_uhr.h"
#include "textfelder.h"

class PicoHttp : public HttpVerbindung {
 public:
  static const uint16_t TIMEOUT_MS = 2000;

  explicit PicoHttp(PicoUhr& uhr) : uhr_(uhr) {}

  void setzeIp(const IPAddress& ip) { ip_ = ip; }
  IPAddress ip() const { return ip_; }

  HttpErgebnis get(const std::string& pfad) override { return anfrage(pfad, false, ""); }
  HttpErgebnis post(const std::string& pfad, const std::string& body) override { return anfrage(pfad, true, body); }

 private:
  HttpErgebnis anfrage(const std::string& pfad, bool post, const std::string& body) {
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(TIMEOUT_MS);
    String url = "http://" + ip_.toString() + ard(pfad);
    // Pico 2 ist die Referenzuhr und schickt seine Uhrzeit bei jeder Anfrage mit (Spezifikation 2.2)
    if (uhr_.gueltig) {
      url += (url.indexOf('?') < 0) ? "?" : "&";
      url += "t=" + String(uhr_.jetzt()) + "&tz=" + String(uhr_.tzMinuten);
    }
    if (!http.begin(client, url)) return {-1, ""};
    int code;
    if (post) {
      http.addHeader("Content-Type", "application/json");
      code = http.POST(ard(body));
    } else {
      code = http.GET();
    }
    HttpErgebnis e{code, ""};
    if (code > 0) e.body = std_(http.getString());
    http.end();
    return e;
  }

  PicoUhr& uhr_;
  IPAddress ip_;
};
