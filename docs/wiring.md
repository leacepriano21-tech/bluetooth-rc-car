# Wiring

Pin numbers match the defaults in [`config.h`](../firmware/bluetooth_rc_car/config.h).

```
                         +----------------------+
   HC-05 TXD ----------->| D10            5V    |----+--> HC-05 VCC, HC-SR04 VCC
   HC-05 RXD <--[div]----| D11            GND   |----+--> common ground
                         |                      |
   HC-SR04 TRIG <--------| D4                   |
   HC-SR04 ECHO -------->| D2 (interrupt)       |
                         |                      |
   L298N ENA <-----------| D5 (PWM)             |
   L298N IN1 <-----------| D7                   |
   L298N IN2 <-----------| D8                   |
   L298N ENB <-----------| D6 (PWM)             |
   L298N IN3 <-----------| D9                   |
   L298N IN4 <-----------| D12                  |
                         |    Arduino Uno       |
                         +----------------------+

  [div] = voltage divider for the HC-05 RXD (3.3 V logic):

      Arduino D11 ---[ 1 kΩ ]---+---> HC-05 RXD
                                |
                             [ 2 kΩ ]
                                |
                               GND
```

## Sensor mounting

Mount the HC-SR04 at the front, facing straight ahead, 5-10 cm above the floor so it doesn't see the floor as an obstacle. Keep wires and the chassis edge out of the cone in front of the two "eyes".

The ECHO pin must be an interrupt pin (D2 or D3 on the Uno), because the sketch times the echo with `attachInterrupt()` instead of `pulseIn()`.

## Motors

```
   L298N OUT1/OUT2 ---> left motor
   L298N OUT3/OUT4 ---> right motor
```

Remove the ENA and ENB jumpers so the Arduino's PWM pins control speed. If a wheel turns the wrong way, set `LEFT_MOTOR_REVERSED` or `RIGHT_MOTOR_REVERSED` in `config.h` instead of swapping wires.

## Power

| Supply | Feeds | Notes |
|---|---|---|
| 2 × 18650 (7.4 V) | L298N 12 V input | The L298N drops about 2 V, so motors see about 5-6 V |
| Arduino | USB while testing; L298N 5 V output or VIN when driving | Only use the L298N 5 V output while its 5 V jumper is on and the input is under 12 V |

All grounds must be connected together (Arduino GND, L298N GND, sensor GND, module GND).
