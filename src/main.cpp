//+------------------------------------------------------------------------
//
// Two Feathers LLC - (c) 2024 Robert Nelson. All Rights Reserved.
//
// File: main.cpp (Created for the Sterilizer Puzzle as part of the Lab Rats Escape Room)
//
// Description:
//
//      The Sterilizer puzzle is solved when three rotary knobs and one push-button 
//      are positioned correctly. The controls are wired in series, so the ESP32 
//      only needs to monitor a single digital input using INPUT_PULLUP. 
//
//      When the input is pulled LOW (all switches in the correct position), 
//      the puzzle is considered solved. This triggers the flames and pump 
//      relays, releases the magnetic lock, and changes the LED pattern. 
//
//      A reset command (from MQTT or game master) returns the puzzle to the 
//      unsolved state and restores initial outputs.
//
// History:         
//      2024-01-01   Robert Nelson   Initial Release
//      2025-08-17   Robert Nelson   Rewrite to single input (series-wired switches)
//
//+------------------------------------------------------------------------

// Includes
#include <WiFiFunctions.h>
#include <Arduino.h>
#include <ArduinoOTA.h>
#include "esp_secrets.h"
#include <SPI.h>
#include "MqttCommandLookup.h"
#include "lights.h"
#include "esp_system.h"

// MQTT topics and IDs
const char DeviceTopic[] = "ToDevice/Sterilizer";
const char HostTopic[] = "ToHost/Sterilizer";
const char deviceID[] = "Sterilizer";

// DEFINES
#define DEBUG
#define NUM_LEDS 22
const int StripPin = 14; // Pin for the NeoPixel strip

NeoPatterns leds(NUM_LEDS, StripPin, NEO_GRB + NEO_KHZ800, nullptr); // Initialize NeoPatterns with 22 LEDs, pin 14, and GRB color order

// Function Declarations
void onSolve();
void onReset();
void mqttCallback(char *, byte *, unsigned int);
void mqttSetup();
void mqttLoop();
void wifiSetup();
void checkWiFi();
void setupOTA();
void handleOTA();
void onLock();
void onUnlock();

// CONSTANTS
int Rotary = 27;
const int Pump = 26;
const int Flames = 33;
const int MagLock = 25;

int LedBright = 120;

bool solveTriggered = false; // Flag to indicate if the solve sequence has been triggered
bool ledSequenceStarted = false; // Flag to indicate if the LED sequence has started

unsigned long lastSolveAttempt = 0;
const unsigned long debounceTime = 500; // milliseconds

unsigned long solveStart = 0; // Timer for solve sequence


enum PuzzleState
{
  Initializing,
  Running,
  Solved
};

PuzzleState puzzle = Initializing;

void setup()
{

  // Initialize serial and wait for port to open:
  Serial.begin(115200);
  Serial.printf("Reset reason: %d\n", (int)esp_reset_reason());
  // Setup the WiFi and MQTT services
  wifiSetup();
  setupOTA();
  delay(500); // Slow down the output
  mqttSetup();
  delay(500); // Slow down the output

#ifdef DEBUG
  Serial.println("Sterilizer initializing");
  delay(250); // Slow down the output
#endif

  // Setup OTA functionality

  // Set the Rotary switch pin as input
  pinMode(Rotary, INPUT_PULLUP);
  Serial.println("Rotary switch pin set as input with pull-up resistor");
  delay(500); // Slow down the output

  // Set the relay pins as output and ensure locks are magnetized and pump/flames are off
  pinMode(Flames, OUTPUT);
  pinMode(Pump, OUTPUT);
  pinMode(MagLock, OUTPUT);
  Serial.println("Relay pins set as output");
  delay(500); // Slow down the output

  Serial.print("Rotary pin state at startup: ");
  Serial.println(digitalRead(Rotary) == LOW ? "LOW (Solved)" : "HIGH (Unsolved)");

  digitalWrite(Flames, LOW);
  Serial.println("Flames turned off");
  delay(500); // Slow down the output
  digitalWrite(Pump, LOW);
  Serial.println("Pump turned off");
  delay(500); // Slow down the output
  digitalWrite(MagLock, HIGH);
  Serial.println("MagLock set to HIGH (locked)");
  delay(500); // Slow down the output

#ifdef DEBUG
  Serial.println("LED's initializing");
#endif

  leds.begin();                  // Initialize the NeoPatterns object
  leds.setBrightness(LedBright); // Set the brightness of the LEDs

  leds.ActivePattern = none;
  leds.Interval = 100;           // arbitrary safe default
  leds.lastUpdate = millis();    // "now" so Update() won't run anything accidentally

  // Cycle the lights blue
  for (int x = 0; x < NUM_LEDS; x++)
  {
    leds.setPixelColor(x, leds.Color(0, 0, 255)); // Set each LED to blue
  }
  leds.show(); // Update the strip to show the blue color
  delay(500);

  // Cycle the lights off
  for (int x = 0; x < NUM_LEDS; x++)
  {
    leds.setPixelColor(x, leds.Color(0, 0, 0)); // Set each LED to off
  }
  leds.show(); // Update the strip to show the off state
  delay(500);
  leds.ColorSet(leds.Color(255, 0, 0), 0, NUM_LEDS); // Set all LEDs to red
  leds.show();                                       // Update the strip to show the red color
  delay(500);
  Serial.println("Sterilizer setup complete. Lights should be Red.");
}

void loop()
{
  checkWiFi();
  handleOTA();
  mqttLoop();

  // Check the state of the rotary switch
  #ifdef DEBUG
  //Serial.print("Rotary switch pin state: ");
  //Serial.println(digitalRead(Rotary) == LOW ? "LOW (Solved)" : "HIGH (Unsolved)");

  #endif
  // Switch action based on the current state of the puzzle
  switch (puzzle)
  {
    case Initializing:{
      puzzle = Running;
      break;
    }
  case Running:
  {
    if (digitalRead(Rotary) == LOW && !solveTriggered && millis() - lastSolveAttempt > debounceTime)
    {
      lastSolveAttempt = millis();
      solveTriggered = true; // Set the flag to indicate solve sequence has been triggered
      onSolve();
      Serial.println(F("Sterilizer Solved!"));
    }
    else if (solveTriggered)
    {
      onSolve(); // If the solve sequence has been triggered, run the solve function
    }
    break;
  }
  case Solved:
  {
    break;
  }
  }
  
  leds.Update(); // Update the LED pattern
}

void onSolve()
{
  if (solveStart == 0)
  {        
    #ifdef DEBUG
    Serial.println("Starting solve sequence...");
    #endif
    puzzle = Running;
    solveStart = millis();      // Start the timer
    solveTriggered = true; // Set the flag to indicate solve sequence has been triggered
    digitalWrite(Flames, HIGH); // Turn on flames
    #ifdef DEBUG
    Serial.println("Flames turned on");
    #endif

    }
  
  unsigned long elapsed = millis() - solveStart;
   
    if (elapsed >= 2000 && !ledSequenceStarted)
    {                           // After 2 seconds
      digitalWrite(Pump, HIGH); // Turn on pump
      #ifdef DEBUG
      Serial.println("Pump turned on");
      #endif
      // Set color effect while pump is on
      leds.ColorSet(leds.Color(0, 0, 255), 0, NUM_LEDS); // Blue color leds                                       
      // Update the LED pattern
      leds.show();
      ledSequenceStarted = true; // Set the flag to indicate the LED sequence has started
    }

    if (elapsed >= 7000)
    {                          // After 7 seconds total
      digitalWrite(Pump, LOW); // Turn off pump
      #ifdef DEBUG
      Serial.println("Pump turned off");
      #endif
      digitalWrite(Flames, LOW); // Turn off flames
      #ifdef DEBUG
      Serial.println("Flames turned off");
      #endif
      leds.ColorSet(leds.Color(0, 255, 0), 0, NUM_LEDS); // Set all LEDs to green
      #ifdef DEBUG
      Serial.println("LEDs set to green");
      #endif
      leds.show(); // Update the strip to show the green color
      delay(500); // Allow time for the LEDs to show the green color
      onUnlock();  // Unlock the maglock
      Serial.println("About to publish to MQTT...");
      MQTTclient.publish(HostTopic, "Sterilizer puzzle has been solved! Awaiting Reset.", true);
      puzzle = Solved; // Update puzzle state
      solveStart = 0;
      solveTriggered = false;
      Serial.println("Sterilizer puzzle solved and published to MQTT.");
    }
}

void onReset()
{
#ifdef DEBUG
  Serial.println("Sterilizer has just been reset!");
#endif

  digitalWrite(Pump, LOW);
  digitalWrite(Flames, LOW);
  onLock(); // Lock the maglock
  leds.ColorWipe(leds.Color(0, 255, 0), 50, 0, NUM_LEDS); // Green color wipe

  unsigned long resetStart = millis();
  while (millis() - resetStart < 1500) {
    handleOTA();
    leds.Update();
    delay(1);                       // <— yield to watchdog
  }

  leds.ActivePattern = none;        // <— stop the running pattern
  leds.ColorSet(leds.Color(255,0,0), 0, NUM_LEDS); // solid red
  leds.show();

  MQTTclient.publish(HostTopic, "Sterilizer has been reset!", true);
  solveTriggered = false;
  ledSequenceStarted = false;
  solveStart = 0;
  puzzle = Running;
}

void onLock()
{

  digitalWrite(MagLock, HIGH); // Lock the maglock
}

void onUnlock()
{
  digitalWrite(MagLock, LOW); // Unlock the maglock
}

void setupOTA()
{
  ArduinoOTA.setHostname(deviceID);

#ifdef SECRET_OTA_PASS
  ArduinoOTA.setPassword(SECRET_OTA_PASS);
#endif

  ArduinoOTA
      .onStart([]() {
        const char *type = (ArduinoOTA.getCommand() == U_FLASH) ? "sketch" : "filesystem";
        Serial.print("OTA update starting: ");
        Serial.println(type);

        digitalWrite(Pump, LOW);
        digitalWrite(Flames, LOW);
      })
      .onEnd([]() {
        Serial.println("\nOTA update complete");
      })
      .onProgress([](unsigned int progress, unsigned int total) {
        Serial.printf("OTA progress: %u%%\r", (progress * 100) / total);
      })
      .onError([](ota_error_t error) {
        Serial.printf("OTA error[%u]: ", error);
        if (error == OTA_AUTH_ERROR)
          Serial.println("auth failed");
        else if (error == OTA_BEGIN_ERROR)
          Serial.println("begin failed");
        else if (error == OTA_CONNECT_ERROR)
          Serial.println("connect failed");
        else if (error == OTA_RECEIVE_ERROR)
          Serial.println("receive failed");
        else if (error == OTA_END_ERROR)
          Serial.println("end failed");
      });

  ArduinoOTA.begin();
  Serial.print("OTA ready. Hostname: ");
  Serial.println(deviceID);
}

void handleOTA()
{
  if (WiFi.status() == WL_CONNECTED)
  {
    ArduinoOTA.handle();
  }
}
