// Bluetooth RC car with obstacle stop
//
// An Arduino Uno drives a two-motor car through an L298N driver. Commands arrive
// as single characters from a Bluetooth RC-car app on an Android phone (HC-05 /
// HC-06 module), or from the USB Serial Monitor for bench testing.
//
// An HC-SR04 ultrasonic sensor at the front measures the distance ahead about 16
// times a second. Inside SLOW_DISTANCE_CM the forward speed is capped; at
// STOP_DISTANCE_CM the car stops and refuses to drive forward until the path is
// clear. Reversing and turning still work, so the driver can steer away.
//
// The echo is timed with an interrupt and everything else runs from loop() with
// millis(): no delay() and no pulseIn(), so the car never stops listening.

#include <SoftwareSerial.h>
#include "config.h"

enum DriveMode {
  DRIVE_STOP,
  DRIVE_FORWARD,
  DRIVE_BACKWARD,
  DRIVE_LEFT,
  DRIVE_RIGHT,
  DRIVE_FORWARD_LEFT,
  DRIVE_FORWARD_RIGHT,
  DRIVE_BACKWARD_LEFT,
  DRIVE_BACKWARD_RIGHT
};

const char *const DRIVE_NAMES[] = {
  "stop", "forward", "backward", "left", "right",
  "forward-left", "forward-right", "backward-left", "backward-right"
};

// Function prototypes (declared here so the enum is known before use).
void handleCommand(char command);
void drive(DriveMode mode);
void applyDrive(DriveMode mode);
void setMotor(uint8_t enPin, uint8_t in1Pin, uint8_t in2Pin, bool reversed, int value);
void setSpeed(uint8_t newSpeed);
uint8_t effectiveSpeed(DriveMode mode);
bool isForward(DriveMode mode);
void enforceDriveTimeout();
void updateDistance();
void sendPing();
void onEcho();
void enforceObstacleRules();
void reportStatus();
void sendLine(const char *text);

SoftwareSerial bluetooth(BT_RX_PIN, BT_TX_PIN);

uint8_t speed = DEFAULT_SPEED;
DriveMode currentDrive = DRIVE_STOP;
unsigned long lastDriveCommandAt = 0;

// Distance sensing. The interrupt records the echo pulse width; loop() reads it.
volatile unsigned long echoStartedAt = 0;
volatile unsigned long echoWidthUs = 0;
volatile bool echoReady = false;
unsigned long lastPingAt = 0;
bool awaitingEcho = false;
long distanceCm = -1;  // -1 = no echo (nothing within range)

bool forwardBlocked = false;
bool inSlowZone = false;

void setup() {
  const uint8_t motorPins[] = {
    LEFT_EN_PIN, LEFT_IN1_PIN, LEFT_IN2_PIN,
    RIGHT_EN_PIN, RIGHT_IN1_PIN, RIGHT_IN2_PIN
  };
  for (uint8_t pin : motorPins) {
    pinMode(pin, OUTPUT);
  }
  applyDrive(DRIVE_STOP);

  pinMode(TRIG_PIN, OUTPUT);
  digitalWrite(TRIG_PIN, LOW);
  pinMode(ECHO_PIN, INPUT);
  pinMode(STATUS_LED_PIN, OUTPUT);
  attachInterrupt(digitalPinToInterrupt(ECHO_PIN), onEcho, CHANGE);

  Serial.begin(9600);
  bluetooth.begin(BT_BAUD);
  sendLine("Bluetooth car ready. Send ? for status.");
}

void loop() {
  while (bluetooth.available() > 0) {
    handleCommand((char)bluetooth.read());
  }
  while (Serial.available() > 0) {
    handleCommand((char)Serial.read());
  }
  updateDistance();
  enforceObstacleRules();
  enforceDriveTimeout();
}

// ---- Commands ------------------------------------------------------------------

void handleCommand(char command) {
  switch (command) {
    case 'F': drive(DRIVE_FORWARD); break;
    case 'B': drive(DRIVE_BACKWARD); break;
    case 'L': drive(DRIVE_LEFT); break;
    case 'R': drive(DRIVE_RIGHT); break;
    case 'G': drive(DRIVE_FORWARD_LEFT); break;
    case 'I': drive(DRIVE_FORWARD_RIGHT); break;
    case 'H': drive(DRIVE_BACKWARD_LEFT); break;
    case 'J': drive(DRIVE_BACKWARD_RIGHT); break;
    case 'S': drive(DRIVE_STOP); break;
    case 'D': drive(DRIVE_STOP); break;  // the app's "stop all" button
    case 'q': setSpeed(255); break;      // full speed
    case '?': reportStatus(); break;

    default:
      // '0'..'9' are the speed slider steps in most Bluetooth RC apps.
      if (command >= '0' && command <= '9') {
        int step = command - '0';
        setSpeed(MIN_SPEED + step * (255 - MIN_SPEED) / 10);
      }
      // Anything else (lights/horn buttons, line endings) is ignored.
      break;
  }
}

// ---- Driving -------------------------------------------------------------------

bool isForward(DriveMode mode) {
  return mode == DRIVE_FORWARD || mode == DRIVE_FORWARD_LEFT || mode == DRIVE_FORWARD_RIGHT;
}

void drive(DriveMode mode) {
  lastDriveCommandAt = millis();
  if (forwardBlocked && isForward(mode)) {
    mode = DRIVE_STOP;  // don't drive into the obstacle; reverse and turns still work
  }
  if (mode != currentDrive) {
    applyDrive(mode);
  }
}

// Speed actually used for a move: capped near an obstacle when going forward.
uint8_t effectiveSpeed(DriveMode mode) {
  if (inSlowZone && isForward(mode) && speed > SLOW_ZONE_SPEED) {
    return SLOW_ZONE_SPEED;
  }
  return speed;
}

void applyDrive(DriveMode mode) {
  int full = effectiveSpeed(mode);
  int inner = (int)(full * TURN_RATIO);
  int left = 0;
  int right = 0;

  switch (mode) {
    case DRIVE_FORWARD:        left = full;    right = full;    break;
    case DRIVE_BACKWARD:       left = -full;   right = -full;   break;
    case DRIVE_LEFT:           left = -full;   right = full;    break;  // spin in place
    case DRIVE_RIGHT:          left = full;    right = -full;   break;
    case DRIVE_FORWARD_LEFT:   left = inner;   right = full;    break;
    case DRIVE_FORWARD_RIGHT:  left = full;    right = inner;   break;
    case DRIVE_BACKWARD_LEFT:  left = -inner;  right = -full;   break;
    case DRIVE_BACKWARD_RIGHT: left = -full;   right = -inner;  break;
    case DRIVE_STOP:           break;
  }

  setMotor(LEFT_EN_PIN, LEFT_IN1_PIN, LEFT_IN2_PIN, LEFT_MOTOR_REVERSED, left);
  setMotor(RIGHT_EN_PIN, RIGHT_IN1_PIN, RIGHT_IN2_PIN, RIGHT_MOTOR_REVERSED, right);
  currentDrive = mode;
}

// value: -255 (full reverse) .. 0 (stop) .. 255 (full forward)
void setMotor(uint8_t enPin, uint8_t in1Pin, uint8_t in2Pin, bool reversed, int value) {
  if (reversed) {
    value = -value;
  }
  if (value > 0) {
    digitalWrite(in1Pin, HIGH);
    digitalWrite(in2Pin, LOW);
  } else if (value < 0) {
    digitalWrite(in1Pin, LOW);
    digitalWrite(in2Pin, HIGH);
  } else {
    digitalWrite(in1Pin, LOW);
    digitalWrite(in2Pin, LOW);
  }
  analogWrite(enPin, constrain(abs(value), 0, 255));
}

void setSpeed(uint8_t newSpeed) {
  speed = newSpeed;
  if (currentDrive != DRIVE_STOP) {
    applyDrive(currentDrive);  // apply the new speed without waiting for the next command
  }
}

// Failsafe: stop if the phone stops sending (out of range, app closed).
void enforceDriveTimeout() {
  if (COMMAND_TIMEOUT_MS == 0 || currentDrive == DRIVE_STOP) {
    return;
  }
  if (millis() - lastDriveCommandAt > COMMAND_TIMEOUT_MS) {
    applyDrive(DRIVE_STOP);
  }
}

// ---- Distance sensing ----------------------------------------------------------

// Interrupt on every edge of the echo pin: rising = sound sent, falling = echo back.
void onEcho() {
  if (digitalRead(ECHO_PIN) == HIGH) {
    echoStartedAt = micros();
  } else {
    echoWidthUs = micros() - echoStartedAt;
    echoReady = true;
  }
}

void sendPing() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);  // a 10 µs pulse starts one measurement
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
}

void updateDistance() {
  unsigned long now = millis();

  if (echoReady) {
    noInterrupts();
    unsigned long width = echoWidthUs;
    echoReady = false;
    interrupts();
    long cm = (long)(width / 58UL);  // sound needs ~58 µs to travel 1 cm and back
    if (cm >= MIN_VALID_CM) {
      distanceCm = cm;
    }
    awaitingEcho = false;
  } else if (awaitingEcho && now - lastPingAt > ECHO_TIMEOUT_MS) {
    distanceCm = -1;  // no echo: nothing within range
    awaitingEcho = false;
  }

  if (!awaitingEcho && now - lastPingAt >= PING_INTERVAL_MS) {
    sendPing();
    lastPingAt = now;
    awaitingEcho = true;
  }
}

void enforceObstacleRules() {
  bool hasReading = distanceCm >= 0;

  if (!forwardBlocked && hasReading && distanceCm <= STOP_DISTANCE_CM) {
    forwardBlocked = true;
    digitalWrite(STATUS_LED_PIN, HIGH);
    if (isForward(currentDrive)) {
      applyDrive(DRIVE_STOP);
    }
    char line[48];
    snprintf(line, sizeof(line), "Obstacle at %ld cm: forward blocked", distanceCm);
    sendLine(line);
  } else if (forwardBlocked && (!hasReading || distanceCm >= STOP_DISTANCE_CM + CLEAR_MARGIN_CM)) {
    forwardBlocked = false;
    digitalWrite(STATUS_LED_PIN, LOW);
    sendLine("Path clear");
  }

  bool slow = SLOW_DISTANCE_CM > 0 && hasReading && distanceCm <= SLOW_DISTANCE_CM;
  if (slow != inSlowZone) {
    inSlowZone = slow;
    if (isForward(currentDrive)) {
      applyDrive(currentDrive);  // re-apply so the speed cap starts or ends right away
    }
  }
}

// ---- Helpers -------------------------------------------------------------------

void reportStatus() {
  char line[96];
  if (distanceCm >= 0) {
    snprintf(line, sizeof(line), "drive=%s speed=%u distance=%ldcm blocked=%s",
             DRIVE_NAMES[currentDrive], (unsigned)speed, distanceCm,
             forwardBlocked ? "yes" : "no");
  } else {
    snprintf(line, sizeof(line), "drive=%s speed=%u distance=none blocked=%s",
             DRIVE_NAMES[currentDrive], (unsigned)speed, forwardBlocked ? "yes" : "no");
  }
  sendLine(line);
}

// Replies go to both the phone and the USB Serial Monitor.
void sendLine(const char *text) {
  bluetooth.println(text);
  Serial.println(text);
}
