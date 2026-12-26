# Brief

## Purpose

The autopilot firmware runs on the mower's ESP32-P4 board. This first version proves on the mower that driving, the blade, the encoders and the battery measurement work, and measures what the mower can do at full power. A person starts test sequences over USB or with a button, and reads the results from a log. The mower also has its own Wi-Fi network, over which a phone or a laptop controls it without the server. It reads its position from a GNSS module. It opens an internet connection over the LTE modem. It gets its certificates from the server after a person approved a one-time code. It logs in to the server, reports its state there and takes commands from it. It replaces its own firmware with a version from the server. Later epics add driving and measurements over the server.

## Scenarios

### SC-01 Self-test on the bench

1. The person lifts the wheels off the ground and connects USB.
2. The person types `run selftest`.
3. The firmware checks the parts on the I2C bus and the battery voltage, and then moves each motor for a short time in both directions.
4. The firmware prints pass or fail for each item.

### SC-02 Full-power sequence over USB

1. The person types `run <sequence>`.
2. The firmware runs the steps, prints the live values, and records duty cycle, speed, encoder turns and battery voltage.
3. The firmware prints the result of each step and saves the record.
4. The person types `log` and saves the record on the computer.

### SC-03 Driving on the ground without USB

1. The person selects the sequence for the button over USB and disconnects USB.
2. The person puts the mower on the ground and presses the button.
3. The firmware waits 5 seconds and runs the sequence.
4. The person connects USB again and reads the saved record.

### SC-04 Stop

1. A sequence runs.
2. The person types `stop`, or presses the button.
3. The motors stop at once.

### SC-05 A shaft is blocked

1. A motor gets power, but its shaft does not turn.
2. The firmware stops all motors and reports which shaft is blocked.

### SC-06 The I2C bus or the firmware fails

1. The firmware cannot reach the encoders or the PWM board while the mower drives.
2. The motors run on with their last power for up to 1 s. If the person releases the joystick, switches the blade off or stops, all motors go off at once.
3. If the bus answers within this time, the drive goes on. If the motors went off in between, they start with the ramp when the person still drives.
4. If the bus stays silent, the motor outputs go off with a fault. When the bus answers again, the firmware is ready for a new command. No motor starts by itself.
5. If the firmware stops to run, the motor outputs go off, also while the bus is silent.

### SC-07 Tuning

1. The person types `set <name> <value>`, for example the wheel diameter or a gain.
2. The firmware uses the value at once and keeps it across a restart.

### SC-08 Joining the mower's Wi-Fi

1. The person types `wifi <password>` over USB once, and restarts the mower.
2. The mower opens its Wi-Fi network.
3. The person joins the network with the password and gets an address from the mower.
4. If no password is stored, or the Wi-Fi chip does not answer, there is no network. Everything else works.

### SC-09 Driving over Wi-Fi

1. The phone opens the link and gets the state of the mower.
2. The phone starts the manual mode and sends the wanted speed and turn rate about 10 times per second.
3. The phone switches the blade on with a speed, changes the speed while the blade runs, and switches it off.
4. The phone shows the wheel speeds, the blade and the battery while the mower drives.

### SC-10 The phone is gone

1. The Wi-Fi ends while the mower drives.
2. The wheels and the blade stop after 0.4 s.
3. After 5 s the mower is idle again. The phone connects again and starts the manual mode.

### SC-11 Two sides want control

1. A test over USB runs, or the server controls the mower.
2. The phone asks for the manual mode and gets an error.
3. The phone sends `stop`. The mower stops, whoever was in control.

### SC-12 The first certificate

1. The person joins the Wi-Fi network of a new mower and opens `http://192.168.4.1`. The page shows that the mower waits for the internet, and then a code with a link to the app.
2. The person opens the link, logs in, chooses the name of the mower and approves the code.
3. The mower collects its certificates, checks them and stores them. The page shows the name.
4. The phone opens the encrypted link. No restart is necessary.

### SC-13 The certificate is renewed

1. The phone sees in the state when the certificate of the mower ends, and the server has a newer one.
2. The phone sends the new one over the link while the mower is idle.
3. The mower checks it, stores it, and uses it from the next connection. The open link stays open.

### SC-20 Position

1. The mower starts and tells the GNSS module to send its measurements.
2. The person types `status` and sees the quality of the position, the satellites, the accuracy, the speed and the direction. `status` does not show the place, because people copy it into public issues.
3. The mower stands still. The direction is unknown.
4. The person types `position` and also sees the latitude, the longitude and the height.
5. The phone opens the link and gets the same values with the wheel speeds, 5 times per second.

### SC-21 No satellites, or no module

1. The antenna is covered or not connected. The quality becomes `none`, and the position is unknown.
2. The module sends nothing. After 1 s the position is unknown, and never the last one that was known.
3. The mower tells the module again and again to send. When it answers, the position comes back without help. Everything else works during all of this.
4. `status` and the log say that the module does not answer. In the telemetry, the quality and the satellites are `null`. With an antenna without satellites they are `none` and a number.

### SC-14 The modem over the gateway board

1. The mower starts and asks the gateway board for its firmware version and for the state of the modem.
2. The person types `status` and sees both.
3. The person types `modem`. The mower switches the modem on if it is off, asks it for an answer, sends a long file to it and reads it back.
4. The mower prints pass or fail, and never a text of the modem.
5. A phone can drive the mower during all of this.

### SC-15 The gateway board is missing, old or restarts

1. The gateway board does not answer, or its firmware does not know the version question.
2. The version is unknown. Everything else works.
3. When the gateway board starts again, the mower asks again, and the link works without help.

### SC-16 The mower goes online

1. The mower starts. Its Wi-Fi network opens at once, and a phone can drive.
2. Meanwhile the mower switches the modem off and on again, because the modem can still be in a session from before the start.
3. The mower opens the internet connection, finds a public host by its name and reaches it.
4. The person types `status` and sees that the mower is online.

### SC-17 The modem test while the mower is online

1. The person types `modem`.
2. The mower ends the internet connection and runs the test.
3. After the test, the mower restarts the modem and goes online again.

### SC-18 The mobile network is gone

1. The signal is lost, or the connection looks open and carries no data. The mower notices it and is offline. A phone can still drive.
2. The mower waits for the network and connects again without a restart of the modem.
3. If this does not work, the mower restarts the modem. It tries again without an end, with growing waiting times.
4. While a motor runs, the mower does not restart the modem. The restart waits until all motors stand.

### SC-19 The modem or the gateway board fails

1. The modem switches off. The mower notices it, switches the modem on and goes online again.
2. The gateway board restarts. The modem keeps running and the connection stays open.

### SC-22 A person tests the repair

1. The person types `internet radio_off`, `internet radio_on` or `internet modem_off`.
2. The log shows when the mower is offline, and when it is online again.

### SC-23 Is the mower online

1. The person types `status`, or the phone sends the command `network`.
2. The answer says if the mower is online, since when, why not, and how strong the signal is. A person can drive over the internet during the question for the signal.
3. The clock of the mower is set from the internet. From then on, the messages to the phone hold the time, and a command that is too old is refused.

### SC-24 The code is not approved, or an answer is lost

1. The code ends after 15 minutes. While the page is open, a new one comes by itself. While the page is closed, the mower does not ask again.
2. The internet connection ends while a code is valid. The page keeps the code and says that there is no internet. The mower goes on when the internet is back.
3. An answer of the server is lost. The mower asks again, and the person does not approve twice.

### SC-25 The certificates are not usable

1. The server gives a certificate with a wrong key or name, or one that ended.
2. The mower stores nothing, and the page shows what failed. The old certificates stay.
3. The person opens the page again, and a new try starts.

### SC-26 The mower needs new certificates

1. A certificate ended, or the server refused the login certificate three times in a row.
2. The person opens the page, gets a code and approves it, as in SC-12.
3. The mower drives at that moment. It stores the new certificates only after it stands and nobody controls it.

### SC-27 The server sees the mower

1. The mower is online, knows the time and has its login certificate. It logs in to the server.
2. The server sees the mower as online, with its firmware version and its state. Each change of the state goes to the server.
3. The power of the mower ends. The server sees it as offline within 30 s.

### SC-28 The server or the line is gone

1. The server restarts. When it is back, the mower sends its state again, also after a break of a few milliseconds.
2. The line is gone. The mower logs in again without help, with growing waiting times. After 10 s the link counts as lost.
3. A person drives the mower over its Wi-Fi during all of this, and notices nothing.

### SC-29 The server refuses the login

1. The server ends the connection after the mower accepted its certificate. The mower tries again after growing waiting times.
2. After three refusals in a row, the mower also wants new certificates, as in SC-26.
3. New certificates are stored. The mower logs in with them at once, without a restart.

### SC-30 Two mowers with the same name

1. A second mower logs in with a certificate for the same name. The server ends the connection of the first one.
2. Each of them waits longer after each short connection, up to 60 s.

### SC-63 The connection to the server is lost while two phones are there

1. Two phones are on the Wi-Fi link: one drives, and the old connection of the other one did not end yet.
2. The connection to the server is lost. The mower logs in again, and the drive goes on.
3. A third phone comes before the login is done. The mower refuses it, and the phone tries again.

### SC-31 A command from the server

1. The server sends `stop` while a person drives over the Wi-Fi of the mower. The mower stops and answers `done`.
2. The server sends a command that the mower does not know. The mower answers `unknown_cmd` and changes nothing.
3. The answer is lost. The server sends the same command again, and the mower sends the same answer without a second run.

### SC-32 A restart from far away

1. The mower has a fault that stays. A person sends `restart` from the app or from the phone.
2. The mower answers, waits one second, and restarts.
3. A person who drives gets `wrong_mode` for `restart`. The other side gets `not_in_control`.

### SC-33 The same test for each connection

1. A person starts the set of driving tests on a laptop, for one connection. The motors can be without power.
2. The laptop sends right and wrong commands and setpoints over this connection, and reads the motor outputs over USB.
3. The laptop shows for each step if it passed, and how long the mower needs to stop after the last setpoint.

### SC-34 A person drives through the server

1. A person starts the manual mode in the app, far away from the mower, and steers. The setpoints come about 10 times per second.
2. The line gets worse. Late setpoints are dropped, and the motors and the blade stop 0.4 s after the last good one.
3. The line ends. The mower stays in the mode `manual`, and it moves again only with new setpoints.
4. Meanwhile, a phone on the Wi-Fi of the mower can stop it, and can start to drive after that.

### SC-35 A person asks how the mower is

1. A person far away sends `status`, `tasks`, `memory` or `network` while another person drives over the Wi-Fi of the mower.
2. The mower answers from its last measurement. The drive goes on without a change.
3. A part does not answer, for example the GNSS module. `status` shows this part as `false`, and the other values stay.

### SC-36 The app shows what the mower measures

1. The mower goes online. The app shows the name, the unit and the range of each measurement, without a change of the app.
2. The mower stands. A new value of each measurement comes each 10 s, and the signal and the data use come each minute.
3. A person drives. The position, the speeds, the battery voltage and the blade come each second. The steering is not slower than without them.
4. The line is lost for some seconds. The values of this time are missing, and the newest ones come at once after it.

### SC-37 The mower turns on the spot

1. The mower starts. The map shows its place without a direction.
2. The mower drives one metre. The map shows where its front points.
3. The mower turns on the spot, and then stands. The front on the map turns with the mower, and the place stays.
4. The app draws the mower to scale, with the sizes that the mower told.

### SC-38 Something happens while the line is gone

1. A wheel is blocked while the mower has no internet. The mower stops, and its state is `fault`.
2. The internet comes back. The app shows the fault once, with the time when it happened.
3. The firmware crashes and starts again. The app shows the start with its reason, and also what the mower could not send before.

### SC-39 A person watches a value

1. A person opens the chart of the battery voltage in the app. The mower sends 100 values per second.
2. A second person drives over the Wi-Fi of the mower. The steering and the stop are as fast as before.
3. The first person closes the chart, or loses the connection. The stream ends without help.

### SC-40 A developer looks for the reason of a problem

1. The GNSS module does not answer. Some seconds later, the developer reads the warning on the server, with its time.
2. The mower loses the internet for an hour. After that, the lines of this hour arrive. Where lines were lost, the server shows a gap.
3. The developer asks for more lines for ten minutes. After that, only warnings and errors come again.
4. A part of the program writes the Wi-Fi password into its log by mistake. The server gets the line without it.

### SC-41 The firmware crashes

1. The firmware crashes while a person drives. The motors stop at once. The board writes a crash report and starts again.
2. The mower is on the server again. The server fetches the report in parts. The line breaks in the middle, and later the server goes on where it stopped.
3. The server has the whole report, and only then the mower deletes its copy.
4. A developer reads which function crashed.

### SC-50 The mower gets the login of the caster

1. The mower logs in to the server for the first time. The server sends the address and the login of the NTRIP caster.
2. The mower stores them and answers `done`. After a restart they are still there.
3. A motor runs when they come. The mower answers `failed`, and the server sends them again later.
4. The server has no caster any more. It sends `ntrip_clear`, and the mower forgets them.

### SC-51 The position gets corrections

1. The mower starts and goes online. The GNSS module finds its place, and the mower connects to the NTRIP caster.
2. The corrections go to the module. The position goes from `single` to `rtk_float`, and then to `rtk_fixed`.
3. The mobile network is gone for one minute. The mower connects again when the internet is back. Nobody has to do anything.
4. A person drives all the time. The steering is not slower than without corrections.

### SC-52 The login of the caster is wrong

1. The caster refuses the login. The mower says so over USB and in the answer to `network`, without the login.
2. The mower waits 10 minutes before it tries again, and then longer.
3. The server sends the right login. The mower uses it at once.

### SC-53 The GNSS module restarts while corrections arrive

1. The module forgets what to send. It says that it started, and the mower tells it again at once. When this message is lost, the mower does it after 3 s without a message.
2. The commands go between two corrections, never inside one.

### SC-60 A new firmware version

1. A person starts the update in the app. The mower stops the motors and the blade, and waits until they stand.
2. The mower downloads the new version from the server in parts, checks it, and restarts into it.
3. The new version reaches the server and confirms itself. The app shows the new version and the one before.

### SC-61 The new version does not work

1. The new version crashes, or it does not reach the server within 5 minutes.
2. The old version starts again and tells the server that the update failed.

### SC-62 The update does not come to its end

1. The connection is lost for a short time. The download waits and goes on where it was.
2. The person sends `stop`, the connection stays away, or the file is damaged or not the wanted version.
3. The old version keeps running, and the server gets the reason. The mower can drive again.

## Out of scope

- The rest of the server link: epic https://github.com/rmx-lt/rmx-mower-autopilot/issues/16.
- Paths: https://github.com/rmx-lt/rmx-mower-autopilot/issues/12.
- The driving page for the phone: it is part of the app, https://github.com/rmx-lt/rmx-server-app/issues/199. The mower serves only the page with the one-time code.
- Battery current: no ADC board at hand, https://github.com/rmx-lt/rmx-mower-autopilot/issues/41.

## Glossary

| Term | Meaning |
|---|---|
| Duty | The share of the battery voltage that a motor gets, from -100 % to 100 %. Negative is backward |
| Encoder turn | One turn of a motor shaft, where the encoder sits. A wheel turns slower, through its gearbox |
| Sequence | A fixed list of steps. Each step sets the motors for a given time |
| At rest | All motors are off, and the battery voltage had time to settle |
| Login certificate | What the mower shows to the server to log in. Its key never leaves the mower |
| One-time code | Eight letters that a person approves in the app, so that the server gives the mower its certificates |
