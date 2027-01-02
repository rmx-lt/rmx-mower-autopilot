# Requirements

The owner let the agent fill in these requirements on 2026-12-16. A number without a source is a starting value, which a test on the mower can change.

The owner approved the requirements for the epic https://github.com/rmx-lt/rmx-server-app/issues/196 on 2026-12-16: F-REQ-008, F-REQ-042 to F-REQ-045 and NF-REQ-003.

## Motors and encoders

| ID | Title | Requirement |
|---|---|---|
| F-REQ-001 | Motor output | Each wheel and the blade run at a commanded duty from -100 % to 100 %, in both directions. The full battery voltage is allowed. |
| F-REQ-002 | Gentle change | The duty changes at a limited rate, also through zero when the direction changes. A stop is immediate. |
| F-REQ-003 | Shaft speed | The speed and the rotation of the three motor shafts are known at all times, up to 150 turns per second. Magnet warnings of an encoder are not a failure. |
| F-REQ-004 | Safe stop | The motor outputs are off at start, on a stop, on an I2C failure that F-REQ-009 does not allow, when the firmware restarts, and when no command came for 0.5 s. |
| F-REQ-005 | Wheel speed control | Each wheel holds a commanded speed with the encoder as feedback. |
| F-REQ-006 | Forward speed and turn rate | The mower drives at a forward speed in m/s and a turn rate in rad/s, positive to the left. |
| F-REQ-007 | Stall | A shaft that gets power and does not turn stops all motors. The report names the shaft: `motor_stall` for a wheel, `blade_stall` for the blade. |
| F-REQ-008 | Blade speed control | The blade holds a commanded speed from 0 to 3000 RPM with its encoder as feedback. The speed can change while the blade runs. When full power is not enough, the blade runs as fast as it can, and that is not a fault. |
| F-REQ-009 | Short bus failure | While the I2C bus is silent, the motors run on with their last power for a time that can be set from 0 to 1 s, at the start 1 s, counted from the first failed round. Then the motors go off with a fault. A released joystick, a stop or a blade that is switched off turns all motors off within 25 ms. If only the blade runs, a joystick at rest does not stop it. A moved joystick has no effect until the bus answers. After the silence, the drive goes on without a jerk if the outputs stayed on, or else with the ramp if a drive is still wanted. The outputs stay on only while the values in the PWM board are certain. The owner decided these rules on 2026-12-26 in https://github.com/rmx-lt/rmx-mower-autopilot/issues/180. |
| F-REQ-147 | Record of a bus failure | Each failure of the I2C bus gives one record in the log: the first failed message, the levels of the two wires, which parts restarted, when each part answered again, and the motor power, the battery voltage and the LTE state just before. A check never writes to a part before the traces of a restart are read. At most 10 records per minute are written, and the rest is counted. Once per minute, a line gives the messages and the failed messages of each part, if the motors ran or a message failed. |

## Battery

| ID | Title | Requirement |
|---|---|---|
| F-REQ-010 | Battery voltage | The battery voltage is measured, at rest and while the motors run. The person sees an average over about 1 s. The test record keeps each reading. |
| F-REQ-011 | Battery level | The remaining charge in percent comes from the voltage at rest. The last level stays while the motors run. After a start, the first voltage gives the level. |
| F-REQ-012 | Battery never blocks | The voltage and the level are information. They never stop the mower, and they never refuse a command or a test. |

## Tests

| ID | Title | Requirement |
|---|---|---|
| F-REQ-020 | Self-test | One command tests the I2C parts, the battery voltage and each motor with its encoder, and gives pass or fail for each. |
| F-REQ-021 | Sequences | One command runs a sequence: speed steps to full power, fast start and stop, reversal, turn on the spot, long full-power run, blade alone, wheels with blade, speed control, driving on the ground, and a benchmark that measures speed against duty cycle in steps of 5 %. |
| F-REQ-022 | Record | Duty, speed, encoder turns and battery voltage are recorded during a sequence, with pass or fail for each step and the settings of the run, so that charts need only the record. The last record stays after a restart and can be saved over USB. |
| F-REQ-023 | Stop command | A stop command or the button ends a sequence at once. |
| F-REQ-024 | Start without USB | The button starts a selected sequence after 5 s. |
| F-REQ-025 | Modem test | One command over USB tests the gateway board and the modem: the modem answers `AT`, and about 100 KB go to the modem and come back without a wrong or lost byte. A text of the modem is never shown, because it can hold its identity. The internet connection pauses during the test and comes back by itself. |
| F-REQ-026 | Break the internet connection | Commands over USB switch the radio of the modem off and on, and switch the modem off, so that the repair can be tested without touching the antenna. |
| F-REQ-027 | Outputs over USB | A command over USB shows the commanded output of each motor at each start, stop and change of direction, within 20 ms. So a test can prove each connection without power on the motors, and can measure how long a stop takes. |
| F-REQ-028 | Silent bus over USB | A command over USB makes the I2C bus silent for a chosen time of at most 2 s, also during a run. Another command shows the counters of the bus since the start. |

## Storage

| ID | Title | Requirement |
|---|---|---|
| F-REQ-030 | Tunable values | The mower's sizes, calibration, gains and limits can be changed over USB. They stay after a restart. |

## Direct Wi-Fi link

| ID | Title | Requirement |
|---|---|---|
| F-REQ-040 | Wi-Fi network | The mower has its own Wi-Fi network with WPA2 or WPA3. A phone or a laptop joins it and gets an address. Without the Wi-Fi chip, the rest of the firmware works. |
| F-REQ-041 | Wi-Fi password | Each mower has its own password of 12 to 63 characters. It is set over USB, stays after a restart and is never shown. Without a password there is no network. |
| F-REQ-042 | Direct link | One phone or laptop at a time controls the mower over an encrypted WebSocket, with the messages of wiki Mower-Protocol §17. Only a page from `https://app.rmx.lt` or a program that is not a browser can use the link. |
| F-REQ-043 | Name and internet | The mower answers for its own name on its network and refuses all other names. A phone keeps its mobile internet while it is on the network. |
| F-REQ-044 | Certificate | The mower keeps the certificate of the link and its key. A new one comes over the link or with a one-time code, and is used from the next connection without a restart. It replaces the old one only if the key fits, and over the link only if the name stays the same. The key is never shown. |
| F-REQ-045 | Second connection | While a new connection opens, the setpoints of the open one have no gap of 0.4 s. |
| F-REQ-046 | Only over the own Wi-Fi | The link and the answer for the own name exist only on the Wi-Fi network of the mower, never on its internet connection. |

## Control

| ID | Title | Requirement |
|---|---|---|
| F-REQ-050 | Modes and commands | The mower is `idle`, `manual` or in `fault`. It obeys `stop`, `manual_start`, `manual_stop`, `blade`, `clear_fault` and `speed_limit` by the rules of wiki Mower-Protocol §5 and §8, the same for each side that sends them. When more than one error applies, the answer is the first one in the order of §5.1. A command that comes again with the same id does not run again and gets the same answer. |
| F-REQ-051 | Live driving | In `manual` the mower follows setpoints of forward speed and turn rate. After 0.4 s without one, the wheels and the blade stop, and the blade stays off until it is switched on again. |
| F-REQ-052 | State and measurements | The controlling side gets the state on each change, the wheel speeds, blade and battery 5 times per second, and the events. |
| F-REQ-053 | One side in control | The phone, the server and the tests over USB never drive at the same time. `stop` works from each of them at any time. |
| F-REQ-054 | The same on every connection | A command has the same effect, errors and answer on each connection. Only the exceptions of wiki Mower-Protocol §5.1 are different. |
| F-REQ-055 | Restart by command | `restart` works in `idle` and in `fault`, on each connection. The mower answers first. Before it restarts, the motors are off, no test runs and changed speed limits are stored. |
| F-REQ-056 | Condition | `status`, `tasks`, `memory` and `network` tell the condition of the mower in each mode, on each connection, also to the side that is not in control. An answer has at most 4096 bytes. A value that is not known is `null`. No answer holds a secret, an address, the name of a Wi-Fi client, or an identity of the modem or the SIM card. |
| F-REQ-057 | Condition without a disturbance | The mower measures the load, the tasks and the memory every 10 s, also when nobody asks. A question reads the last measurement, so any number of questions changes nothing for the motors. |
| F-REQ-058 | Sizes | `geometry` tells the shape of the mower, its wheels, blade and antenna, in each mode and on each connection. The sizes are constants of the firmware, and the mower drives with the same values. No setting holds a size. |
| F-REQ-059 | Events | The mower tells each start with its reason, each fault and its end, a lost and a regained RTK fix, and a drive without setpoints. A change of the fix counts after 1 s, and only after the mower had an RTK fix once. |

## Position

The agent wrote these requirements on 2026-12-23 from https://github.com/rmx-lt/rmx-mower-autopilot/issues/71, https://github.com/rmx-lt/rmx-mower-autopilot/issues/72 and wiki Mower-Protocol §16, as https://github.com/rmx-lt/blade-of-grass/issues/160 allows.

| ID | Title | Requirement |
|---|---|---|
| F-REQ-080 | Position | The mower knows the place of its antenna 10 times per second: latitude and longitude with 8 decimals, height, speed, satellites, accuracy, and the age of the corrections. All values of one reading come from the same measurement. |
| F-REQ-081 | Quality | Each position has a quality: `none`, `single`, `dgps`, `rtk_float` or `rtk_fixed`. With `none`, the position is unknown. |
| F-REQ-082 | Direction | The direction of movement is known while the antenna moves, and unknown while it stands still. |
| F-REQ-083 | No false position | A damaged or cut message never changes the position. After 1 s without a good message, the position is unknown. |
| F-REQ-084 | Module missing or restarted | Without the GNSS module, the rest of the firmware works. When the module starts later or again, the position comes back without help. It comes back within 1 s after the module says that it started. |
| F-REQ-085 | Position for a person and for the app | One command over USB shows the place with 8 decimals, and the quality. Each telemetry message has these values too, and `null` for a value that is not known. The heading in it is where the front of the mower points, also when the mower drives backward. The place in it is the one of the mower. |
| F-REQ-086 | A silent module is reported | A module that sends no good message looks different from a module without satellites, over USB and in the telemetry. The log says when the module becomes silent for 3 s, when it answers again, and when it started again. |
| F-REQ-087 | The place stays private | Only the command for the place and the telemetry show the place. The log, `status` and the test records never do. |
| F-REQ-088 | The place of the mower | Each position that leaves the mower in a message is the middle of the drive axle, not the antenna. A turn on the spot does not move it. While the heading is unknown, the place of the antenna takes its place, and the accuracy includes this distance. The command over USB shows the antenna. |
| F-REQ-089 | Heading | The heading comes from the movement of the antenna while the mower drives forward or backward. While it stands or turns on the spot, the wheel encoders keep the last heading up to date. It is unknown until the first movement forward or backward after a start. |

## Link to the gateway board

The agent wrote these requirements on 2026-12-22 from wiki Mower-Protocol §14 and https://github.com/rmx-lt/rmx-mower-autopilot/issues/73, as https://github.com/rmx-lt/blade-of-grass/issues/160 allows.

| ID | Title | Requirement |
|---|---|---|
| F-REQ-060 | Modem bytes | The bytes to and from the modem pass over the bridge link of wiki Mower-Protocol §14, in order, unchanged and without a loss. The mower stops sending them when the gateway board asks for a pause. |
| F-REQ-061 | Gateway version | The firmware version of the gateway board is shown in the log and over USB. Without an answer it is unknown, and nothing waits for it. |
| F-REQ-062 | Modem power | The mower knows if the modem is on, and can press its power key. |
| F-REQ-063 | Gateway missing or restarted | Without the gateway board, the rest of the firmware works. After a restart of the gateway board, the link works again without help. |

## Internet connection

The agent wrote these requirements, F-REQ-026 and F-REQ-046 on 2026-12-23 from https://github.com/rmx-lt/rmx-mower-autopilot/issues/75, https://github.com/rmx-lt/rmx-mower-autopilot/issues/76 and https://github.com/rmx-lt/rmx-mower-autopilot/issues/74, as https://github.com/rmx-lt/blade-of-grass/issues/160 allows.

| ID | Title | Requirement |
|---|---|---|
| F-REQ-070 | Connection after the start | After each start, the mower restarts the modem and opens the internet connection without help. If a try fails, it tries again. |
| F-REQ-071 | A host by name | The mower finds a public host by its name and reaches it. Only then it is online. USB shows if it is online. |
| F-REQ-072 | Nothing waits for the internet | The Wi-Fi network of the mower, driving and the tests work before, during and without the internet connection. |
| F-REQ-073 | Repair | A lost connection comes back without help: first in the same session of the modem, then with a restart of the modem, then again with growing waiting times up to 5 minutes and without an end. |
| F-REQ-074 | Dead connection | A connection that looks open and carries no data is found within 2 minutes. |
| F-REQ-075 | Clock | Within one minute after the mower is online, its clock is set from the internet. It stays within 0.1 s while the mower is online. |
| F-REQ-076 | Report | USB and the link show if the mower is online, since when, why not, and the signal in dBm. The signal is read once a minute and never stops the data. The messages of the link hold the time. |
| F-REQ-077 | The repair does not stop a drive | While a wheel or the blade runs, the repair does not switch the modem off and does not let it join the network. It waits until all motors stand. It can still connect again without a restart of the modem. |

## Certificates by one-time code

The agent wrote these requirements and changed F-REQ-044 on 2026-12-23 from wiki Mower-Protocol §18 and https://github.com/rmx-lt/rmx-mower-autopilot/issues/77, as https://github.com/rmx-lt/blade-of-grass/issues/160 allows.

| ID | Title | Requirement |
|---|---|---|
| F-REQ-090 | Own key | The mower makes its own random private key at its first start. The key never leaves the board. No key, one-time code or certificate request is in a log or in an answer to a command. |
| F-REQ-091 | One-time code | A mower gets its login certificate and its link certificate from the server with a one-time code that a person approves. It asks when one of them is missing or ended, or when the server refused the login certificate three times in a row. |
| F-REQ-092 | Mobile data | The mower asks for a code only while a person has its page open. With a code, it asks for the certificates until the code ends, also when the page is closed. |
| F-REQ-093 | Real server | The mower talks only to `https://app.rmx.lt`, checks its certificate, and follows no redirect. |
| F-REQ-094 | Lost answers | After a lost answer or an error of the server, the mower asks again with growing waiting times up to 60 s. It waits as long as the server tells it. |
| F-REQ-095 | Check before use | New certificates replace the old ones only if the keys and the names fit and none of them ended. Both change together, or none of them. |
| F-REQ-096 | Not while it drives | The mower stores new certificates only while nobody controls it. |
| F-REQ-097 | Page | `http://192.168.4.1/` shows the code, the link to the app and the state, and nothing else. It exists only on the Wi-Fi network of the mower, also without a certificate. Every other address answers 404. |
| F-REQ-098 | Kept | The key and the certificates stay after a restart and after new firmware. |

## Connection to the server

The agent wrote these requirements on 2026-12-23 from wiki Mower-Protocol §2 to §7 and https://github.com/rmx-lt/rmx-mower-autopilot/issues/78, as https://github.com/rmx-lt/blade-of-grass/issues/160 allows. It removed F-REQ-027, the commands over USB that acted as a refused login: the real login took their place.

| ID | Title | Requirement |
|---|---|---|
| F-REQ-100 | Login | The mower logs in to `mqtt.rmx.lt` with its login certificate over an encrypted connection. It accepts only a certificate for that name from Let's Encrypt that did not end. It tries only with internet, a set clock and a login certificate. |
| F-REQ-101 | Online and offline | The server sees the mower as online after each login. It sees it as offline within 30 s after the power or the line is gone. |
| F-REQ-102 | State | The server gets the state of the mower each time that the link to it starts, and on each change. Each time that the server comes back is a new start, also after a few milliseconds. |
| F-REQ-103 | Lost link | The link to the server counts as lost after 10 s without a break, not earlier. |
| F-REQ-104 | Login again | A lost or failed login comes back without help, with waiting times that grow from 2 s to 60 s, and to 5 minutes after a refused login. They start again from 2 s only after a connection of 2 minutes, so two mowers with the same name do not push each other out without a pause. |
| F-REQ-105 | Refused login | A login is refused when the server ends the connection after the mower accepted its certificate. The end comes as a TLS alert, or as a TCP reset that hides the alert. A lost line, no answer and a wrong certificate of the server are no refusals. New certificates are used at once, without a restart. |
| F-REQ-106 | Nothing waits for the server | Driving, the Wi-Fi network of the mower and the tests never wait for the connection to the server. It opens only when enough memory stays free for the direct link. |
| F-REQ-107 | Report | USB shows if the server is online, since when, and why not. |
| F-REQ-108 | Commands of the server | The mower takes commands of up to 4096 bytes from the server and answers each one within 1 s on a good line. A lost command or a lost answer is repaired when the server sends the command again. A command that the broker kept from an earlier time never runs. |
| F-REQ-109 | Stop of the server | `stop` from the server stops the motors at once, also when the phone drives and also in the moments when the link to the server starts or counts as lost. In those moments, the mower takes no other command from the server. |
| F-REQ-110 | Drive through the server | The mower follows setpoints from the server by the same rules as those of the phone. It drops a setpoint that is more than 1 s old, and each one whose age it cannot know: while its clock is not set, without a time, or with a time more than 1 s in the future. |
| F-REQ-111 | Lost server | When the connection to the server is lost, a drive through the server stops, and the mode stays `manual`. A drive over the Wi-Fi of the mower goes on without a change. |
| F-REQ-112 | Catalogue | Each time that the link to the server starts, the mower sends the list of its measurements, in parts of at most 4096 bytes. The list names only what the mower measures, with unit, period, range and warning levels. It has a new revision after each change. |
| F-REQ-113 | Measurements for the server | The mower sends each measurement at the period of the catalogue, and in `idle` not more often than each 10 s. A value that it does not know is `null`. A message that cannot go out is lost: it never waits, and it never holds up a command, an answer or a setpoint. |
| F-REQ-114 | Data use | The mower counts the bytes on the mobile connection and the bytes of each MQTT topic since its start, in both directions. |
| F-REQ-115 | Signal of the phone | The mower reports the signal of the device on its Wi-Fi each 10 s. With more than one device, it is the one that uses the link. |
| F-REQ-116 | Each event once | An event waits in the mower until the broker has it. A lost connection, a lost answer and a restart do not lose it. A repeated event has the same numbers, so the server takes it once. When more than 4 KB wait, the oldest one goes. |
| F-REQ-117 | Streams | On request, the mower sends chosen measurements up to 100 times per second, on each connection. All streams together have at most 400 values per second. A stream ends by itself, on request, and with the connection that asked for it. |
| F-REQ-118 | A stream disturbs nothing | A stream never holds up the control of the motors, a stop, a setpoint, or an answer. A sample that cannot go out is lost. |
| F-REQ-119 | Kept over a restart | Texts that wait for the server stay in memory over a restart, also after a crash. After a loss of power, or when their memory is damaged, they are gone, and the mower starts without them. |
| F-REQ-120 | Log lines on the server | A warning and an error of the program are on the server within 3 s on a good line. The lines go in groups, in their order, with their numbers, and use at most 16 KB per minute. |
| F-REQ-121 | Log level | A command from each side sets which lines the server gets. A level with more lines ends by itself after at most one hour, and with a restart. |
| F-REQ-122 | Lines without a connection | The newest 16 KB of lines wait in the mower, also over a restart and a crash. The older ones are lost, and the mower counts them. A lost line leaves a gap in the numbers. |
| F-REQ-123 | No secret in a line | A line for the server holds no password, no key, no one-time code, no login of a caster, no identity of the modem and no address, also if a part of the program writes one into its log. |
| F-REQ-124 | Logs disturb nothing | A part of the program never waits because it writes a line. A flood of lines does not slow down the control of the motors, a stop or an answer. |
| F-REQ-125 | Crash report | After a crash, the mower keeps a report with the stacks and the registers of all tasks. The report does not hold the rest of the memory. A newer crash replaces it. |
| F-REQ-126 | Motors at a crash | The motor outputs go off at the start of a crash, before the mower writes the report. |
| F-REQ-127 | Report to the server | The server can fetch the report in parts, also after a broken connection. The mower deletes it only after the server says that it has the whole report, and only while nobody drives. No drive can start during the delete. |
| F-REQ-128 | Damaged report | A damaged report does not go to the server. The mower deletes it at the start and logs an error. |
| F-REQ-129 | Forced crash | A command over USB crashes the firmware for a test. No other connection has it. It is refused while a motor runs or somebody drives. |

## Corrections

| ID | Title | Requirement |
|---|---|---|
| F-REQ-130 | Login of the caster | The server gives the mower the address and the login of the NTRIP caster, and can remove them. Only the server can do this. They stay after a restart. A wrong value changes nothing. The mower answers `done` only after they are in flash, and `failed` while a motor runs. |
| F-REQ-131 | Secret password | The password of the caster is in no log, no answer, no state and no text over USB. |
| F-REQ-132 | Corrections | The mower gets the corrections from the caster over its own connection, and gives each whole and undamaged RTCM 3 message to the GNSS module without a change. Other bytes do not reach the module. |
| F-REQ-133 | Position for the caster | The mower connects only after the first position of the module since the start. It sends the position (GGA) with the request and then every 10 s. |
| F-REQ-134 | Connect again | A lost connection, no answer within 15 s, or 30 s without a correction leads to a new connection. The waiting time grows from 10 s to 5 minutes. It starts again from 10 s only after 2 minutes of corrections. |
| F-REQ-135 | Refused login of the caster | After a refused login or an unknown mount point, the mower waits 10 minutes, and then longer, up to 60 minutes. It uses a new login at once. The same login again changes nothing. |
| F-REQ-136 | Commands beside corrections | A command to the GNSS module never lands inside a correction, also when the module restarts. |
| F-REQ-137 | Nothing waits for the corrections | Driving, the stop, the link and the server never wait for the caster or for the bytes to the module. |
| F-REQ-138 | Report of the corrections | USB and the answer to `network` show if corrections arrive, since when, and why not. The server gets the bytes that this connection used. No log holds the place of the mower, and no text holds the address or the login of the caster. |

## Firmware update

The agent wrote these requirements on 2026-12-23 from https://github.com/rmx-lt/rmx-mower-autopilot/issues/98 and wiki Mower-Protocol §6 and §12, as https://github.com/rmx-lt/blade-of-grass/issues/160 allows.

| ID | Title | Requirement |
|---|---|---|
| F-REQ-140 | Update through the server | The command `ota` from the server replaces the firmware by the wanted version. Only the server can send it, and only in the mode `idle`. The app sees the reason when the mower refuses it. |
| F-REQ-141 | Only a whole and right file | The mower starts a new version only if the whole file came without a change, and it is firmware of this project for this chip with the wanted version and size. The file has no signature (decision of the developer, 2026-12-23): who controls the server can drive the mower anyway. |
| F-REQ-142 | A failed update changes nothing | After a cancel, a lost connection, a loss of power or a wrong file, the mower runs the same version as before. |
| F-REQ-143 | Way back | A new version stays only if it reaches the server within 5 minutes after its first start and does not restart before that. If not, the version before starts again without help. |
| F-REQ-144 | Final answer | The server gets one final answer with the id of the command, also when the mower restarted in between: the new version and the one before, or the reason of the failure. |
| F-REQ-145 | Motors during an update | The update stops the wheels and the blade, and starts only when they stand. Until its end, no side can start them, and `stop` cancels it before the restart. The battery is never a reason to refuse it. |
| F-REQ-146 | Short loss | The download goes on at the same part after a loss of the connection of up to 5 minutes. |

## Quality

| ID | Title | Requirement |
|---|---|---|
| NF-REQ-001 | Host tests | The logic for rotation, speed control, stall, battery level, commands and sequences runs on a computer without the board. |
| NF-REQ-002 | Public repository | The firmware and its logs hold no secret and no personal data. |
| NF-REQ-003 | Memory | The record of a test takes memory only while the test runs. When memory is short, the mower refuses the connection or the test, and does not restart. |
| NF-REQ-004 | Memory for connections | A new connection starts only when its memory is free, with 45 KB left for the rest of the mower. Two connections never count the same memory. While the mower waits for its login at the server, a new phone must leave the memory for this login. A phone that is connected stays connected. |
