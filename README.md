# Bluetooth RC Car with Obstacle Stop

![Compile sketch](https://github.com/leacepriano21-tech/bluetooth-rc-car/actions/workflows/compile.yml/badge.svg)

An Arduino car you drive from an Android phone over Bluetooth, with an ultrasonic sensor that stops it when something is 20 cm ahead.

## About

A remote-controlled car built on an Arduino Uno. You drive it with any "Bluetooth RC car" app; an HC-SR04 ultrasonic sensor at the front watches the distance ahead, slows the car down as it gets close to something, and stops it 20 cm from anything the sensor can measure. A missed echo never lifts the stop, and if the sensor stops answering, forward driving is blocked until it works again. Reversing and turning still work while it's blocked, so you can steer away.

This repository is a clean 2026 rebuild of an earlier project of mine.

## Features

- **Bluetooth control** from any "Arduino Bluetooth RC Car"-style Android app (single-character commands) through an HC-05 or HC-06 module.
- **8-direction driving** (forward, back, spin left/right and four diagonals) with 10 speed steps plus full speed.
- **Obstacle stop:** at 20 cm or closer the car stops and refuses to go forward until 3 valid readings in a row show 25 cm or more (the 5 cm margin stops it flickering on and off). A missed echo never counts as clear.
- **Sensor fault detection:** if the sensor doesn't answer at all for about half a second (loose wire, no power), forward driving is blocked and the phone is told once. It recovers by itself when valid readings return.
- **Slow zone:** within 50 cm, forward speed is capped so the car can't arrive at the obstacle at full speed.
- **Feedback on the phone:** "Obstacle at 14 cm: forward blocked", "Path clear" and "Distance sensor not responding: forward blocked" messages, and `?` reports the last distance. The Uno's built-in LED lights while forward driving is blocked.
- **Lost-signal failsafe:** the car stops by itself if commands stop arriving (phone out of range or app closed).
- **Non-blocking firmware:** the echo is timed with an interrupt (no `pulseIn()`), and everything else runs on `millis()` (no `delay()`), so the car never stops listening for commands.
- **One config file** (`config.h`) for pins, distances, speeds and timings.

## Hardware

| Part | Qty | Notes |
|---|---|---|
| Arduino Uno R3 (or compatible) | 1 | |
| HC-05 or HC-06 Bluetooth module | 1 | 9600 baud (factory default) |
| HC-SR04 ultrasonic distance sensor | 1 | Mounted at the front, facing forward |
| L298N dual H-bridge motor driver | 1 | |
| 2WD car chassis with 2 DC gear motors and a caster wheel | 1 | 4WD works too: wire each side's motors in parallel |
| 2 × 18650 Li-ion cells + holder (7.4 V) | 1 | Powers the motors (L298N 12 V input) |
| 5 V logic supply: USB power bank, or a buck converter module set to 5 V | 1 | Powers the Arduino, module and sensor (see [Power](docs/wiring.md#power)) |
| Electrolytic capacitor, 470-1000 µF, 16 V or more | 1 | Across the L298N's battery input |
| 1 kΩ and 2 kΩ resistors | 1 each | Voltage divider for the module's RXD (3.3 V) |
| Jumper wires, switch | | |

## Wiring

| From | To |
|---|---|
| HC-05 TXD | Arduino D10 |
| HC-05 RXD | Arduino D11 **through a 1 kΩ / 2 kΩ divider** |
| HC-05 VCC / GND | Arduino 5V / GND |
| HC-SR04 TRIG / ECHO | Arduino D4 / D2 (D2 is an interrupt pin) |
| HC-SR04 VCC / GND | Arduino 5V / GND |
| L298N ENA / IN1 / IN2 | D5 / D7 / D8 (left motor) |
| L298N ENB / IN3 / IN4 | D6 / D9 / D12 (right motor) |
| L298N 12V / GND | Battery + / − (GND also to Arduino GND), with the capacitor across them |
| Arduino power | 5 V logic supply (USB socket, or a buck converter to the 5V pin), **not** the L298N 5 V terminal |
| *Option:* HC-05 TXD / RXD on hardware serial | D0 / D1 (RXD through the divider) instead of D10 / D11, with `BT_ON_HARDWARE_SERIAL` = `1` (see [Limitations](#limitations)) |

Remove the ENA/ENB jumpers on the L298N so the Arduino controls speed. A diagram and power notes are in [docs/wiring.md](docs/wiring.md).

## Bluetooth commands

These match the defaults of common Android "Arduino Bluetooth RC Car" apps, so most apps work without changes.

| Command | Action |
|---|---|
| `F` `B` `L` `R` | Forward, backward, spin left, spin right |
| `G` `I` `H` `J` | Forward-left, forward-right, backward-left, backward-right |
| `S` or `D` | Stop |
| `0` … `9` | Speed steps (slow → fast) |
| `q` | Full speed |
| `?` | Short status: drive, speed, last distance, state (`ok`, `blocked` or `fault`), e.g. `forward 200 73cm ok` |

Forward commands (`F`, `G`, `I`) are ignored while forward driving is blocked. Light and horn buttons in the app are ignored.

## How the obstacle stop works

1. Every 60 ms the sketch sends a 10 µs pulse to the HC-SR04's TRIG pin.
2. The sensor sends an ultrasonic burst and holds ECHO high until the echo returns. An interrupt on D2 records when ECHO goes high and when it goes low, so the code never waits for the echo. A falling edge only counts if the rising edge of the same ping was seen, and the start time is reset at every ping.
3. `loop()` turns the pulse width into centimetres (about 58 µs per cm, there and back). A pulse longer than 30 ms is thrown away, and no echo within 30 ms gives no reading: the last valid distance is kept.
4. Within 50 cm, forward speed is capped. At 20 cm, the car stops and forward commands are refused until 3 valid readings in a row of 25 cm or more. A missed echo restarts that count, so it can never unblock the car.
5. If ECHO doesn't even go high for 8 pings in a row (about 0.5 s), the sensor counts as faulty: forward driving is blocked, the car stops if it was going forward, and the phone gets "Distance sensor not responding: forward blocked" once. After 3 valid readings in a row it sends "Distance sensor OK" and the normal rules apply again. A sensor that answers but hears nothing (open space) is not a fault.

## Getting started

1. Install the [Arduino IDE 2](https://www.arduino.cc/en/software). No extra libraries are needed: `SoftwareSerial` comes with the AVR core.
2. Open `firmware/bluetooth_rc_car/bluetooth_rc_car.ino`.
3. Check `config.h` against your wiring (motor direction, distances, speeds).
4. Select **Tools → Board → Arduino Uno** and the right port, then **Upload**.
   Tip: unplug the Bluetooth module's TXD wire while uploading if the upload fails.
5. Bench test with the wheels off the ground: open the Serial Monitor at 9600 baud, type `F`, then move your hand toward the sensor. The wheels should stop at about 20 cm and the monitor shows "forward blocked". Move your hand away: "Path clear" appears once the sensor has measured 25 cm or more three times. Type `?` to see the distance. With the car stopped, unplug the ECHO wire: "Distance sensor not responding: forward blocked" appears within about half a second, and `F` is refused until you plug it back in.
6. Pair the phone with the module (PIN is usually `1234` or `0000`), open the RC app, connect, and drive.

## Configuration

Everything you'd normally tune is in [`config.h`](firmware/bluetooth_rc_car/config.h):

| Setting | Default | What it does |
|---|---|---|
| `STOP_DISTANCE_CM` | `20` | Forward driving is blocked at or below this distance |
| `CLEAR_MARGIN_CM` | `5` | Extra distance needed before forward driving is allowed again |
| `CLEAR_READINGS` | `3` | Valid readings in a row beyond the margin needed to unblock (also ends a sensor fault) |
| `SENSOR_FAULT_PINGS` | `8` | Pings in a row without any answer from the sensor before it counts as faulty |
| `SLOW_DISTANCE_CM`, `SLOW_ZONE_SPEED` | `50`, `130` | Forward speed cap near obstacles; `0` turns the slow zone off |
| `DEFAULT_SPEED`, `MIN_SPEED` | `200`, `90` | Starting speed and the slowest speed step |
| `TURN_RATIO` | `0.4` | Inner-wheel share on diagonals; the inner wheel is raised to `MIN_SPEED` if it would be slower (or stopped at the lowest speed step), so it never stalls |
| `COMMAND_TIMEOUT_MS` | `700` | Failsafe stop time; `0` turns it off for apps that send each command once |
| `LEFT_MOTOR_REVERSED`, `RIGHT_MOTOR_REVERSED` | `false` | Fix a wheel that turns the wrong way without rewiring |
| `BT_ON_HARDWARE_SERIAL` | `0` | `1` moves the module to the hardware serial port (D0/D1), see below |

## Limitations

- The sensor faces forward only, so reversing isn't protected.
- The car only stops for what the sensor can measure. Very soft or angled surfaces (curtains, a wall at a sharp angle) and thin or low objects can absorb, deflect or miss the sound and give no echo, so the car is not stopped by them.
- A stop is only lifted by a measured clear distance. If whatever caused it moves away and nothing else is within the sensor's range (about 4 m, e.g. outdoors), forward stays blocked: turn the car toward something nearby so it can measure a clear path.
- **Bluetooth on SoftwareSerial:** the HC-05 is on `SoftwareSerial` (D10/D11), which can't receive while it sends. Each reply character takes about 1 ms at 9600 baud, so a command sent while the car is replying can be lost or garbled (a garbled byte can even read as a different command, such as a speed digit). Replies are kept short for that reason. `SoftwareSerial` also turns interrupts off for about 1 ms per character it sends or receives, which can delay the echo interrupt: a delayed falling edge reads up to about 17 cm too far. Requiring 3 clear readings in a row keeps one such reading from unblocking the car.
- **Hardware serial option:** to remove both problems, set `BT_ON_HARDWARE_SERIAL` to `1` in `config.h` and move the module to the hardware serial port: module TXD to **D0**, module RXD to **D1** through the same 1 kΩ / 2 kΩ divider. D0/D1 are also the USB link, so unplug the module (at least its TXD) while uploading, and the Serial Monitor then shows the replies but can't send commands while the module is connected. The default build (CI) uses `SoftwareSerial`.

## Project structure

```
bluetooth-rc-car/
├── firmware/
│   └── bluetooth_rc_car/
│       ├── bluetooth_rc_car.ino   # main sketch: commands, driving, distance, obstacle rules
│       └── config.h               # pins, distances and tuning values
├── docs/
│   └── wiring.md                  # wiring diagram and power notes
├── .github/workflows/compile.yml  # compiles the sketch for Arduino Uno on every push
├── LICENSE
└── README.md
```

## License

MIT, see [LICENSE](LICENSE).

## Author

**Lea Fee A. Cepriano**, Software Developer
[LinkedIn](https://www.linkedin.com/in/leafeecepriano/) · [Portfolio](https://leafeecepriano.vercel.app)
