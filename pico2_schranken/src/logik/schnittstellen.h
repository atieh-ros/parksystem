// Schnittstellen zwischen der Logik von Pico 2 und der Hardware / Umgebung.
// Die Logik (Parkhaus) kennt nur diese Klassen. Auf dem Pico werden die Adapter in
// src/adapter/ übergeben, in den Tests die Test Doubles aus test/doubles/.
#pragma once
#include <stdint.h>
#include <string>
#include <vector>

// Schranke (Servo). Auf dem Pico: ServoSchranke (Einfahrt) bzw. KassenSchranke (Ausfahrt,
// der Servo hängt an Pico 1).
class Schranke {
 public:
  virtual ~Schranke() {}
  // true = die Schranke ist wirklich offen. Die Ausfahrt gibt false zurück, wenn Pico 1
  // den Befehl nicht bestätigt hat (F-003).
  virtual bool oeffnen() = 0;
  virtual void schliessen() = 0;
};

// Zeit. Auf dem Pico: PicoUhr (millis() und die mit dem Browser bzw. Pico 1 abgeglichene Uhrzeit).
class Uhr {
 public:
  virtual ~Uhr() {}
  // Unix-Zeit in Sekunden, 0 = Uhrzeit ist noch nicht gesetzt
  virtual uint32_t jetzt() const = 0;
  // Laufzeit in Millisekunden (für das automatische Schliessen der Schranken)
  virtual uint32_t millisekunden() const = 0;
};

// Antwort der Kasse auf GET /api/status, ausgewertet (A07-01, Spezifikation 2.4)
enum class Bezahlstatus {
  Bezahlt,          // 200, bezahlt=true: Schranke darf öffnen
  Offen,            // 200, status=offen
  Abgelaufen,       // 200, status=abgelaufen (Karenzzeit vorbei)
  Unbekannt,        // 404 kennzeichen_unbekannt: die Kasse kennt das Fahrzeug nicht
  NichtErreichbar,  // keine Antwort (Timeout, keine Verbindung, Pico 1 nicht gemeldet)
  Fehler            // Fehlercode (400, 403, 500, ...) oder ungültige Antwort (kein JSON, Feld fehlt, ...)
};

struct KassenAuskunft {
  Bezahlstatus status;
  uint32_t bezahltUm;  // Unix-Zeit der letzten Zahlung, 0 = nie bezahlt
  int32_t rappen;      // Summe aller Zahlungen
};

// Kommunikation mit der Kasse (Pico 1) über WLAN / HTTP. Auf dem Pico: KassenClient
// (src/logik/kassen_client.h) mit dem HTTP-Adapter PicoHttp.
class Kasse {
 public:
  virtual ~Kasse() {}
  virtual bool erreichbar() = 0;
  virtual KassenAuskunft status(const std::string& kz) = 0;
  virtual bool einfahrtMelden(const std::string& kz, uint32_t einfahrt) = 0;
  virtual void ausfahrtMelden(const std::string& kz) = 0;
  virtual bool zuruecksetzen() = 0;
};

struct Parkvorgang {
  std::string kz;
  uint32_t einfahrt;
  bool sync;  // true = Einfahrt wurde an Pico 1 übermittelt
};

struct ArchivEintrag {
  std::string kz;
  uint32_t einfahrt;
  uint32_t bezahlt;
  uint32_t ausfahrt;
  int32_t rappen;
};

// Speicherung der eingefahrenen Fahrzeuge und des Archivs. Auf dem Pico: FlashSpeicher (LittleFS).
class Speicher {
 public:
  virtual ~Speicher() {}
  virtual void offeneSpeichern(const std::vector<Parkvorgang>& offene) = 0;
  virtual std::vector<Parkvorgang> offeneLaden() = 0;
  virtual void archivieren(const ArchivEintrag& eintrag) = 0;
  virtual void archivLoeschen() = 0;
};

// Logbuch für manuelle Öffnungen, Hilfeknopf und Reset (US 5). Auf dem Pico: FlashLogbuch.
class Logbuch {
 public:
  virtual ~Logbuch() {}
  virtual void eintragen(const std::string& benutzer, const std::string& text) = 0;
  virtual void neuBeginnen() = 0;  // beim Reset: altes Logbuch archivieren
};
