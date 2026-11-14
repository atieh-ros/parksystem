// Schnittstellen zwischen der Logik von Pico 1 (Kasse) und der Hardware / Umgebung.
// Auf dem Pico werden die Adapter aus src/adapter/ übergeben, in den Tests die Test Doubles.
#pragma once
#include <stdint.h>
#include <string>
#include <vector>

// Ausfahrtsschranke (Servo an GP8). Auf dem Pico: ServoSchranke.
class Schranke {
 public:
  virtual ~Schranke() {}
  virtual bool oeffnen() = 0;
  virtual void schliessen() = 0;
};

// Zeit. Auf dem Pico: PicoUhr (millis() und die von Pico 2 übernommene Uhrzeit).
class Uhr {
 public:
  virtual ~Uhr() {}
  // Unix-Zeit in Sekunden, 0 = Uhrzeit ist noch nicht gesetzt
  virtual uint32_t jetzt() const = 0;
  // Laufzeit in Millisekunden (für das automatische Schliessen der Schranke)
  virtual uint32_t millisekunden() const = 0;
};

struct Vorgang {
  std::string kz;
  uint32_t einfahrt;
  uint32_t bezahltUm;     // 0 = noch nicht bezahlt
  int32_t bezahltRappen;  // Summe aller Zahlungen
  std::string zahlart;
};

// Speicherung der Parkvorgänge. Auf dem Pico: FlashSpeicher (LittleFS).
class VorgangSpeicher {
 public:
  virtual ~VorgangSpeicher() {}
  virtual void speichern(const std::vector<Vorgang>& vorgaenge) = 0;
  virtual std::vector<Vorgang> laden() = 0;
};
