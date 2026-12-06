# ESP32 IR Controller — API Reference

This reference documents the currently implemented routes in
[ir-transmitter-and-receiver-poc.ino](ir-transmitter-and-receiver-poc.ino).
For protocol analysis and hardware context, see [DAIKIN216_RECEIVER_REPORT.md](DAIKIN216_RECEIVER_REPORT.md).

## Contents

1. [Connection and conventions](#1-connection-and-conventions)
2. [Complete endpoint list](#2-complete-endpoint-list)
3. [Power](#3-power)
4. [Temperature](#4-temperature)
5. [Fan speed and vertical direction](#5-fan-speed-and-vertical-direction)
6. [Operating mode](#6-operating-mode)
7. [Cross-endpoint combinations and workflows](#7-cross-endpoint-combinations-and-workflows)
8. [Last received IR message](#8-last-received-ir-message)
9. [LED status and control](#9-led-status-and-control)
10. [Generic short-code transmission](#10-generic-short-code-transmission)
11. [Fetch and transmit from an upstream API](#11-fetch-and-transmit-from-an-upstream-api)
12. [Errors](#12-errors)
13. [Response fields and verification](#13-response-fields-and-verification)

## 1. Connection and conventions

Upload the updated firmware and use the IP printed in the Serial Monitor. The examples use:

```sh
BASE_URL='http://192.168.100.15'
```

Commands below reference this variable. Run only the examples you want to apply: the control endpoints transmit
IR immediately. The commands were not sent to the physical controller while preparing this document.

- Server: HTTP port 80. There is no authentication or HTTPS in this sketch.
- AC requests use `POST` and `Content-Type: application/json`. A charset suffix is accepted.
- AC request bodies are limited to **128 bytes**. Keys and string values are case-sensitive.
- Extra, duplicate, and unknown JSON fields are rejected. Only fan accepts two fields (`fan` and `position`).
- Numeric inputs must have an integral value where integers are required; for example `24.0` equals `24`.
  Strings such as `"24"` are not numbers. JSON whitespace and key order do not change the request's meaning.
- Application handlers return JSON with a trailing newline and `Access-Control-Allow-Origin: *`.
  No explicit `OPTIONS` handler is registered; browser cross-origin JSON POST preflight is not implemented.
- `sent: true` means the transmit routine completed. It does not confirm receipt or execution by the AC.
- The controller remembers settings in RAM. A valid received DAIKIN216 command can replace that remembered state.
  Reboot restores the compiled startup state: Power On, Cool, 16°C, Auto fan, vertical direction F. Startup does
  **not** transmit that state. Remembered state is not a readback of the appliance.
- `/ir/read` reports the last received signal, not the most recent transmitted command or a full AC status object.
- Absolute requests can be repeated to resend a selection. Repeating a temperature delta changes the setpoint again.

### Baseline used for all independent AC examples

Every curl/response pair in sections 3–6 starts independently from this remembered state:

| Field                      | Value                                                      |
|----------------------------|------------------------------------------------------------|
| Power                      | On                                                         |
| Mode                       | Cool (3)                                                   |
| Temperature                | 28°C                                                       |
| Fan                        | Medium (3)                                                 |
| Vertical direction         | F (15)                                                     |
| Horizontal swing           | Off                                                        |
| Remembered manual settings | 28°C, Medium fan                                           |
| Full state                 | `0x0220E004000000060220E004003138805F0000066000008000063A` |

This is the user's captured Cool state, not the reboot default. The examples are **independent**, not a sequence.
Your actual `code`, previous values, power, temperature and fan depend on the last learned/commanded state.
All 78 success responses in those sections were generated from the actual sketch handlers and checked by decoding
simulated IR output; they are not HTTP responses collected from a live device.

## 2. Complete endpoint list

| Method | Path                 | Parameters                                | Purpose                                                           |
|--------|----------------------|-------------------------------------------|-------------------------------------------------------------------|
| GET    | `/status`            | None                                      | Report controller LED state                                       |
| GET    | `/led`               | Query `state=on` or `state=off`           | Set controller LED                                                |
| GET    | `/ir/read`           | None                                      | Return latest received IR message/hash                            |
| POST   | `/ir/ac/power`       | JSON `power`                              | Request AC On or Off                                              |
| POST   | `/ir/ac/temperature` | JSON `temperature` **or** `delta`         | Set 16–30°C or change by one degree                               |
| POST   | `/ir/ac/fan`         | JSON `fan`, optional `position`           | Set fan speed and optionally vertical direction                   |
| POST   | `/ir/ac/mode`        | JSON `mode`                               | Select Cool, Heat or Auto                                         |
| GET    | `/ir/send`           | Query `code`, optional `protocol`, `bits` | Transmit a short integer IR command                               |
| GET    | `/ir/send-from-api`  | None                                      | Fetch an upstream code and send NEC/32; placeholder configuration |

There is no `/ac/fan` alias, separate swing endpoint, combined AC-state POST, horizontal-swing API, or AC-state GET.
Wrong paths/methods use the WebServer's default routing behavior; the sketch does not define a custom JSON error
for them. Use the exact methods and paths above.

## 3. Power

`POST /ir/ac/power` accepts exactly `{"power":"on"}` or `{"power":"off"}`.
It works in Cool, Heat, Auto, and other learned modes. It preserves mode, temperature-related bytes, fan and swing.
In Auto, the response's `temperature` is `null`.

Request `{"power":"on"}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/power" \
  -H 'Content-Type: application/json' \
  -d '{"power":"on"}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "code": "0x0220E004000000060220E004003138805F0000066000008000063A",
  "bits": 216
}
```

Request `{"power":"off"}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/power" \
  -H 'Content-Type: application/json' \
  -d '{"power":"off"}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "off",
  "temperature": 28,
  "code": "0x0220E004000000060220E004003038805F00000660000080000639",
  "bits": 216
}
```

## 4. Temperature

`POST /ir/ac/temperature` accepts exactly one of:

| Field         | Supported values                 | Meaning                                           |
|---------------|----------------------------------|---------------------------------------------------|
| `temperature` | Every integer from 16 through 30 | Absolute target temperature in °C                 |
| `delta`       | `1`, `-1`                        | Increase or decrease the remembered target by 1°C |

All 17 request choices appear below. Successful requests preserve power, mode, fan and swing. An Off state stays
Off. Auto operating mode returns **409**; choose Cool or Heat first. A calculated target outside 16–30°C returns
**422** without clamping or transmission. Temperature requests do not represent room-temperature measurements.
The implementation rejects Auto specifically; other learned modes are not separately blocked, though their
physical interpretation is not established for this remote.

### Every supported absolute temperature

Request `{"temperature":16}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' \
  -d '{"temperature":16}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "previousTemperature": 28,
  "temperature": 16,
  "code": "0x0220E004000000060220E004003120805F00000660000080000622",
  "bits": 216
}
```

Request `{"temperature":17}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' \
  -d '{"temperature":17}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "previousTemperature": 28,
  "temperature": 17,
  "code": "0x0220E004000000060220E004003122805F00000660000080000624",
  "bits": 216
}
```

Request `{"temperature":18}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' \
  -d '{"temperature":18}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "previousTemperature": 28,
  "temperature": 18,
  "code": "0x0220E004000000060220E004003124805F00000660000080000626",
  "bits": 216
}
```

Request `{"temperature":19}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' \
  -d '{"temperature":19}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "previousTemperature": 28,
  "temperature": 19,
  "code": "0x0220E004000000060220E004003126805F00000660000080000628",
  "bits": 216
}
```

Request `{"temperature":20}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' \
  -d '{"temperature":20}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "previousTemperature": 28,
  "temperature": 20,
  "code": "0x0220E004000000060220E004003128805F0000066000008000062A",
  "bits": 216
}
```

Request `{"temperature":21}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' \
  -d '{"temperature":21}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "previousTemperature": 28,
  "temperature": 21,
  "code": "0x0220E004000000060220E00400312A805F0000066000008000062C",
  "bits": 216
}
```

Request `{"temperature":22}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' \
  -d '{"temperature":22}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "previousTemperature": 28,
  "temperature": 22,
  "code": "0x0220E004000000060220E00400312C805F0000066000008000062E",
  "bits": 216
}
```

Request `{"temperature":23}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' \
  -d '{"temperature":23}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "previousTemperature": 28,
  "temperature": 23,
  "code": "0x0220E004000000060220E00400312E805F00000660000080000630",
  "bits": 216
}
```

Request `{"temperature":24}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' \
  -d '{"temperature":24}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "previousTemperature": 28,
  "temperature": 24,
  "code": "0x0220E004000000060220E004003130805F00000660000080000632",
  "bits": 216
}
```

Request `{"temperature":25}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' \
  -d '{"temperature":25}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "previousTemperature": 28,
  "temperature": 25,
  "code": "0x0220E004000000060220E004003132805F00000660000080000634",
  "bits": 216
}
```

Request `{"temperature":26}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' \
  -d '{"temperature":26}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "previousTemperature": 28,
  "temperature": 26,
  "code": "0x0220E004000000060220E004003134805F00000660000080000636",
  "bits": 216
}
```

Request `{"temperature":27}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' \
  -d '{"temperature":27}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "previousTemperature": 28,
  "temperature": 27,
  "code": "0x0220E004000000060220E004003136805F00000660000080000638",
  "bits": 216
}
```

Request `{"temperature":28}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' \
  -d '{"temperature":28}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "previousTemperature": 28,
  "temperature": 28,
  "code": "0x0220E004000000060220E004003138805F0000066000008000063A",
  "bits": 216
}
```

Request `{"temperature":29}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' \
  -d '{"temperature":29}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "previousTemperature": 28,
  "temperature": 29,
  "code": "0x0220E004000000060220E00400313A805F0000066000008000063C",
  "bits": 216
}
```

Request `{"temperature":30}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' \
  -d '{"temperature":30}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "previousTemperature": 28,
  "temperature": 30,
  "code": "0x0220E004000000060220E00400313C805F0000066000008000063E",
  "bits": 216
}
```

### Both supported relative adjustments

Request `{"delta":1}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' \
  -d '{"delta":1}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "previousTemperature": 28,
  "temperature": 29,
  "code": "0x0220E004000000060220E00400313A805F0000066000008000063C",
  "bits": 216
}
```

Request `{"delta":-1}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' \
  -d '{"delta":-1}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "previousTemperature": 28,
  "temperature": 27,
  "code": "0x0220E004000000060220E004003136805F00000660000080000638",
  "bits": 216
}
```

## 5. Fan speed and vertical direction

`POST /ir/ac/fan` requires `fan` and optionally accepts `position`.

| Fan name   | Equivalent numeric value |
|------------|--------------------------|
| `"low"`    | `1`                      |
| `"medium"` | `3`                      |
| `"high"`   | `5`                      |
| `"auto"`   | `10`                     |

| Position input | Effect                         | Response `swingCode`  |
|----------------|--------------------------------|-----------------------|
| Omitted        | Preserve remembered direction  | Current raw direction |
| `1`            | Select remote direction code 1 | 1                     |
| `2`            | Select remote direction code 2 | 2                     |
| `3`            | Select remote direction code 3 | 3                     |
| `4`            | Select remote direction code 4 | 4                     |
| `5`            | Select remote direction code 5 | 5                     |
| `"auto"`       | Select remote direction code F | 15                    |

Codes 1–5 appear to select fixed vane positions; their physical angles/order require confirmation on the AC.
`"auto"` maps to the library's swing-on code F. `position: 15`, `"off"`, booleans and numeric strings are rejected.
`fan` remains required even when you only want to change direction: send the desired current fan alongside position.
Fan speed is separate from Cool/Heat/Auto operating mode and from automatic vertical swing.

There are **56 accepted request combinations**: 8 fan representations × 7 position choices. All are listed below.
In Auto operating mode, only `"auto"` or `10` fan is accepted: **14** of these request combinations, including all
six positions or omission. Other fan choices return 409 without changing direction or transmitting.
Power, mode, temperature and horizontal swing are preserved. Both fields are validated before one message is sent.

### Fan value `"low"`: all seven position choices

Request `{"fan":"low"}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"low"}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "low",
  "fanSpeed": 1,
  "swingCode": 15,
  "code": "0x0220E004000000060220E004003138803F0000066000008000061A",
  "bits": 216
}
```

Request `{"fan":"low","position":1}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"low","position":1}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "low",
  "fanSpeed": 1,
  "swingCode": 1,
  "code": "0x0220E004000000060220E00400313880310000066000008000060C",
  "bits": 216
}
```

Request `{"fan":"low","position":2}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"low","position":2}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "low",
  "fanSpeed": 1,
  "swingCode": 2,
  "code": "0x0220E004000000060220E00400313880320000066000008000060D",
  "bits": 216
}
```

Request `{"fan":"low","position":3}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"low","position":3}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "low",
  "fanSpeed": 1,
  "swingCode": 3,
  "code": "0x0220E004000000060220E00400313880330000066000008000060E",
  "bits": 216
}
```

Request `{"fan":"low","position":4}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"low","position":4}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "low",
  "fanSpeed": 1,
  "swingCode": 4,
  "code": "0x0220E004000000060220E00400313880340000066000008000060F",
  "bits": 216
}
```

Request `{"fan":"low","position":5}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"low","position":5}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "low",
  "fanSpeed": 1,
  "swingCode": 5,
  "code": "0x0220E004000000060220E004003138803500000660000080000610",
  "bits": 216
}
```

Request `{"fan":"low","position":"auto"}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"low","position":"auto"}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "low",
  "fanSpeed": 1,
  "swingCode": 15,
  "code": "0x0220E004000000060220E004003138803F0000066000008000061A",
  "bits": 216
}
```

### Fan value `"medium"`: all seven position choices

Request `{"fan":"medium"}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"medium"}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "medium",
  "fanSpeed": 3,
  "swingCode": 15,
  "code": "0x0220E004000000060220E004003138805F0000066000008000063A",
  "bits": 216
}
```

Request `{"fan":"medium","position":1}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"medium","position":1}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "medium",
  "fanSpeed": 3,
  "swingCode": 1,
  "code": "0x0220E004000000060220E00400313880510000066000008000062C",
  "bits": 216
}
```

Request `{"fan":"medium","position":2}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"medium","position":2}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "medium",
  "fanSpeed": 3,
  "swingCode": 2,
  "code": "0x0220E004000000060220E00400313880520000066000008000062D",
  "bits": 216
}
```

Request `{"fan":"medium","position":3}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"medium","position":3}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "medium",
  "fanSpeed": 3,
  "swingCode": 3,
  "code": "0x0220E004000000060220E00400313880530000066000008000062E",
  "bits": 216
}
```

Request `{"fan":"medium","position":4}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"medium","position":4}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "medium",
  "fanSpeed": 3,
  "swingCode": 4,
  "code": "0x0220E004000000060220E00400313880540000066000008000062F",
  "bits": 216
}
```

Request `{"fan":"medium","position":5}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"medium","position":5}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "medium",
  "fanSpeed": 3,
  "swingCode": 5,
  "code": "0x0220E004000000060220E004003138805500000660000080000630",
  "bits": 216
}
```

Request `{"fan":"medium","position":"auto"}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"medium","position":"auto"}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "medium",
  "fanSpeed": 3,
  "swingCode": 15,
  "code": "0x0220E004000000060220E004003138805F0000066000008000063A",
  "bits": 216
}
```

### Fan value `"high"`: all seven position choices

Request `{"fan":"high"}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"high"}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "high",
  "fanSpeed": 5,
  "swingCode": 15,
  "code": "0x0220E004000000060220E004003138807F0000066000008000065A",
  "bits": 216
}
```

Request `{"fan":"high","position":1}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"high","position":1}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "high",
  "fanSpeed": 5,
  "swingCode": 1,
  "code": "0x0220E004000000060220E00400313880710000066000008000064C",
  "bits": 216
}
```

Request `{"fan":"high","position":2}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"high","position":2}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "high",
  "fanSpeed": 5,
  "swingCode": 2,
  "code": "0x0220E004000000060220E00400313880720000066000008000064D",
  "bits": 216
}
```

Request `{"fan":"high","position":3}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"high","position":3}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "high",
  "fanSpeed": 5,
  "swingCode": 3,
  "code": "0x0220E004000000060220E00400313880730000066000008000064E",
  "bits": 216
}
```

Request `{"fan":"high","position":4}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"high","position":4}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "high",
  "fanSpeed": 5,
  "swingCode": 4,
  "code": "0x0220E004000000060220E00400313880740000066000008000064F",
  "bits": 216
}
```

Request `{"fan":"high","position":5}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"high","position":5}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "high",
  "fanSpeed": 5,
  "swingCode": 5,
  "code": "0x0220E004000000060220E004003138807500000660000080000650",
  "bits": 216
}
```

Request `{"fan":"high","position":"auto"}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"high","position":"auto"}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "high",
  "fanSpeed": 5,
  "swingCode": 15,
  "code": "0x0220E004000000060220E004003138807F0000066000008000065A",
  "bits": 216
}
```

### Fan value `"auto"`: all seven position choices

Request `{"fan":"auto"}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"auto"}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "auto",
  "fanSpeed": 10,
  "swingCode": 15,
  "code": "0x0220E004000000060220E00400313880AF0000066000008000068A",
  "bits": 216
}
```

Request `{"fan":"auto","position":1}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"auto","position":1}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "auto",
  "fanSpeed": 10,
  "swingCode": 1,
  "code": "0x0220E004000000060220E00400313880A10000066000008000067C",
  "bits": 216
}
```

Request `{"fan":"auto","position":2}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"auto","position":2}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "auto",
  "fanSpeed": 10,
  "swingCode": 2,
  "code": "0x0220E004000000060220E00400313880A20000066000008000067D",
  "bits": 216
}
```

Request `{"fan":"auto","position":3}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"auto","position":3}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "auto",
  "fanSpeed": 10,
  "swingCode": 3,
  "code": "0x0220E004000000060220E00400313880A30000066000008000067E",
  "bits": 216
}
```

Request `{"fan":"auto","position":4}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"auto","position":4}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "auto",
  "fanSpeed": 10,
  "swingCode": 4,
  "code": "0x0220E004000000060220E00400313880A40000066000008000067F",
  "bits": 216
}
```

Request `{"fan":"auto","position":5}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"auto","position":5}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "auto",
  "fanSpeed": 10,
  "swingCode": 5,
  "code": "0x0220E004000000060220E00400313880A500000660000080000680",
  "bits": 216
}
```

Request `{"fan":"auto","position":"auto"}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"auto","position":"auto"}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "auto",
  "fanSpeed": 10,
  "swingCode": 15,
  "code": "0x0220E004000000060220E00400313880AF0000066000008000068A",
  "bits": 216
}
```

### Fan value `1`: all seven position choices

Request `{"fan":1}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":1}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "low",
  "fanSpeed": 1,
  "swingCode": 15,
  "code": "0x0220E004000000060220E004003138803F0000066000008000061A",
  "bits": 216
}
```

Request `{"fan":1,"position":1}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":1,"position":1}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "low",
  "fanSpeed": 1,
  "swingCode": 1,
  "code": "0x0220E004000000060220E00400313880310000066000008000060C",
  "bits": 216
}
```

Request `{"fan":1,"position":2}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":1,"position":2}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "low",
  "fanSpeed": 1,
  "swingCode": 2,
  "code": "0x0220E004000000060220E00400313880320000066000008000060D",
  "bits": 216
}
```

Request `{"fan":1,"position":3}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":1,"position":3}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "low",
  "fanSpeed": 1,
  "swingCode": 3,
  "code": "0x0220E004000000060220E00400313880330000066000008000060E",
  "bits": 216
}
```

Request `{"fan":1,"position":4}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":1,"position":4}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "low",
  "fanSpeed": 1,
  "swingCode": 4,
  "code": "0x0220E004000000060220E00400313880340000066000008000060F",
  "bits": 216
}
```

Request `{"fan":1,"position":5}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":1,"position":5}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "low",
  "fanSpeed": 1,
  "swingCode": 5,
  "code": "0x0220E004000000060220E004003138803500000660000080000610",
  "bits": 216
}
```

Request `{"fan":1,"position":"auto"}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":1,"position":"auto"}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "low",
  "fanSpeed": 1,
  "swingCode": 15,
  "code": "0x0220E004000000060220E004003138803F0000066000008000061A",
  "bits": 216
}
```

### Fan value `3`: all seven position choices

Request `{"fan":3}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":3}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "medium",
  "fanSpeed": 3,
  "swingCode": 15,
  "code": "0x0220E004000000060220E004003138805F0000066000008000063A",
  "bits": 216
}
```

Request `{"fan":3,"position":1}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":3,"position":1}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "medium",
  "fanSpeed": 3,
  "swingCode": 1,
  "code": "0x0220E004000000060220E00400313880510000066000008000062C",
  "bits": 216
}
```

Request `{"fan":3,"position":2}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":3,"position":2}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "medium",
  "fanSpeed": 3,
  "swingCode": 2,
  "code": "0x0220E004000000060220E00400313880520000066000008000062D",
  "bits": 216
}
```

Request `{"fan":3,"position":3}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":3,"position":3}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "medium",
  "fanSpeed": 3,
  "swingCode": 3,
  "code": "0x0220E004000000060220E00400313880530000066000008000062E",
  "bits": 216
}
```

Request `{"fan":3,"position":4}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":3,"position":4}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "medium",
  "fanSpeed": 3,
  "swingCode": 4,
  "code": "0x0220E004000000060220E00400313880540000066000008000062F",
  "bits": 216
}
```

Request `{"fan":3,"position":5}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":3,"position":5}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "medium",
  "fanSpeed": 3,
  "swingCode": 5,
  "code": "0x0220E004000000060220E004003138805500000660000080000630",
  "bits": 216
}
```

Request `{"fan":3,"position":"auto"}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":3,"position":"auto"}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "medium",
  "fanSpeed": 3,
  "swingCode": 15,
  "code": "0x0220E004000000060220E004003138805F0000066000008000063A",
  "bits": 216
}
```

### Fan value `5`: all seven position choices

Request `{"fan":5}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":5}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "high",
  "fanSpeed": 5,
  "swingCode": 15,
  "code": "0x0220E004000000060220E004003138807F0000066000008000065A",
  "bits": 216
}
```

Request `{"fan":5,"position":1}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":5,"position":1}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "high",
  "fanSpeed": 5,
  "swingCode": 1,
  "code": "0x0220E004000000060220E00400313880710000066000008000064C",
  "bits": 216
}
```

Request `{"fan":5,"position":2}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":5,"position":2}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "high",
  "fanSpeed": 5,
  "swingCode": 2,
  "code": "0x0220E004000000060220E00400313880720000066000008000064D",
  "bits": 216
}
```

Request `{"fan":5,"position":3}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":5,"position":3}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "high",
  "fanSpeed": 5,
  "swingCode": 3,
  "code": "0x0220E004000000060220E00400313880730000066000008000064E",
  "bits": 216
}
```

Request `{"fan":5,"position":4}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":5,"position":4}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "high",
  "fanSpeed": 5,
  "swingCode": 4,
  "code": "0x0220E004000000060220E00400313880740000066000008000064F",
  "bits": 216
}
```

Request `{"fan":5,"position":5}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":5,"position":5}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "high",
  "fanSpeed": 5,
  "swingCode": 5,
  "code": "0x0220E004000000060220E004003138807500000660000080000650",
  "bits": 216
}
```

Request `{"fan":5,"position":"auto"}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":5,"position":"auto"}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "high",
  "fanSpeed": 5,
  "swingCode": 15,
  "code": "0x0220E004000000060220E004003138807F0000066000008000065A",
  "bits": 216
}
```

### Fan value `10`: all seven position choices

Request `{"fan":10}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":10}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "auto",
  "fanSpeed": 10,
  "swingCode": 15,
  "code": "0x0220E004000000060220E00400313880AF0000066000008000068A",
  "bits": 216
}
```

Request `{"fan":10,"position":1}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":10,"position":1}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "auto",
  "fanSpeed": 10,
  "swingCode": 1,
  "code": "0x0220E004000000060220E00400313880A10000066000008000067C",
  "bits": 216
}
```

Request `{"fan":10,"position":2}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":10,"position":2}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "auto",
  "fanSpeed": 10,
  "swingCode": 2,
  "code": "0x0220E004000000060220E00400313880A20000066000008000067D",
  "bits": 216
}
```

Request `{"fan":10,"position":3}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":10,"position":3}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "auto",
  "fanSpeed": 10,
  "swingCode": 3,
  "code": "0x0220E004000000060220E00400313880A30000066000008000067E",
  "bits": 216
}
```

Request `{"fan":10,"position":4}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":10,"position":4}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "auto",
  "fanSpeed": 10,
  "swingCode": 4,
  "code": "0x0220E004000000060220E00400313880A40000066000008000067F",
  "bits": 216
}
```

Request `{"fan":10,"position":5}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":10,"position":5}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "auto",
  "fanSpeed": 10,
  "swingCode": 5,
  "code": "0x0220E004000000060220E00400313880A500000660000080000680",
  "bits": 216
}
```

Request `{"fan":10,"position":"auto"}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":10,"position":"auto"}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": 28,
  "previousFanSpeed": 3,
  "fan": "auto",
  "fanSpeed": 10,
  "swingCode": 15,
  "code": "0x0220E004000000060220E00400313880AF0000066000008000068A",
  "bits": 216
}
```

## 6. Operating mode

`POST /ir/ac/mode` accepts exactly one of the three requests below. Power and both swing directions are preserved.

| Mode     | Mode code | Temperature/fan behavior                           |
|----------|-----------|----------------------------------------------------|
| `"cool"` | 3         | Keep/restore last valid manual temperature and fan |
| `"heat"` | 4         | Keep/restore last valid manual temperature and fan |
| `"auto"` | 0         | Use captured temperature byte E0 and Auto fan      |

Cool and Heat share one remembered manual temperature/fan pair, not separate per-mode presets. Valid non-Auto
remote commands and manual API changes update that pair. Entering Auto preserves it; leaving Auto restores it.
After restart the fallback is 16°C and Auto fan. Repeating Auto does not overwrite the saved manual settings.
The special E0 field is not presented as a literal 48°C setpoint: responses in Auto contain `temperature: null`.
Mode 1, Dry, Fan-only, numeric mode inputs, and uppercase mode names are not exposed by this API.
Actual heating capability and Auto behavior depend on the appliance.

Request `{"mode":"cool"}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/mode" \
  -H 'Content-Type: application/json' \
  -d '{"mode":"cool"}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "mode": "cool",
  "modeCode": 3,
  "previousModeCode": 3,
  "temperature": 28,
  "fanSpeed": 3,
  "swingCode": 15,
  "code": "0x0220E004000000060220E004003138805F0000066000008000063A",
  "bits": 216
}
```

Request `{"mode":"heat"}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/mode" \
  -H 'Content-Type: application/json' \
  -d '{"mode":"heat"}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "mode": "heat",
  "modeCode": 4,
  "previousModeCode": 3,
  "temperature": 28,
  "fanSpeed": 3,
  "swingCode": 15,
  "code": "0x0220E004000000060220E004004138805F0000066000008000064A",
  "bits": 216
}
```

Request `{"mode":"auto"}`:

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/mode" \
  -H 'Content-Type: application/json' \
  -d '{"mode":"auto"}'
```

HTTP **200** (from the independent example baseline):

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "mode": "auto",
  "modeCode": 0,
  "previousModeCode": 3,
  "temperature": null,
  "fanSpeed": 10,
  "swingCode": 15,
  "code": "0x0220E004000000060220E0040001E080AF00000660000080000602",
  "bits": 216
}
```

## 7. Cross-endpoint combinations and workflows

### Complete application-level setting matrix

| Current mode | Power     | Temperature requests          | Fan requests                                       | Position choices               |
|--------------|-----------|-------------------------------|----------------------------------------------------|--------------------------------|
| Cool         | On or Off | 16–30; delta ±1 within bounds | Low / Medium / High / Auto, or numeric equivalents | 1–5 / auto; omission preserves |
| Heat         | On or Off | 16–30; delta ±1 within bounds | Low / Medium / High / Auto, or numeric equivalents | 1–5 / auto; omission preserves |
| Auto         | On or Off | Rejected with 409             | Auto only (`"auto"` or `10`)                       | 1–5 / auto; omission preserves |

All nine mode-to-mode transitions are supported, including retries selecting the current mode. The same power,
mode and fan/position request shapes apply whether remembered power is On or Off. This matrix covers every
combination of the exposed settings; it does not assert that every appliance physically implements every setting.
A learned unknown mode is preserved by power/fan/temperature commands; select a supported mode to normalize it.

You cannot combine mode, temperature, power and fan in one POST. Make separate requests. Each successful request
transmits a complete state, and there is no transaction across multiple requests.

### Cool at 24°C, Medium fan, position 3, then turn On

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/mode" \
  -H 'Content-Type: application/json' -d '{"mode":"cool"}'
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' -d '{"temperature":24}'
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' -d '{"fan":"medium","position":3}'
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/power" \
  -H 'Content-Type: application/json' -d '{"power":"on"}'
```

These commands preserve the existing power state until the last request. If the AC was already On, the intermediate
commands also carry Power On. Each response follows the corresponding endpoint schema in sections 3–6.

### Auto mode with automatic vertical swing

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/mode" \
  -H 'Content-Type: application/json' -d '{"mode":"auto"}'
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' -d '{"fan":"auto","position":"auto"}'
```

The second response, with Power On and the captured protocol bytes, is:

```json
{
  "sent": true,
  "protocol": "DAIKIN216",
  "power": "on",
  "temperature": null,
  "previousFanSpeed": 10,
  "fan": "auto",
  "fanSpeed": 10,
  "swingCode": 15,
  "code": "0x0220E004000000060220E0040001E080AF00000660000080000602",
  "bits": 216
}
```

### Leave Auto, restore manual settings, then select Heat at 26°C

```sh
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/mode" \
  -H 'Content-Type: application/json' -d '{"mode":"heat"}'
curl --fail-with-body -sS -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' -d '{"temperature":26}'
```

Mode must change before the temperature request, because Auto blocks that request. Fan and power remain as
restored/preserved; changing mode does not implicitly turn on the AC.

## 8. Last received IR message

```sh
curl --fail-with-body -sS "$BASE_URL/ir/read"
```

HTTP 200 after receiving the Cool baseline:

```json
{
  "protocol": "DAIKIN216",
  "code": "0x0220E004000000060220E004003138805F0000066000008000063A",
  "bits": 216
}
```

Before any received message:

```json
{
  "protocol": "UNKNOWN",
  "code": "0x0",
  "bits": 0
}
```

An undecoded signal can replace the last-read record, for example:

```json
{
  "protocol": "UNKNOWN",
  "code": "0x6D0AAF7D",
  "bits": 71
}
```

For UNKNOWN, `code` is a timing fingerprint/hash and `bits` is an estimate, not a decoded command. Such a record
cannot be replayed as the original signal using its hash. It does not replace the remembered Daikin control state.
For supported short protocols, `code` contains the decoded integer. For DAIKIN216 it contains the full 27-byte state.
There is no timestamp, receive counter, queue, or decoded AC settings object in this response. Sending an AC API
command does not directly update `/ir/read`; the receiver is disabled during the AC transmit routine.

## 9. LED status and control

### Read LED state

```sh
curl --fail-with-body -sS "$BASE_URL/status"
```

HTTP 200, depending on the current LED flag:

```json
{
  "led": false
}
```

or:

```json
{
  "led": true
}
```

This is controller LED state, not AC power, connectivity or temperature.

### Both LED control choices

```sh
curl --fail-with-body -sS "$BASE_URL/led?state=on"
```

HTTP 200:

```json
{
  "ok": true,
  "led": true
}
```

```sh
curl --fail-with-body -sS "$BASE_URL/led?state=off"
```

HTTP 200:

```json
{
  "ok": true,
  "led": false
}
```

A successful AC transmission sets this LED flag On; it is not automatically turned Off after a timed blink.
A generic `/ir/send` request sets the flag according to its success. `/ir/send-from-api` does not explicitly change it.
A missing or different `state` returns HTTP 400:

```json
{
  "error": "use state=on or off"
}
```

## 10. Generic short-code transmission

`GET /ir/send` is a legacy endpoint for a single unsigned integer IR code, not the DAIKIN216 state array.

| Query parameter | Required?     | Behavior                                                                     |
|-----------------|---------------|------------------------------------------------------------------------------|
| `code`          | Yes, nonempty | Parsed as unsigned 64-bit integer; use `0x` hexadecimal or ordinary decimal  |
| `protocol`      | No            | Defaults to NEC if absent/empty; otherwise resolved by the installed library |
| `bits`          | No            | Defaults to 32 if absent/empty; otherwise converted to a 16-bit value        |

The handler does not rigorously validate code syntax, overflow or protocol-specific bit lengths. Do not rely on
HTTP 400 for malformed numeric inputs. A leading zero can select octal parsing; use `0x...` for hex explicitly.
There is no `repeat` parameter: the library uses its default/minimum repeats. Missing `bits` always means 32,
even for protocols whose normal length differs. Generic code values are open-ended; a finite list of every possible
integer code is not meaningful. Use a known captured code and appropriate bit count for the target device.

### All four optional-parameter combinations

These four examples resolve to the same NEC/32 request:

```sh
curl --fail-with-body -sS "$BASE_URL/ir/send?code=0x20DF10EF"
curl --fail-with-body -sS "$BASE_URL/ir/send?protocol=NEC&code=0x20DF10EF"
curl --fail-with-body -sS "$BASE_URL/ir/send?code=0x20DF10EF&bits=32"
curl --fail-with-body -sS "$BASE_URL/ir/send?protocol=NEC&code=0x20DF10EF&bits=32"
```

Each returns HTTP 200 when that sender is enabled:

```json
{
  "sent": true,
  "protocol": "NEC",
  "code": "0x20DF10EF",
  "bits": 32
}
```

Decimal representation of the same code:

```sh
curl --fail-with-body -sS "$BASE_URL/ir/send?protocol=NEC&code=551489775&bits=32"
```

The response normalizes the code to hexadecimal. This endpoint does not update the remembered Daikin state.

### Protocol dispatch scope

The installed IRremoteESP8266 source has short-integer send branches for the following names after excluding
protocols blocked by this sketch's `hasACState()` guard. Actual availability depends on enabled `SEND_*` build flags;
a recognized name does not guarantee the target device accepts a particular code/bit count.

`AIRTON`, `AIRWELL`, `AIWA_RC_T501`, `ARRIS`, `BOSE`, `CARRIER_AC`, `CARRIER_AC40`, `CARRIER_AC64`, `CLIMABUTLER`,
`COOLIX`, `COOLIX48`, `DAIKIN64`, `DELONGHI_AC`, `DENON`, `DISH`, `DOSHISHA`, `ECOCLIM`, `ELITESCREENS`, `EPSON`,
`GICABLE`, `GOODWEATHER`, `GORENJE`, `INAX`, `JVC`, `KELON`, `LASERTAG`, `LEGOPF`, `LG`, `LG2`, `LUTRON`, `MAGIQUEST`,
`METZ`, `MIDEA`, `MIDEA24`, `MILESTAG2`, `MITSUBISHI`, `MITSUBISHI2`, `MULTIBRACKETS`, `NEC`, `NEC_LIKE`, `NIKAI`,
`PANASONIC`, `PANASONIC_AC32`, `PIONEER`, `RC5`, `RC5X`, `RC6`, `RCMM`, `SAMSUNG`, `SAMSUNG36`, `SANYO_LC7461`, `SHARP`,
`SHERWOOD`, `SONY`, `SONY_38K`, `SYMPHONY`, `TECHNIBEL_AC`, `TECO`, `TOTO`, `TRANSCOLD`, `TRUMA`, `VESTEL_AC`,`WHYNTER`,
`WOWWEE`, `XMP`, `ZEPEAL`.

Missing code returns HTTP 400:

```sh
curl -i "$BASE_URL/ir/send?protocol=NEC"
```

```json
{
  "error": "missing code"
}
```

DAIKIN216 is rejected by this route. For example:

```sh
curl -i "$BASE_URL/ir/send?protocol=DAIKIN216&code=0x1&bits=216"
```

HTTP 400:

```json
{
  "sent": false,
  "protocol": "DAIKIN216",
  "code": "0x1",
  "bits": 216
}
```

Use `/ir/ac/*` for this AC. This route cannot accept the full captured DAIKIN216 hex state or raw timing arrays.

## 11. Fetch and transmit from an upstream API

```sh
curl --fail-with-body -sS "$BASE_URL/ir/send-from-api"
```

**Registered but requires configuration.** The firmware currently fetches
`http://your-api.example.com/next-ir-code`, a placeholder hardcoded in the sketch. This URL is not configurable via
request parameters. Change it and upload firmware to use this route with a real upstream service.

The implementation always sends **NEC, 32 bits**. It extracts only the code string using a substring search;
upstream `protocol` and `bits` fields are ignored. The parser requires the exact substring `"code":"` with no
whitespace between the key, colon and opening quote. For example, this compact upstream response works:

```json
{
  "protocol": "NEC",
  "code": "0x20DF10EF",
  "bits": 32
}
```

A formatted `"code": "0x20DF10EF"` does not match. This is not a general JSON parser or a Daikin-state replay API.

HTTP 200 after a configured upstream supplies a usable code and the sender reports success:

```json
{
  "sent": true,
  "code": "0x20DF10EF"
}
```

The code string is echoed as received. If the send dispatcher returns false, HTTP 400 uses the same shape with
`sent:false`. Other responses:

| HTTP status | Example JSON                  | Meaning                                                  |
|-------------|-------------------------------|----------------------------------------------------------|
| 503         | `{"error":"wifi down"}`       | Wi-Fi check failed inside handler                        |
| 502         | `{"error":"api http 404"}`    | Upstream returned a non-200 HTTP code                    |
| 502         | `{"error":"api http -1"}`     | Example HTTPClient transport error; actual number varies |
| 502         | `{"error":"bad api payload"}` | Exact code substring was not found                       |

If the device cannot be reached over Wi-Fi, curl may fail at the network level before any JSON response is possible.

## 12. Errors

AC POST validation occurs before changing state/transmitting. Rejected AC requests preserve both the full remembered
message and saved manual settings. HTTP error responses contain an `error` string. `curl -i` shows status and body;
`--fail-with-body` displays the body and returns a nonzero curl exit status on HTTP errors.

### All defined AC error categories

| Status | Condition                                            | Exact error text                                                        |
|--------|------------------------------------------------------|-------------------------------------------------------------------------|
| 415    | Missing/unsupported Content-Type                     | `use Content-Type: application/json`                                    |
| 413    | Body longer than 128 bytes                           | `request body too large`                                                |
| 400    | Invalid JSON/non-object/empty object/too many fields | `expected a JSON object with the supported fields`                      |
| 400    | Invalid power field/value                            | `expected exactly {"power":"on"} or {"power":"off"}`                    |
| 400    | Invalid temperature/delta field, type or value       | `use an integer temperature or delta of 1 or -1`                        |
| 409    | Valid temperature request in Auto mode               | `select cool or heat before setting temperature`                        |
| 422    | Absolute/calculated temperature outside 16–30        | `target temperature must be between 16 and 30 C`                        |
| 400    | Fan missing, duplicate/unknown fan fields            | `use fan and optional position only, without duplicates`                |
| 400    | Invalid position                                     | `position must be an integer from 1 to 5 or auto`                       |
| 400    | Invalid fan                                          | `fan must be low, medium, high, auto, or numeric 1, 3, 5, 10`           |
| 409    | Manual fan requested in Auto mode                    | `auto mode requires auto fan; select cool or heat for manual fan speed` |
| 400    | Invalid mode                                         | `mode must be cool, heat, or auto`                                      |

Depending on which check fails first, a duplicate or unknown field can yield the generic shape error or the
endpoint-specific error. Validation order is Content-Type → length → JSON shape → endpoint fields → mode/range
restrictions. For a well-formed temperature request in Auto, 409 takes precedence over the target-range check.

### Missing JSON content type

```sh
curl -i -X POST "$BASE_URL/ir/ac/power" \
  -d '{"power":"on"}'
```

HTTP **415**:

```json
{
  "error": "use Content-Type: application/json"
}
```

### Unsupported power value

```sh
curl -i -X POST "$BASE_URL/ir/ac/power" \
  -H 'Content-Type: application/json' \
  -d '{"power":"toggle"}'
```

HTTP **400**:

```json
{
  "error": "expected exactly {\"power\":\"on\"} or {\"power\":\"off\"}"
}
```

### Unsupported temperature delta

```sh
curl -i -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' \
  -d '{"delta":2}'
```

HTTP **400**:

```json
{
  "error": "use an integer temperature or delta of 1 or -1"
}
```

### Out-of-range temperature (while Cool/Heat)

```sh
curl -i -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' \
  -d '{"temperature":31}'
```

HTTP **422**:

```json
{
  "error": "target temperature must be between 16 and 30 C"
}
```

### Temperature while Auto

```sh
curl -i -X POST "$BASE_URL/ir/ac/temperature" \
  -H 'Content-Type: application/json' \
  -d '{"temperature":24}'
```

HTTP **409**:

```json
{
  "error": "select cool or heat before setting temperature"
}
```

### Unsupported fan speed

```sh
curl -i -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":2}'
```

HTTP **400**:

```json
{
  "error": "fan must be low, medium, high, auto, or numeric 1, 3, 5, 10"
}
```

### Position without required fan

```sh
curl -i -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"position":3}'
```

HTTP **400**:

```json
{
  "error": "use fan and optional position only, without duplicates"
}
```

### Unsupported numeric direction 15

```sh
curl -i -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"low","position":15}'
```

HTTP **400**:

```json
{
  "error": "position must be an integer from 1 to 5 or auto"
}
```

### Manual fan while Auto

```sh
curl -i -X POST "$BASE_URL/ir/ac/fan" \
  -H 'Content-Type: application/json' \
  -d '{"fan":"high"}'
```

HTTP **409**:

```json
{
  "error": "auto mode requires auto fan; select cool or heat for manual fan speed"
}
```

### Unsupported mode

```sh
curl -i -X POST "$BASE_URL/ir/ac/mode" \
  -H 'Content-Type: application/json' \
  -d '{"mode":"dry"}'
```

HTTP **400**:

```json
{
  "error": "mode must be cool, heat, or auto"
}
```

### Combined settings are not accepted

```sh
curl -i -X POST "$BASE_URL/ir/ac/mode" \
  -H 'Content-Type: application/json' \
  -d '{"mode":"cool","temperature":24}'
```

HTTP **400**:

```json
{
  "error": "expected a JSON object with the supported fields"
}
```

## 13. Response fields and verification

Fields are endpoint-specific; do not expect every field in every response.

| Field                 | JSON type      | Meaning                                                                                   |
|-----------------------|----------------|-------------------------------------------------------------------------------------------|
| `sent`                | boolean        | Sender completion/dispatch result; not appliance acknowledgement                          |
| `protocol`            | string         | DAIKIN216 for AC control; decoded/requested name on other routes                          |
| `power`               | string         | `on` or `off` in remembered transmitted state                                             |
| `temperature`         | number or null | Decoded target in non-Auto state; null in Auto                                            |
| `previousTemperature` | number         | Setpoint before a successful temperature request                                          |
| `fan`                 | string         | Canonical fan name, including when requested numerically                                  |
| `fanSpeed`            | number         | Library fan speed; regular API choices are 1, 3, 5, 10                                    |
| `previousFanSpeed`    | number         | Remembered fan speed before fan request                                                   |
| `swingCode`           | number         | Raw vertical code; 15 means hexadecimal F                                                 |
| `mode`                | string         | Requested canonical mode: cool, heat or auto                                              |
| `modeCode`            | number         | 3, 4 or 0 respectively                                                                    |
| `previousModeCode`    | number         | Prior raw mode, possibly 1 from a learned remote command                                  |
| `code`                | string         | Full transmitted/received hex state, short integer, or UNKNOWN hash depending on endpoint |
| `bits`                | number         | 216 for DAIKIN216 control; protocol length/estimate on receive                            |
| `led`                 | boolean        | Controller LED flag                                                                       |
| `ok`                  | boolean        | Successful LED command                                                                    |
| `error`               | string         | Reason for application error                                                              |

Remote learning can introduce values not directly selectable through the APIs, including mode 1 or other library
fan speeds. Mode transitions restore valid remembered fan values (1–5, Auto 10, Quiet 11), while direct fan requests
accept only 1, 3, 5 and 10. Omitted `position` preserves any learned direction code. Current APIs are not an appliance
capability-discovery mechanism.

The firmware suite previously passed 509 handler checks and an ESP32-S3 compile. For this document, 78 independent
success examples (2 power + 17 temperature + 56 fan/position + 3 mode) were generated by the real handlers with the
real cJSON parser and IRremoteESP8266 library. Each simulated transmitted waveform decoded back into the expected
state with valid checksums. These checks do not test Wi-Fi/HTTP transport, optical range or physical AC behavior.

Additional GET-route and error examples were checked against the handler source. Generic protocol send branches
are build-dependent. The upstream-fetch route remains a configured-placeholder feature as described in section 11.
