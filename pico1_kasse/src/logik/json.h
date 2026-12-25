// Kleines JSON-Hilfsmodul für die Schnittstelle zwischen Pico 1 und Pico 2 (A07-01).
// Die Schnittstelle verwendet nur flache Objekte: {"name": Wert, ...}
// Erlaubte Werte: Text, ganze Zahl, true/false, null. Verschachtelte Objekte und Listen
// werden abgelehnt. Reines C++ ohne Arduino, damit es in den native Tests läuft.
// Gleiche Datei wie in pico1_kasse/src/logik/json.h
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <map>
#include <string>

struct JsonWert {
  enum class Typ { Text, Zahl, Wahrheitswert, Null };
  Typ typ = Typ::Null;
  std::string text;
  long long zahl = 0;
  bool wahr = false;
};

class JsonObjekt {
 public:
  std::map<std::string, JsonWert> felder;

  bool hat(const std::string& name) const { return felder.count(name) > 0; }

  // true, wenn das Feld vorhanden ist UND den richtigen Typ hat
  bool text(const std::string& name, std::string& aus) const {
    auto it = felder.find(name);
    if (it == felder.end() || it->second.typ != JsonWert::Typ::Text) return false;
    aus = it->second.text;
    return true;
  }
  bool zahl(const std::string& name, long long& aus) const {
    auto it = felder.find(name);
    if (it == felder.end() || it->second.typ != JsonWert::Typ::Zahl) return false;
    aus = it->second.zahl;
    return true;
  }
  bool wahrheitswert(const std::string& name, bool& aus) const {
    auto it = felder.find(name);
    if (it == felder.end() || it->second.typ != JsonWert::Typ::Wahrheitswert) return false;
    aus = it->second.wahr;
    return true;
  }
};

namespace json {

// ---------- Schreiben ----------

// Text als JSON-String mit Anführungszeichen. UTF-8 (z.B. Ü) bleibt unverändert.
inline std::string text(const std::string& s) {
  static const char* hex = "0123456789abcdef";
  std::string r = "\"";
  for (char ch : s) {
    uint8_t c = (uint8_t)ch;
    if (c == '"') r += "\\\"";
    else if (c == '\\') r += "\\\\";
    else if (c == '\n') r += "\\n";
    else if (c == '\r') r += "\\r";
    else if (c == '\t') r += "\\t";
    else if (c < 0x20) {
      r += "\\u00";
      r += hex[c >> 4];
      r += hex[c & 15];
    } else {
      r += ch;
    }
  }
  r += '"';
  return r;
}

inline std::string zahl(long long n) {
  char buf[24];
  snprintf(buf, sizeof(buf), "%lld", n);
  return std::string(buf);
}

inline std::string wahrheitswert(bool b) { return b ? "true" : "false"; }

// ---------- Lesen ----------

namespace detail {

inline void leer(const std::string& s, size_t& i) {
  while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) i++;
}

inline void utf8(std::string& r, uint32_t cp) {
  if (cp < 0x80) {
    r += (char)cp;
  } else if (cp < 0x800) {
    r += (char)(0xC0 | (cp >> 6));
    r += (char)(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    r += (char)(0xE0 | (cp >> 12));
    r += (char)(0x80 | ((cp >> 6) & 0x3F));
    r += (char)(0x80 | (cp & 0x3F));
  } else {
    r += (char)(0xF0 | (cp >> 18));
    r += (char)(0x80 | ((cp >> 12) & 0x3F));
    r += (char)(0x80 | ((cp >> 6) & 0x3F));
    r += (char)(0x80 | (cp & 0x3F));
  }
}

inline bool hex4(const std::string& s, size_t& i, uint32_t& cp) {
  if (i + 4 > s.size()) return false;
  cp = 0;
  for (int k = 0; k < 4; k++) {
    char c = s[i++];
    cp <<= 4;
    if (c >= '0' && c <= '9') cp |= (uint32_t)(c - '0');
    else if (c >= 'a' && c <= 'f') cp |= (uint32_t)(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F') cp |= (uint32_t)(c - 'A' + 10);
    else return false;
  }
  return true;
}

// s[i] muss auf dem öffnenden Anführungszeichen stehen
inline bool string(const std::string& s, size_t& i, std::string& aus) {
  if (i >= s.size() || s[i] != '"') return false;
  i++;
  aus.clear();
  while (i < s.size()) {
    uint8_t c = (uint8_t)s[i++];
    if (c == '"') return true;
    if (c < 0x20) return false;  // Steuerzeichen müssen escaped sein
    if (c != '\\') {
      aus += (char)c;
      continue;
    }
    if (i >= s.size()) return false;
    char e = s[i++];
    switch (e) {
      case '"': aus += '"'; break;
      case '\\': aus += '\\'; break;
      case '/': aus += '/'; break;
      case 'b': aus += '\b'; break;
      case 'f': aus += '\f'; break;
      case 'n': aus += '\n'; break;
      case 'r': aus += '\r'; break;
      case 't': aus += '\t'; break;
      case 'u': {
        uint32_t cp;
        if (!hex4(s, i, cp)) return false;
        if (cp >= 0xD800 && cp <= 0xDBFF) {  // Surrogate-Paar (z.B. Emoji)
          uint32_t tief;
          if (i + 1 >= s.size() || s[i] != '\\' || s[i + 1] != 'u') return false;
          i += 2;
          if (!hex4(s, i, tief) || tief < 0xDC00 || tief > 0xDFFF) return false;
          cp = 0x10000 + ((cp - 0xD800) << 10) + (tief - 0xDC00);
        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
          return false;
        }
        utf8(aus, cp);
        break;
      }
      default: return false;
    }
  }
  return false;  // String nicht abgeschlossen
}

// Nur ganze Zahlen (die Schnittstelle kennt keine Kommazahlen)
inline bool ganzeZahl(const std::string& s, size_t& i, long long& aus) {
  size_t start = i;
  if (i < s.size() && s[i] == '-') i++;
  if (i >= s.size() || s[i] < '0' || s[i] > '9') return false;
  if (s[i] == '0' && i + 1 < s.size() && s[i + 1] >= '0' && s[i + 1] <= '9') return false;  // keine führende 0
  size_t ziffern = 0;
  while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
    i++;
    ziffern++;
  }
  if (ziffern > 15) return false;  // viel grösser als jede Unix-Zeit oder jeder Betrag
  if (i < s.size() && (s[i] == '.' || s[i] == 'e' || s[i] == 'E')) return false;
  aus = strtoll(s.substr(start, i - start).c_str(), nullptr, 10);
  return true;
}

inline bool wort(const std::string& s, size_t& i, const char* w) {
  size_t n = strlen(w);
  if (s.compare(i, n, w) != 0) return false;
  i += n;
  return true;
}

}  // namespace detail

// Liest ein flaches JSON-Objekt. false = kein gültiges JSON oder nicht flach.
inline bool lesen(const std::string& s, JsonObjekt& aus) {
  using namespace detail;
  aus.felder.clear();
  size_t i = 0;
  leer(s, i);
  if (i >= s.size() || s[i] != '{') return false;
  i++;
  leer(s, i);
  if (i < s.size() && s[i] == '}') {
    i++;
  } else {
    while (true) {
      std::string name;
      leer(s, i);
      if (!string(s, i, name)) return false;
      leer(s, i);
      if (i >= s.size() || s[i] != ':') return false;
      i++;
      leer(s, i);
      if (i >= s.size()) return false;
      JsonWert w;
      char c = s[i];
      if (c == '"') {
        w.typ = JsonWert::Typ::Text;
        if (!string(s, i, w.text)) return false;
      } else if (c == '-' || (c >= '0' && c <= '9')) {
        w.typ = JsonWert::Typ::Zahl;
        if (!ganzeZahl(s, i, w.zahl)) return false;
      } else if (wort(s, i, "true")) {
        w.typ = JsonWert::Typ::Wahrheitswert;
        w.wahr = true;
      } else if (wort(s, i, "false")) {
        w.typ = JsonWert::Typ::Wahrheitswert;
        w.wahr = false;
      } else if (wort(s, i, "null")) {
        w.typ = JsonWert::Typ::Null;
      } else {
        return false;  // auch verschachtelte Objekte { und Listen [
      }
      aus.felder[name] = w;
      leer(s, i);
      if (i < s.size() && s[i] == ',') {
        i++;
        continue;
      }
      if (i < s.size() && s[i] == '}') {
        i++;
        break;
      }
      return false;
    }
  }
  leer(s, i);
  return i == s.size();  // nach dem Objekt darf nichts mehr kommen
}

}  // namespace json
