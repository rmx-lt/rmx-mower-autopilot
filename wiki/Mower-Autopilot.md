# Mower autopilot

[rmx-mower-autopilot](https://github.com/rmx-lt/rmx-mower-autopilot) is the firmware of the mower's autopilot board (Guition JC-ESP32P4-M3-DEV, ESP32-P4 + C6). It runs all of the mower firmware:

- Sensors, motion and blade control, and safety. It stops the mower by itself when the server's command acknowledgements or the link to the server are lost, and never relies on the server to stop the blades.
- All communications. It drives the SIM7600G-H modem through the gateway board's modem bridge ([Mower-Protocol §14](Mower-Protocol#14-bridge-link-uart)): esp_modem with CMUX and PPP, and the modem pins through the control channel. On top of that it runs MQTT over TLS to the server with the device key and certificate, the NTRIP client, firmware updates, and later a phone link through the C6.
- On MQTT the mower is one device: the autopilot publishes and receives the `mower/<name>/...` topics, and the gateway board has no MQTT connection ([Mower-Protocol](Mower-Protocol) §1, §3).

**Status:** the first firmware drives the wheels and the blade, measures the battery and runs the test sequences below. It ran all full-power tests on the mower on 2026-12-16, with the mower lifted: [results](Mower-Hardware#what-the-mower-can-do-without-load). The design is in [`.espstack/architecture/`](https://github.com/rmx-lt/rmx-mower-autopilot/tree/development/.espstack/architecture). The communications follow in [rmx-mower-autopilot#16](https://github.com/rmx-lt/rmx-mower-autopilot/issues/16).

**Reference code:** the full gateway firmware ran the communications on the gateway's ESP32 and was verified on hardware. The tag [`gateway-full-final`](https://github.com/rmx-lt/rmx-mower-gateway/tree/gateway-full-final) of rmx-mower-gateway keeps it, with its pages `Mower-Gateway-Server-Contract` (broker, TLS chain, ACL, firmware chunks) and `Mower-Gateway-Plan` (certificate dates, risks). The modem facts stay on [Mower-Gateway-SIM7600](Mower-Gateway-SIM7600) and [Mower-Gateway-PPP](Mower-Gateway-PPP).

## Build and flash

Run this in the repository folder, in any terminal:

```
python tools/flash.py
```

It builds the firmware and puts it on the mower. When the P4 board is connected over USB, it flashes over USB. Else, it uploads the build to the server, starts the update and shows the progress, until the new version runs or the old one is back ([Update through the server](#update-through-the-server)). `--usb` and `--ota` force one way.

- It works from any commit, also with changes that are not committed. Each build gets its own version, for example `dev-1de8419-20261223-193012`.
- It finds the P4 board by the USB chip CH340. The gateway board has another USB chip (CH9102), so its port is never opened. `esptool` also refuses a chip that is not an ESP32-P4.
- It never erases the flash, so the settings and the certificates of the mower stay.
- The motors stop during a flash or an update. Lift the mower or keep it still.
- The way through the server needs an upload token once, in `%LOCALAPPDATA%\rmx-flash\upload-token`. Without it, the script says how to make one. The token is only for this file: never put it into the repo.

To build without a flash, run this in PowerShell:

```powershell
. C:/Espressif/tools/Microsoft.v6.1.PowerShell_profile.ps1
idf.py build
```

The host tests need no board:

```
cmake -S test -B build/test -G Ninja -DCMAKE_C_COMPILER=gcc
cmake --build build/test
ctest --test-dir build/test --output-on-failure -j 4
```

`test_firmware` runs the whole firmware against a simulated mower. `first_code`, `lost_answer`, `enrollment` and `restart` run it against a simulated server that gives certificates. `link_script` runs `tools/link_test.py` against the same simulated mower, also over a simulated second connection. It needs a Python with `websockets` and `cryptography`, such as the one of ESP-IDF: add `-DPython3_EXECUTABLE=C:/Espressif/tools/python/v6.1/venv/Scripts/python.exe` to the first command.

## Flash layout

The flash has 16 MB. The layout is in [`partitions.csv`](https://github.com/rmx-lt/rmx-mower-autopilot/blob/development/partitions.csv).

| Partition | Start | Size | Content |
|---|---|---|---|
| `nvs` | 0x9000 | 24 KB | The settings, the Wi-Fi password and the login of the NTRIP server. Also the certificate of the direct link and its key, if an older firmware stored them |
| `phy_init` | 0xF000 | 4 KB | Not used |
| `otadata` | 0x10000 | 8 KB | Which firmware starts. Empty: `ota_0` |
| `ota_0` | 0x20000 | 4032 KB | Firmware |
| `test_log` | 0x410000 | 1 MB | The last test record |
| `ota_1` | 0x510000 | 4032 KB | Firmware, from the first update without USB on |
| `coredump` | 0x900000 | 256 KB | The report of the last crash, until the server has it ([Crash reports](#crash-reports)) |
| `identity` | 0x940000 | 64 KB | NVS (key-value storage) for the private key of the mower, its login certificate, and the certificate of the direct link with its key |
| free | 0x950000 | 6848 KB | |

- `idf.py flash` writes the firmware to `ota_0` and empties `otadata`, so the board starts the firmware that you flashed. It does not touch `nvs`, `test_log` and `identity`.
- A change of the layout needs USB. Do not move a partition, because its content is then lost. A new partition goes into the free space.
- `identity` is separate because `nvs` is too small for it. `nvs` holds about 20 KB, and the certificate of the link can take 8 KB two times while a new one replaces the old one.
- There is no `factory` partition. When both firmware places are damaged, flash over USB.
- The field `partition` of the state ([Mower-Protocol](Mower-Protocol)) tells which firmware place runs.

## Run a test

`tools/mower_test.py` sends a command, saves the record in `logs/` and prints the measured limits:

```powershell
python tools/mower_test.py COM5 run selftest
```

A serial terminal at 115200 baud also works. Type `help` for all commands. The terminal must set DTR and RTS to the same state, because DTR alone holds the BOOT button's pin low, and the firmware then stops each run.

| Sequence | What it does |
|---|---|
| `selftest` | Each motor for 1 s in both directions, 20 % duty |
| `steps` | Wheels: duty steps up to 100 %, both directions |
| `accel` | Wheels: from 0 to 100 % and stop |
| `reverse` | Wheels: 100 % forward to 100 % backward |
| `spin` | Wheels: turn on the spot at 100 % |
| `long` | Wheels: 100 % for `long_run` seconds |
| `blade` | Blade: duty steps up to 100 %, both directions |
| `all` | Wheels and blade at 100 % together |
| `speed` | Wheels: speed control from 10 to 80 % of the top speed |
| `benchmark` | Wheels: 10 to 100 % in steps of 5 %, both directions, 80 s. Data for charts |
| `benchmark_blade` | Blade: 20 to 100 % in steps of 5 %, both directions, 110 s. Data for charts |
| `blade_speed` | Blade: speed control at 1000, 2000, 2800 and again 1000 RPM |
| `ground` | On the ground: 4 s forward, 4 s back, two slow turns, with speed control |
| `ground_full` | On the ground: 4 s forward and 4 s back at full power |

- `duty <left %> <right %> <blade %> <s>` and `drive <m/s> <rad/s> <blade RPM> <s>` run one step.
- `stop` or a press of the BOOT button ends a run at once.
- `silence <s>` makes the I2C bus silent for up to 2 s, also during a run. `bus` shows the messages and the failed messages of each part on the bus.
- `log` prints the last record as CSV. It stays in flash after a restart.

### Data for charts

`selftest` only tells if the parts work. `benchmark` and `benchmark_blade` measure what the mower can do. For each run, `tools/mower_test.py` saves three files in `logs/`:

- `<time>-<name>.csv`: the record of the firmware, every 40 ms, with the settings of the run.
- `<time>-<name>-time.csv`: the same rows in chart units. It has duty, motor voltage, battery voltage, wheel and blade RPM, speed of each wheel, ground speed, turn rate and distance.
- `<time>-<name>-steps.csv`: one row for each step and shaft, with the steady values. Use it for charts such as ground speed against duty.

The two benchmarks of 2026-12-16 are in [`records/`](https://github.com/rmx-lt/rmx-mower-autopilot/tree/development/records). To get the `-time.csv` file back, run `python tools/mower_test.py --file <record.csv>`.

The motor voltage is duty times battery voltage, not a measurement. The ground speed comes from the wheel turns, so it is the real speed only if no wheel slips. Power in watts needs the current sensor: [rmx-mower-autopilot#41](https://github.com/rmx-lt/rmx-mower-autopilot/issues/41).

### Without USB

1. Type `button <sequence>`. Until then, the button starts nothing.
2. Hold the BOOT button for 1 to 4 seconds and release it. The sequence starts 5 seconds later.
3. Connect USB again and type `log`.

## Wi-Fi network

The mower opens its own Wi-Fi network `mower` through the ESP32-C6 on the board. The link over it is defined in [Mower-Protocol §17](Mower-Protocol#17-direct-link-wi-fi).

1. Run `python tools/mower_test.py COM5 wifi` and type a password of 12 to 63 characters. The password is stored only on the mower.
2. Restart the board. The log says `network mower is open`.
3. Join the network `mower`. The mower has the address `192.168.4.1`.

Without a password, or when the C6 does not answer, there is no network and everything else works.

The mower gives the client an address without a router, so a phone keeps its mobile internet. The mower also answers DNS questions: its own name gets `192.168.4.1`, and every other name is refused.

### Certificates by one-time code

The mower needs two certificates from the server. The link is encrypted with the link certificate, for a name such as `mower-01.direct.rmx.lt`. With the login certificate, the mower logs in to the server. Without the link certificate the network is open, but every connection to the link is refused.

1. Join the Wi-Fi network of the mower and open `http://192.168.4.1`. The mower needs its internet connection for this.
2. Wait until the page shows a code. Open the link next to it. A phone opens it over its mobile internet.
3. Log in to the app, choose the name of the mower and approve the code.
4. Wait until the page shows the name of the mower. The next connection uses the new certificate, without a restart.

The rules are in [Mower-Protocol §18](Mower-Protocol#18-certificates-by-one-time-code). What this firmware adds:

- The mower makes its private key at the first start. The random numbers for it come from the ADC (the converter that also measures the battery), so the key is made before the battery measurement starts.
- The key and the certificates are in the partition `identity`. They stay after new firmware and after `idf.py flash`. An erase of the whole flash removes them, and then the mower needs a new code.
- Both certificates are one entry in the flash, so a loss of power never leaves a new one next to an old one.
- The mower stores certificates only when nobody controls it, because a write to the flash stops both processor cores for a moment. While somebody drives, the page still shows the code.
- With less than 95 KB of free memory, the mower waits and does not ask the server ([Memory for new connections](#memory-for-new-connections)).
- Firmware before this change stored the link certificate in `nvs`, from a command over USB that does not exist any more. This firmware still reads it there. The first new certificate goes into `identity`, and the old one is removed. After that, the older firmware finds no certificate.

When the server refuses the login certificate three times in a row, the mower also asks for new certificates ([Connection to the server](#connection-to-the-server)).

The app can also replace only the link certificate, over the link with the command `cert` ([Mower-Protocol §17.6](Mower-Protocol#176-certificate-of-the-link)). There, the name must be the name of the stored certificate.

The mower checks that it can read everything, that the keys fit the certificates, and that the names are right. If a check fails, it says which one, and the old certificates stay. No key, code or certificate request is on the terminal or in the log.

Use a key of the type ECDSA P-256. The chip computes this curve in hardware, and a new connection takes about 100 ms. With an RSA key it took 0.75 s, and the setpoints of an open link would stop.

For a test without a real certificate, run `python test/make_certificates.py <folder>`. It makes a CA (the issuer that a client trusts) and test certificates for `mower-01.direct.rmx.lt`. Keep the folder outside of the repository.

### Measured values

Measured on 2026-12-16 with a laptop next to the mower, and the mower lifted:

| What | Result |
|---|---|
| Delay of an answer over the link, motors off | 3 ms, 99 % below 27 ms. Without `TCP_NODELAY` on the socket it was 52 ms |
| The same while the motors run | 4 ms, 99 % below 14 ms, longest 31 ms. At full power the longest was 12 ms |
| Loss | 0 of 80 pings with the motors off, and every setpoint got its answer with the motors on |
| Setpoints stop | Motors off after 0.51 s |
| Wi-Fi cut at 0.3 m/s with the blade on | Wheels still after 0.56 s. The blade has no power either, and turns without it until 2.0 s |
| Longest motor control cycle with Wi-Fi traffic, motors off | 5.2 ms in place of 3 ms |

Those values are without encryption. Measured on 2026-12-17 with the encrypted link and a test certificate as large as the real one, 5 KB with four certificates:

| What | Result |
|---|---|
| Delay of an answer over the link while the motors run | 5 ms, 99 % below 15 ms. Once it was 310 ms, when another client connected and said nothing |
| New connection | 87 to 112 ms in the mower, about 170 ms for the laptop |
| Six new clients, one after the other | No restart. Each one was open after at most 172 ms |
| Free memory | 295 KB with one connection, 260 KB with two, 138 KB with two connections while `benchmark_blade` runs |
| Setpoints stop | Motors off after 0.51 s |
| New certificate over the link | Used from the next connection, no restart. Tested with 8192 bytes, the largest one |
| Wi-Fi of the client lost | The mower closes the link 2 to 5 s after the loss, and all its memory is free again |
| Free memory without a client, over 62 connections with 20 losses of the Wi-Fi | From 324.0 to 322.3 KB. The last 64 answers to commands take that memory, and they take about 5 KB when all 64 are there |

The range outdoors is not measured yet.

### Control over the link

The link is at `wss://<name in the certificate>/link`, port 443. Its messages are the ones of [Mower-Protocol](Mower-Protocol#17-direct-link-wi-fi), and the rules are there. What this firmware adds:

- It supports the modes `idle`, `manual` and `fault`. The direct link, the server and the tests over USB can drive, one at a time ([driving through the server](#driving-through-the-server)).
- While a test runs over USB, the button counts down, or `log` prints, `manual_start` fails with `failed`. `stop` over the link ends the test and the countdown.
- While the link drives, `run`, `set` and `log` over USB answer `busy`. `stop` over USB and the BOOT button end the mode `manual`.
- `blade` with `on: true` fails with `failed` while no setpoints arrive, because the blade runs only together with them.
- `blade` with `on: true` needs `rpm`, from 0 to 3000. The blade holds that speed, and a new value changes it without a stop.
- The speed limit also limits the turn rate: in a turn on the spot, no wheel is faster than the limit.
- A new speed limit applies at once. It goes to the flash when the mower is idle and the motors have no power, because a write to the flash stops both processor cores for a moment.
- The battery never blocks the mower: there is no battery fault, and no command or test is refused because of it. The voltage and the level are information.
- At most three connections are open at a time, because each one takes about 35 KB of memory. With less than 80 KB free, the mower refuses a new one, and the phone can try again. While the mower wants to log in at the server, this limit is 148 KB ([Memory for new connections](#memory-for-new-connections)).
- A connection without a sign of life for 5 s ends. The mower then drops the messages that the lost client did not confirm. Without that, TCP keeps 25 KB for each lost client and repeats them for many minutes, and after about ten losses the mower refuses every connection.
- A new client closes the older one with the WebSocket code 4001 and the reason `replaced`. A client that gets it must not connect again by itself.
- While a client drives, another one has 0.2 s to finish the encryption. Without a client it has 3 s. The motors stop after 0.4 s without a setpoint, and the setpoints wait while a connection opens.
- `restart` works in `idle` and in `fault`. The mower answers, waits one second, stops what started in that second, stores changed speed limits, and restarts. While a test runs over USB, it fails with `failed`.
- `cert` fails with `failed` while a test runs over USB or the motors are not off yet. Send all parts again later.

### Test from a laptop

`tools/link_test.py` drives the mower over one connection and tells what works. Over the Wi-Fi of the mower it needs no internet. Run it in the same PowerShell as `idf.py`, because it uses the Python of ESP-IDF.

1. Lift the mower. The wheels and the blade run at full power.
2. Join the Wi-Fi network `mower` with the laptop.
3. Run `python tools/link_test.py` and press Enter.

| Option | When to use it |
|---|---|
| `--name mower-02.direct.rmx.lt` | The certificate is for another name than `mower-01.direct.rmx.lt` |
| `--ca <folder>/ca.pem` | The mower has a test certificate. Without this option, only a certificate of a public issuer is accepted |
| `--cert <folder>/next.pem` | The test also replaces the certificate of the mower |
| `--usb COM5` | The test first runs the common set below. It also compares the position with the one over USB, and shows only the distance between the two |
| `--power-off` | The motors have no power, for example on a desk. Only the common set runs. Needs `--usb` |
| `--through <connection>` | The common set runs over another connection than `wifi`. Needs `--usb` |
| `--other <connection>` | This connection takes part as the other side. Without it, the steps with two sides are left out. Needs `--usb` |
| `--server <address>` | With the connection `server`: another server than `https://app.rmx.lt`. The script asks for your login of the app, or reads it from `RMX_USER` and `RMX_PASSWORD` |
| `--yes` | No question before the start |

Without `--usb`, it tests the answer of the mower, refused commands, forward, backward, a turn, the blade at two speeds, everything at full power, `stop`, setpoints that stop arriving, a closed link, and the position. It also opens other connections while the mower drives, and six new clients one after the other. This takes about 45 seconds. The test ends at the first step that fails. It sends `stop` at the end, after an error and on Ctrl+C.

#### The common set

These tests are the same for every connection. A new connection is ready when it passes them. The set takes about 30 seconds and reads the motor outputs over USB, so it needs no power on the motors.

- Each command with a right and a wrong value, in the modes `idle`, `manual` and `fault`. Only the right `restart` is left out, because it ends the test
- Each direction of the wheels, and the blade
- `stop` from both sides and over USB
- One side in control: the other side gets `not_in_control`, and its setpoints do nothing
- Both sides start at the same moment, twelve times
- The setpoints stop, five times. The test shows the time from the last setpoint until the outputs are off
- The connection drops, and the other connection drops

Over USB, `outputs on` shows the outputs that the firmware commands at each start, stop and change of direction, also without power on the motors. `outputs off` ends it. The connections are `wifi` and `server`. A third one, `second`, exists only on the simulated mower: it goes through the simulated broker, without the server.

Every message goes to `logs/<time>-link.jsonl` with its time, also the delay of each setpoint. The Wi-Fi password is not in it, because the script never knows it. The text of a certificate is not in it either.

#### Tests on the real mower and the live server

The list of the open steps, with what must be ready first, is in https://github.com/rmx-lt/rmx-mower-autopilot/issues/139. Two scripts do most of it. Run them in a terminal of ESP-IDF, and close each other program on the serial port. `RMX_USER` and `RMX_PASSWORD` hold the login of the app. Without them, the scripts ask.

| Script | What it does |
|---|---|
| `python tools/board_test.py --usb COM5 --elf build/rmx_mower_autopilot.elf all` | Six checks in about 6 minutes: measurements, a stream, a loss of LTE, a restart, a forced crash, secrets in the logs. No motor runs, and no person is needed |
| `python tools/board_drive.py --usb COM5 --motors-may-run <test>` | One driving test. Only with a yes of the owner, and with the mower lifted |

The driving test `stream` drives over the Wi-Fi and reads the stream from the server, so the PC needs a second connection to the internet. `server_stream` drives through the server and does not need it. It does not test the setpoints over the Wi-Fi. Run `first_drive` before the other tests with power: it drives slowly for one second and makes sure that `stop` works.

Both scripts read the battery voltage before and after each test. A test below 11 V does not count and fails: at a reading of about 4 V, the GNSS module restarted and the I2C bus failed ([measurement](https://github.com/rmx-lt/rmx-mower-autopilot/issues/130#issuecomment-7994856347)).

`wifi_commands` starts no motor and does not need `--motors-may-run`: it sends the commands that the driving tests do not send over the Wi-Fi.

`--help` shows the other checks and tests. Each one writes a file to `%USERPROFILE%/rmx-mower-results`. A script refuses a folder in a repo. When a result looks like a position, a password, a code, a certificate, an address or an identity, the file has only the verdict.

`tools/board_drive.py` types `stop` over USB at the end of each test, also after an error, and reads that the three outputs are off. A second program, the guard, does the same when the first one hangs or is gone. It also ends the test and takes the PC back to its earlier Wi-Fi network. If the stop is not confirmed, switch the mower off by hand.

`update` did not run on the real mower yet. `both_set`, `stream` and the step `a fault` did not run there either: they need a second connection of the PC or motors without power.

Results of `board_test` on the real mower and the live server on 2026-12-23, over LTE, without motors, with firmware 8977247 and a battery of 12.0 to 12.1 V:

| What | Measured |
|---|---|
| Measurements | All 34 of the catalogue came and have a history. `position.heading` has no value while the mower stands, and `direct.rssi` has none without a phone |
| Free memory at rest, with the server and the corrections | 155 to 163 KB. The lowest value was 127 KB |
| Least unused stack of our tasks | `gnss` 2.7 KB, `motion` 2.8 KB, `modem` and `gateway` 3.3 KB, `corrections` 3.4 KB, `monitor` 4.5 KB, `server` 5.0 KB, `mqtt_task` 9.2 KB |
| `battery.v` with 100 values per second for one minute | 6020 values, no gap |
| Radio off for one minute | Offline on the server after 23 s. Online 13 s after the radio was on again. No log line was missing, and the corrections came back |
| Log line without others before it | On the server after 3.9 to 4.9 s |
| `restart` from the server | Online again after 53 s, one event `boot`, and the login of the NTRIP server was still stored |
| Forced crash | Online again after 53 s. The report of 29 KB was on the server after 61 s and named `crash_on_command` |
| Restart of the broker | Online again 4.6 s after the server showed the mower as offline |
| Secrets | None in 357 stored log lines and none over USB, also not the place of the mower and the login of the NTRIP server |
| Ports 80 and 443 from the internet | No answer |

Results of `board_drive` on the lifted mower on 2026-12-23, with firmware 8977247. No wheel had a load.

| What | Over the server and LTE | Over the Wi-Fi |
|---|---|---|
| Motors off after the last setpoint | Median 573 ms, 95 % below 701 ms, longest 735 ms, 40 times | 439 ms, longest 446 ms, 5 times. With the blade 0.41 s |
| The part of the mower in it | Median 400 ms, longest 405 ms | Nearly all of it |
| Motors off after `stop` | 87 to 315 ms | 17 ms |
| Stops during a drive without a pause in the setpoints | 0 in 10 minutes, and 32 in 10 minutes in a second run | 0 in 2 minutes, also during a restart of the broker |
| Radio off during the drive | Motors off after 1.3 to 1.5 s, one event `drive_timeout`, also after a crash | Not tested |
| 4 x 100 values per second to the server during the drive | 6060 samples without a gap, 8 stops in 1 minute | Not tested |

- The second run had `set_tcp_nodelay` in the broker, but a weaker LTE signal (-67 dBm, not -57 dBm). Its setpoints needed 126 ms (median), less than 470 ms (99 %) and 612 ms (longest). After the last setpoint, the motors were off after 509 ms (median), 641 ms (95 %) and 797 ms (longest). The two runs do not show if the option helps.
- **Data use of a drive through the server:** 2.9 to 3.2 MB per hour up, and 8.5 to 10.1 MB per hour down.
- **Data use in `idle`:** 1.0 MB per hour up and 3.8 MB per hour down, from the history of 53 minutes. The corrections are 3.4 MB of it.
- **Memory with the Wi-Fi link open:** 125 KB free after the drive, and 89 KB at the lowest point. The longest cycle of the motor task was 3.3 ms.
- **Full power of the wheels and the blade:** 1.37 m/s left, 1.88 m/s right, 2993 RPM, and a battery reading of 10.90 V. The left wheel is the slower one ([Mower-Hardware](Mower-Hardware)).
- **Command `restart` over the Wi-Fi:** the network of the mower was back after 8.0 s.
- The GNSS module did not restart and the I2C bus did not fail in any driving test.
| Restarts of the GNSS module, failures of the I2C bus | None in the stored log lines of 15 starts |

The longest motor control cycle was 3.5 to 5.1 ms. It was 15 ms once after each loss of LTE of one minute, when the encrypted connections opened again. In the first 4.5 s of each start, it is 131 ms once, before anybody can drive.

### Firmware of the C6

The P4 uses the C6 through [`esp_hosted`](https://components.espressif.com/components/espressif/esp_hosted) 2.13.1, the major version that the Wi-Fi example of ESP-IDF 6.1 uses. Both sides need the same version. At each start the log shows both: `firmware of the Wi-Fi chip 2.13.1, this side 2.13.1`.

If the versions are different, update the C6 through the P4. No other cable is needed:

1. Download `esp_hosted` 2.13.1 from the component registry and unpack it in a short path.
2. Build `slave/` for `esp32c6`. The result is `network_adapter.bin`.
3. Copy that file to `examples/host_performs_slave_ota/components/ota_partition/slave_fw_bin/`.
4. In `examples/host_performs_slave_ota`, add `CONFIG_ESP32P4_SELECTS_REV_LESS_V3=y`, `CONFIG_ESP32P4_REV_MIN_0=y` and `CONFIG_OTA_METHOD_PARTITION=y` to `sdkconfig.defaults`, and set the version of `esp_hosted` to `==2.13.1` in `main/idf_component.yml`.
5. Build it for `esp32p4` and flash it to the P4. It writes the C6 and restarts.
6. Erase the settings with `esptool erase-region 0x9000 0x6000`, because the example writes its own data there. Then flash the mower firmware and set the password again.

## Position

The firmware reads the place of the GNSS antenna 10 times per second. `status` over USB shows it, for example:

```
position: single, 14 satellites, accuracy 1.500 m, speed 0.02 m/s
```

`position` shows the same line with the latitude, the longitude and the height before it. The telemetry over the Wi-Fi of the mower has the same values, 5 times per second, with the names of [Mower-Protocol §16.5](Mower-Protocol#165-metrics-of-the-firmware).

| Value | Meaning |
|---|---|
| Quality | `none`, `single` (satellites only), `dgps`, `rtk_float` or `rtk_fixed` (about 2 cm). The names are the ones of [Mower-Protocol §16.4](Mower-Protocol#164-keys) |
| Accuracy | One standard deviation of the horizontal error, as the module estimates it |
| Direction | The direction of movement, clockwise from north. It is unknown below 0.1 m/s, and below 3 times the error of the speed that the module estimates, because then it is only noise. A still antenna with weak reception showed up to 0.6 m/s (2026-12-23). When the mower drives backward, it points backward. The telemetry has the heading instead ([below](#the-place-and-the-heading-of-the-mower)) |
| Corrections | The age of the RTK corrections. It is not shown without corrections |

- `status` does not show the latitude and the longitude, because people copy it into public issues. The log and the file of `tools/link_test.py` do not have them either. Do not publish what `position` shows.
- All values come from one message of the module, `BESTNAVA`. Its checksum has 32 bits, and a damaged message is ignored.
- After 1 s without a good message, the position is unknown. The last known position is never kept longer.
- When the module says that it started, the firmware tells it at once what to send, and the log says `the module started again`. After 3 s without a good message, the firmware does the same. So a module that starts later, or restarts, needs no help.
- When the module does not answer, `status` and `position` say `the GNSS module does not answer`, the log says it once, and the telemetry has `null` for the quality and the satellites. Everything else works. With an antenna that sees no satellites, the quality is `none`.
- `position` and `status` over USB show the place of the antenna. The telemetry shows the middle of the drive axle.

### The place and the heading of the mower

The mower turns about the middle of its drive axle, and the antenna is 0.18 m in front of it ([Mower-Hardware](Mower-Hardware#geometry)). So each position in the telemetry is corrected to the middle of the axle.

- While the mower drives forward or backward, the heading follows the direction in which the antenna moves, within about 1 s. In a curve the antenna also moves to the side, and the wheel speeds correct this.
- While the mower stands or turns on the spot, the wheel encoders keep the heading up to date.
- After a start, the heading is unknown until the mower drives forward or backward for about half a second. Until then, `position.heading` is `null`, the position is the one of the antenna, and `gnss.accuracy` includes the 0.18 m.
- When somebody lifts the mower and turns it, the heading is wrong until it drives again for some seconds.
- The height is still the one of the antenna, because its height above the ground is not measured yet.

In the simulation, a turn on the spot of more than 360 degrees moved the reported place by at most 7 mm, and the heading was less than 3 degrees wrong after each drive. The real module can be later than the simulated one, so the real mower must show the true values.

## Corrections

With corrections from an NTRIP server, the quality of the position goes from `single` to `rtk_float` and then to `rtk_fixed`. The mower gets them over its own connection, so they also arrive while our server is down. The rules are in [Mower-Protocol §13](Mower-Protocol#13-corrections-ntrip).

`status` over USB shows if corrections arrive, since when, and why not. The answer to `network` has the same values. For example:

```
corrections: off for 42 s, the NTRIP server refused the login
```

- The mower connects when it has the login of the NTRIP server, the internet and a first position. It sends the position (the GGA sentence of the module) with the request and then every 10 s, because the NTRIP server stops without it.
- The module gets only whole RTCM 3 messages with the right checksum, without a change. The mower drops all other bytes, because the connection has no encryption, and the module obeys text commands on the same wire.
- The commands for the module go over the same wire. The mower writes each correction and each group of commands in one step, so they never mix.
- After a lost connection, no answer within 15 s, or 30 s without a correction, the mower waits 10 s, 20 s, 40 s and so on, up to 5 minutes. The waiting time starts again from 10 s only after 2 minutes of corrections. An NTRIP server can block a mower that connects too often.
- After a refused login or an unknown mount point, the mower waits 10 minutes, and then longer, up to 60 minutes. A new login from the server is used at once. The same login again changes nothing.
- The log has no position, no address of the NTRIP server and no login.

The tests ran on a computer with a simulated NTRIP server. Nobody tested the corrections on the real mower yet: https://github.com/rmx-lt/rmx-mower-autopilot/issues/133.

## Link to the gateway board

The mower reaches its LTE modem through the gateway board ([Mower-Protocol §14](Mower-Protocol#14-bridge-link-uart), wiring on [Mower-Hardware](Mower-Hardware#the-bridge-link)). This firmware exchanges bytes and control messages with that board, and opens its [internet connection](#internet-connection) over them.

- After a start, and after each restart of the gateway board, the mower asks for the state of the modem and for the firmware version of the gateway board. It asks three times, one second apart. The answer is in the log and in `status`: `gateway board: rmx-mower-gateway,1.0.0,14d02ee, modem: on`.
- Without an answer, the version is unknown and everything else works.
- When nothing comes from the gateway board for 10 s, the mower asks again, once per second. After 3 more seconds without an answer, its state and its version are unknown. The mower goes on asking, so a gateway board that comes back needs no help.
- When the gateway board asks for a pause, the mower stops the modem bytes until the board allows them again. Control messages go on.
- At a start, the mower opens the UART driver first and connects the pins last. In the other order, the data of a modem that is still online filled the receiver before the driver read it. Then each message of the gateway board came some messages too late until the next start, and the mower pressed the power key of the modem at the wrong time ([issue 146](https://github.com/rmx-lt/rmx-mower-autopilot/issues/146)).

### Test the modem

Run `python tools/mower_test.py COM5 modem`. It takes about 30 s. During a start of the modem, it first waits until the modem answers. The mower ends the internet connection, switches the modem on if it is off, and sends `AT`. Then it writes a file of 12400 bytes to the modem and reads it back, eight times. It compares each byte, and deletes the file at the end. The motors do not run, and the mower can still be driven over Wi-Fi. After the test, the modem restarts and the mower goes online again.

- The last line is `RESULT modem: PASS` or `FAIL`, with the number of bytes.
- The test never shows a text of the modem, because such a text can hold the identity of the modem or of the SIM card.
- `stop` ends the test. If it ends in the middle of a file, the modem still waits for the rest of it.

Result on the real boards on 2026-12-22: `AT` got `OK`. Three runs sent 99200 bytes each and got all of them back with 0 wrong. The longest motor control cycle stayed at 3.0 ms during the test, with the motors off.

### Memory for new connections

A connection needs much memory while it opens. Before each one, the mower looks at the free memory and subtracts the need of the connections that open at that moment. So two starts never count the same memory. At least 45 KB must stay free after it.

| New connection | Needs | Limit |
|---|---|---|
| Login at the server | 68 KB | 113 KB |
| Phone on the link over Wi-Fi | 35 KB | 80 KB |
| Phone, while the mower wants to log in at the server | 35 KB | 148 KB |
| Request for a code or a certificate | 50 KB | 95 KB |

- The 45 KB are for the messages that a phone did not confirm yet (25 KB), for received data that waits (17 KB) and for short texts. The motor control takes no memory while it runs.
- Without a connection to the server, the login goes before a new phone. A phone that is connected stays connected.
- A connection that finds too little memory is refused, and it can try again. The motor control goes on.

The numbers are estimates. https://github.com/rmx-lt/rmx-mower-autopilot/issues/115 measures them on the board. If the memory is too small, https://github.com/rmx-lt/rmx-mower-autopilot/issues/140 describes the external memory of the chip.

### Memory at the start

Before `app_main`, only two parts of the internal memory are free: the part after the fixed data of the firmware (`.data`, `.bss` and code in the internal memory), and the rest of the low-power memory (LP RAM). ESP-IDF adds the other 402 KB only after the main task has its stack. But the Wi-Fi driver `esp_hosted` takes its buffers before that. If the two parts are too small, the chip restarts without end, and no code of this repo runs:

```
assert failed: esp_startup_start_app app_startup.c:83 (res == pdTRUE)
```

Measured on the board on 2026-12-23, in bytes:

| Firmware | First part | LP RAM | Free at `app_main` |
|---|---|---|---|
| 53092c6 | 131,552 | 32,604 | 21,116 |
| 5173606, with corrections, log and crash reports | 119,472 | 12,124 | about 11,000 are missing, it restarts without end |
| 981c320, repaired | 127,712 | 12,124 | 12,708, in ten starts of ten |

- Each start writes the free bytes to the log: `start: free before app_main: ...`.
- The build fails with the text "Too much fixed data" when less than 4 KB would be free (`main/start_memory.ld`). Then make fixed data smaller, or take a large buffer once with `heap_caps_malloc` in the start of its component and keep it. The component must go on without it. A firmware exactly at this limit started on the board with 3.7 KB free.
- The number 127,200 in that file is what ESP-IDF, the driver and the stack of the main task take. After a change of ESP-IDF, of the driver or of their settings, measure it again: the size of both parts (`heap_init` in the log) minus the free bytes.
- `CONFIG_ESP_HOSTED_SDIO_RX_Q_SIZE` is 5 and not 20, which frees 23 KB. It is the number of buffers for data that comes from the Wi-Fi chip. When they are full, the data waits in the Wi-Fi chip. The speed with two phones is not measured yet (https://github.com/rmx-lt/rmx-mower-autopilot/issues/139, steps B5 and B8).
- ESP-IDF keeps the data for light sleep only in the first part. The mower never sleeps, so `CONFIG_PM_SLEEP_CLK_ICG_ENABLE` is off. Keep it off.

A new version with this fault does not stop the mower: after its first failed start, the bootloader starts the version before. Tested on the board on 2026-12-23 with 5173606 in the second place, written over USB.

## Internet connection

After each start, the mower goes online by itself. `status` shows if it is online, since when, why not, and the signal in dBm. The Wi-Fi network of the mower opens at once and does not wait for the modem.

1. The mower switches the modem off and on again with its power key. The modem keeps running when the mower restarts, and a session from before cannot always be used again.
2. The mower waits until the modem answers `AT` and has a mobile network.
3. `esp_modem` opens CMUX. One channel carries the internet connection (PPP, APN `internet`), and the other one is free for AT commands.
4. The mower finds `app.rmx.lt` by its name and opens a TCP connection to it. Only then it is online.

- The server of the direct link and the answer for the own name are open only to the Wi-Fi of the mower. A person who can send to the mower over the mobile network cannot reach them.
- The log never shows the IP address of the mower or a text of the modem.
- The bytes of the modem have a buffer for 350 ms. When the gateway board asks for a pause, the IP stack waits for 180 ms, and never more than 250 ms.

Result on the real boards on 2026-12-23: ten restarts of the P4 in a row, and the mower was online each time after 47 s. The Wi-Fi network was open after 4 s. The restart of the modem was part of each start, but the supply of the boards stayed on.

### Clock and signal

- After each new connection, the mower sets its clock from `time.cloudflare.com` (SNTP), and then every 10 minutes. `status` shows the time in UTC, or `time: not known`.
- After a restart, the time is not known until the first answer. Then the messages of the link have `time: null`, and a command with `expires_at` fails with `no_clock`. When the clock is set, a command that is too old fails with `expired`.
- lwIP does not correct the travel time of the answer by default, so the clock was 44 ms late over LTE. The build of the component `network_time` switches the correction on.
- The mower asks the modem for the signal once a minute with `AT+CSQ`. The question uses the second CMUX channel, so the internet connection never pauses for it. A person can drive over LTE at the same time.
- Over Wi-Fi, the command `network` ([Mower-Protocol §8.1](Mower-Protocol#81-commands-that-read-the-condition)) answers with the state of each connection ([below](#the-condition-of-the-mower)). The telemetry holds `signal.rssi`.

Results on the real boards on 2026-12-23: the clock was set 0.13 s after the mower was online, and 12 ms behind the time server. During 12 minutes online, the clock was between 21 ms behind and 13 ms ahead of the time server (8 readings, 100 s apart). It gains about 2.4 ms per minute until the next correction. The signal was between -55 and -71 dBm.

### Repair of the internet connection

The log says why the mower is offline. Then the mower repairs the connection by itself. Driving does not wait for the repair, but a drive over Wi-Fi during a repair is not tested yet.

1. The mower waits until the modem has a mobile network, and connects again in the same CMUX session. The modem does not restart.
2. If there is no network for 130 s, or the new connection fails, the modem restarts.
3. If this also fails, the mower tries again after 10 s, 20 s, 40 s and so on, up to 300 s, without an end. Without a mobile network, it waits for this time with the modem on, so it is online soon after the signal is back.

The radio of the modem disturbs the I2C bus of the motor side when the modem joins the mobile network or leaves it, and a failure that is longer than `bus_silence_s` stops the motors ([measurement](https://github.com/rmx-lt/rmx-mower-autopilot/issues/75#issuecomment-7973926404)). So the repair does not do this while a wheel or the blade runs:

- It waits until all motors stand before it switches the modem off. The log says `the repair waits until the motors stand`. To connect again in the same session stays allowed at any time.
- After a restart, the modem starts with its radio off. The mower switches the radio on when all motors stand. So a drive that starts during the restart does not meet the moment when the modem joins the network.

Two cases stay open. A motor that starts in the few seconds after the mower switched the modem or its radio can still stop. The modem can also join the network again by itself, for example after a place without a signal.

The mower notices a lost connection in three ways. The modem ends the connection, the gateway board says that the modem is off, or `app.rmx.lt` does not answer. The mower opens a TCP connection to that host each minute and sends nothing on it. Two tries without an answer mean that the connection carries no data. The estimated cost is 15 to 20 MB per month.

To test the repair, use these commands. The antenna stays connected.

| Command | What it does |
|---|---|
| `internet radio_off` | Switches the radio of the modem off, as a lost signal. It stays off after a restart of the modem |
| `internet radio_on` | Switches it on again. A start of the mower or of the gateway board does the same |
| `internet modem_off` | Switches the modem off with its power key |

Results on the real boards on 2026-12-23, with the motors off:

| Fault | Offline after | Online again |
|---|---|---|
| Radio off for less than 130 s | 4 to 8 s | 10 s after the radio was on again, in the same session of the modem |
| Radio off for 215 s, with a restart of the modem in between | 4 s | 2.4 s after the radio was on again |
| Modem switched off | 10 s | After 60 s more. The mower switched the modem on by itself |
| Open connection without data (a test build pretended it) | About 100 s at most, by the limits in the firmware | After 1.4 s more, in the same session of the modem |
| Gateway board restarted with its reset pin | Not offline | The connection stayed open, and the next check of the host passed |

## Connection to the server

The mower logs in to `mqtt.rmx.lt`, port 8884, with its login certificate. Then the server shows it as online, with its state. The topics and the rules are in [Mower-Protocol §2 to §7](Mower-Protocol#2-version). `status` over USB shows if the server is online, since when, and why not.

- The mower logs in when it has the internet, the time and a login certificate. It accepts only a certificate of the server from Let's Encrypt (the root certificates in `certs/`), for the right name and not ended.
- After a failed or lost login, it waits 2 s, 4 s, 8 s and so on, up to 60 s, and up to 5 minutes after a refused login. The waiting time starts again from 2 s only after a connection of 2 minutes. So two mowers with the same name do not push each other out without a pause. When the internet comes back, or a new certificate is stored, the next login comes at once.
- While a motor runs, the repair of the internet connection can wait ([above](#repair-of-the-internet-connection)). Then the connection to the server waits too, and driving over Wi-Fi goes on.
- A login is refused when the server ends the connection after the mower accepted the certificate of the server. The mower counts a TLS alert and also a TCP reset at that moment, because the broker closes the connection right after its alert, and the reset can hide it.
- The mower reports protocol version 0.7. The server sends commands to each version from 0.5 on. A command that this firmware does not have yet gets `unknown_cmd`.
- The server asks once for the sizes of the mower with `geometry`, and again after a new firmware. The sizes are constants in `geometry_table.c`, and the mower drives with the same values.
- The mower reads `cmd`, `drive`, `fw/chunk`, `fw/res`, `crash/req` and `crash/done`. It answers commands on `cmd/ack` and asks for the parts of a firmware on `fw/req`. The status, the state and these answers go to the server, with the measurements ([below](#the-measurements-for-the-server)) and the [events](#events).
- The server sends the address and the login of the NTRIP server with `ntrip_set`, once for each mower and again after a change ([Mower-Protocol §13](Mower-Protocol#13-corrections-ntrip)). The mower answers `done` only after they are in flash. While a motor runs, it answers `failed`. While an update runs, it answers `busy`. [Mower-Protocol §8](Mower-Protocol#8-autopilot-commands) describes when the server sends them again. The phone cannot set them. What the mower does with them is in [Corrections](#corrections).
- The password of the NTRIP server is in no log, answer or state. It is in the flash without encryption, as the Wi-Fi password is. So a saved copy of the flash holds it.
- `stop` from the server also works in the moments when the mower counts the server as lost. The mower ignores every other command then, and the server sends it again after 5 s.
- The mower ignores a command that the broker kept from an earlier time. Without this rule, such a command would run at each login.
- With less than 113 KB of free memory, the mower does not log in and tries again later ([Memory for new connections](#memory-for-new-connections)).

The tests ran on a computer, with the real server and a real Mosquitto with the access rules of the server: login, refused login, restart of the server and of the broker, lost line, and a second mower with the same name. After a lost line, the server showed the mower as offline after 22 s.

Losses at the same time, on a computer with a delay of 40 ms one way. These are not values of the real mower:

| What | Online again, with the right state |
|---|---|
| The broker restarts and forgets all it kept, while a person drives over Wi-Fi | 2 to 4 s after the restart. The drive had no gap |
| The broker and the server are gone for 15 s, while a person drives over Wi-Fi | 8 to 17 s after the server came back. The drive had no gap |
| The server restarts while the line is lost, and the mode changes meanwhile | 7 to 8 s after the line came back, with the new mode |
| The mower restarts with a command in hand | 1 s after the start. The server shows the command as failed with `mower_restarted`, and the mower does not run it later |

The commands ran in the same way, at first with a copy of the firmware that reported version 0.5. Since the mower reports 0.7, they run without a change. `stop` from the server switched the motors off within 0.25 s while a phone drove. After a pause of 7 s, the server had sent a command twice: it ran once, and both answers were the same. A command of 4096 bytes works, and a longer one gets `bad_request`.

### Driving through the server

The rules are in [Mower-Protocol §9](Mower-Protocol#9-live-driving). The mower drives through the server only when the server supports its protocol version (see above).

- The motors and the blade stop 0.4 s after the last setpoint that arrived. The mode stays `manual`.
- The mower drops a setpoint from the server that is more than 1 s old, that has no time, or that has a time more than 1 s in the future. Without a set clock, it drops all of them. It also does not log in then.
- When the connection to the server is lost, the mower stays in `manual`, and the server stays in control. A phone sends `stop` first and can drive after that.
- The loss of the server changes nothing for a drive over the Wi-Fi of the mower.

The [common set](#the-common-set) ran on a computer with the real server and a real Mosquitto. A relay made the delay of the line, in both directions between the mower and the broker. These are not values of the real mower:

| Line, one way | Motors off after the last setpoint | Stops during a drive of 50 s |
|---|---|---|
| No delay | 428 ms, longest 430 ms | Not measured |
| 40 ms, jitter 20 ms | Not measured | 0 |
| 80 ms, jitter 20 ms for the stop and 40 ms for the drive | 500 ms, longest 525 ms | 0 |
| 80 ms, jitter 40 ms, 1 % of the packets lost | Not measured | 5 |
| 150 ms, jitter 80 ms | Not measured | 0 |

A lost packet holds up the setpoints after it until the sender repeats it. In the relay this took 360 ms more, so the mower stopped for a moment. The measurement on the real mower ([rmx-mower-autopilot#123](https://github.com/rmx-lt/rmx-mower-autopilot/issues/123)) decides if 0.4 s stays.

### The condition of the mower

The commands `status`, `tasks`, `memory` and `network` ([Mower-Protocol §8.1](Mower-Protocol#81-commands-that-read-the-condition)) work over Wi-Fi and through the server, also while the other side drives. What this firmware adds:

- The task `control` measures the load, the tasks, the memory and the temperature every 10 s, also when nobody asks. A question reads the last measurement. So any number of questions costs the motors nothing.
- The first answer after a start holds the load since the start. Each later one holds the load of the last 10 s.
- `count` is the number of all tasks. The list holds the 32 with the least free stack.
- `psram` is 0 in each field, because this firmware does not use the external memory.
- `ntrip` is `null` until [rmx-mower-autopilot#82](https://github.com/rmx-lt/rmx-mower-autopilot/issues/82), because the firmware does not have it yet.
- The mower does not keep these answers for a repeated question, because 64 of them would fill the memory. A question that comes twice gets a new answer.

To read the tasks, ESP-IDF stops the scheduler of both cores while it looks through the unused part of each stack. The estimate is 1 ms, once in 10 s. The motion task works every 20 ms and measures its own time step, so a step that is 1 ms late changes nothing. The log says how long it took (`meter: reading 30 tasks took ... us`), and `longest cycle` in `status` over USB shows the longest step of the motion task. The measurement on the board is a step of [rmx-mower-autopilot#115](https://github.com/rmx-lt/rmx-mower-autopilot/issues/115).

| Cost | The FreeRTOS options for the load | Everything for the four commands, options included |
|---|---|---|
| Flash, from two builds | 3.2 KB | 13 KB |
| Internal memory that is always in use, from two builds | 0.5 KB | 1.2 KB |
| Internal memory from the heap, estimate | 0.4 KB for 30 tasks, and 8 bytes for each queue and mutex | 1.4 KB more, and up to 12 KB for a moment while the mower writes the answer to `tasks` |
| Time, estimate | Less than 0.1 % of a core | 1 ms every 10 s |

### The measurements for the server

The mower sends the list of its measurements (the catalogue, [Mower-Protocol §16](Mower-Protocol#16-metrics)) each time that the link to the server starts, and then the values. The table in `metric_table.c` is the one source for both: the name, the unit, the period, the range and the warning levels. After a change of the table, a host test fails until the revision has a new number, because the server reads the catalogue again only then.

- In `manual` and `fault`, most values come each second. In `idle`, no value comes more often than each 10 s. The signal of LTE and the data use come each minute.
- Not in the catalogue: the current and the power of the battery (not measured), the path (no paths yet), and the external memory (this firmware does not use it). So the server shows its keys `path.point` and `path.points` as missing.
- Over the Wi-Fi of the mower, the telemetry stays the same: 5 times per second, and only the values that a person needs to drive.
- Only the newest message waits. When the line is slow, older values are lost, and the answers to commands go first.
- The range and the warning levels are for this mower: battery 10 to 15 V with a warning below 11.3 V, because the lowest voltage of all tests with full load was 11.34 V.
- `usage.total` counts the IP packets on the mobile connection, without PPP and the multiplexer of the modem. `usage.mqtt` counts whole MQTT packets, without the encryption. A topic that carried nothing since the last message is left out.
- `direct.rssi` is the signal of the device that uses the link, up to 10 s old. The question to the Wi-Fi chip can take 5 s, so it runs in the task of the page with the code. Version 2.13.1 of `esp_hosted` restarts the mower when the chip does not answer this question. `access_point_driver.c` prevents it.

What it costs, measured on a computer with the real server and broker on 2026-12-23, one minute each. The check of the internet connection each minute and the clock add about 0.03 MB per hour (estimate).

| | Up | Down | Together |
|---|---|---|---|
| At rest, per hour | 0.35 MB | 0.08 MB | 0.43 MB, about 310 MB in 30 days without a break |
| A person drives through the server, per hour | 3.8 MB | 5.6 MB | 9.4 MB. Most of it is the 10 setpoints per second |

Driving did not get slower: the motors stop 424 ms after the last setpoint without a delay on the line, and 501 ms with 80 ms in each direction. Before, it was 428 and 500 ms.

The firmware grew from 1,302,112 to 1,310,080 bytes, and the static internal memory from 107,616 to 108,656 bytes. While the mower writes a message, it needs up to 8 KB for a moment.

### Events

The mower keeps each event ([Mower-Protocol §7.3](Mower-Protocol#73-mowernameevent)) until the broker confirms it. When the connection ends between an event and its confirmation, the mower sends the event again. The server drops an event with a start counter and a number that it knows, so it has each event once.

- The events are `boot`, `fault`, `fault_cleared`, `fix_lost`, `fix_regained` and `drive_timeout`. A change of the RTK fix counts after 1 s. The first good fix after a start is no event.
- The events wait in 4 KB of the low-power memory, about 30 events. A restart and a crash do not clear this memory, and a loss of power does. A new firmware can clear it too. When it is full, the oldest events go.
- The mower sends one event at a time, in their order, and only while the server is online. A device on the Wi-Fi of the mower gets only the events of that moment.

### Streams of fast values

`monitor_start` ([Mower-Protocol §15](Mower-Protocol#15-monitor)) works on both connections, in each mode. The task `monitor` takes the samples each 10 ms. It exists only while a stream runs, and it needs 6 KB of memory then. Its priority is below the task that stops the motors.

- All streams together have at most 400 values per second, and at most 16 streams run at a time. More of them get `over_budget`.
- The position has 10 samples per second, and the battery voltage, the wheels and the blade have up to 100. The mower measures the speeds `rounds_per_s` times per second, so at a higher rate some samples repeat the last speed. The data use has up to 10. The other measurements have no stream, because the mower measures them only each second or less often.
- A fast sample of the battery voltage is the average of 8 readings, not of 64. So it moves more than the value in the telemetry.
- When a line is slow, the messages that do not fit are lost. The `index` shows the gap.

The tests ran on a computer. Simulated: with 400 values per second on both connections, the wheels kept their speed for 20 s, and they stopped at most 0.33 s after a last setpoint that was 0.1 s old. A dead line to the server and a phone that does not read did not change that. With the real server and 80 ms delay in each direction: 400 values per second for 30 s without a missing sample, while a person drove. The connection ended near the moment of an event six times, and the server had each event once.

The firmware grew from 1,318,208 to 1,326,128 bytes, and the static internal memory from 108,788 to 109,028 bytes. The low-power memory was free memory before, so the free memory is 4 KB less.

### Logs on the server

The mower sends its log lines to the server ([Mower-Protocol §19.1](Mower-Protocol#191-log-lines)). It sends warnings and errors, and the command `log_level` changes that for a time. All lines still go to USB.

- The newest lines wait in 16 KB of the low-power memory, about 180 lines. A restart and a crash do not clear it. A loss of power does, and a new firmware can.
- When the memory is full, the oldest lines go. `status` over USB shows how many lines wait and how many are lost. The server sees each gap in the numbers.
- The mower sends at most 14 KB of lines per minute, and the next message goes only after the broker confirms the last one.
- A task that writes a line never waits for another one. When two tasks write at the same moment, one of the lines can be lost.

No line may hold a secret. The filter works before a line goes into the memory, and it writes `***` for:

- The values that the firmware tells it (`logbook_secret.h`): the password of the mower's Wi-Fi, and the login of the NTRIP service
- A value after a name such as `password`, `token`, `key` or `user`, and the login in an address
- Private keys, long random text, one-time codes, numbers with 14 digits or more, rows of bytes and IP addresses

It works on one line and cannot know a short secret that has none of these forms. So a new secret must go to `logbook_secret_set` before anything can log it. A secret with less than 4 characters stays in the line, because it would match normal text. So the password of the NTRIP server needs at least 4 characters.

The tests ran on a computer. Simulated: 200 lines per second for 20 s, while a person drove through the server. The wheels kept their speed, and `stop` worked within 0.25 s. With the real server, a warning was there after 1.3 s, and 60 lines from a time without a connection came later, in their order and without a gap.

The firmware grew from 1,326,128 to 1,331,920 bytes, and the static internal memory from 109,028 to 109,772 bytes. The low-power memory was free memory before, so the free memory is 16 KB less.

### Crash reports

When the firmware crashes, the motor outputs go off first. Then ESP-IDF writes a crash report (a core dump) to the partition `coredump`, and the board restarts. The report holds the registers and the stacks of all tasks, and no other memory. The server fetches it in parts ([Mower-Protocol §19.3](Mower-Protocol#193-crash-report)).

- The mower deletes the report only after the server says that it has all of it, and only while nobody drives. Nobody can start to drive in this moment.
- A newer crash replaces the report, also when the server does not have it yet.
- At the start, the mower deletes a damaged report and logs an error.
- ESP-IDF writes the report on a stack of its own, so a crash because of a full stack also leaves one.

To read a report:

1. Download it from the page of the mower in the app.
2. Find the ELF file (the build result with the names of the functions) of the firmware that crashed. The report names the start of its SHA-256. A new build of the same code can have another one, so keep the ELF file of each firmware that you flash.
3. In a terminal of ESP-IDF, run `python tools/crash_report.py <report> build/rmx_mower_autopilot.elf`. When names of tasks are missing, run it again, because the first start of GDB can be too slow.

Do not publish a report or this text, because the stacks can hold secrets.

To make a crash for a test, type `crash` over USB. No other connection has this command. The mower refuses it while a motor runs, a test runs or somebody drives.

The tests ran on a computer. With the real server and a cut line in the middle, a report of 40 KB arrived whole, and the mower deleted it only after that. In a simulated ESP32-C3, two real crashes gave reports that name the function that crashed. The time that a report needs on the board is not measured yet.

The firmware grew from 1,331,920 to 1,344,704 bytes, and the static internal memory from 109,772 to 113,816 bytes. Of these, 1.9 KB are the stack for the report.

### How a command is handled

Every connection gives its commands to `control`, and only carries the messages. The table in `control_message` says for each command who can send it, in which modes, and if the sender must be in control. To add a command, add a line to that table and its work in `control_task`. To add a connection, add its name to `control_side_t` and to the texts of the state. No command changes. A host test sends the same list of commands over Wi-Fi and through the server, and compares each answer and each mode. The order of the errors is the one of [Mower-Protocol §5.1](Mower-Protocol#51-the-same-commands-on-every-connection).

## Update through the server

The command `ota` ([Mower-Protocol §6](Mower-Protocol#6-firmware-update)) replaces the firmware without USB.

1. The mower stops the motors and waits until the three shafts stand. From now until the end of the update, no motor can start: all commands except `stop` and `network` get `busy`, also from the phone and over USB.
2. It downloads the file in parts of 4096 bytes into the firmware place that does not run. After a loss of the connection, it goes on at the same part. After 5 minutes without a connection, the update ends. After the error `internal` of the server, it asks for the part again, because a server that shuts down sends this error.
3. It checks the project, the version, the size and the SHA-256 of the file. Then ESP-IDF checks the image: the chip and the SHA-256 that the build puts at its end.
4. It restarts into the new version. The new version is on trial until it is logged in, the server is online, and the broker accepted all its topics.
5. If the new version does not reach the server within 5 minutes, or restarts before that, the old version starts again. It then sends `rolled_back`.

`stop` cancels the update before the restart. Below -105 dBm, the mower refuses it with `low_signal`. The battery is never a reason to refuse it. After a cancel, a failure or a loss of power, the old version runs, because the other place gets selected only after all checks.

The way back is a function of the bootloader (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`), and an update does not replace the bootloader. So each board needs one flash over USB before its first update, with a firmware that has no signature check.

The firmware has no signature, because who controls the server can drive the mower anyway ([decision](https://github.com/rmx-lt/rmx-mower-autopilot/issues/164)). Never switch on the hardware Secure Boot (`CONFIG_SECURE_BOOT`). It burns eFuses, and nobody can undo that.

`test_update` runs the update on the simulated mower against a server that the test plays. On 2026-12-23, the update code ran as a Linux program with the real esp-mqtt, a real Mosquitto and the real server code: a good update of 1.3 MB, a restart of the server and 45 s without a line in the middle, and a version that cannot connect and goes back after 5 minutes.

On 2026-12-23, `tools/flash.py` also flashed the real mower over USB, and then updated it over LTE with the live server. The signal was -57 dBm. No motor ran, and all outputs were 0 before and after. The way back to the old version did not run on the real mower.

| Step | Time |
|---|---|
| Flash over USB: write the image | 19 s |
| Flash over USB: whole command, with a build of all files | 94 s, and 51 s more until the mower is online on the server |
| Update over LTE: download of 1,373,952 bytes | 206 s, which is 6.7 KB per second |
| Update over LTE: from the last part until the new version is online | 52 s. The server showed the mower as offline for 29 s of it |
| Update over LTE: whole command, with the build and the upload | 5 min 15 s |

## Publish a version

A merge to `production` builds the firmware and makes the GitHub release `v<version>` with the image and the ELF file. The server reads the releases by itself and puts the new version into the list of the app ([Server-App](Server-App)). It needs no secret and no setup.

1. In a PR to `development`, put a new version into the file `VERSION`, for example `0.2.0`.
2. Merge `development` into `production`. The check `new-version` of this PR fails if the version is published already. A PR that changes only the wiki does not need a new version.
3. The workflow [`publish.yml`](https://github.com/rmx-lt/rmx-mower-autopilot/blob/development/.github/workflows/publish.yml) runs. Crash reports need the ELF file of the release.

The builds of `tools/flash.py` start with `dev-`, and the test builds of CI have the name that git gives them, for example `53092c6`. So they never look like a published version.

If the workflow fails, its last line says why. "Re-run failed jobs" is always safe: the release is a draft until both files are in it, and a new run replaces the draft. After `published already`, put a new version into `VERSION`.

## Check the GNSS module

`tools/gnss_check` is a small test program. It connects the USB port to the GNSS module: each line that you type goes to the module, and everything that the module sends is printed. Use it when the mower has no position, to find a wrong wire. The wiring is on [Mower-Hardware](Mower-Hardware#gnss-module).

1. Build and flash it: `idf.py -C tools/gnss_check -p COM5 flash`. The settings of the mower stay on the board. The motors stay off.
2. Run `python tools/mower_test.py COM5 LOG GNGGA ONCE`.
3. Read the answer. A line that starts with `$GNGGA` means that both wires work. The sixth value after `$GNGGA` is the quality: 0 is no position, 1 is a position without corrections.
4. Flash the mower firmware again: `python tools/flash.py --usb`.

If there is no answer, check TX and RX, then the supply, then the baud rate. The other commands are in the [hub](https://github.com/jRmx0/esp-knowledge/blob/main/modules/wtrtk-980.md#commands-for-the-position). The answers contain the place of the mower and the serial number of the module, so do not publish them.

## Settings

`settings` lists all values with their limits. `set <name> <value>` changes one. It works at once, only while no run is active, and stays after a restart.

| Setting | Start value | Meaning |
|---|---|---|
| `wheel_ratio` | 66 | Encoder turns for one wheel turn. Measured on the right wheel on 2026-12-16: 1833.39 encoder turns for 27.77 wheel turns. Then 116 wheel turns at 60 % duty (77 encoder turns per second) ended at the same spot. Both wheel motors are the same type (Bosch 0 390 241 509) |
| `full_left`, `full_right` | 98, 140 | Encoder turns per second at 100 % duty, forward. From `benchmark` on 2026-12-16, without load |
| `back_left`, `back_right` | 120, 107 | The same backward. Each wheel motor is faster in one direction |
| `full_blade`, `dead_blade` | 54, 5 % | The same two values for the blade in both directions, from `benchmark_blade` on 2026-12-16 |
| `dead_left`, `dead_right` | 5 %, 8 % | Duty at which the motor starts to turn, from the bench test of 2026-12-16 |
| `kp`, `ki` | 0.3, 1.5 | Gains of the speed control of the wheels |
| `blade_kp`, `blade_ki` | 3, 5 | Gains of the speed control of the blade. It is heavy: after a change of the duty, it needs 0.6 s for 63 % of the new speed |
| `wheel_ramp`, `blade_ramp` | 150, 100 %/s | How fast the duty changes. A stop or a fault does not use the ramp |
| `stall_duty`, `stall_time` | 30 %, 0.7 s | A shaft that does not turn at this duty for this time is a stall |
| `battery_scale` | 5 | Battery voltage for 1 V at the sensor pin. Correct it with a multimeter and the voltage of `status`, with the motors off: new value = old value × multimeter ÷ `status` |
| `long_run` | 60 s | Time of the sequence `long` |
| `limit_max`, `limit_manual`, `limit_transit`, `limit_edge`, `limit_fill` | 1.0, 0.8, 0.8, 0.3, 0.5 m/s | The speed limits of Mower-Protocol §7.1, 0 for no limit. Only the first two have an effect now. The tests over USB do not use them |
| `bus_khz` | 100 | I2C speed, used when the bus opens. 100 to 400. Below 100, the two readings of an encoder can be too far apart for a speed |
| `bus_silence_s` | 1 s | How long the motors run on while the I2C bus is silent, 0 to 1 s. With 0, five failed rounds in a row are a fault |
| `rounds_per_s` | 50 | How often the motion task reads the encoders and sets the motors, 20 to 100 times per second |

A value that was changed with `set` stays after an update of the firmware. So a mower with a changed `bus_khz` needs `set bus_khz 100` and a restart. A stored value outside the limits does not stop the start: the firmware uses the start value and leaves the stored one in the flash until the next `set`.

## How it behaves

- The motion task works in rounds, 50 times per second. In each round it reads the left, the right and the blade encoder, reads all three again, and then sets the motors. This keeps the traffic on the I2C bus low.
- The speed of a shaft comes only from the two readings of one round and the time between them. At 100 kHz they are 2.3 ms apart by calculation. Up to 3.33 ms, the speed is certain up to 150 turns per second. Readings that are further apart count as a failed reading.
- The counted turns use the measured speed to find the whole turns between two rounds. They have no effect on the speed.
- A round at 100 kHz takes 7.3 ms, and 4.7 ms with the motors off. This is calculated with 0.05 ms for the driver at each transfer.
- `longest round` in `status` shows the longest time that a round took since the last `stop`. `longest cycle` shows the longest time from the start of one round to the next. To measure the readings alone, wait until the motors are off, type `stop`, and then `status`. If this round takes more than 6.6 ms, the two readings of an encoder are too far apart.
- A stop acts in the next round, at most 25 ms later by calculation.
- After a failed reading, the last speeds stay. What happens to the motors then is in [A silent I2C bus](#a-silent-i2c-bus).
- The blade holds its speed with its encoder. Under load the duty grows, up to 100 %. When that is not enough, the blade runs as fast as it can, and there is no fault. A blade that gets power and does not turn is still a fault.
- The duty of the blade never rises faster than `blade_ramp`, also while the speed control works.
- The PWM frequency of the motors is 1017 Hz. The benchmark and the dead-band values of 2026-12-16 were measured at 200 Hz.
- The outputs go off when no command came for 0.5 s, when the I2C bus is silent for `bus_silence_s`, on a stall, and 0.1 s after the motion task stops working. This also holds while the bus is silent.
- After a fault, the next `run` clears it. No motor starts by itself.
- The voltage in the telemetry (`battery.v`) and in `status` is an average over about 1 s. The test record keeps each reading.
- The battery level comes from the voltage after 60 s without motors, with these points: 11.8 V = 0 %, 12.0 V = 25 %, 12.2 V = 50 %, 12.4 V = 75 %, 13.0 V = 100 %. The charger of the mower ends at 13.0 V. A drop under load does not change it. After a start, or when the battery was disconnected, the first level comes after 2 s.

Speed of the blade, measured on 2026-12-17 on the lifted mower with `blade_speed`, at 12.3 to 12.5 V:

| Selected | Within 5 % after | From 3 s on | Duty |
|---|---|---|---|
| 1000 RPM, from standstill | 2.1 s, highest 1083 RPM | 989 to 1021 RPM | 32 % |
| 2000 RPM, from 1000 | 0.7 s | 1982 to 2024 RPM | 61 % |
| 2800 RPM, from 2000 | 0.6 s | 2786 to 2827 RPM | 85 % |
| 1000 RPM, from 2800 | 2.2 s, lowest 920 RPM | 972 to 1010 RPM | 32 % |

With both wheels at full power and 3000 RPM selected, the blade ran at 2982 RPM at 11.6 V. Grass as a load is not measured yet.

### A silent I2C bus

A short failure of the I2C bus does not stop the drive. The silence begins with the first failed round and ends with the first good one.

| While the bus is silent | What happens |
|---|---|
| The person keeps driving | The motors run on with their last power for up to `bus_silence_s`. Then they go off with a fault |
| Joystick released, stop, or blade switched off | All motors go off at once, wheels and blade. This works without I2C |
| Only the blade runs, joystick at rest | The blade runs on |
| Joystick moved | No effect until the bus answers |
| The bus answers, and the motors stayed on | The drive goes on without a jerk |
| The bus answers, and the motors went off or the PWM board restarted | The motors start with the ramp, without a fault, if the person still drives |

The mower looks at the commands every 5 ms in this time. It tries the bus every 5 ms in the first 100 ms, and then once per round. The ramp, the speed control and the stall check stand still.

The motors stay on only while the values in the PWM board are certain. In these cases they go off before the time is over, and start again with the ramp:

- A motor command broke off after the PWM board could take a value. The same command goes out again at once. If this works, the outputs were off for about 3 ms (simulated), and there is no ramp.
- A message ran into its time limit of 10 ms. The driver of ESP-IDF can then send clock pulses by itself.
- SDA or SCL is low. The outputs go off, and then nine clock pulses free the bus.
- The PWM board lost its settings.

The firmware sends no message while a wire is low, and it opens the driver again after each failed message. Without this, ESP-IDF v6.1 sends clock pulses before the next message, and a PWM board in the middle of a byte can read them as full power.

Simulated, from the command to the outputs off:

| Bus | `stop` | Joystick released or blade switched off |
|---|---|---|
| Works | 20 ms | Uses the ramp |
| Nobody answers, or one encoder is gone | 16 ms | 18 ms |
| Each message runs into its time limit | 16 ms | 26 ms: the first silent message takes 10 ms |

#### Records of the failures

Each failure gives two warnings in the log, at most ten times per minute. They also reach the server.

```
bus: failure 24: right, read, ESP_ERR_INVALID_RESPONSE, 0.53 ms, SDA 1, SCL 1. hub kept 0x80, PWM kept 0x20. ms to answer: hub 0.3, PWM 0.9, left 1.7, right never, blade 3.3
bus: failure 24: gave up after 998.4 ms, motors off after 998.4 ms. before: motors 42 39 62 %, change 0 %, 12.03 V, LTE online for 360 s, -71 dBm
```

- The first line begins with the first failed message: the part, read or write, the error, how long the message took, and the two wires right after it. `hub, write` is the selection of a channel. `ESP_ERR_NOT_ALLOWED` comes from the command `silence`. `ESP_ERR_INVALID_STATE` with 0 ms means that a wire was low before the message.
- `kept`, `RESTARTED`, `unclear` or `silent` tells the state of the hub and of the PWM board, with the value of the register. It is read before the firmware writes to the bus again. A hub that shows `kept 0x00` answered together with a PWM board that restarted.
- `ms to answer` is the time until each part answered again.
- `change` is the largest change of the power of one motor in the 0.2 s before. An LTE connection that is offline for some seconds is in the middle of a new connection.

| Hub | PWM board | Most likely |
|---|---|---|
| `RESTARTED` | `RESTARTED` | The 3.3 V supply of the motor side drops |
| `RESTARTED` | `kept` | The hub alone: its RST pin or its supply contact |
| `kept` | `RESTARTED` | The supply contact of the PWM board |
| `kept` | `kept` | The contact of SDA or SCL, noise, or a drop that is too small to restart a part |

One more warning comes per minute, if a motor ran or a message failed in that minute:

```
bus: minute, messages/failed: hub 18000/2, PWM 3000/0, left 6000/1, right 6000/0, blade 6000/0. too far apart 0, failures 3, 0 without a record
```

If one encoder has most of the failed messages, look at its cable, its connector and its hub channel. If all parts have similar numbers, look at the hub, the 3.3 V supply and the wires between the board and the hub. `too far apart` counts pairs of readings that came too late for a speed. That is no failure of the bus.

Measured on 2026-12-27 on the lifted mower, wheels at 0.3 m/s, blade off, with the command `silence`: after 0.5 s of silence the wheels ran on and the test passed. A `stop` 0.3 s into the silence switched the motors off within about 30 ms. In a silence of 2 s, the motors went off after 1.0 s with the fault. A round with the motors off took 4.7 ms, as before.

## Related pages

- [Mower-Hardware](Mower-Hardware): the two boards and the bridge link between them
- [Mower-Gateway](Mower-Gateway): the modem bridge firmware on the T-SIM7600 board

## Work

The [Blade of Grass project board](https://github.com/orgs/rmx-lt/projects/1).
