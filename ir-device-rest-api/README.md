# ESP32-S3 unified device-state API

This is a separate Arduino program based on
[the original sketch](../ir-transmitter-and-receiver-poc/ir-transmitter-and-receiver-poc.ino).
Open [ir-device-rest-api.ino](ir-device-rest-api.ino) in Arduino IDE and upload this sketch to use the unified API.
The original sketch and its API reference are unchanged.

The program uses the same hardware and dependencies: ESP32-S3, IR receiver on GPIO 4, IR transmitter on GPIO 5,
onboard RGB LED on GPIO 48, IRremoteESP8266, and the ESP32 core's cJSON parser. Local network settings were copied
from the reference sketch into `wifi_config.h`; edit that file if your Wi-Fi settings change.

## Routes

| Method | Path | Purpose |
|--------|------|---------|
| GET | `/api/v1/device/state` | Complete remembered device state and last received IR information |
| PATCH | `/api/v1/device/state` | Atomically validate and apply one or more supported properties |
| OPTIONS | `/api/v1/device/state` | Browser CORS preflight; HTTP 204 |
| GET | `/ir/send` | Preserved generic short-integer IR transmission |

There are two device-state operations. The independent generic IR sender remains available because it sends
arbitrary short codes rather than updating the remembered Daikin state. The separate power, temperature, fan,
mode, LED and IR-read endpoints are not registered in this program.

The server listens on HTTP port 80 and uses the IP printed by Serial Monitor. No authentication is implemented.
Responses use `application/json`; CORS allows any origin. Unknown paths and unregistered methods return HTTP 404
with `{"error":"route not found"}`.

```sh
BASE_URL='http://192.168.100.15'
```

## GET: complete state

```sh
curl --fail-with-body -sS "$BASE_URL/api/v1/device/state"
```

HTTP 200 immediately after startup, before receiving a remote signal:

```json
{
  "sent": false,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 16,
  "mode": "cool",
  "modeCode": 3,
  "fan": "auto",
  "fanSpeed": 10,
  "position": "auto",
  "swingCode": 15,
  "swingHorizontal": false,
  "quiet": false,
  "powerful": false,
  "led": false,
  "code": "0x0220E004000000060220E00400312080AF00000660000080000672",
  "bits": 216,
  "lastReceived": {
    "received": false,
    "protocol": "UNKNOWN",
    "code": "0x0",
    "bits": 0,
    "overflow": false,
    "stateApplied": false
  }
}
```

GET does not transmit IR, change the LED, consume a capture, or alter remembered settings. This is the controller's
remembered state, not an acknowledgement or sensor reading from the AC. Startup initializes the captured
Cool/16°C/Auto-fan/direction-F state in RAM without sending it.

## PATCH: supported properties

Every property is optional, but the JSON object must contain at least one supported property. Supply
`Content-Type: application/json`. The body limit remains **128 bytes**; use compact JSON for combined updates.
Whitespace and key order do not affect meaning. Names are case-sensitive. Duplicate, unknown and read-only
properties are rejected. Null does not mean "preserve" or "delete"; omit a property to preserve it.

| Property | Accepted JSON values | Notes |
|----------|----------------------|-------|
| `power` | `"on"`, `"off"` | Independent of mode; selecting a mode does not turn power on |
| `temperature` | Integer 16–30 | Absolute °C target; unavailable in final Auto mode |
| `delta` | `1`, `-1` | Relative to the candidate setpoint after any mode change; cannot coexist with `temperature` |
| `mode` | `"cool"`, `"heat"`, `"auto"` | Only these modes can be selected through PATCH |
| `fan` | `"low"`, `"medium"`, `"high"`, `"auto"`, or numeric `1`, `3`, `5`, `10` | Final Auto mode accepts only Auto fan |
| `position` | Integers `1`–`5`, or `"auto"` | Can be supplied independently of `fan`; Auto maps to raw code F |
| `led` | Boolean `true`, `false` | Controller LED only; does not represent AC power |

Integral numeric values such as `24.0` are accepted; numeric strings, booleans used as numbers, non-finite values,
and fractional values are rejected. Position code 15 must be requested as `"auto"`, not numeric 15.
Positions 1–5 reproduce the observed remote codes; their physical vane angles still need appliance confirmation.

### Partial update: temperature only

```sh
curl --fail-with-body -sS -X PATCH "$BASE_URL/api/v1/device/state" \
  -H 'Content-Type: application/json' \
  -d '{"temperature":24}'
```

Preserves power, mode, fan, both swing directions, LED and unrelated protocol bits. HTTP 409 if the current mode is
Auto and this request does not also select Cool or Heat.

### Combined update

```sh
curl --fail-with-body -sS -X PATCH "$BASE_URL/api/v1/device/state" \
  -H 'Content-Type: application/json' \
  -d '{"power":"on","temperature":26,"mode":"cool","fan":"auto","position":3}'
```

One request sends **one complete 216-bit message**. Starting from the startup state above, HTTP 200 contains:

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 26,
  "mode": "cool",
  "modeCode": 3,
  "fan": "auto",
  "fanSpeed": 10,
  "position": 3,
  "swingCode": 3,
  "swingHorizontal": false,
  "quiet": false,
  "powerful": false,
  "led": false,
  "code": "0x0220E004000000060220E00400313480A30000066000008000067A",
  "bits": 216,
  "lastReceived": {
    "received": false,
    "protocol": "UNKNOWN",
    "code": "0x0",
    "bits": 0,
    "overflow": false,
    "stateApplied": false
  }
}
```

### Other supported request shapes

Power Off:

```sh
curl --fail-with-body -sS -X PATCH "$BASE_URL/api/v1/device/state" \
  -H 'Content-Type: application/json' -d '{"power":"off"}'
```

Increase or decrease by one degree:

```sh
curl --fail-with-body -sS -X PATCH "$BASE_URL/api/v1/device/state" \
  -H 'Content-Type: application/json' -d '{"delta":1}'
curl --fail-with-body -sS -X PATCH "$BASE_URL/api/v1/device/state" \
  -H 'Content-Type: application/json' -d '{"delta":-1}'
```

Change just the vertical direction, keeping fan speed:

```sh
curl --fail-with-body -sS -X PATCH "$BASE_URL/api/v1/device/state" \
  -H 'Content-Type: application/json' -d '{"position":"auto"}'
```

Set High fan and position 5:

```sh
curl --fail-with-body -sS -X PATCH "$BASE_URL/api/v1/device/state" \
  -H 'Content-Type: application/json' -d '{"fan":"high","position":5}'
```

Turn the LED on without any IR transmission:

```sh
curl --fail-with-body -sS -X PATCH "$BASE_URL/api/v1/device/state" \
  -H 'Content-Type: application/json' -d '{"led":true}'
```

Combine LED and AC control:

```sh
curl --fail-with-body -sS -X PATCH "$BASE_URL/api/v1/device/state" \
  -H 'Content-Type: application/json' -d '{"power":"on","led":false}'
```

All successful PATCH requests return the complete state with the same fields as GET. `sent` is true if the request
contained any AC property and the transmit routine completed; it is false for LED-only patches and GET responses.
An identical absolute AC selection retransmits once. An identical LED-only patch does not transmit or rewrite the
LED. Repeating `delta` changes temperature again; use absolute values when retries must preserve the target.

## Mode-dependent behavior

The final requested mode controls validation, regardless of property order.

| Final mode | Temperature | Fan | Position / power / LED |
|------------|-------------|-----|------------------------|
| Cool | 16–30, or bounded delta | All four supported fan speeds | Independently selectable |
| Heat | 16–30, or bounded delta | All four supported fan speeds | Independently selectable |
| Auto | No temperature/delta property; raw byte E0 | Auto only if fan is supplied | Independently selectable |

Selecting Auto saves valid manual settings, sets the whole temperature byte to `E0`, and selects Auto fan. The
response reports `temperature: null`, not the library's generic `48C` interpretation. Auto-to-Auto retries retain
the saved manual settings. Power and swing are preserved unless explicitly supplied.

Selecting Cool or Heat restores the shared last valid manual temperature/fan pair, then applies explicit overrides
from the same PATCH. Cool and Heat do not have separate saved profiles. The whole temperature byte is restored,
clearing the high bit of `E0`. `delta` operates on that restored setpoint. The fallback is 16°C and Auto fan if no
other valid manual state has been remembered since startup.

Enter Auto and select a direction:

```sh
curl --fail-with-body -sS -X PATCH "$BASE_URL/api/v1/device/state" \
  -H 'Content-Type: application/json' -d '{"mode":"auto","position":3}'
```

Leave Auto and set manual controls in the same request:

```sh
curl --fail-with-body -sS -X PATCH "$BASE_URL/api/v1/device/state" \
  -H 'Content-Type: application/json' -d '{"temperature":26,"fan":"low","mode":"heat"}'
```

These conflicting requests return HTTP 409 and change nothing, including the LED:

```json
{"mode":"auto","temperature":24,"led":true}
```

```json
{"mode":"auto","fan":"low"}
```

If mode is omitted, its stored value is preserved, including unknown learned mode 1. As in the reference program,
temperature and fan restrictions specifically apply to Auto; other learned modes are not forcibly converted.
A patch that does not request a mode change does not normalize unspecified fields in a learned remote state.

## Atomic validation and transmission

The request is parsed and all provided fields are validated in a temporary candidate state. This includes duplicate
keys, types, supported values, final-mode compatibility and the resulting temperature range. An error discards the
candidate: AC bytes, saved manual settings, LED and receive metadata remain unchanged and no IR is transmitted.

After validation, the complete response is allocated, the candidate is committed, and the AC sender is called once
if any AC property was provided. The receiver is paused during that transmission to avoid learning the command
as a new remote signal. Checksums are computed by IRremoteESP8266. A combined LED/AC patch updates both only after
validation. AC updates no longer turn the LED on implicitly; omission preserves the LED as required for PATCH.

This is atomic validation and state application within a single synchronous request. It is not a physical AC
acknowledgement or a guarantee of delivery through the IR transmitter. A network response can be lost after a
command has been sent. There is no version/ETag mechanism; requests and completed remote captures are applied
in the order processed by the ESP32 loop.

## Remote synchronization and read-only fields

Every completed capture updates `lastReceived`. A DAIKIN216 capture is applied to the shared AC state only when
it has 216 bits, no overflow, and valid checksums. Applying it also updates the remembered valid manual settings;
an Auto capture retains the preceding manual settings. Unknown, incomplete, overflowed and bad-checksum captures
remain visible in `lastReceived` but do not overwrite the AC state. The LED is unaffected by incoming IR.

The loop handles a completed capture before the next HTTP request. PATCH and GET do not overwrite `lastReceived`.
The top-level `code` is the current remembered AC state; `lastReceived.code` is the last captured signal, which can
be different. For protocol UNKNOWN it is a timing hash, not replayable command data.

| Read-only field | Meaning |
|-----------------|---------|
| `sent` | Request-scoped transmit result; false on GET, not a persistent device attribute |
| `protocol`, `bits`, `code` | Current full Daikin216 state, 216 bits / 27 bytes |
| `modeCode` | Raw operating-mode number; unknown values retain their number |
| `fanSpeed` | Numeric library fan value, even for learned values not directly selectable |
| `swingCode` | Raw vertical-direction code; F is decimal 15 |
| `swingHorizontal`, `quiet`, `powerful` | Library interpretation of additional preserved AC fields |
| `lastReceived.received` | Whether any signal has been recorded since startup |
| `lastReceived.protocol`, `.code`, `.bits` | Last signal's protocol, full code/hash, and decoded/estimated bit count |
| `lastReceived.overflow` | Capture overflow flag |
| `lastReceived.stateApplied` | Whether that specific last capture synchronized the AC state |

Known learned modes are labeled `auto`, `cool`, `heat`, `dry`, `fan`; unknown values are labeled `unknown`.
Learned fan values outside Low/Medium/High/Auto may be labeled `quiet` or `unknown`, with `fanSpeed` retaining the
numeric value. A learned vertical code outside 1–5/F is exposed as `position: null` with its raw `swingCode`.
These read representations do not add writable values to PATCH. GET output contains read-only fields, so do not
send the complete GET object back as a PATCH; submit only writable properties you want to change.

## Error responses

Errors use the form `{"error":"reason"}`. All client validation errors leave the state unchanged.

| Status | Conditions |
|--------|------------|
| 400 | Malformed/empty/non-object JSON; unknown, duplicate or read-only properties; invalid types or enum values; temperature plus delta |
| 409 | Temperature/delta with final Auto mode; manual fan with final Auto mode |
| 413 | Body exceeds 128 bytes |
| 415 | Missing or unsupported Content-Type |
| 422 | Absolute or calculated temperature outside 16–30°C |
| 500 | Unable to allocate complete response; no state commit or transmission |
| 404 | Unregistered route/method |

Validation order: Content-Type, body length, JSON shape/keys, value types/enums, final-mode compatibility,
temperature range. Thus valid numeric temperature input in Auto returns 409 before its range is considered.

Example: select Cool and attempt a temperature outside the supported range:

```sh
curl -i -X PATCH "$BASE_URL/api/v1/device/state" \
  -H 'Content-Type: application/json' -d '{"mode":"cool","temperature":31,"led":true}'
```

HTTP 422; mode and LED also remain unchanged:

```json
{"error":"target temperature must be between 16 and 30 C"}
```

## Generic IR transmission

The existing generic route remains available with the same query parameters and response format:

```sh
curl --fail-with-body -sS "$BASE_URL/ir/send?protocol=NEC&code=0x20DF10EF&bits=32"
```

```json
{"sent":true,"protocol":"NEC","code":"0x20DF10EF","bits":32}
```

`code` is required; missing protocol defaults to NEC and missing bits defaults to 32. Supported senders depend on
the installed library and build flags. State-array protocols such as DAIKIN216 remain rejected by this generic
route; use the unified PATCH for this AC. Numeric query parsing retains the reference program's permissive behavior.
No raw timing-array replay is provided.

Generic transmission does not directly modify remembered AC bytes or manual settings. It retains its original LED
behavior: success sets the LED on and unsupported dispatch sets it off, visible in the next unified GET. Missing
code returns 400 without changing the LED. A later received signal can independently update receive metadata.

## Migration from the original program

| Original operation | New operation |
|--------------------|---------------|
| GET `/status` | GET state, read `led` |
| GET `/led?state=on` | PATCH state with `{"led":true}` |
| GET `/ir/read` | GET state, read `lastReceived` |
| POST `/ir/ac/power` | PATCH state with the same power field |
| POST `/ir/ac/temperature` | PATCH state with temperature or delta |
| POST `/ir/ac/fan` | PATCH state with fan and/or position |
| POST `/ir/ac/mode` | PATCH state with mode |
| Several separate AC calls | One PATCH containing all desired fields |
| GET `/ir/send` | Preserved |

The old routes remain in the original program on disk, but are not exposed when this new sketch is flashed.

## Implementation and verification

- [device_state.cpp](device_state.cpp) centralizes validation, mode transitions, raw-state preservation, receive
  synchronization and complete-state serialization. Staging has no hardware effects.
- [ir-device-rest-api.ino](ir-device-rest-api.ino) handles HTTP, one-time commit/transmission, LED output, Wi-Fi and IR polling.
- [device_state.h](device_state.h) defines the shared state and staging interface.
- [Integration tests](../tests/device_state_api_test.cpp) compile the actual HTTP handlers and state module with
  real cJSON and IRremoteESP8266, using host adapters for transport and hardware control.

Verification completed: **1,554 PATCH checks passed**, including all 1,440 Cool/Heat × power × temperature × fan ×
direction combinations, Auto operations and restoration, captures, partial updates, rejection without side effects,
property-order independence, remote synchronization, GET consistency and preserved generic NEC dispatch. Every
successful simulated AC transmission decodes back into the exact expected state with valid checksums.
The ESP32-S3 build passed: 1,118,149 program bytes (85%) and 47,192 bytes static RAM (14%).

Run the host checks from the workspace root:

```sh
python3 tests/run_device_state_api_tests.py \
  --library "$HOME/Documents/Arduino/libraries/IRremoteESP8266" \
  --cjson-source /path/to/cJSON.c \
  --cjson-include /path/to/cjson/include
```

The runner requires Python 3, clang/clang++, IRremoteESP8266 2.9.0 and cJSON 1.7.19 source/header. It builds in a
temporary directory and does not emit physical IR. The firmware has not been uploaded; Wi-Fi transport and physical
AC operation still need testing after upload.
