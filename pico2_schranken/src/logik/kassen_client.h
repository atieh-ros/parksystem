// Client der Kassen-Schnittstelle (Pico 2 -> Pico 1), Spezifikation: A07-01, Kapitel 2.
//
// Aufgeteilt in drei Teile, damit sich alles ohne WLAN testen lässt:
//   HttpVerbindung    nur der HTTP-Aufruf. Auf dem Pico: PicoHttp (src/adapter/pico_http.h),
//                     in den Tests: HttpStub / HttpMock (test/doubles).
//   statusAuswerten   wertet Statuscode und JSON-Antwort aus (reine Funktion)
//   KassenClient      baut die Anfragen laut Spezifikation und ruft die Auswertung auf
#pragma once
#include <stdint.h>
#include <string>
#include "schnittstellen.h"

struct HttpErgebnis {
  // HTTP-Statuscode. Negativ = keine Antwort (Timeout, keine Verbindung). So liefert es
  // auch der HTTPClient des Picos (z.B. -1 Verbindung abgelehnt, -11 Timeout).
  int code;
  std::string body;
};

class HttpVerbindung {
 public:
  virtual ~HttpVerbindung() {}
  // pfad inkl. Query, z.B. "/api/status?kz=ZH%20123&key=..."
  virtual HttpErgebnis get(const std::string& pfad) = 0;
  virtual HttpErgebnis post(const std::string& pfad, const std::string& jsonBody) = 0;
};

// ---------- Auswertung der Antworten (ohne HTTP) ----------

// Antwort auf GET /api/status?kz=<kz>. Alles, was nicht genau der Spezifikation entspricht,
// gibt Bezahlstatus::Fehler (die Schranke bleibt dann zu).
KassenAuskunft statusAuswerten(const HttpErgebnis& e, const std::string& kz);

// Antwort auf POST /api/schranke, /api/einfahrt, /api/reset: true nur bei 200 und {"ok":true,...}
bool bestaetigungAuswerten(const HttpErgebnis& e);

// ---------- Client ----------

class KassenClient : public Kasse {
 public:
  static const uint32_t ONLINE_MS = 15000;  // Pico 1 gilt als erreichbar, wenn er sich so kürzlich gemeldet hat

  KassenClient(HttpVerbindung& http, const Uhr& uhr, const std::string& apiKey)
      : http_(http), uhr_(uhr), apiKey_(apiKey) {}

  // Pico 1 hat sich über /api/hello gemeldet
  void gemeldet();
  bool bekannt() const { return bekannt_; }

  bool erreichbar() override;
  KassenAuskunft status(const std::string& kz) override;
  bool einfahrtMelden(const std::string& kz, uint32_t einfahrt) override;
  void ausfahrtMelden(const std::string& kz) override;
  bool zuruecksetzen() override;
  // Servo der Ausfahrt an Pico 1 öffnen. true nur, wenn Pico 1 den Befehl bestätigt (F-003).
  bool schrankeOeffnen();

  static std::string urlEncode(const std::string& s);

 private:
  HttpErgebnis get(const std::string& pfad);
  HttpErgebnis post(const std::string& pfad, const std::string& body);
  void antwortErhalten(const HttpErgebnis& e);

  HttpVerbindung& http_;
  const Uhr& uhr_;
  std::string apiKey_;
  bool bekannt_ = false;
  uint32_t kontakt_ = 0;
};

// Ausfahrtsschranke, deren Servo an Pico 1 hängt (Aufbau laut README).
// Optional bewegt sie zusätzlich einen Servo an Pico 2 (GP9), wie in Firmware 1.1.0.
class KassenSchranke : public Schranke {
 public:
  KassenSchranke(KassenClient& kasse, Schranke* lokal) : kasse_(kasse), lokal_(lokal) {}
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
  KassenClient& kasse_;
  Schranke* lokal_;
};
