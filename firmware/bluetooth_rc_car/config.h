// Pin map and tuning values for the Bluetooth car with obstacle stop.
// Change these to match your wiring; the sketch itself does not need editing.
#pragma once

#include <Arduino.h>

// ---- Bluetooth module (HC-05 / HC-06) -------------------------------------
// Arduino pin 10 receives from the module's TXD.
// Arduino pin 11 sends to the module's RXD through a 1k/2k voltage divider,
// because the module's RXD pin is 3.3 V.
const uint8_t BT_RX_PIN = 10;
const uint8_t BT_TX_PIN = 11;
const long BT_BAUD = 9600;  // HC-05 / HC-06 factory default

// SoftwareSerial (pins 10/11) turns interrupts off for about 1 ms per character
// it sends or receives, which can delay the echo timing (see README). Set this
// to 1 to use the hardware serial port instead: module TXD to D0, module RXD to
// D1 through the same divider. Pins 10/11 are then unused, the USB Serial
// Monitor shares the port (it shows the replies, but typing commands only works
// with the module unplugged), and the module must be unplugged from D0 while
// uploading.
#define BT_ON_HARDWARE_SERIAL 0

// ---- L298N motor driver -----------------------------------------------------
const uint8_t LEFT_EN_PIN = 5;     // ENA (PWM)
const uint8_t LEFT_IN1_PIN = 7;    // IN1
const uint8_t LEFT_IN2_PIN = 8;    // IN2
const uint8_t RIGHT_EN_PIN = 6;    // ENB (PWM)
const uint8_t RIGHT_IN1_PIN = 9;   // IN3
const uint8_t RIGHT_IN2_PIN = 12;  // IN4

// Flip a side if that wheel turns the wrong way (instead of rewiring).
const bool LEFT_MOTOR_REVERSED = false;
const bool RIGHT_MOTOR_REVERSED = false;

// ---- HC-SR04 ultrasonic sensor (facing forward) ---------------------------------
const uint8_t TRIG_PIN = 4;
const uint8_t ECHO_PIN = 2;  // must be an interrupt pin: 2 or 3 on the Uno

const uint8_t STATUS_LED_PIN = LED_BUILTIN;  // lights while forward driving is blocked

// ---- Driving -----------------------------------------------------------------
const uint8_t DEFAULT_SPEED = 200;  // PWM 0-255
const uint8_t MIN_SPEED = 90;       // most hobby gear motors stall below this
// Inner-wheel speed on diagonal moves, as a share of the outer wheel. The inner
// wheel never runs below MIN_SPEED: it is raised to MIN_SPEED (a gentler curve
// at low speeds), or stopped so the car pivots on it when the outer wheel is
// at MIN_SPEED itself.
const float TURN_RATIO = 0.4;

// Stop the car if no drive command arrives for this long (lost connection,
// phone out of range). Bluetooth RC apps resend the command while a button is
// held. Set to 0 to disable if your app sends each command only once.
const unsigned long COMMAND_TIMEOUT_MS = 700;

// ---- Obstacle stop -------------------------------------------------------------
const int STOP_DISTANCE_CM = 20;    // forward driving is blocked at or below this
const int CLEAR_MARGIN_CM = 5;      // must read STOP + margin to unblock (no flicker)
// Valid readings in a row at STOP + margin or more before forward driving is
// allowed again (at least 1). A missed echo never counts and restarts the count.
// Also the number of valid readings that ends a sensor fault.
const uint8_t CLEAR_READINGS = 3;
const int SLOW_DISTANCE_CM = 50;    // forward speed is capped inside this; 0 disables
const uint8_t SLOW_ZONE_SPEED = 130;
const int MIN_VALID_CM = 2;         // the HC-SR04 can't measure closer than ~2 cm

const unsigned long PING_INTERVAL_MS = 60;  // ~16 readings per second
const unsigned long ECHO_TIMEOUT_MS = 30;   // no echo by then = no reading (~5 m)

// Sensor fault: if the sensor doesn't answer at all (its ECHO pin never goes
// high) for this many pings in a row, forward driving is blocked until valid
// readings return. 8 x 60 ms = about half a second.
const uint8_t SENSOR_FAULT_PINGS = 8;
