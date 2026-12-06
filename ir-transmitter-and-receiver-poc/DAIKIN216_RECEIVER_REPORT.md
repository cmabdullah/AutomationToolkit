# Daikin216 IR reception report

Date: 2026-12-06  
Target: ESP32-S3  
Library inspected: IRremoteESP8266 2.9.0  
Sketch: [ir-transmitter-and-receiver-poc.ino](./ir-transmitter-and-receiver-poc.ino)

## 1. Findings

The receiver captured two 216-bit Daikin-format messages, each containing 27 bytes. The messages describe the remote's
requested AC state, including power, mode, target temperature, fan, and swing settings.

Exactly two bytes differ between the supplied Power Off and Power On captures:

- Byte 13 changes from `0x30` to `0x31`: the power bit changes from off to on.
- Byte 26 changes from `0x89` to `0x8A`: the second section's checksum changes to match the updated data.

All byte positions in this report are **zero-based**. Byte 13 means the fourteenth byte.

Both captures pass the library's two additive checksum calculations. This establishes that the supplied bytes are
internally consistent with those checks; it does not establish that the AC received or applied the command.

The earlier repeated value, `0x600000004E02002`, came from reading only the first eight bytes through `results.value`.
Those bytes are identical in both captures. The power field is later in the message.

Subsequent captures cover every integer temperature from 16°C to 30°C with power on and other settings unchanged.
They confirm that the temperature field changes in byte 14, with a corresponding checksum change in byte 26.
Section 15 records these observations; section 16 describes the implemented temperature API and verification.
**Temperature API support is implemented and compiled. Upload the updated sketch to use it on the ESP32.**

## 2. Original observations

### Power Off

```text
RX DAIKIN216  state=0x 02 20 E0 04 00 00 00 06 02 20 E0 04 00 30 38 80 AF 00 00 06 60 00 00 80 00 06 89  bits=216
AC: Power: Off, Mode: 3 (Cool), Temp: 28C, Fan: 10 (Auto), Swing(H): Off, Swing(V): On, Quiet: Off, Powerful: Off
```

### Power On

```text
RX DAIKIN216  state=0x0220E004000000060220E00400313880AF0000066000008000068A  bits=216
AC: Power: On, Mode: 3 (Cool), Temp: 28C, Fan: 10 (Auto), Swing(H): Off, Swing(V): On, Quiet: Off, Powerful: Off
```

These are observations supplied from Serial Monitor. No new physical capture was performed for this report.

## 3. What the receiver physically receives

The remote emits timed bursts of infrared light. A typical demodulating IR receiver module detects the bursts and
outputs an electrical pulse envelope to the ESP32. The sketch uses GPIO 4 for that input.

The module does not deliver hexadecimal text, JSON, or words such as `Power: On`. The ESP32 software constructs those
representations after decoding the pulse timings.

```mermaid
flowchart TD
    A[Remote button pressed] --> B[Remote sends infrared bursts]
    B --> C[Receiver module outputs electrical pulses]
    C --> D[GPIO 4: library captures pulse durations]
    D --> E[Daikin216 decoder reconstructs 27 bytes]
    E --> F[Sketch prints full hexadecimal state]
    E --> G[Library interprets AC settings]
    F --> H[Latest message stored for GET /ir/read]
```

The installed library defines these nominal Daikin216 timings:

| Component          | Nominal representation                  |
|--------------------|-----------------------------------------|
| Carrier            | 38,000 Hz                               |
| Section header     | 3,440 µs mark, then 1,750 µs space      |
| Data bit `0`       | 420 µs mark, then 450 µs space          |
| Data bit `1`       | 420 µs mark, then 1,300 µs space        |
| Section footer/gap | 420 µs mark, then nominal 29,650 µs gap |
| Byte bit order     | Least significant bit first             |

A **mark** is a burst of carrier; a **space** is an interval without the burst. A common receiver module outputs low
during a detected mark, but the exact electrical behavior depends on the module.

These timings describe the library's expected protocol format, not measurements extracted from the supplied log. The
decoder allows timing tolerance. The log does not reveal exact pulse durations, optical strength, or measured carrier
frequency.

For example, byte `0x02` is conventionally written in binary as `00000010`, most significant bit first. Its bits are
transmitted in the sequence `0, 1, 0, 0, 0, 0, 0, 0` because this protocol sends the least significant bit first.

## 4. Message structure

The decoder handles two sections:

| Section | Byte positions |              Length |  Checksum position |
|---------|----------------|--------------------:|-------------------:|
| First   | 0–7            |   8 bytes / 64 bits |                  7 |
| Second  | 8–26           | 19 bytes / 152 bits |                 26 |
| Total   | 0–26           | 27 bytes / 216 bits | Two checksum bytes |

The `bits=216` field counts decoded data bits, including the checksum bytes. It does not count the section headers,
footer marks, or gaps.

Each hexadecimal digit represents four bits. The state has 54 hexadecimal digits after `0x`: `54 × 4 = 216`. The `0x`
prefix is a display convention and is not part of the transmitted data.

### Power Off, separated into bytes

```text
Section 1:
02 20 E0 04 00 00 00 06

Section 2:
02 20 E0 04 00 30 38 80 AF 00 00 06 60 00 00 80 00 06 89
```

### Power On, separated into bytes

```text
Section 1:
02 20 E0 04 00 00 00 06

Section 2:
02 20 E0 04 00 31 38 80 AF 00 00 06 60 00 00 80 00 06 8A
```

## 5. Complete byte comparison

The interpretations below follow the installed library's `Daikin216Protocol` structure. Unmapped bytes must be
preserved; lack of a decoded setting does not mean the byte is unimportant or can be set to zero.

|  Index | Off      | On       | Interpretation                              |
|-------:|----------|----------|---------------------------------------------|
|      0 | `02`     | `02`     | Unmapped protocol byte                      |
|      1 | `20`     | `20`     | Unmapped protocol byte                      |
|      2 | `E0`     | `E0`     | Unmapped protocol byte                      |
|      3 | `04`     | `04`     | Unmapped protocol byte                      |
|      4 | `00`     | `00`     | Unmapped protocol byte                      |
|      5 | `00`     | `00`     | Unmapped protocol byte                      |
|      6 | `00`     | `00`     | Unmapped protocol byte                      |
|      7 | `06`     | `06`     | First section checksum                      |
|      8 | `02`     | `02`     | Unmapped protocol byte                      |
|      9 | `20`     | `20`     | Unmapped protocol byte                      |
|     10 | `E0`     | `E0`     | Unmapped protocol byte                      |
|     11 | `04`     | `04`     | Unmapped protocol byte                      |
|     12 | `00`     | `00`     | Unmapped protocol byte                      |
| **13** | **`30`** | **`31`** | **Power and operating mode; power changes** |
|     14 | `38`     | `38`     | Target temperature                          |
|     15 | `80`     | `80`     | Unmapped protocol byte                      |
|     16 | `AF`     | `AF`     | Fan and vertical swing                      |
|     17 | `00`     | `00`     | Horizontal swing in low four bits           |
|     18 | `00`     | `00`     | Unmapped protocol byte                      |
|     19 | `06`     | `06`     | Unmapped protocol byte                      |
|     20 | `60`     | `60`     | Unmapped protocol byte                      |
|     21 | `00`     | `00`     | Powerful mode in lowest bit                 |
|     22 | `00`     | `00`     | Unmapped protocol byte                      |
|     23 | `80`     | `80`     | Unmapped protocol byte                      |
|     24 | `00`     | `00`     | Unmapped protocol byte                      |
|     25 | `06`     | `06`     | Unmapped protocol byte                      |
| **26** | **`89`** | **`8A`** | **Second section checksum changes**         |

## 6. How the settings are decoded

### Power and mode: byte 13

```text
Bit position:  7 6 5 4 3 2 1 0
OFF, 0x30:    0 0 1 1 0 0 0 0
ON,  0x31:    0 0 1 1 0 0 0 1
                            ^
                         Power bit
```

Power occupies bit 0. Mode occupies bits 4–6:

```cpp
bool power = (state[13] & 0x01) != 0;
uint8_t mode = (state[13] >> 4) & 0x07;
```

For both captures, mode is `3`, interpreted as Cool. Power changes from `false` to `true`. These messages explicitly
carry the desired power state; the decoder is not merely reporting a generic “toggle button” identifier.

### Temperature: byte 14

Temperature occupies bits 1–6:

```cpp
uint8_t temperatureC = (state[14] >> 1) & 0x3F;
```

`0x38` is decimal 56. Shifting right by one gives 28, so the decoded target is **28°C**. This is a setpoint from the
remote, not a measurement of room temperature.

### Fan and vertical swing: byte 16

```text
0xAF = 1010 1111
       ---- ----
        Fan SwingV
```

The upper four bits are `0xA`, decimal 10, which the library identifies as Auto. The lower four bits are `0xF`,
indicating vertical swing on.

`Fan: 10` is the protocol's Auto identifier, not a speed measurement or a tenth speed level.

### Horizontal swing: byte 17

The low four bits are zero, so horizontal swing is off.

### Powerful and Quiet

The lowest bit of byte 21 is zero, so Powerful mode is off.

The installed library derives Quiet status from whether the fan setting equals its special Quiet value. It does not
decode a separate Quiet bit here. Because these captures use Auto fan, the library prints `Quiet: Off`.

### Why settings appear in the Power Off message

The remote still sends its configured mode, target temperature, fan, and swing settings while asking for power off.
Therefore `Power: Off, Mode: Cool, Temp: 28C` is consistent: the requested power state is off, while the other
configuration fields remain populated.

## 7. Checksum verification

Each checksum is the sum of the preceding bytes within its section, reduced to one byte:

```text
checksum1 = sum(state[0..6])  modulo 256
checksum2 = sum(state[8..25]) modulo 256
```

For the first section:

```text
0x02 + 0x20 + 0xE0 + 0x04 + 0x00 + 0x00 + 0x00
= 0x106

0x106 modulo 256 = 0x06
```

For the second section:

| Capture | Sum before reduction | Calculated checksum | Received checksum |
|---------|---------------------:|--------------------:|------------------:|
| Off     |              `0x389` |              `0x89` |            `0x89` |
| On      |              `0x38A` |              `0x8A` |            `0x8A` |

Changing byte 13 from `0x30` to `0x31` increases the sum by one. Consequently, byte 26 must also increase by one.

These are additive checksums, not encryption, authentication, or acknowledgements from the AC. A valid checksum also
cannot guarantee that every possible transmission error has been detected.

## 8. What the sketch executes

### Initialization

The sketch constructs the receiver with:

```cpp
IRrecv irrecv(kRecvPin, 1024, 50, true);
```

`kRecvPin` is GPIO 4. The buffer holds raw timing entries; 1024 is not a count of decoded message bytes. The 50 ms
timeout helps determine when capture has ended, and the final argument enables a saved raw buffer.

During `setup()`:

1. `Serial.begin(115200)` initializes serial output.
2. `irrecv.enableIRIn()` enables IR capture.
3. `irsend.begin()` initializes the transmitter.
4. The sketch waits for Wi-Fi, registers HTTP handlers, and starts the server.

Although IR capture is enabled before Wi-Fi connects, the sketch does not enter its decoding/printing loop until the
blocking Wi-Fi wait finishes.

### Processing a captured signal

The receive block formats and prints messages as follows (the additional Daikin learning step is described in section
10):

```cpp
if (irrecv.decode(&results)) {
  lastProtocol = results.decode_type;
  lastCode = resultToHexidecimal(&results);
  lastBits = results.bits;

  Serial.printf("RX %s  %s=%s  bits=%u\n",
                typeToString(lastProtocol).c_str(),
                lastProtocol == decode_type_t::UNKNOWN ? "hash" :
                    (hasACState(lastProtocol) ? "state" : "code"),
                lastCode.c_str(), lastBits);

  const String acDescription = IRAcUtils::resultAcToString(&results);
  if (acDescription.length()) {
    Serial.print("AC: ");
    Serial.println(acDescription);
  }
  irrecv.resume();
}
```

For a recognized Daikin216 capture:

| Operation                               | Result                                              |
|-----------------------------------------|-----------------------------------------------------|
| `irrecv.decode(&results)`               | Decodes pulse timings into the result structure     |
| `results.decode_type`                   | `DAIKIN216`                                         |
| `results.bits`                          | `216`                                               |
| `results.state`                         | The full 27-byte message                            |
| `resultToHexidecimal(&results)`         | Produces `0x` followed by all 54 hexadecimal digits |
| `IRAcUtils::resultAcToString(&results)` | Interprets the bytes as readable AC settings        |
| `Serial.printf` / `Serial.println`      | Produces the two observed log lines                 |
| `irrecv.resume()`                       | Prepares for subsequent reception                   |

The function name `resultToHexidecimal` is spelled this way in the library API.

Receiving alone does not call `sendIr()`, retransmit the message, or change the onboard LED.

## 9. Why the old output was identical

The library uses overlapping storage, a C++ union, for short numeric codes and longer AC states:

```text
results.value  → one 64-bit numeric value
results.state  → an array of state bytes
```

For Daikin216, the decoder fills `results.state`. Reading `results.value` does not convert all 216 bits into a complete
command.

Both captures begin with:

```text
02 20 E0 04 00 00 00 06
```

Interpreting those eight bytes as a little-endian integer on ESP32 gives:

```text
0x0600000004E02002
```

Printing it without a leading zero produces exactly the old result:

```text
0x600000004E02002
```

The updated sketch stores the full hexadecimal state as a `String`, avoiding that loss of information in the displayed
and HTTP-returned message.

## 10. HTTP reception and REST power control

After the Power On capture, requesting `http://<ESP32-IP>/ir/read` returns:

```json
{
  "protocol": "DAIKIN216",
  "code": "0x0220E004000000060220E00400313880AF0000066000008000068A",
  "bits": 216
}
```

The API field remains named `code`, although for Daikin216 its contents represent a complete state byte sequence.

The sketch stores only the latest decoded result in RAM. A later recognized message or an `UNKNOWN` result can replace
it. Restarting the board clears this saved result. There is no message history or persistent storage in the current
implementation.

The existing `/ir/send` endpoint accepts a `uint64_t` code and rejects state-based AC protocols. It cannot replay this
27-byte state. `/ir/send-from-api` also uses a short numeric code and currently sends NEC with 32 bits.

The new `POST /ir/ac/power` endpoint supports Daikin216 power control using the complete state. It calls
`IRDaikin216::setPower()` and `send()`, which update the power bit and recalculate both checksums. It does not use
the older numeric-code endpoints.

### Turn the AC on or off

After uploading the updated sketch, turn on with:

```sh
curl --fail-with-body -X POST 'http://192.168.100.15/ir/ac/power' \
  -H 'Content-Type: application/json' \
  -d '{"power":"on"}'
```

Turn off with:

```sh
curl --fail-with-body -X POST 'http://192.168.100.15/ir/ac/power' \
  -H 'Content-Type: application/json' \
  -d '{"power":"off"}'
```

The request must contain exactly one JSON field, `power`, whose value is the string `on` or `off`.
Malformed JSON, duplicate or extra fields, missing power, and other values produce HTTP 400 without transmission.
Incorrect content type produces HTTP 415; a body longer than 128 bytes produces HTTP 413.
JSON parsing uses cJSON, included with the ESP32 core.

### Starting state and learning from the remote

The user's later capture was:

```text
0220E004000000060220E00400312080AF00000660000080000672
```

This represents **Power On, Cool, 16°C, Auto fan, vertical swing on, horizontal swing off**. It is compiled into
`kInitialDaikinState` as the startup state. Initializing it does not transmit anything or turn the AC on.

Each checksum-valid, complete Daikin216 message received from the original remote replaces the transmitter's
remembered state. `UNKNOWN` messages, other protocols, and invalid or overflowed captures do not replace this
Daikin state, even though `/ir/read` still reports the latest general receive result.

A power POST changes only the power bit and checksums. Temperature, mode, fan, swing, and unmapped bytes remain
as remembered. After receiving a remote command with a 28°C setpoint, a power POST therefore retains 28°C.
Restarting the ESP32 restores the compiled 16°C state; learned changes are not persisted to flash.

The receiver is temporarily disabled during this endpoint's transmission, then re-enabled, to avoid capturing
its own output. Remote signals arriving during transmission may be missed.

### Response semantics

An example successful On response using the startup state is:

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 16,
  "code": "0x0220E004000000060220E00400312080AF00000660000080000672",
  "bits": 216
}
```

`sent: true` means the firmware completed its transmission routine. It does not confirm optical output, AC reception,
or the appliance's actual state. Serial Monitor also prints `TX DAIKIN216` and a readable `AC:` description.

`/ir/read` remains a receive endpoint; sending does not overwrite its last-received record. The POST response describes
the transmitted state.

### Hardware and scope

GPIO 5 drives the transmitter. Connect a suitable IR LED driver/transmitter with a shared ground and aim it at the AC.
An IR receiver module alone cannot transmit. The sketch assumes an IR LED driven through a transistor;
power and signal wiring for a packaged transmitter module depends on that module.

The power endpoint controls power only. The separate temperature endpoint in section 16 supports absolute setpoints
and one-degree increases/decreases. The fan endpoint in section 17 supports Low, Medium, High, and Auto speed.
The fan endpoint also accepts an optional vertical-direction `position` (section 18). The mode endpoint supports
Cool, Heat, and Auto (section 19), including this remote's special Auto temperature field.
No authentication is implemented, so clients with network access to the endpoint can send commands.

The temperature endpoint is specified in section 16. The existing power endpoint retains its request format and
successful response fields.

## 11. Interpreting UNKNOWN captures

Earlier logs also contained `UNKNOWN` results. In that case, the library did not recognize the capture as a supported
protocol and may return a hash derived from timing information.

- The hash is not a decoded Daikin state.
- The reported unknown bit count is not a validated Daikin216 payload length.
- A hash cannot reconstruct the original pulse sequence for replay.
- Partial reception, interference, timing mismatches, and other signals are possible causes; the earlier logs alone do
  not identify the cause.

The current sketch labels such output as `hash=...` to distinguish it from a decoded `state=...`.

## 12. Evidence and limitations

Verified from the two supplied messages:

- Each payload contains 27 bytes.
- Only byte positions 13 and 26 differ.
- Both section checksums match for both messages.
- Field extraction agrees with the supplied readable AC output.
- The first eight bytes reproduce the old repeated 64-bit value exactly.

The sketch with the POST endpoint compiles for the generic ESP32-S3 target with ESP32 core 3.3.12 and
IRremoteESP8266 2.9.0. With temperature and fan support it uses 1,226,021 bytes (93%) of the selected 1,310,720-byte
application partition and
47,800 bytes (14%) of dynamic memory. Build size can vary with board options.

A native C++ check using the real library and its simulated IR sender verified On, Off, repeated Off, and On again
against the supplied 28°C byte fixtures. Each generated pulse sequence was decoded back into Daikin216 with all
27 bytes matching the expected capture and valid checksums. This verifies protocol generation in simulation;
it does not test the physical transmitter, the deployed HTTP handler, or AC response.

Not established by these logs: exact remote model, measured optical waveform, actual room temperature, whether the AC
heard the remote, whether the AC changed state, or the meaning of every unmapped byte. `DAIKIN216` is the library's
protocol classification.

Subsequent hardware observation: the user confirmed that REST power commands operate the AC when the HX-53 transmitter
is close to it. This demonstrates working power control at that tested distance. Limited optical output or alignment
is a plausible explanation for the remaining range issue; the circuit and optical output have not been measured.

## 13. Reproduce the byte comparison

This standalone Python snippet requires no board connection or third-party packages:

```python
off = bytes.fromhex(
    "0220E004000000060220E00400303880AF00000660000080000689"
)
on = bytes.fromhex(
    "0220E004000000060220E00400313880AF0000066000008000068A"
)

for name, message in (("off", off), ("on", on)):
    assert len(message) == 27
    assert sum(message[:7]) % 256 == message[7]
    assert sum(message[8:26]) % 256 == message[26]
    print(name, "power:", bool(message[13] & 1))
    print(name, "mode:", (message[13] >> 4) & 7)
    print(name, "temperature:", (message[14] >> 1) & 0x3F)

for index, (before, after) in enumerate(zip(off, on)):
    if before != after:
        print(f"byte {index}: {before:02X} -> {after:02X}")

print("old value:", hex(int.from_bytes(off[:8], "little")))
```

## 14. Source references

The interpretation was checked against the locally installed library source, including these version-pinned upstream
equivalents:

- [Daikin216 structure and timing definitions: ir_Daikin.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Daikin.h):
  `Daikin216Protocol` and `kDaikin216*` constants.
- [Daikin216 decoding and settings: ir_Daikin.cpp](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Daikin.cpp):
  `decodeDaikin216`, `validChecksum`, power/mode/temperature/fan accessors, and `toString`.
- [Result storage: IRrecv.h](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/IRrecv.h): `decode_results`
  and its union.
- [Hexadecimal formatting: IRutils.cpp](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/IRutils.cpp):
  `resultToHexidecimal`.
- [AC interpretation: IRac.cpp](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/IRac.cpp):
  `IRAcUtils::resultAcToString` and the Daikin216 branch.
- [Project sketch](./ir-transmitter-and-receiver-poc.ino): initialization, receive loop, HTTP read handler, and current
  transmission limits.

## 15. Temperature capture analysis: 16–30°C

### Observed settings and changing bytes

The supplied temperature sequence decreases from 30°C through 16°C, followed by another identical 16°C capture.
The user reports testing temperature increases and decreases. Every supplied temperature message decodes as Power On,
Cool, Auto fan, horizontal swing Off, vertical swing On, Quiet Off, and Powerful Off.

Compared with the 16°C message, only bytes 14 and 26 vary across this supplied temperature sequence:

| Target °C | Byte 14: temperature | Byte 26: checksum |
|----------:|----------------------|-------------------|
|        30 | `3C`                 | `8E`              |
|        29 | `3A`                 | `8C`              |
|        28 | `38`                 | `8A`              |
|        27 | `36`                 | `88`              |
|        26 | `34`                 | `86`              |
|        25 | `32`                 | `84`              |
|        24 | `30`                 | `82`              |
|        23 | `2E`                 | `80`              |
|        22 | `2C`                 | `7E`              |
|        21 | `2A`                 | `7C`              |
|        20 | `28`                 | `7A`              |
|        19 | `26`                 | `78`              |
|        18 | `24`                 | `76`              |
|        17 | `22`                 | `74`              |
|        16 | `20`                 | `72`              |

All these messages have this exact shared layout, where `TT` and `CC` are the two columns above:

```text
02 20 E0 04 00 00 00 06 02 20 E0 04 00 31 TT 80 AF 00 00 06 60 00 00 80 00 06 CC
```

Every row represents a 27-byte message with valid first and second section checksums. The repeated 16°C reading has
the same bytes as the preceding 16°C reading; there is no distinct “decrease button” code in these samples.

### Encoding and decoding temperature

The library maps temperature to bits 1–6 of byte 14:

```cpp
temperatureC = (state[14] >> 1) & 0x3F;
```

In these captures, the other two bits of that byte are zero, so:

```text
byte 14 = temperatureC × 2

16°C → 32 decimal → 0x20
24°C → 48 decimal → 0x30
30°C → 60 decimal → 0x3C
```

Increasing the setpoint by 1°C adds 2 to byte 14 and, for these otherwise identical states, adds 2 to the final
checksum.
Decreasing it by 1°C subtracts 2. For this particular power-on configuration, the final checksum is
`(0x52 + 2 × temperatureC) modulo 256`. That formula is only a description of these fixtures: changing other settings
also changes the checksum. Production code should let the library calculate it from the entire state.

The implemented firmware operation is:

```cpp
daikin.setTemp(targetTemperature);
daikin.send();
```

The installed `setTemp()` implementation writes the named temperature field while preserving neighboring bits.
`send()` calls `getRaw()`, which recalculates checksums before transmission. A separate hardcoded message for every
temperature is unnecessary.

The API enforces the **16–30°C range observed for this remote**, rather than relying on the library's broader
generic Daikin limits or its automatic clamping. These captures are for Cool mode; they do not establish how the AC
interprets setpoints in every other operating mode.

## 16. Temperature API implementation and usage

**Status: implemented in the sketch, with compilation and host integration checks passing. Upload the updated firmware
before using these requests. Temperature control has not yet been verified on the physical AC.**

### API contract

`POST /ir/ac/temperature` accepts exactly one of the following JSON objects:

| Operation                   | Request body         | Behavior                                             |
|-----------------------------|----------------------|------------------------------------------------------|
| Set an absolute temperature | `{"temperature":24}` | Set the remembered target to 24°C and transmit       |
| Increase by 1°C             | `{"delta":1}`        | Add 1°C to the remembered target and transmit        |
| Decrease by 1°C             | `{"delta":-1}`       | Subtract 1°C from the remembered target and transmit |

The body must contain exactly one property. `temperature` must be a finite numeric integer from 16 through 30.
`delta` must be the numeric value `1` or `-1`. Reject both properties together, duplicate keys, unknown keys,
strings, booleans, null, arrays, fractional values, and malformed JSON.

The delta is relative to `daikin.getTemp()`: the last remembered setpoint, updated by a valid received remote state
or an accepted API command. It is not relative to measured room temperature or an independently queried AC state.

### Curl calls after uploading

Set 24°C:

```sh
curl --fail-with-body -X POST 'http://192.168.100.15/ir/ac/temperature' \
  -H 'Content-Type: application/json' \
  -d '{"temperature":24}'
```

Increase by 1°C:

```sh
curl --fail-with-body -X POST 'http://192.168.100.15/ir/ac/temperature' \
  -H 'Content-Type: application/json' \
  -d '{"delta":1}'
```

Decrease by 1°C:

```sh
curl --fail-with-body -X POST 'http://192.168.100.15/ir/ac/temperature' \
  -H 'Content-Type: application/json' \
  -d '{"delta":-1}'
```

Sending the same absolute setpoint again will retransmit that state. This permits a deliberate retry after a missed
IR command. A delta request changes the remembered state on every accepted call: retrying `{"delta":1}` can increase
the target twice. Clients that automatically retry requests should use absolute temperatures.

### Response and boundary behavior

For a valid request, return HTTP 200 with the prior temperature, new temperature, preserved power state, and transmitted
message. For example, setting 24°C from the initial 16°C power-on state would return:

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "previousTemperature": 16,
  "temperature": 24,
  "code": "0x0220E004000000060220E00400313080AF00000660000080000682",
  "bits": 216
}
```

| Condition                                        | HTTP status | Mutation or IR transmission     |
|--------------------------------------------------|------------:|---------------------------------|
| Valid request and target                         |         200 | Update temperature and transmit |
| Invalid JSON, schema, type, or unsupported delta |         400 | None                            |
| Body longer than 128 bytes                       |         413 | None                            |
| Content type other than `application/json`       |         415 | None                            |
| Absolute or calculated target outside 16–30°C    |         422 | None                            |

At 30°C, increasing by 1°C returns HTTP 422. At 16°C, decreasing by 1°C returns HTTP 422.
While the remembered mode is Auto, valid temperature requests instead return HTTP 409 without changing state or
transmitting. Select Cool or Heat first (section 19).
The API does not wrap around or silently clamp. It validates the target as a signed floating-point number before
converting to `uint8_t`, so large and negative values cannot wrap into the valid range.
If a learned remote state is outside the API's supported range, an absolute in-range request can recover it; a delta
request is accepted only if its calculated target falls in range.

### State and power behavior

- Preserve power, mode, fan, swing, and all unrelated protocol bits when changing temperature.
- If remembered power is Off, a temperature request keeps power Off. To turn on, use the existing power endpoint.
- Retain the current startup state: 16°C, Power On, Cool, Auto fan, vertical swing On. Startup initializes memory
  without transmitting; a later temperature command transmits that remembered power state. This can turn on an AC
  that is physically off if the ESP32's remembered power is On.
- Valid remote captures continue to synchronize the `daikin` object. `UNKNOWN` results must not replace its state.
- Keep `/ir/read` as the last-received-message endpoint. It will not report commands sent by the API; use the POST
  response and TX log for those commands.
- State remains in RAM and resets to the compiled startup capture after reboot. Persistence and a new state-reading
  endpoint are outside this change.
- No AC acknowledgement exists. A missed IR transmission can leave remembered state different from the appliance's
  state. Keep the HX-53 in the position where power commands have been confirmed to work during acceptance testing.

### Implemented firmware changes

1. `kAcMinTemperature` and `kAcMaxTemperature` define the observed limits, 16 and 30.
2. `readAcRequest()` handles the shared JSON content-type, 128-byte body limit, parsing, and exactly-one-field checks
   for power and temperature requests. It returns an owned cJSON object or sends an error and returns `nullptr`.
3. `handleAcTemperature()` validates the selected field's numeric type, finiteness, integrality, and allowed delta.
   It reads `daikin.getTemp()`, calculates the target, and checks the range before mutating any state.
4. `daikin.setTemp()` changes only the temperature field. `transmitAcState()` pauses reception, transmits with
   refreshed checksums, resumes reception, logs the state, sets the status LED, and returns the hexadecimal message.
   The existing power handler now shares this transmission helper.
5. The temperature response includes `previousTemperature`, the resulting `temperature`, preserved `power`, and
   full transmitted `code`. Power responses retain their existing fields.
6. `setup()` registers `server.on("/ir/ac/temperature", HTTP_POST, handleAcTemperature)`.

Conceptual handler flow:

```text
Receive POST
    → validate content type and JSON
    → read remembered temperature
    → calculate and validate target
    → daikin.setTemp(target)
    → pause receiver
    → daikin.send() [refresh checksums, transmit 27 bytes]
    → resume receiver
    → log and return transmitted state
```

### Verification coverage and hardware acceptance

1. **Captured-message fixtures:** use all 15 temperatures in section 15 as independent expected messages. Starting
   from the captured state, call the real library's `setTemp()` and confirm exact 27-byte equality and both checksums.
   Exercise temperatures in increasing and decreasing order.
2. **Preserved settings:** confirm that temperature updates preserve byte 13 (power/mode), fan, swing, and all unrelated
   bytes. Test both power-on and power-off starting states. Only temperature bits and the corresponding checksum
   may change; loading a different state is a separate operation.
3. **Waveform simulation:** send generated states with the library's simulated sender and decode the pulse sequences.
   Confirm Daikin216, 216 bits, and the expected temperature and power.
4. **API validation:** test absolute 16/24/30, relative changes in both directions, repeated absolute requests,
   and the two range boundaries. Invalid JSON, extra/duplicate fields, both operations together, strings, booleans,
   fractional numbers, unsupported deltas, wrong content type, and oversized bodies must never transmit or mutate state.
5. **Integration:** set a temperature with the remote, then apply an API delta and confirm it uses the learned value.
   Verify that power POST calls preserve the new temperature, and reboot restores the documented startup state.
6. **Build and hardware:** compile for ESP32-S3 and check application size. After upload, operate the AC at the known
   working transmitter distance, verify selected temperatures on the appliance where it exposes them, and compare TX
   logs with the fixtures. Simulated decoding and HTTP success alone do not establish physical AC response.

Completion means absolute, increase, and decrease calls work over the observed 16–30°C range, invalid requests have
no side effects, existing power control still works, and documentation distinguishes remembered state from AC feedback.

### Completed verification

- ESP32-S3 compilation passed: 1,226,021 bytes of application storage (93%) and 47,800 bytes of dynamic memory (14%).
- **173 host handler checks passed**, including the fan tests in section 17. The test runner extracts the current power,
  temperature, and fan handlers directly
  from the sketch, uses the real cJSON 1.7.19 parser and IRremoteESP8266 2.9.0 library, and supplies small host adapters
  for HTTP input/output, Arduino strings, serial logging, and receiver enable/disable calls.
- Absolute temperature requests in ascending and descending order match all 15 independent captured messages exactly.
  Relative requests traverse the full range in both directions. A repeated absolute request retransmits the same state.
- Every successful test transmission is captured by the library's simulated sender and decoded back into the exact
  expected Daikin216 state with valid checksums.
- Rejected requests leave all 27 state bytes unchanged and emit no simulated IR signal. Coverage includes both range
  boundaries, negative/oversized values, non-finite numbers, fractions, wrong types, unknown/duplicate/extra keys,
  malformed JSON, unsupported deltas, wrong content type, and oversized bodies.
- Power requests preserve temperature. A temperature update while power is Off preserves Off and matches the supplied
  28°C Off fixture. Loading a received state before a delta uses that state's temperature; loading the startup state
  restores 16°C. These are host simulations of state loading, not new physical receiver or reboot tests.

Tests live in [tests/ac_api_test.cpp](../tests/ac_api_test.cpp) and
[tests/run_ac_api_tests.py](../tests/run_ac_api_tests.py). To reproduce, provide the installed IR library, cJSON 1.7.19
source, and the directory containing its matching `cJSON.h` (the ESP32 core includes the header):

```sh
python3 tests/run_ac_api_tests.py \
  --library "$HOME/Documents/Arduino/libraries/IRremoteESP8266" \
  --cjson-source /path/to/cJSON.c \
  --cjson-include /path/to/cjson/include
```

Run this command from the repository root. It requires `clang`/`clang++` and Python 3, builds in a temporary directory,
and does not transmit physical IR. The cJSON 1.7.19 source is available from its
[upstream release](https://github.com/DaveGamble/cJSON/tree/v1.7.19).

Remaining hardware check: upload the sketch, keep the HX-53 at the confirmed working range, and test absolute and
relative temperature commands on the AC. The host tests do not exercise the actual Wi-Fi/HTTP transport, electrical
output, optical range, or appliance response. The firmware has not been uploaded as part of this change.

## 17. Fan-speed API

**Status: implemented and compiled. Upload the updated sketch before calling this endpoint. Physical fan control
has not been tested as part of this change.**

### Request and supported speeds

Use `POST /ir/ac/fan` with required field `fan` and optional field `position` (section 18). Fan accepts the lowercase
names below or their numeric
library speed values. This changes fan speed, not the operating mode (Cool, Heat, or Fan-only).

| Fan speed | Named request      | Numeric request | Encoded upper four bits of byte 16 |
|-----------|--------------------|-----------------|------------------------------------|
| Low       | `{"fan":"low"}`    | `{"fan":1}`     | `3`                                |
| Medium    | `{"fan":"medium"}` | `{"fan":3}`     | `5`                                |
| High      | `{"fan":"high"}`   | `{"fan":5}`     | `7`                                |
| Auto      | `{"fan":"auto"}`   | `{"fan":10}`    | `A`                                |

For example, select Medium:

```sh
curl --fail-with-body -X POST 'http://192.168.100.15/ir/ac/fan' \
  -H 'Content-Type: application/json' \
  -d '{"fan":"medium"}'
```

Select Auto using its numeric value:

```sh
curl --fail-with-body -X POST 'http://192.168.100.15/ir/ac/fan' \
  -H 'Content-Type: application/json' \
  -d '{"fan":10}'
```

Replace the value with any supported name or number to select the other speeds. Numeric strings such as `"3"`,
uppercase names such as `"LOW"`, unsupported numbers (including 2 and 4), booleans, fractions, null, and unknown
or duplicate fields return HTTP 400 without changing state or transmitting. Wrong content type returns 415;
a body longer than 128 bytes returns 413. Supplying the same speed again retransmits it.
In Auto operating mode, selecting a manual fan speed returns HTTP 409. `{"fan":"auto"}` remains available,
including an optional `position` to control vertical direction. See section 19.

### Response and state preservation

Starting from the user's Low-fan capture (Power Off, Heat, 22°C, vertical direction F), the Medium request returns:

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "off",
  "temperature": 22,
  "previousFanSpeed": 1,
  "fan": "medium",
  "fanSpeed": 3,
  "swingCode": 15,
  "code": "0x0220E004000000060220E00400402C805F0000066000008000063D",
  "bits": 216
}
```

`handleAcFan()` validates the request, calls `daikin.setFan()`, and transmits through the same `transmitAcState()`
helper
as power and temperature control. The library changes only the upper four bits of byte 16 and refreshes the checksum.
It preserves the lower four bits, including the observed vertical-direction codes 1–5 and F, unless `position`
is supplied. The response's `swingCode` reports those bits as a decimal number (15 means hexadecimal F).

Power, temperature, operating mode, horizontal swing, and other protocol bytes are preserved. A fan request while
remembered power is Off remains Off; use `/ir/ac/power` to turn on. If the remembered operating mode is Heat, the
fan endpoint keeps Heat. Because the library derives Quiet status from its special fan value, selecting one of these
four regular speeds also makes its readable Quiet label Off.

As with other endpoints, `sent` confirms completion of the transmit routine, not an acknowledgement from the AC.
`/ir/read` continues to report the last received message. Learned and commanded settings remain in RAM; restarting
restores the startup state's Auto fan setting.
Power and fan responses report `temperature: null` in Auto operating mode; the raw Auto field is not interpreted
as a literal 48°C setpoint by these APIs.

### Captured-message verification

The four distinct supplied fan captures have Power Off, Heat, 22°C, and vertical direction F:

| Fan    | Byte 16 | Final checksum |
|--------|---------|----------------|
| Low    | `3F`    | `1D`           |
| Medium | `5F`    | `3D`           |
| High   | `7F`    | `5D`           |
| Auto   | `AF`    | `8D`           |

Both string and numeric API requests reproduce these complete 27-byte captures exactly. Tests also exercise all four
speeds with each of the six observed vertical-direction values, confirming those lower bits are never overwritten.
Every successful test transmission is decoded from the library's simulated pulse output and compared with the
transmitted bytes. Invalid requests leave the full state and transmission counters unchanged.

The combined power, temperature, fan/swing, and mode suite passes **509 handler checks**. The existing power and
temperature
tests remain part of that run, including checks that those endpoints preserve the selected fan speed.

## 18. Vertical air direction through the fan API

The remote cycles the low four bits of byte 16 through `1 → 2 → 3 → 4 → 5 → F → 1`.
The likely physical behavior is five fixed flap positions followed by continuous automatic vertical swing.
The captures confirm the codes, but do not establish their physical angles or order from top to bottom. Confirm
those details by watching the AC flap. `auto` maps to F, the library's swing-on code.

All six readings say `Swing(V): On` because the library formats this four-bit field as a boolean: every nonzero
value becomes On. That label does not distinguish a fixed position from continuous movement. See the
[IRDaikin216 implementation](https://github.com/crankyoldgit/IRremoteESP8266/blob/v2.9.0/src/ir_Daikin.cpp).
The sketch now prints an additional `Swing(V) raw code: 0x3` (for example) on receive and transmit.

| Byte 16, Low fan | Vertical code | Request position | Final checksum in the supplied Heat/22°C/On capture |
|------------------|---------------|------------------|-----------------------------------------------------|
| `31`             | `1`           | `1`              | `10`                                                |
| `32`             | `2`           | `2`              | `11`                                                |
| `33`             | `3`           | `3`              | `12`                                                |
| `34`             | `4`           | `4`              | `13`                                                |
| `35`             | `5`           | `5`              | `14`                                                |
| `3F`             | `F`           | `"auto"`         | `1E`                                                |

Upload the updated sketch, then select Low fan and position 3:

```sh
curl --fail-with-body -X POST 'http://192.168.100.15/ir/ac/fan' \
  -H 'Content-Type: application/json' \
  -d '{"fan":"low","position":3}'
```

Select Low fan and automatic swing:

```sh
curl --fail-with-body -X POST 'http://192.168.100.15/ir/ac/fan' \
  -H 'Content-Type: application/json' \
  -d '{"fan":"low","position":"auto"}'
```

Fan remains required and accepts the names/numbers in section 17. Omit `position` to keep the remembered direction.
The position must be numeric 1–5 or the exact string `"auto"`; numeric 15, `"3"`, `"off"`, booleans, fractions,
null, unknown fields and duplicate fields are rejected with HTTP 400. No position-only endpoint or `/ac/fan`
alias is registered; the URL is `/ir/ac/fan`.

Both fields are validated before changing state. The handler sets the fan bits, replaces only the low four bits
of byte 16 if requested, and sends one complete 216-bit state with recalculated checksums. It preserves power,
temperature, operating mode and horizontal swing. It does not cycle through intermediate positions. Repeating
the same request retransmits the same selection. An Off state remains Off.

The response retains the fan fields and includes `swingCode`: 1–5 for the captured positions, 15 for F.
For example, starting with the supplied On/Heat/22°C/Low state, position 3 produces:

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 22,
  "previousFanSpeed": 1,
  "fan": "low",
  "fanSpeed": 1,
  "swingCode": 3,
  "code": "0x0220E004000000060220E00400412C803300000660000080000612",
  "bits": 216
}
```

The host checks include exact matches to all six supplied swing captures, repeated selections, all four
fan speeds with all six directions while power is On and Off, preservation of direction during subsequent
temperature/power requests, and invalid combined requests that must not mutate state or transmit. Every successful
simulated waveform decodes back into the expected state. Physical flap behavior and HTTP transport need testing
after upload; `sent` is not an acknowledgement from the AC.

## 19. Operating-mode API

Use `POST /ir/ac/mode` with exactly one JSON field, `mode`, containing lowercase `cool`, `heat`, or `auto`.
Upload the updated firmware before using it. These are absolute selections; repeating one sends that state again.

```sh
curl --fail-with-body -X POST 'http://192.168.100.15/ir/ac/mode' \
  -H 'Content-Type: application/json' \
  -d '{"mode":"cool"}'
```

Replace `cool` with `heat` or `auto` to select those modes. Numeric values, mode 1, `dry`, `fan`, uppercase names,
wrong types, missing/duplicate/extra fields and malformed JSON return HTTP 400. Wrong content type returns 415;
bodies longer than 128 bytes return 413. Rejected requests neither modify remembered settings nor transmit IR.

### State transitions and Auto handling

Mode occupies bits 4–6 of byte 13: Auto is 0, Cool is 3, Heat is 4. Bit 0 is power and remains unchanged.
Every mode request preserves vertical direction, horizontal swing and unrelated protocol bytes. A mode request
while power is Off keeps it Off; changing mode does not implicitly turn on the AC.

| Target mode | Temperature field                                        | Fan behavior                |
|-------------|----------------------------------------------------------|-----------------------------|
| Cool        | Last valid manual temperature, 16–30°C                   | Last valid manual fan speed |
| Heat        | Last valid manual temperature, 16–30°C                   | Last valid manual fan speed |
| Auto        | Full byte 14 becomes `E0`, matching the supplied capture | Auto fan (10)               |

Cool and Heat share one remembered temperature/fan pair; they do not have separate per-mode presets. Before
entering Auto, the sketch remembers valid non-Auto settings. Successful manual API changes update these settings.
Checksum-validated incoming remote commands also update them; learning an Auto command retains the preceding
manual settings. A received mode-1 state may contribute its valid temperature/fan values, but mode 1 is not exposed
as a named API mode. Defaults after restart are 16°C and Auto fan, matching the compiled startup state.

On leaving Auto, the complete temperature byte is restored to the normal encoding. This clears `E0`'s high bit;
changing only the library's six-bit temperature field would leave that bit behind. Checksums are recalculated and
one complete DAIKIN216 message is sent. Auto-to-Auto retries do not replace the remembered manual settings.

The meaning of `E0` on the physical appliance is not fully established. This implementation reproduces the user's
captured Auto field rather than interpreting the library's `48C` label as a temperature. Generic library serial
descriptions may still show 48C. Mode, power, and fan API responses report `temperature: null` whenever mode is Auto.

To keep API-generated Auto states consistent with the capture:

- Valid absolute/relative temperature requests return HTTP 409 while mode is Auto.
- Requests for Low, Medium, or High fan return HTTP 409 while mode is Auto.
- Auto fan and optional flap position remain controllable via `/ir/ac/fan`.
- Power remains controllable via `/ir/ac/power`.
- Select Cool or Heat before changing temperature or choosing a manual fan speed.

These restrictions are application policy based on the observed Auto capture, not a claim that every Daikin model
forbids temperature or manual fan adjustments in Auto. Remote commands are still learned as received.

### Response example

Starting with the supplied Heat/26°C/Low/Power On/direction F state, selecting Auto produces:

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "mode": "auto",
  "modeCode": 0,
  "previousModeCode": 4,
  "temperature": null,
  "fanSpeed": 10,
  "swingCode": 15,
  "code": "0x0220E004000000060220E0040001E080AF00000660000080000602",
  "bits": 216
}
```

Selecting Heat again restores 26°C and Low fan, reproducing
`0x0220E004000000060220E004004134803F00000660000080000626`.
If Cool/28°C/Medium was the last manual state instead, leaving Auto for Cool reproduces
`0x0220E004000000060220E004003138805F0000066000008000063A`.

### Verification and limits

The combined suite passes 509 handler checks. New coverage includes all nine mode transitions with both power
states and all six captured vertical directions, exact Heat/Auto/Cool capture comparisons, Auto retries, remote
learning, startup fallback, manual updates followed by Auto round trips, Auto restrictions, nullable temperatures,
and invalid requests preserving both message bytes and remembered settings. Successful simulated IR waveforms
are decoded using the real library and checked against the transmitted state and checksums.

This does not verify appliance behavior or heating capability. Firmware upload and physical AC testing remain
necessary; `sent` indicates the transmit routine completed and is not an AC acknowledgement.
