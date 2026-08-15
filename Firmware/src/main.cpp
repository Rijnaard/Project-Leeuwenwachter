#include <Arduino.h>
#include <Wire.h>
#include <U8g2lib.h>
#include <Adafruit_NeoPixel.h>

#define LED_PIN   18
#define LED_COUNT 10

Adafruit_NeoPixel leds(LED_COUNT, LED_PIN, NEO_GRB + NEO_KHZ800);





// Project Leeuwenwachter
// OLED: 1.3" SH1106 128x64 I2C
// ESP32: SDA = GPIO21, SCL = GPIO22

U8G2_SH1106_128X64_NONAME_F_HW_I2C u8g2(
    U8G2_R0,
    U8X8_PIN_NONE,
    22,   // SCL
    21    // SDA
);

void setup()
{
    Serial.begin(115200);
    delay(1000);

    Serial.println();
    Serial.println("==============================");
    Serial.println("PROJECT LEEUWENWACHTER");
    Serial.println("Firmware gestart");
    Serial.println("==============================");

    // OLED starten
    u8g2.begin();

    // Tekst op OLED
    u8g2.clearBuffer();

    u8g2.setFont(u8g2_font_6x12_tf);
    u8g2.drawStr(0, 18, "PROJECT");
    u8g2.drawStr(0, 34, "LEEUWENWACHTER");
    u8g2.drawStr(0, 54, "Firmware gestart");

    u8g2.sendBuffer();
    // WS2812B starten
leds.begin();
leds.clear();

// Ogen: LED 0 en LED 1
leds.setPixelColor(0, leds.Color(255, 0, 0));   // oog 1 rood
leds.setPixelColor(1, leds.Color(0, 0, 255));   // oog 2 blauw

// LED 2 t/m 9 blijven uit
leds.show();

Serial.println("WS2812B gestart: 2 ogen actief");
}

void loop()
{
    // Wordt later gevuld
}