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

With `BT_ON_HARDWARE_SERIAL` set to `1` in `config.h`, the module moves to the hardware serial port: HC-05 TXD to **D0**, HC-05 RXD to **D1** through the same divider, and D10/D11 stay free. Unplug the module from D0 while uploading (D0/D1 are also the USB link). See the README's Limitations for why you might want this.

## Sensor mounting

Mount the HC-SR04 at the front, facing straight ahead, 5-10 cm above the floor so it doesn't see the floor as an obstacle. Keep wires and the chassis edge out of the cone in front of the two "eyes".

The ECHO pin must be an interrupt pin (D2 or D3 on the Uno), because the sketch times the echo with `attachInterrupt()` instead of `pulseIn()`. The sketch turns on the pin's internal pull-up, so a disconnected ECHO wire reads as a sensor that doesn't answer (forward blocked) instead of picking up noise.

## Motors

```
   L298N OUT1/OUT2 ---> left motor
   L298N OUT3/OUT4 ---> right motor
```

Remove the ENA and ENB jumpers so the Arduino's PWM pins control speed. If a wheel turns the wrong way, set `LEFT_MOTOR_REVERSED` or `RIGHT_MOTOR_REVERSED` in `config.h` instead of swapping wires.

## Power

```
   2 x 18650 (+) --switch--+------------> L298N 12V
                           |
                      [ 470-1000 µF ]  (+ to battery +, − to GND)
                           |
   2 x 18650 (−) ----------+------------> L298N GND ----> Arduino GND

   5 V logic supply ---> Arduino USB socket (power bank)
                    or   Arduino 5V pin (buck converter set to 5.0 V)
```

| Supply | Feeds | Notes |
|---|---|---|
| 2 × 18650 (7.4 V nominal, about 6-8.4 V) | L298N 12 V input (motors only) | The L298N drops about 2 V, so the motors see about 5-6 V |
| Separate 5 V logic supply | Arduino, and from its 5V pin the HC-05 and HC-SR04 | Best: a small USB power bank in the Uno's USB socket (one that doesn't switch itself off at the Uno's low current draw). Or: a small buck converter module (e.g. MP1584) from the battery, set to 5.0 V, into the Uno's 5V pin |

- **Don't power the Arduino from the L298N's 5 V terminal or from VIN** with this 2-cell pack. Both go through linear regulators (the L298N's 78M05 and the Uno's own regulator) that need about 7 V in, and the pack sags below that when the motors start or stall. The 5 V rail then dips: the Uno resets, the HC-05 drops the connection, or the HC-SR04 misreads.
- **Buck converter:** it keeps 5 V out with much less input headroom than those linear regulators. Set its output to 5.0 V with a multimeter **before** connecting it. It feeds the 5V pin directly (bypassing the Uno's regulator), so disconnect it while the USB cable is plugged in.
- **L298N 5 V terminal:** leave the 5 V jumper on (it powers only the driver's own logic) and leave the terminal unconnected. Don't join it to the Arduino's 5V: two 5 V sources would fight.
- **Bulk capacitor:** an electrolytic capacitor of 470-1000 µF, rated 16 V or more, across the L298N's 12 V and GND terminals (mind the polarity) absorbs the motors' start-up current. A 100 nF ceramic capacitor across each motor's terminals also reduces electrical noise.

All grounds must be connected together (battery −, L298N GND, Arduino GND, sensor GND, module GND, and the logic supply's ground through the Arduino).
