# GOAL

A system to received an IR signal from a classical IR emeter and drive a trapdoor on ceil.

## Specifications

The trapdoor move with a 230V motor.
Motor can run up and down with a relay shield v3.0 from seed Studio. (4 relays).

Central borad is a XIAO nRF52840, fixed on the trapdoor.
Connected to the XIAO :
- a IR receiver IRrecMain
- a IR emetter  IRemeMain 
- a IR receiver IRrecScreen
- a IR emetter  IRemeScreen,

The IRrecMain receive the command from a manual emetter (LUMENE initialy for the screen).
The IRemeMain drive a home theater screen (Lumene: up, down, stop).
The IRrecScreen and IRemeScreen detect if the screen is up or not. If signal the screen is up then)
the trapdoor can move from the position open to close.
XIAO calcul the angle of the trapdoor. when the trapdoor is close the angle is 0° (horizontal position).
I can add if necessary an electric contact to validate the zero position.
The open posiiton is when the trapdoor has a 50° angle.
When the trapdoor is at 50° then the XIAO can drive the screen to down position.

## testing before attach the system.

We can use a breadboard to test all element.
---

# Design decisions

## Remote control: Epson projector remote

The XIAO is driven by the **Epson video projector remote** (IRrecMain), not by the Lumene
remote. The Lumene screen does not react to Epson codes, so the screen can never move
down before the trapdoor is open.

| Epson button | Action |
|--------------|--------|
| **Down** arrow | open the trapdoor (0° → 50°), then send *Lumene DOWN* to the screen |
| **Up** arrow   | send *Lumene UP* to the screen, wait until the screen is up, then close the trapdoor (50° → 0°) |
| **Esc**        | **STOP**: stop the motor and send *Lumene STOP* to the screen |

Notes:
- Epson remotes normally use the **NEC** protocol (to be confirmed by capturing the codes).
- The projector also receives these buttons. Check that Up/Down/Esc do nothing harmful on
  the projector when no menu is shown.
- The **Lumene** codes (UP / DOWN / STOP) are captured once from the Lumene remote and
  stored in the firmware; the XIAO re-emits them with IRemeMain.

## Sequence (state machine)

```
            Down                 angle ≥ 50°                 (send Lumene DOWN)
 CLOSED ──────────► OPENING ─────────────────► OPEN ──────────────────────────► SCREEN_DOWN
   ▲                                                                                  │ Up
   │  angle ≤ 0° or 0° contact          beam clear (screen up)                        ▼
   └──────────────────── CLOSING ◄──────────────────────────── SCREEN_RISING ◄─ (send Lumene UP)

 Esc from any state                → STOPPED (motor off, Lumene STOP sent)
 motor runs longer than max time   → FAULT   (motor off, needs a manual reset)
 IMU error / incoherent angle      → FAULT
```

Rules:
- The trapdoor **never closes** unless the screen beam is clear (screen detected up).
- The screen is **never sent down** unless the trapdoor is at 50°.
- The motor has a **maximum run time** (e.g. 60 s, to tune). If it is exceeded, the
  firmware switches the motor off and goes to FAULT.
- From STOPPED, Down or Up restarts the matching sequence from the current position.

## Trapdoor angle

- The XIAO nRF52840 **Sense** is fixed on the trapdoor. Its built-in accelerometer
  (LSM6DS3TR-C) gives the tilt angle from gravity: 0° = closed (horizontal), 50° = open.
- The angle is low-pass filtered (motor vibrations) and calibrated at installation
  (0° and 50° offsets).
- A **0° contact** (switch closing to GND) confirms the closed position.

## Motor: 230 V tubular roller-blind motor

Wires: **common, up, down, earth**.

- The motor's **built-in end-stops** are adjusted mechanically just beyond 0° and 50°:
  they are the hardware safety. The firmware stops the motor slightly before them.
- Tubular motors have a thermal duty limit (≈ 4 min). One trapdoor movement is far below it.

### Relay wiring (interlocked)

Only relays 1 and 2 of the Seeed Relay Shield v3.0 are used. With this wiring, UP and DOWN
can **never** be powered at the same time, even if the software fails:

```
Live (L) ── Relay 1 (POWER)  COM → NO ──┐
                                        └── Relay 2 (DIRECTION) COM
                                              NC → motor UP wire
                                              NO → motor DOWN wire
Neutral (N) ── motor COMMON
Earth (PE)  ── motor EARTH + trapdoor metal frame
```

- Relay 1 off → motor unpowered, whatever relay 2 does.
- To change direction: relay 1 off → wait ≈ 500 ms → switch relay 2 → relay 1 on.
  Relay 2 is **never** switched while relay 1 is on.
- Check the relay contact rating against the motor current at 230 V AC.
- The shield expects 5 V logic and the XIAO outputs 3.3 V. Check on the breadboard that the relays
  switch reliably. If they do not, add one NPN transistor per relay input.

## Infrared parts

| Function | Part | Wiring |
|----------|------|--------|
| IRrecMain (Epson remote) | **VS1838B**: 38 kHz demodulating receiver, output active low | VCC on **3V3** (not 5 V: nRF52840 inputs are not 5 V tolerant), 100 Ω + 4.7 µF supply filter, OUT → D0 |
| IRemeMain (to Lumene screen) | **IR204-A**: 940 nm LED | VBUS (5 V) → 47–68 Ω → LED → NPN collector (2N3904, or BC547C), base ← 1 kΩ ← D2, emitter → GND |
| IRemeScreen (beam) | **IR204-A** | same as IRemeMain, base ← 1 kΩ ← D3 |
| IRrecScreen (beam) | **VS1838B** or **PT204-6B** | see below |

The emitters are modulated at **38 kHz**: about 50 mA peak in the LED, 33 % duty.

### Screen detection beam

The beam is **clear when the screen is up**. This is fail-safe: if the emitter, the receiver
or a wire fails, the firmware sees "beam blocked" = "screen not up" and refuses to close
the trapdoor.

Two possible receivers:
- **VS1838B** (preferred): the emitter sends **38 kHz bursts** (e.g. 600 µs on / 600 µs off,
  repeated). A continuous 38 kHz beam does not work, because the receiver's automatic gain control
  suppresses it. Beam clear = output pulses seen during the last 100 ms.
- **PT204-6B** phototransistor: collector → 10 kΩ → 3V3, emitter → GND, collector → D1
  (analog A1). The emitter is switched on/off slowly and the firmware compares the ADC readings with the
  LED on and off. This difference rejects ambient light.

## XIAO pinout

| XIAO pin | Function | Notes |
|----------|----------|-------|
| D0 | IRrecMain | VS1838B output, interrupt input |
| D1 / A1 | IRrecScreen | VS1838B (digital) or PT204-6B (analog) |
| D2 | IRemeMain | 38 kHz PWM → NPN → IR204-A |
| D3 | IRemeScreen | 38 kHz bursts → NPN → IR204-A |
| D8 | Relay 1: POWER | to relay shield input 1 |
| D9 | Relay 2: DIRECTION | to relay shield input 2 |
| D10 | 0° contact | input with pull-up, contact to GND |
| D4–D7 | spare | |
| internal | LSM6DS3TR-C IMU | internal I2C, no header pin used |

## Power

- One **5 V** supply feeds the relay shield (5 V) and the XIAO (**VBUS** pin = USB 5 V line, used as input; the onboard regulator makes 3.3 V).
- The IR receivers are powered from the XIAO **3V3** pin.
- While debugging over USB-C, disconnect the external 5 V from the XIAO's VBUS pin
  (unless back-feeding has been checked safe on this board), to protect the PC and the board.

# Breadboard test plan

**No 230 V on the breadboard.** Use LEDs or a multimeter in place of the motor.

1. **IR receive:** decode the Epson and Lumene remotes on D0 and print the codes over USB serial.
2. **IR send:** replay the Lumene codes with IRemeMain and check that the screen responds.
3. **Angle:** tilt the XIAO by hand, print the filtered angle, calibrate 0° and 50°.
4. **Relays:** switch relays 1 and 2 from the XIAO (3.3 V logic check), and check the interlock sequence.
5. **Screen beam:** emitter + receiver, detect clear / blocked.
6. **Full sequence:** state machine with simulated sensors, STOP, max run time and FAULT.
7. Only then, install on the trapdoor with the real motor and screen.

# Firmware

Zephyr app in this folder, built for `xiao_ble/nrf52840/sense`:

```
src/main.c          application (currently: step 2, Epson remote -> Lumene screen)
src/ir_rx.c/.h      IR capture: edge timestamps on D0 with TIMER2 at 1 MHz
src/ir_decode.c/.h  NEC protocol decoder (Epson remote)
src/ir_tx.c/.h      IR send: 38 kHz carrier from PWM1 on D2
src/lumene.c/.h     Lumene protocol: codes, encoder, decoder
src/epson.h         Epson remote codes
app.overlay         pin assignment (zephyr,user), TIMER2 and PWM1 setup
```

## Step 1: read the remotes

Wiring: VS1838B **VCC → 3V3**, **GND → GND**, **OUT → D0**.

1. Build: `Ctrl+Shift+B` → `trapdoor` → `xiao_ble/nrf52840/sense`
   (or `west build -b xiao_ble/nrf52840/sense -d trapdoor/build trapdoor`).
2. Flash: double-tap reset, then the task **West: Flash (UF2)**.
3. Open the task **Serial monitor (/dev/ttyACM0)** and press the remote buttons.
   The green LED flashes on each received frame.

Example output:
```
#1 NEC-ext addr=0x5583 cmd=0x91 (raw=0x6E915583)
#2 NEC-repeat (button held)
#3 unknown protocol
  raw (67 durations, us, +mark -space):
  +9010 -4480 +590 -540 ...
```

Write down the codes of the **Epson Up / Down / Esc** buttons and the raw frames (or codes)
of the **Lumene UP / DOWN / STOP** buttons in the table below.

| Remote | Button | Protocol | Address | Command / raw |
|--------|--------|----------|---------|---------------|
| Epson  | Up     | NEC-ext  | 0x5583  | cmd 0xB0 (raw 0x4FB05583) |
| Epson  | Down   | NEC-ext  | 0x5583  | cmd 0xB2 (raw 0x4DB25583) |
| Epson  | Esc    | NEC-ext  | 0x5583  | cmd 0x84 (raw 0x7B845583) |
| Lumene | UP     | Lumene 32-bit | n/a | 0xF011DDDE |
| Lumene | DOWN   | Lumene 32-bit | n/a | 0xF041EE1F |
| Lumene | STOP   | Lumene 32-bit | n/a | 0xF021CCDD |

Captured on 2026-12-12; each code was identical on two separate presses. The Lumene UP / DOWN / STOP
mapping assumes the buttons were pressed in that order: confirm it in step 2 by replaying
each code to the screen.

### Lumene protocol (measured)

- 38 kHz carrier, **no header**, **32 bits, MSB first**, then the frame ends after the 32nd mark.
- Pulse-width coding, bit period ≈ 1700 µs:
  - **1** = mark ≈ 1290 µs + space ≈ 420 µs
  - **0** = mark ≈ 430 µs + space ≈ 1230 µs
- The remote sends the frame 3 times per short press, with **≈ 30 ms** of silence between copies (measured).
- All codes start with 0xF0; the second byte looks like the command (0x11 UP, 0x41 DOWN, 0x21 STOP).

The Epson remote sends **full NEC frames** while a button is held (no NEC repeat codes).

## Step 2: drive the screen

Wiring (in addition to step 1), IRemeMain:
```
VBUS ── 47–68 Ω ── IR204-A anode │ cathode ── NPN collector (2N3904, or BC547C)
D2 ── 1 kΩ ── NPN base
                NPN emitter ── GND
```
The IR204-A long leg is the anode (+).

Behaviour:
- Epson **Up / Down / Esc** → the XIAO sends Lumene **UP / DOWN / STOP** 3 times, 30 ms apart
  (blue LED on while sending).
- The XIAO sends only once the Epson button is **released** (150 ms without IR). While a button
  is held, the remote keeps transmitting, and its frames would collide with ours at the screen.
- Every frame received is printed on the USB console with `[gap N ms]`, the silence since the previous frame.
- `DIAG_SCREEN_TEST` in `src/main.c` (0 by default): when set to 1, the XIAO sends DOWN / STOP / UP
  8 s after boot without any remote, to test the link to the screen on its own.

Results (2026-12-12, 47 Ω LED resistor, 2N3904):
- The codes, timing and 38 kHz carrier are accepted by the screen.
- Range: the screen reacts up to **≈ 50 cm**, not at 1 m (the original remote drives its LED harder).
- This is enough: in the final installation, **IRemeMain sits in the same enclosure as the screen's
  IR receiver**, a few cm away. IRrecMain (Epson receiver) is outside, on the ceiling, so:
  - the Epson remote's IR cannot reach the screen's receiver (no collision);
  - the XIAO's own frames cannot reach IRrecMain (no echo).
- If more range is ever needed: a 22 Ω LED resistor (≈ 150 mA peak) with a 470 Ω base resistor and
  high-drive mode on D2, plus 100 µF across VBUS/GND near the LED; or two IR204-A in series with 15 Ω.

Test:
1. Point the IR204-A at the screen's receiver (≤ 50 cm).
2. Short press on Epson **Down**: the screen goes down. **Esc**: it stops. **Up**: it goes up.
