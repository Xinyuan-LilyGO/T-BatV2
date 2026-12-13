/**
 * SPDX-License-Identifier: MIT
 *
 * LilyGo T-BatV2 AXP517 power and charger example.
 *
 * The AXP517 PMIC IRQ pin is active low.  The PWRON button events are
 * reported through that pin and are handled in loop(), never in the ISR.
 */

#include <Arduino.h>
#include <Wire.h>

#ifndef TBATV2_PMIC_SDA
// Example ESP32-S3 host wiring; adjust to match your connections.
#define TBATV2_PMIC_SDA 40
#endif

#ifndef TBATV2_PMIC_SCL
#define TBATV2_PMIC_SCL 41
#endif

#ifndef TBATV2_PMIC_IRQ
#define TBATV2_PMIC_IRQ 42
#endif

static constexpr uint8_t AXP517_ADDRESS = 0x34;
static constexpr uint32_t I2C_FREQUENCY_HZ = 400000;

// T-BatV2 uses a single-cell Li-ion battery.
static constexpr uint16_t CHARGE_VOLTAGE_MV = 4200;
static constexpr uint16_t CHARGE_CURRENT_MA = 1024;

// Startup VINDPM threshold: 4.7 V. This is input droop regulation, not a
// maximum-voltage clamp. At this threshold the PMIC reduces input/charge load.
// For an actual marginal 4.7 V source, use 3900 instead, as explained in the
// dashboard example: a 4700 mV threshold can prevent charging from starting.
static constexpr uint16_t INPUT_VOLTAGE_LIMIT_MV = 4700;

namespace axp517 {

// BMU status and module control.
static constexpr uint8_t REG_STATUS0       = 0x00;
static constexpr uint8_t REG_STATUS1       = 0x01;
static constexpr uint8_t REG_INPUT_VOLTAGE = 0x16;
static constexpr uint8_t REG_MODULE_EN1    = 0x19;
static constexpr uint8_t REG_MPPT_CFG      = 0x22;

// Battery temperature protection and charger settings.
static constexpr uint8_t REG_TS_PIN_CFG    = 0x50;
static constexpr uint8_t REG_CHARGE_CURRENT = 0x62;
static constexpr uint8_t REG_CHARGE_VOLTAGE = 0x64;

// Interrupt control and status.
static constexpr uint8_t REG_IRQ_ENABLE0   = 0x40;
static constexpr uint8_t REG_IRQ_ENABLE1   = 0x41;
static constexpr uint8_t REG_IRQ_ENABLE2   = 0x42;
static constexpr uint8_t REG_IRQ_ENABLE3   = 0x43;
static constexpr uint8_t REG_IRQ_STATUS0   = 0x48;
static constexpr uint8_t REG_IRQ_STATUS1   = 0x49;
static constexpr uint8_t REG_IRQ_STATUS2   = 0x4A;
static constexpr uint8_t REG_IRQ_STATUS3   = 0x4B;

// ADC control and result registers.
static constexpr uint8_t REG_ADC_ENABLE    = 0x90;
static constexpr uint8_t REG_BAT_VOLT_H    = 0x91;
static constexpr uint8_t REG_BAT_VOLT_L    = 0x92;
static constexpr uint8_t REG_BAT_CURR_H    = 0x93;
static constexpr uint8_t REG_BAT_CURR_L    = 0x94;
static constexpr uint8_t REG_VBUS_CURR_H   = 0x97;
static constexpr uint8_t REG_VBUS_CURR_L   = 0x98;
static constexpr uint8_t REG_VBUS_VOLT_H   = 0x99;
static constexpr uint8_t REG_VBUS_VOLT_L   = 0x9A;
static constexpr uint8_t REG_ADC_DATA_SEL  = 0x9B;
static constexpr uint8_t REG_ADC_DATA_H    = 0x9C;
static constexpr uint8_t REG_ADC_DATA_L    = 0x9D;

} // namespace axp517

volatile bool pmicIrqPending = false;

void onPmicIrq()
{
    // Keep the ISR short.  Wire and Serial are used only from loop().
    pmicIrqPending = true;
}

bool writeRegister(uint8_t reg, uint8_t value)
{
    Wire.beginTransmission(AXP517_ADDRESS);
    Wire.write(reg);
    Wire.write(value);
    return Wire.endTransmission() == 0;
}

int readRegister(uint8_t reg)
{
    Wire.beginTransmission(AXP517_ADDRESS);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) {
        return -1;
    }

    if (Wire.requestFrom(AXP517_ADDRESS, static_cast<uint8_t>(1)) != 1 ||
            !Wire.available()) {
        return -1;
    }
    return Wire.read();
}

bool updateRegisterBits(uint8_t reg, uint8_t mask, uint8_t value)
{
    const int current = readRegister(reg);
    if (current < 0) {
        return false;
    }
    const uint8_t next = static_cast<uint8_t>((current & ~mask) | (value & mask));
    if (!writeRegister(reg, next)) return false;
    const int actual = readRegister(reg);
    if (actual < 0 || (actual & mask) != (next & mask)) {
        Serial.printf("Register 0x%02X: configuration readback failed\n", reg);
        return false;
    }
    return true;
}

bool readStablePair(uint8_t highReg, uint8_t lowReg, uint8_t &high, uint8_t &low)
{
    // The PMIC register window does not auto-increment on burst reads.
    // A conversion can roll over between the two byte reads.  Retry if the
    // high byte changed while the pair was being read.
    for (uint8_t attempt = 0; attempt < 3; ++attempt) {
        const int highBefore = readRegister(highReg);
        const int lowValue = readRegister(lowReg);
        const int highAfter = readRegister(highReg);
        if (highBefore < 0 || lowValue < 0 || highAfter < 0) {
            return false;
        }
        if (highBefore == highAfter) {
            high = static_cast<uint8_t>(highBefore);
            low = static_cast<uint8_t>(lowValue);
            return true;
        }
    }
    return false;
}

bool readMultiplexedAdc(uint8_t selector, uint16_t &raw)
{
    const int current = readRegister(axp517::REG_ADC_DATA_SEL);
    if (current < 0) {
        return false;
    }

    if ((current & 0x0F) != selector) {
        if (!writeRegister(axp517::REG_ADC_DATA_SEL,
                           static_cast<uint8_t>((current & 0xF0) | selector))) {
            return false;
        }
        // REG9C/REG9D still contains the previous channel briefly after the
        // selector changes.
        delay(10);
    }

    uint8_t high = 0;
    uint8_t low = 0;
    if (!readStablePair(axp517::REG_ADC_DATA_H, axp517::REG_ADC_DATA_L, high, low)) {
        return false;
    }
    raw = static_cast<uint16_t>(((high & 0x3F) << 8) | low);
    return true;
}

bool setInputVoltageLimit(uint16_t millivolts)
{
    if (millivolts < 3600) millivolts = 3600;
    if (millivolts > 16200) millivolts = 16200;
    const uint8_t code = static_cast<uint8_t>((millivolts - 3600) / 100 + 1);
    return updateRegisterBits(axp517::REG_INPUT_VOLTAGE, 0x7F, code);
}

uint16_t getInputVoltageLimit()
{
    const int value = readRegister(axp517::REG_INPUT_VOLTAGE);
    if (value < 0) return 0;
    const uint8_t code = static_cast<uint8_t>(value) & 0x7F;
    return code == 0 ? 3600 : static_cast<uint16_t>(3600 + (code - 1) * 100);
}

// REG64[2:0] voltage codes, in register order (not numerical order).
static constexpr uint16_t CHARGE_VOLTAGES_MV[] = {
    4000, 4100, 4200, 4350, 4400, 3800, 3600, 5000
};

bool setChargeVoltage(uint16_t millivolts)
{
    for (uint8_t code = 0; code < 8; ++code) {
        if (CHARGE_VOLTAGES_MV[code] == millivolts) {
            return updateRegisterBits(axp517::REG_CHARGE_VOLTAGE, 0x07, code);
        }
    }
    return false;
}

uint16_t getChargeVoltage()
{
    const int value = readRegister(axp517::REG_CHARGE_VOLTAGE);
    return value < 0 ? 0 : CHARGE_VOLTAGES_MV[value & 0x07];
}

bool setChargeCurrent(uint16_t milliamps)
{
    if (milliamps > 5120) milliamps = 5120;
    const uint8_t code = static_cast<uint8_t>(milliamps / 64);
    return updateRegisterBits(axp517::REG_CHARGE_CURRENT, 0x7F, code);
}

uint16_t getChargeCurrent()
{
    const int value = readRegister(axp517::REG_CHARGE_CURRENT);
    return value < 0 ? 0 : static_cast<uint16_t>(value & 0x7F) * 64;
}

bool enableModule(uint8_t reg, uint8_t bit, bool enable)
{
    return updateRegisterBits(reg, static_cast<uint8_t>(1U << bit),
                              enable ? static_cast<uint8_t>(1U << bit) : 0);
}

bool readAdcPair(uint8_t highReg, uint8_t lowReg, uint16_t &raw)
{
    uint8_t high = 0;
    uint8_t low = 0;
    if (!readStablePair(highReg, lowReg, high, low)) {
        return false;
    }
    // Battery current is a signed 16-bit result.  Apply the 14-bit mask only
    // at the call sites for voltage and VBUS-current channels.
    raw = static_cast<uint16_t>((high << 8) | low);
    return true;
}

void printAdcChannel(const char *label, const char *unit, uint8_t highReg,
                     uint8_t lowReg, float scale, bool signedValue, bool present)
{
    if (!present) {
        Serial.printf("%s: 0 %s (absent)\n", label, unit);
        return;
    }
    uint16_t raw = 0;
    if (!readAdcPair(highReg, lowReg, raw)) {
        Serial.printf("%s: read failed\n", label);
        return;
    }
    const float value = signedValue ? static_cast<int16_t>(raw) : (raw & 0x3FFF);
    Serial.printf("%s: %.1f %s\n", label, value * scale, unit);
}

void printAdcSample()
{
    const int status = readRegister(axp517::REG_STATUS0);
    if (status < 0) {
        Serial.println("ADC: failed to read battery/VBUS presence");
        return;
    }
    const bool vbusPresent = (status & 0x20) != 0;
    const bool batteryPresent = (status & 0x08) != 0;
    Serial.println("--- ADC ---");
    printAdcChannel("VBUS voltage", "mV", axp517::REG_VBUS_VOLT_H,
                    axp517::REG_VBUS_VOLT_L, 2.0f, false, vbusPresent);
    printAdcChannel("VBUS current", "mA", axp517::REG_VBUS_CURR_H,
                    axp517::REG_VBUS_CURR_L, 1.0f, false, vbusPresent);
    printAdcChannel("Battery voltage", "mV", axp517::REG_BAT_VOLT_H,
                    axp517::REG_BAT_VOLT_L, 1.0f, false, batteryPresent);
    printAdcChannel("Battery current", "mA", axp517::REG_BAT_CURR_H,
                    axp517::REG_BAT_CURR_L, 0.25f, true, batteryPresent);

    uint16_t raw = 0;
    if (readMultiplexedAdc(0x01, raw)) {
        Serial.printf("System voltage: %u mV\n", static_cast<unsigned>(raw));
    } else {
        Serial.println("System voltage: read failed");
    }
    if (readMultiplexedAdc(0x00, raw)) {
        Serial.printf("Die temperature: %.1f C\n", (3552.0f - raw) / 1.79f + 25.0f);
    } else {
        Serial.println("Die temperature: read failed");
    }
}

void printPmicStatus()
{
    const int status0 = readRegister(axp517::REG_STATUS0);
    const int status1 = readRegister(axp517::REG_STATUS1);
    if (status0 < 0 || status1 < 0) {
        Serial.println("PMIC status: read failed");
        return;
    }
    static const char *const states[] = {
        "trickle", "pre-charge", "constant-current", "constant-voltage",
        "done", "not charging", "reserved", "reserved"
    };
    const uint8_t state = (status0 & 0x28) == 0x28 ? status1 & 0x07 : 5;
    Serial.printf("VBUS: %s, battery: %s, VINDPM: %s, charge: %s\n",
                  status0 & 0x20 ? "present" : "absent",
                  status0 & 0x08 ? "present" : "absent",
                  status1 & 0x08 ? "active" : "inactive", states[state]);
    const int mppt = readRegister(axp517::REG_MPPT_CFG);
    if (mppt >= 0) {
        Serial.printf("MPPT software: %s, hardware: %s\n",
                      mppt & 0x01 ? "enabled" : "disabled",
                      mppt & 0x02 ? "active" : "inactive");
    } else {
        Serial.println("MPPT status: read failed");
    }
}

bool clearInterruptStatus(uint8_t status0, uint8_t status1,
                          uint8_t status2, uint8_t status3)
{
    // IRQ status registers are write-one-to-clear.  Clear only the bits that
    // were observed; a different event arriving meanwhile is retained.
    bool ok = true;
    if (status0) ok &= writeRegister(axp517::REG_IRQ_STATUS0, status0);
    if (status1) ok &= writeRegister(axp517::REG_IRQ_STATUS1, status1);
    if (status2) ok &= writeRegister(axp517::REG_IRQ_STATUS2, status2);
    if (status3) ok &= writeRegister(axp517::REG_IRQ_STATUS3, status3);
    return ok;
}

void printInterruptEvents(uint8_t status0, uint8_t status1,
                          uint8_t status2, uint8_t status3)
{
    if (status0 & 0x01) Serial.println("[IRQ] VBUS fault");
    if (status0 & 0x02) Serial.println("[IRQ] VBUS over-voltage");
    if (status0 & 0x04) Serial.println("[IRQ] Boost over-voltage");

    if (status1 & 0x80) Serial.println("[IRQ] VBUS inserted");
    if (status1 & 0x40) Serial.println("[IRQ] VBUS removed");
    if (status1 & 0x20) Serial.println("[IRQ] Battery inserted");
    if (status1 & 0x10) Serial.println("[IRQ] Battery removed");
    if (status1 & 0x08) Serial.println("[IRQ] PWRON short press");
    if (status1 & 0x04) Serial.println("[IRQ] PWRON long press");
    if (status1 & 0x02) Serial.println("[IRQ] PWRON negative edge");
    if (status1 & 0x01) Serial.println("[IRQ] PWRON positive edge");

    if (status2 & 0x20) Serial.println("[IRQ] Battery FET over-current");
    if (status2 & 0x10) Serial.println("[IRQ] Charge done");
    if (status2 & 0x08) Serial.println("[IRQ] Charge started");
    if (status2 & 0x04) Serial.println("[IRQ] Die over-temperature");
    if (status2 & 0x02) Serial.println("[IRQ] Charge safety timer");
    if (status2 & 0x01) Serial.println("[IRQ] Battery over-voltage");

    if (status3 & 0x10) Serial.println("[IRQ] Battery over-temperature: charge stopped");
    if (status3 & 0x08) Serial.println("[IRQ] Battery over-temperature while charging");
    if (status3 & 0x04) Serial.println("[IRQ] Battery under-temperature while charging");
    if (status3 & 0x02) Serial.println("[IRQ] Battery over-temperature while working");
    if (status3 & 0x01) Serial.println("[IRQ] Battery under-temperature while working");
}

bool servicePmicInterrupt()
{
    static uint32_t lastAttempt = 0;
    // A held-low IRQ or I2C fault must not starve the periodic ADC output.
    if (millis() - lastAttempt < 20) return false;
    if (!pmicIrqPending && digitalRead(TBATV2_PMIC_IRQ) != LOW) {
        return false;
    }
    lastAttempt = millis();

    noInterrupts();
    pmicIrqPending = false;
    interrupts();

    bool handled = false;
    for (uint8_t attempt = 0; attempt < 8; ++attempt) {
        const int status0 = readRegister(axp517::REG_IRQ_STATUS0);
        const int status1 = readRegister(axp517::REG_IRQ_STATUS1);
        const int status2 = readRegister(axp517::REG_IRQ_STATUS2);
        const int status3 = readRegister(axp517::REG_IRQ_STATUS3);
        if (status0 < 0 || status1 < 0 || status2 < 0 || status3 < 0) {
            Serial.println("[IRQ] Failed to read PMIC interrupt status");
            break;
        }

        if (!(status0 || status1 || status2 || status3)) break;
        handled = true;
        Serial.printf("[IRQ] raw=%02X %02X %02X %02X\n",
                      status0, status1, status2, status3);
        printInterruptEvents(static_cast<uint8_t>(status0),
                             static_cast<uint8_t>(status1),
                             static_cast<uint8_t>(status2),
                             static_cast<uint8_t>(status3));
        if (!clearInterruptStatus(static_cast<uint8_t>(status0),
                                  static_cast<uint8_t>(status1),
                                  static_cast<uint8_t>(status2),
                                  static_cast<uint8_t>(status3))) {
            Serial.println("[IRQ] Failed to clear PMIC interrupt status");
            break;
        }
        delay(2);
        if (digitalRead(TBATV2_PMIC_IRQ) != LOW) break;
    }

    return handled;
}

bool configurePmic()
{
    // Make the input limit the first PMIC configuration write, before
    // applying the battery profile and enabling charging.
    if (!setInputVoltageLimit(INPUT_VOLTAGE_LIMIT_MV)) {
        Serial.println("Failed to set input voltage limit");
        enableModule(axp517::REG_MODULE_EN1, 1, false);
        return false;
    }
    Serial.print("Input voltage limit: ");
    Serial.print(getInputVoltageLimit());
    Serial.println(" mV");

    // Pause charging while applying the battery profile.
    if (!enableModule(axp517::REG_MODULE_EN1, 1, false)) return false;
    if (!setChargeVoltage(CHARGE_VOLTAGE_MV)) {
        Serial.println("Failed to set charge voltage");
        return false;
    }
    if (!setChargeCurrent(CHARGE_CURRENT_MA)) {
        Serial.println("Failed to set charge current");
        return false;
    }

    // Match the dashboard example for a battery without an NTC. For a
    // suitable connected NTC, change 0x10 to 0x04 and enable ADC bit 1 below.
    if (!updateRegisterBits(axp517::REG_TS_PIN_CFG, 0x1C, 0x10)) {
        Serial.println("Failed to disable battery TS protection");
        return false;
    }

    // BAT voltage/current, VBUS voltage/current, VSYS and die temperature.
    // The TS ADC bit is intentionally left disabled.
    if (!updateRegisterBits(axp517::REG_ADC_ENABLE, 0xFF, 0xFD)) {
        Serial.println("Failed to enable ADC channels");
        return false;
    }

    if (!enableModule(axp517::REG_MPPT_CFG, 0, true)) {
        Serial.println("Failed to enable MPPT");
        return false;
    }
    delay(20);

    const int mppt = readRegister(axp517::REG_MPPT_CFG);
    if (mppt < 0 || !(mppt & 0x01)) {
        Serial.println("Failed to verify MPPT enable");
        return false;
    }
    Serial.println("MPPT: enabled");

    if (!enableModule(axp517::REG_MODULE_EN1, 3, true) ||
            !enableModule(axp517::REG_MODULE_EN1, 1, true)) {
        Serial.println("Failed to enable buck/charger modules");
        return false;
    }

    Serial.print("Charge voltage: ");
    Serial.print(getChargeVoltage());
    Serial.println(" mV");
    Serial.print("Charge current: ");
    Serial.print(getChargeCurrent());
    Serial.println(" mA");
    return true;
}

bool configureInterrupts()
{
    // Enable VBUS/fault events, all PWRON/button edge events, battery events,
    // and charger state/fault events. Access each register separately.
    bool ok = true;
    ok &= updateRegisterBits(axp517::REG_IRQ_ENABLE0, 0x07, 0x07);
    ok &= updateRegisterBits(axp517::REG_IRQ_ENABLE1, 0xFF, 0xFF);
    ok &= updateRegisterBits(axp517::REG_IRQ_ENABLE2, 0x3F, 0x3F);
    ok &= updateRegisterBits(axp517::REG_IRQ_ENABLE3, 0x1F, 0x1F);

    // Clear stale power-on/button events before connecting the GPIO ISR.
    ok &= clearInterruptStatus(0xFF, 0xFF, 0xFF, 0xFF);
    if (!ok) {
        Serial.println("Failed to configure PMIC interrupts");
    }
    return ok;
}

void setup()
{
    Serial.begin(115200);
    delay(500);
    Serial.println("\n=== T-BatV2 AXP517 power example ===");

    if (!Wire.begin(TBATV2_PMIC_SDA, TBATV2_PMIC_SCL)) {
        Serial.println("Failed to start I2C; check the configured pins");
        while (true) delay(1000);
    }
    Wire.setClock(I2C_FREQUENCY_HZ);

    Wire.beginTransmission(AXP517_ADDRESS);
    if (Wire.endTransmission() != 0) {
        Serial.println("AXP517 was not found at I2C address 0x34");
        while (true) delay(1000);
    }
    Serial.println("AXP517 I2C probe: OK");
    Serial.printf("I2C: SDA=%d, SCL=%d, address=0x%02X, IRQ=%d\n",
                  TBATV2_PMIC_SDA, TBATV2_PMIC_SCL, AXP517_ADDRESS, TBATV2_PMIC_IRQ);

    if (!configurePmic()) {
        Serial.println("AXP517 configuration failed; check power and I2C wiring");
        while (true) delay(1000);
    }
    if (!configureInterrupts()) {
        while (true) delay(1000);
    }

    pinMode(TBATV2_PMIC_IRQ, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(TBATV2_PMIC_IRQ), onPmicIrq, FALLING);
    printPmicStatus();
    Serial.println("Waiting for PWRON button and PMIC events...");
}

void loop()
{
    static uint32_t lastSample = 0;

    servicePmicInterrupt();

    if (millis() - lastSample >= 2000) {
        lastSample = millis();
        printPmicStatus();
        printAdcSample();
    }

    delay(10);
}
