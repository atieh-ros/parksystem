// Produktive Schranke: Servo der Ausfahrt an GP8 von Pico 1
#pragma once
#include <Arduino.h>
#include <Servo.h>
#include "../logik/schnittstellen.h"

class ServoSchranke : public Schranke {
 public:
  ServoSchranke(const char* name, int pin, int winkelZu, int winkelOffen)
      : name_(name), pin_(pin), zu_(winkelZu), offen_(winkelOffen) {}

  void begin() {
    servo_.attach(pin_, 500, 2400);
    servo_.write(zu_);
  }
  bool oeffnen() override {
    servo_.write(offen_);
    Serial.printf("Schranke %s offen\n", name_);
    return true;
  }
  void schliessen() override {
    servo_.write(zu_);
    Serial.printf("Schranke %s geschlossen\n", name_);
  }

 private:
  Servo servo_;
  const char* name_;
  int pin_;
  int zu_;
  int offen_;
};
