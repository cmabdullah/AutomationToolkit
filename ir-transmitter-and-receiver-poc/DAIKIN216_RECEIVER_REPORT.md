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

## 2. Original observations

### Power Off

```text
RX DAIKIN216  state=0x0220E004000000060220E00400303880AF00000660000080000689  bits=216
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

The receive block formats and prints messages as follows (the additional Daikin learning step is described in section 10):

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

This endpoint controls power only. REST changes to temperature, mode, fan, and swing are not implemented.
Those settings can currently be learned from the physical remote or changed in the compiled startup state.
No authentication is implemented, so clients with network access to the endpoint can send commands.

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
IRremoteESP8266 2.9.0. It uses 1,222,805 bytes (93%) of the selected 1,310,720-byte application partition and
47,800 bytes (14%) of dynamic memory. Build size can vary with board options.

A native C++ check using the real library and its simulated IR sender verified On, Off, repeated Off, and On again
against the supplied 28°C byte fixtures. Each generated pulse sequence was decoded back into Daikin216 with all
27 bytes matching the expected capture and valid checksums. This verifies protocol generation in simulation;
it does not test the physical transmitter, the deployed HTTP handler, or AC response.

Not established by these logs: exact remote model, measured optical waveform, actual room temperature, whether the AC
heard the remote, whether the AC changed state, or the meaning of every unmapped byte. `DAIKIN216` is the library's
protocol classification.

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
