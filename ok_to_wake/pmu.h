#pragma once
// Minimal AXP2101 PMU reader over Wire (I2C address 0x34).
// Avoids pulling in the full XPowersLib dependency while giving accurate
// battery %, voltage, charging state, and USB (VBUS) presence.

#include <Arduino.h>
#include <Wire.h>

#define AXP2101_ADDR               0x34
#define AXP2101_REG_STATUS1        0x00
#define AXP2101_REG_STATUS2        0x01
#define AXP2101_REG_IC_TYPE        0x03
#define AXP2101_REG_ADC_CTRL       0x30
#define AXP2101_REG_VBAT_H         0x34
#define AXP2101_REG_VBAT_L         0x35
#define AXP2101_REG_BAT_DET_CTRL   0x68
#define AXP2101_REG_BAT_PERCENT    0xA4

struct PowerStatus {
  bool pmuOk = false;
  bool usbPlugged = false;
  bool batteryPresent = false;
  bool charging = false;
  int batteryPct = -1;       // 0..100, or -1 if no battery / no PMU
  uint16_t batteryMv = 0;
};

class AXP2101Reader {
 public:
  bool begin() {
    Wire.beginTransmission(AXP2101_ADDR);
    if (Wire.endTransmission() != 0) {
      ok_ = false;
      return false;
    }
    uint8_t id = readReg(AXP2101_REG_IC_TYPE);
    // AXP2101 chip ID has 0x4A in bits [5:4]=0x00? Actual datasheet chip ID is 0x4A (masked 0xCF == 0x4A).
    if ((id & 0xCF) != 0x4A && id != 0x4A) {
      // Still accept if it ACKed and returns a plausible non-FF ID on this board
      if (id == 0xFF || id == 0x00) {
        ok_ = false;
        return false;
      }
    }
    // Enable battery voltage ADC (bit 0) and battery presence detection (bit 0)
    setBit(AXP2101_REG_ADC_CTRL, 0);
    setBit(AXP2101_REG_BAT_DET_CTRL, 0);
    ok_ = true;
    return true;
  }

  PowerStatus read() {
    PowerStatus st;
    st.pmuOk = ok_;
    if (!ok_) return st;

    uint8_t s1 = readReg(AXP2101_REG_STATUS1);
    uint8_t s2 = readReg(AXP2101_REG_STATUS2);

    bool vbusGood = (s1 & (1 << 5)) != 0;
    bool vbusIn = ((s2 & (1 << 3)) == 0) && vbusGood;
    st.usbPlugged = vbusIn;
    st.batteryPresent = (s1 & (1 << 3)) != 0;
    st.charging = ((s2 >> 5) & 0x03) == 0x01;

    if (st.batteryPresent) {
      uint8_t hi = readReg(AXP2101_REG_VBAT_H) & 0x1F;
      uint8_t lo = readReg(AXP2101_REG_VBAT_L);
      st.batteryMv = ((uint16_t)hi << 8) | lo;
      uint8_t pct = readReg(AXP2101_REG_BAT_PERCENT);
      if (pct <= 100) st.batteryPct = pct;
    }
    return st;
  }

  bool isOk() const { return ok_; }

 private:
  bool ok_ = false;

  uint8_t readReg(uint8_t reg) {
    Wire.beginTransmission(AXP2101_ADDR);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return 0xFF;
    Wire.requestFrom((uint8_t)AXP2101_ADDR, (uint8_t)1);
    return Wire.available() ? Wire.read() : 0xFF;
  }

  void writeReg(uint8_t reg, uint8_t val) {
    Wire.beginTransmission(AXP2101_ADDR);
    Wire.write(reg);
    Wire.write(val);
    Wire.endTransmission();
  }

  void setBit(uint8_t reg, uint8_t bit) {
    uint8_t v = readReg(reg);
    if (v != 0xFF) writeReg(reg, v | (1 << bit));
  }
};
