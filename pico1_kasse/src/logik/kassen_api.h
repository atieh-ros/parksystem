// HTTP-Schnittstelle der Kasse für Pico 2 (A07-01, Spezifikation im Dokument
// «Schnittstellen testen Parksystem», Kapitel 2).
// Die Klasse bekommt eine Anfrage (Methode, Pfad, Parameter, Body) und liefert Statuscode
// und JSON-Antwort. Sie kennt weder WebServer noch WLAN, deshalb lässt sich die ganze
// Schnittstelle in den native Tests prüfen. Der Sketch reicht nur die Anfrage durch.
#pragma once
#include <functional>
#include <string>
#include "kassenlogik.h"

struct ApiAnfrage {
  std::string methode;  // "GET", "POST", ...
  std::string pfad;     // z.B. "/api/status"
  std::string key;      // Query-Parameter key
  bool kzVorhanden = false;
  std::string kz;       // Query-Parameter kz (nur /api/status)
  bool bodyVorhanden = false;
  std::string body;     // Request-Body (JSON), nur bei POST
  std::string t;        // optional: Uhrzeit von Pico 2 (Unix-Zeit)
  std::string tz;       // optional: Zeitzone in Minuten
};

struct ApiAntwort {
  int code;
  std::string body;            // immer JSON
  std::string erlaubt;         // Allow-Header bei 405, sonst leer
};

class KassenApi {
 public:
  static constexpr const char* CONTENT_TYPE = "application/json; charset=utf-8";
  static const size_t MAX_BODY = 512;  // längere Bodies weist die Kasse ab

  // uhrStellen wird aufgerufen, wenn eine Anfrage mit gültigem Key die Parameter t/tz mitbringt
  KassenApi(Kassenlogik& kasse, const std::string& apiKey,
            std::function<void(const std::string&, const std::string&)> uhrStellen)
      : kasse_(kasse), apiKey_(apiKey), uhrStellen_(uhrStellen) {}

  // true für alle Pfade, die diese Klasse beantwortet (/api/...)
  static bool zustaendig(const std::string& pfad);

  ApiAntwort bearbeiten(const ApiAnfrage& a);

  static ApiAntwort fehler(int code, const std::string& fehler, const std::string& meldung,
                           const std::string& feld = "");

 private:
  ApiAntwort status(const ApiAnfrage& a);
  ApiAntwort einfahrt(const ApiAnfrage& a);
  ApiAntwort ausfahrt(const ApiAnfrage& a);
  ApiAntwort reset();
  ApiAntwort schranke();

  Kassenlogik& kasse_;
  std::string apiKey_;
  std::function<void(const std::string&, const std::string&)> uhrStellen_;
};
