// Kennzeichen normalisieren und prüfen (US 1, TC-02, TC-11)
// Reines C++ ohne Arduino, damit es auch in den automatischen Tests auf dem PC läuft.
// Gleiche Datei wie in pico1_kasse/src/logik/kennzeichen.h
#pragma once
#include <stdint.h>
#include <string>

// Leerzeichen am Rand entfernen, mehrfache Leerzeichen zusammenfassen,
// Buchstaben gross schreiben (a-z und die Umlaute ä, ö, ü als UTF-8).
inline std::string normalisiereKennzeichen(const std::string& roh) {
  std::string ergebnis;
  bool letztesLeer = true;
  for (size_t i = 0; i < roh.size(); i++) {
    char c = roh[i];
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
      if (!letztesLeer) ergebnis += ' ';
      letztesLeer = true;
      continue;
    }
    letztesLeer = false;
    uint8_t b = (uint8_t)c;
    if (b == 0xC3 && i + 1 < roh.size()) {
      // ä (C3 A4) -> Ä (C3 84), ö (C3 B6) -> Ö (C3 96), ü (C3 BC) -> Ü (C3 9C)
      uint8_t n = (uint8_t)roh[i + 1];
      if (n == 0xA4 || n == 0xB6 || n == 0xBC) n = (uint8_t)(n - 0x20);
      ergebnis += c;
      ergebnis += (char)n;
      i++;
      continue;
    }
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    ergebnis += c;
  }
  if (!ergebnis.empty() && ergebnis.back() == ' ') ergebnis.pop_back();
  return ergebnis;
}

// Gültig (nach dem Normalisieren): 2 bis 16 Zeichen (ein Umlaut zählt als ein Zeichen),
// nur A-Z, 0-9, Leerzeichen, Bindestrich, Ä, Ö, Ü, mindestens ein Buchstabe und eine Ziffer.
// Andere Zeichen ausserhalb von ASCII (z.B. é, ß, €, Emoji) sind ungültig (F-004, A07-01).
inline bool kennzeichenGueltig(const std::string& kz) {
  size_t zeichen = 0;
  bool buchstabe = false;
  bool ziffer = false;
  for (size_t i = 0; i < kz.size(); i++) {
    uint8_t c = (uint8_t)kz[i];
    zeichen++;
    if (c >= 'A' && c <= 'Z') {
      buchstabe = true;
    } else if (c >= '0' && c <= '9') {
      ziffer = true;
    } else if (c == 0xC3 && i + 1 < kz.size() &&
               ((uint8_t)kz[i + 1] == 0x84 || (uint8_t)kz[i + 1] == 0x96 || (uint8_t)kz[i + 1] == 0x9C)) {
      buchstabe = true;  // Ä, Ö, Ü
      i++;
    } else if (c != ' ' && c != '-') {
      return false;
    }
  }
  return zeichen >= 2 && zeichen <= 16 && buchstabe && ziffer;
}
