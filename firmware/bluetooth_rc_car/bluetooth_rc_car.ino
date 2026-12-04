// Bluetooth RC car with obstacle stop
//
// An Arduino Uno drives a two-motor car through an L298N driver. Commands arrive
// as single characters from a Bluetooth RC-car app on an Android phone (HC-05 /
// HC-06 module), or from the USB Serial Monitor for bench testing.
//
// An HC-SR04 ultrasonic sensor at the front measures the distance ahead about 16
// times a second. Inside SLOW_DISTANCE_CM the forward speed is capped; at
// STOP_DISTANCE_CM the car stops and refuses to drive forward until several valid
// readings in a row show the path is clear. A missed echo never counts as clear,
// and a sensor that stops answering blocks forward driving too. Reversing and
// turning still work, so the driver can steer away.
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
int innerSpeed(int full);
bool isForward(DriveMode mode);
bool isForwardBlocked();
void stopIfDrivingForward();
void enforceDriveTimeout();
void updateDistance();
void sendPing();
void onEcho();
void onValidReading(long cm);
void onMissedEcho(bool answered);
void enforceObstacleRules();
void updateStatusLed();
void reportStatus();
void sendLine(const char *text);

#if BT_ON_HARDWARE_SERIAL
HardwareSerial &bluetooth = Serial;  // module on D0/D1, shared with USB (see config.h)
#else
SoftwareSerial bluetooth(BT_RX_PIN, BT_TX_PIN);
#endif

uint8_t speed = DEFAULT_SPEED;
DriveMode currentDrive = DRIVE_STOP;
unsigned long lastDriveCommandAt = 0;

// Distance sensing. The interrupt times the echo pulse; loop() reads the result.
volatile unsigned long echoStartedAt = 0;
volatile unsigned long echoWidthUs = 0;
volatile bool echoRose = false;   // rising edge seen since the last ping
volatile bool echoReady = false;  // a full pulse (rising, then falling edge) was timed
unsigned long lastPingAt = 0;
bool awaitingEcho = false;

long distanceCm = -1;          // last valid reading (-1 = none yet); a missed echo keeps it
uint8_t validReadings = 0;     // valid readings in a row
uint8_t clearReadings = 0;     // valid readings in a row at STOP + CLEAR_MARGIN or more
uint8_t silentPings = 0;       // pings in a row the sensor didn't answer at all

bool obstacleBlocked = false;  // an obstacle was measured at STOP_DISTANCE_CM or closer
bool sensorFault = false;      // the sensor stopped answering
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
  // Pull-up: a disconnected ECHO wire then reads a steady HIGH (no edges, so a
  // sensor fault) instead of picking up noise that could look like readings.
  pinMode(ECHO_PIN, INPUT_PULLUP);
  pinMode(STATUS_LED_PIN, OUTPUT);
  attachInterrupt(digitalPinToInterrupt(ECHO_PIN), onEcho, CHANGE);

#if !BT_ON_HARDWARE_SERIAL
  Serial.begin(9600);  // USB Serial Monitor for bench testing
#endif
  bluetooth.begin(BT_BAUD);
  sendLine("Bluetooth car ready. Send ? for status.");
}

void loop() {
  while (bluetooth.available() > 0) {
    handleCommand((char)bluetooth.read());
  }
#if !BT_ON_HARDWARE_SERIAL
  while (Serial.available() > 0) {
    handleCommand((char)Serial.read());
  }
#endif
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

// Forward is blocked by a measured obstacle or by a sensor that stopped answering.
bool isForwardBlocked() {
  return obstacleBlocked || sensorFault;
}

void drive(DriveMode mode) {
  lastDriveCommandAt = millis();
  if (isForwardBlocked() && isForward(mode)) {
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

// Inner-wheel speed on diagonal moves. Below MIN_SPEED a gear motor stalls: it
// draws current but doesn't turn. So a too-slow inner wheel is raised to
// MIN_SPEED, or stopped (the car pivots on it) when the outer wheel itself runs
// at MIN_SPEED or slower and raising it would leave no turn.
int innerSpeed(int full) {
  int inner = (int)(full * TURN_RATIO);
  if (inner < MIN_SPEED) {
    inner = (full > MIN_SPEED) ? MIN_SPEED : 0;
  }
  return inner;
}

void applyDrive(DriveMode mode) {
  int full = effectiveSpeed(mode);
  int inner = innerSpeed(full);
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

void stopIfDrivingForward() {
  if (isForward(currentDrive)) {
    applyDrive(DRIVE_STOP);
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
  unsigned long now = micros();
  if (echoReady) {
    return;  // this ping is already measured; wait for the next one
  }
  if (digitalRead(ECHO_PIN) == HIGH) {
    echoStartedAt = now;
    echoRose = true;
  } else if (echoRose) {
    echoWidthUs = now - echoStartedAt;
    echoReady = true;
  }
  // A falling edge without a rising edge since the last ping is ignored: its
  // rising edge was missed, or it belongs to an earlier ping.
}

void sendPing() {
  // Forget the previous pulse, so a late edge can't be timed against a stale start.
  noInterrupts();
  echoStartedAt = 0;
  echoRose = false;
  echoReady = false;
  interrupts();

  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);  // a 10 µs pulse starts one measurement
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
}

void updateDistance() {
  unsigned long now = millis();

  if (awaitingEcho) {
    noInterrupts();
    bool ready = echoReady;
    bool rose = echoRose;
    unsigned long width = echoWidthUs;
    interrupts();

    if (ready) {
      awaitingEcho = false;
      long cm = (long)(width / 58UL);  // sound needs ~58 µs to travel 1 cm and back
      // A pulse longer than the timeout can only come from a delayed edge.
      if (width <= ECHO_TIMEOUT_MS * 1000UL && cm >= MIN_VALID_CM) {
        onValidReading(cm);
      } else {
        onMissedEcho(true);
      }
    } else if (now - lastPingAt > ECHO_TIMEOUT_MS) {
      // No echo in time. If ECHO went high the sensor answered but heard nothing
      // (nothing in range, or a soft or angled surface); if not, it didn't answer.
      awaitingEcho = false;
      onMissedEcho(rose);
    }
  }

  if (!awaitingEcho && now - lastPingAt >= PING_INTERVAL_MS) {
    sendPing();
    lastPingAt = now;
    awaitingEcho = true;
  }
}

void onValidReading(long cm) {
  distanceCm = cm;
  silentPings = 0;
  if (validReadings < 255) {
    validReadings++;
  }
  if (cm >= STOP_DISTANCE_CM + CLEAR_MARGIN_CM) {
    if (clearReadings < 255) {
      clearReadings++;
    }
  } else {
    clearReadings = 0;
  }
}

// answered: the sensor raised ECHO, so it is alive but no usable echo came back.
void onMissedEcho(bool answered) {
  // distanceCm keeps the last valid reading, and a missed echo breaks any run
  // of valid readings: it never counts toward "path clear".
  validReadings = 0;
  clearReadings = 0;
  if (answered) {
    silentPings = 0;
  } else if (silentPings < 255) {
    silentPings++;
  }
}

void enforceObstacleRules() {
  // Sensor fault: no answer at all for SENSOR_FAULT_PINGS pings in a row (loose
  // wire, no power, hung module). It clears by itself once valid readings return.
  if (!sensorFault && silentPings >= SENSOR_FAULT_PINGS) {
    sensorFault = true;
    stopIfDrivingForward();
    updateStatusLed();
    sendLine("Distance sensor not responding: forward blocked");
  } else if (sensorFault && validReadings >= CLEAR_READINGS) {
    sensorFault = false;
    updateStatusLed();
    sendLine("Distance sensor OK");
  }

  // Obstacle stop, from valid readings only (distanceCm is the last valid one).
  bool hasReading = distanceCm >= 0;
  if (!obstacleBlocked && hasReading && distanceCm <= STOP_DISTANCE_CM) {
    obstacleBlocked = true;
    clearReadings = 0;
    stopIfDrivingForward();
    updateStatusLed();
    char line[48];
    snprintf(line, sizeof(line), "Obstacle at %ld cm: forward blocked", distanceCm);
    sendLine(line);
  } else if (obstacleBlocked && clearReadings >= CLEAR_READINGS) {
    obstacleBlocked = false;
    updateStatusLed();
    if (!sensorFault) {
      sendLine("Path clear");
    }
  }

  // The speed cap also follows valid readings only: a missed echo or a sensor
  // fault leaves it as it was.
  bool slow = SLOW_DISTANCE_CM > 0 && hasReading && distanceCm <= SLOW_DISTANCE_CM;
  if (slow != inSlowZone) {
    inSlowZone = slow;
    if (isForward(currentDrive)) {
      applyDrive(currentDrive);  // re-apply so the speed cap starts or ends right away
    }
  }
}

// The built-in LED lights while forward driving is blocked (obstacle or fault).
void updateStatusLed() {
  digitalWrite(STATUS_LED_PIN, isForwardBlocked() ? HIGH : LOW);
}

// ---- Helpers -------------------------------------------------------------------

// Kept short on purpose: SoftwareSerial can't receive while it sends (about 1 ms
// per character at 9600 baud), so a long reply can swallow the next command.
// Example: "forward 200 73cm ok" (state: ok, blocked or fault).
void reportStatus() {
  const char *state = sensorFault ? "fault" : (obstacleBlocked ? "blocked" : "ok");
  char line[40];
  if (distanceCm >= 0) {
    snprintf(line, sizeof(line), "%s %u %ldcm %s",
             DRIVE_NAMES[currentDrive], (unsigned)speed, distanceCm, state);
  } else {
    snprintf(line, sizeof(line), "%s %u --cm %s",
             DRIVE_NAMES[currentDrive], (unsigned)speed, state);
  }
  sendLine(line);
}

// Replies go to both the phone and the USB Serial Monitor.
void sendLine(const char *text) {
  bluetooth.println(text);
#if !BT_ON_HARDWARE_SERIAL
  Serial.println(text);
#endif
}
