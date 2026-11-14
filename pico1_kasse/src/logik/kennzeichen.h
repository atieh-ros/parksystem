// Kennzeichen normalisieren und prüfen (US 1, TC-02, TC-11)
// Reines C++ ohne Arduino, damit es auch in den automatischen Tests auf dem PC läuft.
// Gleiche Datei wie in pico2_schranken/src/logik/kennzeichen.h
#pragma once
#include <stdint.h>
#include <string>

// Leerzeichen am Rand entfernen, mehrfache Leerzeichen zusammenfassen,
// ASCII-Buchstaben gross schreiben. UTF-8 (z.B. Ä, Ö) bleibt unverändert.
inline std::string normalisiereKennzeichen(const std::string& roh) {
  std::string ergebnis;
  bool letztesLeer = true;
  for (char c : roh) {
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
      if (!letztesLeer) ergebnis += ' ';
      letztesLeer = true;
      continue;
    }
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    ergebnis += c;
    letztesLeer = false;
  }
  if (!ergebnis.empty() && ergebnis.back() == ' ') ergebnis.pop_back();
  return ergebnis;
}

// Gültig: 2 bis 16 Bytes, nur A-Z, 0-9, Leerzeichen, Bindestrich oder
// Umlaute (UTF-8), mindestens ein Buchstabe und eine Ziffer.
inline bool kennzeichenGueltig(const std::string& kz) {
  if (kz.length() < 2 || kz.length() > 16) return false;
  bool buchstabe = false;
  bool ziffer = false;
  for (char ch : kz) {
    uint8_t c = (uint8_t)ch;
    if (c >= 'A' && c <= 'Z') buchstabe = true;
    else if (c >= '0' && c <= '9') ziffer = true;
    else if (c >= 0x80) buchstabe = true;
    else if (c != ' ' && c != '-') return false;
  }
  return buchstabe && ziffer;
}
