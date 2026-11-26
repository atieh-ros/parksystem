// Eine Schranke, die sich nach der Durchfahrt von selbst wieder schliesst.
// Gilt gleich für Einfahrt und Ausfahrt, deshalb nur einmal programmiert.
#pragma once
#include <stdint.h>
#include "schnittstellen.h"

class GesteuerteSchranke {
 public:
  static constexpr uint32_t OFFEN_DAUER_MS = 5000;

  GesteuerteSchranke(Schranke& schranke, const Uhr& uhr) : schranke_(schranke), uhr_(uhr) {}

  // false = die Schranke hat das Öffnen nicht bestätigt und bleibt zu (F-003)
  bool oeffnen() {
    if (!schranke_.oeffnen()) return false;
    offen_ = true;
    offenSeit_ = uhr_.millisekunden();
    return true;
  }

  void schliessenWennZeitAbgelaufen() {
    if (offen_ && uhr_.millisekunden() - offenSeit_ >= OFFEN_DAUER_MS) {
      schranke_.schliessen();
      offen_ = false;
    }
  }

  bool istOffen() const { return offen_; }

 private:
  Schranke& schranke_;
  const Uhr& uhr_;
  bool offen_ = false;
  uint32_t offenSeit_ = 0;
};
