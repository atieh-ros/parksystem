// Hilfsfunktionen zum Lesen der Textformate (Antworten von Pico 1, Dateien im Flash)
#pragma once
#include <Arduino.h>

// Wert zu «schluessel=» aus einer mehrzeiligen Antwort lesen
inline String wert(const String& text, const String& schluessel) {
  int start = 0;
  while (start < (int)text.length()) {
    int ende = text.indexOf('\n', start);
    if (ende < 0) ende = text.length();
    String zeile = text.substring(start, ende);
    zeile.trim();
    if (zeile.startsWith(schluessel + "=")) return zeile.substring(schluessel.length() + 1);
    start = ende + 1;
  }
  return "";
}

// n-tes Feld einer mit Tabulatoren getrennten Zeile
inline String feld(const String& zeile, int nummer) {
  int start = 0;
  for (int i = 0; i < nummer; i++) {
    int p = zeile.indexOf('\t', start);
    if (p < 0) return "";
    start = p + 1;
  }
  int ende = zeile.indexOf('\t', start);
  if (ende < 0) return zeile.substring(start);
  return zeile.substring(start, ende);
}

inline std::string std_(const String& s) { return std::string(s.c_str()); }
inline String ard(const std::string& s) { return String(s.c_str()); }
