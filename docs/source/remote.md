# Remote control

Remote control has two parts:

* **Transport** - the connection used to reach the receiver.
* **Protocol** - the set of commands or button events carried over that connection.

The receiver currently supports three transports: **USB Serial**, **TCP over Wi-Fi**, and **Bluetooth Low Energy**. Available protocols are **Ad hoc**, **Kenwood TS-2000 CAT**, **FM-DX**, and **Bluetooth HID**.

While [Time Signals](manual.md#time-signals) is open, commands are refused and reports pause. Ad hoc answers `Error: Time Signals is open`, CAT answers `?;`, and FM-DX does not answer. Bluetooth HID and the ad hoc commands for the encoder and screenshots still work.

## Transports

### USB Serial

Enable `Settings -> USB Port -> Ad hoc` to use USB Serial with the ad hoc protocol.

Use [PuTTY](https://www.chiark.greenend.org.uk/~sgtatham/putty/latest.html) or Picocom to connect to the serial port. Alternatively, open the following web terminal in Chrome, Edge, or Firefox: <https://www.serialterminal.com/>.
[ESP32 documentation](https://docs.espressif.com/projects/esp-idf/en/v5.0/esp32/get-started/establish-serial-connection.html#verify-serial-connection) notes that the default serial settings are 115200 8N1, though 9600 8N1 may be a bit more reliable.

For CAT software, select `Settings -> USB Port -> CAT TS-2000` and choose **Kenwood TS-2000** in the application. Use receive-only operation with split and CAT PTT disabled.

### TCP over Wi-Fi

Enable `Settings -> TCP Port -> Ad hoc` and select `AP Only`, `AP+Connect`, or `Connect` under `Settings -> Wi-Fi`. TCP Port defaults to `Off`, and its setting is saved across restarts. Enabling TCP does not enable Wi-Fi automatically; `Off` and `Sync Only` Wi-Fi modes do not provide a persistent connection.

For Kenwood TS-2000 CAT, select `Settings -> TCP Port -> CAT TS-2000` instead. Both protocols use TCP port **60000**.

Connect to `ats-mini.local` (or the receiver’s configured mDNS name or IP address) on TCP port **60000**. On Linux or macOS, use [socat](https://www.dest-unreach.org/socat/):

```shell
socat -,rawer,escape=0x1d TCP4:ats-mini.local:60000
```

Keystrokes are sent immediately, without pressing Enter. Press **Ctrl+]** to exit.

In PuTTY, use the **Raw** connection type with the same host and port, and set **Terminal -> Local line editing -> Force off** to send each keystroke immediately.

Switching TCP Port to Off, stopping Wi-Fi, or entering CPU Sleep closes the connection. After Wi-Fi resumes, reconnect to the receiver. Ad hoc and CAT TCP control have no authentication. FM-DX uses password authentication as described below. TCP control is unencrypted and intended for trusted networks.

### Bluetooth LE

Enable `Settings -> Bluetooth` to use Bluetooth LE in one of these modes:

* **Ad hoc** - uses the same remote-control protocol as USB Serial, but over BLE.
* **CAT TS-2000** - uses Kenwood TS-2000 CAT over the same BLE serial service as Ad hoc.
* **FM-DX** - controls the receiver and reports signal strength and RDS over BLE serial.
* **HID** - lets the receiver connect to supported Bluetooth remotes and keyboards.
* **Unpair All** - clears all saved Bluetooth bonds, then switches Bluetooth to Off.

Bluetooth support is experimental and may be unstable.

#### Local serial port over BLE

If you prefer using a normal local serial port, you can bridge the receiver's BLE Ad hoc or CAT TS-2000 mode to one with the [ble-serial](https://github.com/Jakeler/ble-serial/) utility.

First install `uv` <https://docs.astral.sh/uv/getting-started/installation/>

The following example commands are primarily for **Linux** and **macOS**:

1. Enable `Settings -> Bluetooth -> Ad hoc` or `CAT TS-2000` on the receiver.
2. Scan for the receiver over BLE:

```shell
uv tool run --from ble-serial ble-scan -s 6E400001-B5A3-F393-E0A9-E50E24DCCA9E
```

Example output with the default receiver name (`ATS-Mini`). A renamed receiver appears under its configured name.

```text
Started general BLE scan

XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX (rssi=-69): ATS-Mini

Finished general BLE scan
```

3. Start the bridge and replace the device id with the one from your scan result:

```shell
uv tool run --from ble-serial ble-serial -d XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX
```

This creates a local serial port at `/tmp/ttyBLE`.

4. Open it with your terminal program:

```shell
picocom /tmp/ttyBLE -b115200
```

You can then use the same ad hoc commands documented below, but through the BLE-backed local serial port instead of USB serial.

On Windows this usually takes a few extra steps to expose the BLE link as a usable COM port. See the [ble-serial](https://github.com/Jakeler/ble-serial/) project for platform-specific details.

## Protocols

### Ad hoc protocol

The ad hoc protocol is the main remote-control protocol. It can be used over:

* **USB Serial**
* **TCP over Wi-Fi** in `Settings -> TCP Port -> Ad hoc` mode
* **Bluetooth LE** in `Settings -> Bluetooth -> Ad hoc` mode

#### Commands

| Button       | Function            | Comments                                                                                         |
|--------------|---------------------|--------------------------------------------------------------------------------------------------|
| <kbd>R</kbd> | Rotate Encoder Up   | Same effect as turning the dial clockwise                                                        |
| <kbd>r</kbd> | Rotate Encoder Down | Same effect as turning the dial counter-clockwise                                                    |
| <kbd>e</kbd> | Encoder Click       | The <kbd>e</kbd> emulates a single click and can not be used for preferences reset or long press |
| <kbd>E</kbd> | Encoder Short Press | The <kbd>E</kbd> emulates a short press (>0.5 sec)                                               |
| <kbd>V</kbd> | Volume Up           |                                                                                                  |
| <kbd>v</kbd> | Volume Down         |                                                                                                  |
| <kbd>B</kbd> | Next Band           |                                                                                                  |
| <kbd>b</kbd> | Previous Band       |                                                                                                  |
| <kbd>M</kbd> | Next Mode           | Next modulation                                                                                  |
| <kbd>m</kbd> | Previous Mode       | Previous modulation                                                                              |
| <kbd>S</kbd> | Next step           |                                                                                                  |
| <kbd>s</kbd> | Previous step       |                                                                                                  |
| <kbd>W</kbd> | Next Bandwidth      |                                                                                                  |
| <kbd>w</kbd> | Previous Bandwidth  |                                                                                                  |
| <kbd>A</kbd> | AGC/Att Up          | Automatic Gain Control or Attenuator up                                                          |
| <kbd>a</kbd> | AGC/Att Down        | Automatic Gain Control or Attenuator down                                                        |
| <kbd>L</kbd> | Backlight Up        |                                                                                                  |
| <kbd>l</kbd> | Backlight Down      |                                                                                                  |
| <kbd>I</kbd> | Calibration Up      |                                                                                                  |
| <kbd>i</kbd> | Calibration Down    |                                                                                                  |
| <kbd>O</kbd> | Sleep On            |                                                                                                  |
| <kbd>o</kbd> | Sleep Off           |                                                                                                  |
| <kbd>t</kbd> | Toggle Log          | Toggle the receiver monitor (log) on and off                                                     |
| <kbd>C</kbd> | Screenshot          | Capture a screenshot and print it as a BMP image in HEX format                                   |
| <kbd>c</kbd> | Screenshot (binary) | Capture a screenshot as a raw little-endian RGB565 BMP (about half the bytes of `C`)             |
| <kbd>$</kbd> | Show Memory Slots   | Show memory slots in a format suitable for restoring them after the reset                        |
| <kbd>#</kbd> | Set Memory Slot     | Example `#01,VHF,107900000,FM,Radio One` (slot, band, frequency, mode, optional name). Set freq to 0 to clear a slot. |
| <kbd>F</kbd> | Set Frequency       | Example `F107900000`. Frequency is in Hz and must stay within the current band. In SSB modes, the exact requested frequency is used and the BFO is derived automatically from the fixed tuning grid. |
| <kbd>T</kbd> | Theme Editor        | Toggle the [theme editor](development.md#theme-editor) on and off                                |
| <kbd>@</kbd> | Get Theme           | Print the current color theme                                                                    |
| <kbd>^</kbd> | Set Theme           | Set the current color theme as a list of HEX numbers (effective until a power cycle)             |

Memory names can contain up to 9 printable ASCII characters. Omit the name field to keep the existing name, or append a comma with no name to clear it (for example, `#01,VHF,107900000,FM,`). The `$` command includes non-empty names in its output.

End `F` and `#` commands with CR, LF, or CRLF.

Incomplete commands time out after 30 seconds without input. Send CR or LF to recover after a timeout or cancel an incomplete theme update.

```{hint}
To edit, back up, or restore memory slots, use the receiver's **Memory** page over [Wi-Fi](manual.md#wi-fi). For older firmware, use the [legacy USB memory editor](memory.md).
```

#### Monitor output

Status logging is disabled when Bluetooth or TCP reconnects.

The following comma separated information is sent out when the monitor (log) mode is enabled:

| Position | Parameter        | Function          | Comments                                           |
|----------|------------------|-------------------|----------------------------------------------------|
| 1        | APP_VERSION      | F/W version       | Example 201, F/W = v2.01                           |
| 2        | currentFrequency | Frequency         | FM = 10 kHz, AM/SSB = 1 kHz                        |
| 3        | currentBFO       | BFO               | SSB = Hz                                           |
| 4        | bandCal          | BFO               | SSB = Hz                                           |
| 5        | bandName         | Band              | See the [bands table](manual.md#bands-table)       |
| 6        | currentMode      | Mode              | FM/LSB/USB/AM                                      |
| 7        | currentStepIdx   | Step              |                                                    |
| 8        | bandwidthIdx     | Bandwidth         |                                                    |
| 9        | agcIdx           | AGC/Attn          |                                                    |
| 10       | volume           | Volume            | 0 to 63 (0 = Mute)                                 |
| 11       | remoteRssi       | RSSI              | 0 to 127 dBuV                                      |
| 12       | remoteSnr        | SNR               | 0 to 127 dB                                        |
| 13       | tuningCapacitor  | Antenna Capacitor | 0 - 6143                                           |
| 14       | remoteVoltage    | ADC average value | Voltage = Value x 1.702 / 1000                     |
| 15       | remoteSeqnum     | Sequence number   | 0 to 255 repeating sequence                        |

In SSB mode, the "Display" frequency (Hz) = (currentFrequency x 1000) + currentBFO

#### Making screenshots

Over Wi-Fi, select **Download screenshot** on the web interface's status page to save a BMP image. The web login is required if configured. Only one screenshot download can run at a time.

The screenshot function is intended for interface and theme designers, as well as for the documentation writers. The `C` command dumps the screen to the remote console as a BMP image in HEX format. To convert it to an image file, you need to convert the HEX string to binary format.

A quick one-liner for macOS and Linux over the **USB Serial** transport (change the `/dev/cu.usbmodem14401` serial port name as needed):

```shell
echo -n C | socat -T5 stdio /dev/cu.usbmodem14401,echo=0,raw | xxd -r -p > /tmp/screenshot.bmp
```

The `-T5` option makes `socat` exit after five seconds without data.

The `c` command sends a BMP file directly, using about half as much data:

```shell
echo -n c | socat -T5 stdio /dev/cu.usbmodem14401,echo=0,raw > /tmp/screenshot.bmp
```

Over **TCP**, enable the TCP Ad hoc transport as described above, then use either command (replace `ats-mini.local` with the configured mDNS name or the receiver’s IP address if needed):

```shell
# Hex screenshot
echo -n C | socat -t 120 -T5 stdio TCP4:ats-mini.local:60000,connect-timeout=5 | xxd -r -p > /tmp/screenshot.bmp

# Binary screenshot
echo -n c | socat -t 120 -T5 stdio TCP4:ats-mini.local:60000,connect-timeout=5 > /tmp/screenshot.bmp
```

The `-t 120` option allows up to two minutes to receive the screenshot after the command input ends; `-T5` exits sooner after five seconds without data.

### Kenwood TS-2000 CAT protocol

Select **CAT TS-2000** under `Settings -> USB Port`, `TCP Port`, or `Bluetooth`. In the application, choose **Kenwood TS-2000**, with split and CAT PTT disabled. End each command with `;`.

| Command | Operation | Supported behavior |
|---------|-----------|--------------------|
| `FA`, `FB` | Read/set | VFO A/B frequency in Hz (11 digits). Selects a suitable band automatically; changing the inactive VFO does not retune reception. |
| `FR` | Read/set | Active receive VFO: `0` = A, `1` = B. |
| `FT` | Read/set | Reports the active VFO; accepts only that same VFO (no split). |
| `MD` | Read/set | Mode: `1` = LSB, `2` = USB, `4` = FM, `5` = AM. FM is limited to the receiver's VHF band. |
| `AG0` | Read/set | Volume, `000`–`255`, rounded to the receiver's levels. |
| `SQ0` | Read/set | Squelch, `000`–`255`, preserving the RSSI/SNR selection. |
| `SM0` | Read | Estimated signal strength, `0000`–`0030`. |
| `FW` | Read/set | Always reports `0000` (normal filter); writes are accepted without changing bandwidth. |
| `EX012`, `RM`, `NR`, `RL` | Read/set | Compatibility stubs for beep volume, transmit meter, and noise reduction. Report zero values; writes do not change receiver settings. Only menu `0120000` is supported by `EX`. |
| `AC` | Read/set | Antenna tuner stub: reports `AC000;` (bypassed, inactive). Writes are ignored. |
| `KS` | Read/set | CW keyer speed stub: reports `KS020;` (20 WPM). Writes from `010` to `060` are ignored. |
| `SL`, `SH`, `PA`, `RA`, `RG`, `NB`, `BC`, `NT`, `PC`, `MG` | Read/set | Compatibility stubs for filters, receiver processing, and transmit controls. Report fixed defaults; writes do not change receiver settings. |
| `IF` | Read | Receiver status, including frequency, mode and active VFO. |
| `ID` | Read | Returns `ID019;` (TS-2000). |
| `AI` | Read/set | `0` = off; `1` = changed `IF` status at most every 1.5 seconds; `2` = individual setting reports; `3` = both. |
| `PS` | Read/set | Reports power on; `PS1` is accepted as a no-op. Power-off is unsupported. |
| `RX` | Set | Remains in receive mode. |
| `UP`, `DN` | Set | Tune by the selected step. Optional two-digit count `00`–`99`; defaults to one step. No seeking or wrapping. |
| `VV` | Set | Copy the active VFO's tuning settings to the inactive VFO. |

Unsupported commands, including transmit operations, and invalid arguments return `?;`.

### FM-DX protocol

[FM-DX Webserver](https://github.com/NoobishSVK/fm-dx-webserver) provides browser-based receiver control. See [FM-DX.org](https://fmdx.org/) for the FM-DX community and resources.

Select `FM-DX` under `Settings -> USB Port`, `TCP Port`, or `Bluetooth`. For FM-DX Webserver, choose the **Si47XX** tuner profile and either serial or xdrd TCP on port **60000**. TCP uses the web-login password from the receiver's **Wi-Fi** page; leave the server password empty if none is configured. TCP requires xdrd authentication even with an empty password. Password changes apply to new connections. USB and BLE need no authentication.

Commands are case-sensitive and end with LF; CRLF is also accepted. Send `x` before other commands. Each connection has its own session, but all connections control the same radio. Invalid arguments and commands not listed below are silently ignored.

| Command | Action | Reply |
| --- | --- | --- |
| `x` | Start reports and commands; reset the reporting interval to 500 ms and clear scan settings | Blank line, `OK`, then `M` and `T` reports |
| `X` | Stop this session until another `x`; keep the receiver on and its settings unchanged | None |
| `T<kHz>` | Tune the active VFO in FM or AM; ignore out-of-band frequencies | `M<mode>` and `T<kHz>,<step-kHz>` |
| `M0` / `M1` | Select FM / AM; when switching between them, use VHF's / ALL's remembered frequency | `M<mode>` and `T<kHz>,<step-kHz>` |
| `C1` / `C2` | Seek down / up in FM or AM using the receiver’s seek thresholds, regardless of schedule-seek mode; PE5PVB extension | Final `M<mode>` and `T<kHz>,<step-kHz>` |
| `W<Hz>` | Select an available bandwidth; `W0` selects automatic FM or default 3 kHz AM bandwidth | `W<applied-Hz>` |
| `Y0`–`Y100` | Set volume as a percentage, rounded to receiver steps | `Y<applied-percent>` |
| `A0`–`A3` | Select automatic, high, low, or medium gain | `A<applied-preset>` |
| `Q0`–`Q127` | Set RSSI squelch in dBf for the current mode; zero disables squelch in all modes | `Q<requested-value>` |
| `B0` / `B1` | Select automatic stereo / forced mono in FM | `B<value>` |
| `D0` / `D1` / `D2` | Select 50 µs EU / 75 µs US deemphasis and RDS/RBDS program-type labels; preserve RDS display options. `D2` acts as `D0` | `D0` or `D1` |
| `I0`–`I1000` | Set the signal-report interval in milliseconds, clamped to at least 100 ms; optional `,0` or `,1` fast-detector flag is accepted but ignored | `I<applied-ms>` |
| `Sa<kHz>` / `Sb<kHz>` | Set scan start / end | None |
| `Sc<kHz>` / `Sw<Hz>` | Set scan step / bandwidth; zero bandwidth selects automatic FM or default AM bandwidth | None |
| `S` | Run one spectrum sweep | `U<kHz>=<dBf>,…` followed by LF |
| Empty line | Cancel a seek or scan | None |

Tuning keeps a suitable current band or selects the narrowest matching FM/AM band, with ALL as the AM fallback. Receiver settings use the normal delayed saving behavior.

Signal reports use `S<stereo><dBf>,0,0,-1`: `s` means a stereo pilot is present, `m` means absent, and uppercase indicates forced mono. The final fields are placeholders for unavailable interference and measured-bandwidth readings. Mode, frequency, bandwidth, and gain changes also produce `M`, `T`, `W`, and `A` reports. Periodic reports pause until an input line is complete and during scans.

FM RDS reports are independent of the signal-report interval and require RDS to be enabled on the receiver. `P<PI>` appends `?` for 1–2 corrected bits or `??` for 3–5 corrected bits; uncorrectable PI blocks are omitted. `R` carries 18 hexadecimal digits containing the four raw blocks and their error indicators.

Scans require start ≤ end, a nonzero step, and a range within FM or AM. FM start and step must be multiples of 10 kHz, and bandwidth must match an available filter. Invalid settings produce no scan or reply. During the sweep, the receiver is muted and shows "Scanning..."; afterward, it restores the receiver’s previous settings.

Input that cancels a seek or scan is consumed without executing its command. During an FM-DX scan, `X` from the requesting connection also closes that session; disconnecting stops the sweep too. A cancelled sweep with samples ends with a comma and LF if the session remains active. `X` or disconnection stops output without completing the result line. No result is sent if no samples were measured.

Recommended FM-DX Webserver plugins:

* [Spectrum Graph](https://github.com/AmateurAudioDude/FM-DX-Webserver-Plugin-Spectrum-Graph) displays spectrum sweeps. Select a supported filter (for example, 60 kHz in FM) and start with a short range; dense full-band sweeps can exceed the plugin's completion timeout.
* [Scanner](https://github.com/Highpoint2000/webserver-scanner) adds automatic station scanning. Enable `Search_PE5PVB_Mode` for the arrow buttons to use receiver-controlled seek; leave `Autoscan_PE5PVB_Mode` disabled. Its spectrum and difference modes also use Spectrum Graph.
* [Enhanced Tuning](https://github.com/Overland-DX/Enhanced-Tuning) adds tuning controls to the web interface.

Follow each plugin's installation instructions.

[XDR-GTK](https://github.com/kkonradpl/xdr-gtk) is desktop software that can be used instead of FM-DX Webserver. It connects over USB or TCP on port **60000**, using the same TCP password described above.

If connecting XDR-GTK over USB on Windows resets the receiver, close all applications using its serial port and run this in Command Prompt, replacing `COM5` with the receiver's port:

```bat
mode COM5: dtr=off rts=off
```

This disables the DTR/RTS control lines. Alternatively, use TCP to avoid USB control lines.

### Bluetooth HID protocol

The Bluetooth HID protocol is available only over **Bluetooth LE** in `Settings -> Bluetooth -> HID` mode.

In this mode the receiver looks for supported BLE HID devices and maps their key events to receiver actions. A list of supported devices is available in [Accessories: Bluetooth LE input devices](accessories.md#bluetooth-le-input-devices). At the moment, support is limited to the specific HID devices recognized by the firmware.

(key-bindings)=
#### Key bindings

| Bluetooth HID key event | Receiver action               | Comments                                                        |
|-------------------------|-------------------------------|-----------------------------------------------------------------|
| Volume Increment        | Rotate encoder up             | Same effect as turning the encoder clockwise                    |
| Volume Decrement        | Rotate encoder down           | Same effect as turning the encoder counter-clockwise            |
| Next Track              | Press and rotate encoder up   | Uses the receiver's press-and-rotate gesture                    |
| Previous Track          | Press and rotate encoder down | Uses the receiver's press-and-rotate gesture                    |
| Play/Pause single click | Encoder click                 |                                                                 |
| Play/Pause double click | Encoder short press           | Only available on devices that do not report the click duration |
| Play/Pause short press  | Encoder short press           | Only available on devices that report the click duration        |

The press-and-rotate mapping is useful for actions that already depend on that gesture, such as direct frequency input mode and fine tuning in Seek mode.

## Community software

The following community projects may be useful if you want a richer remote-control interface:

* [ATS Mini Controller](https://atsminiradio.com/) - a browser-based controller with on-screen controls, a terminal, screenshot capture, and memory-slot tools. Introduced in [Issue #128](https://github.com/esp32-si4732/ats-mini/issues/128).
* [ATS Mini Companion](https://github.com/rodillo69/ATS-Mini-Companion) - an Android app for controlling the receiver over USB or Bluetooth LE. Introduced in [Discussion #264](https://github.com/esp32-si4732/ats-mini/discussions/264). The custom firmware is no longer required.
* [Mini-Radio Control GUI](https://github.com/Kabuse/Mini-Radio-Control) - a Python desktop GUI for serial control with real-time status display and related tools. Introduced in [Discussion #101](https://github.com/esp32-si4732/ats-mini/discussions/101).
* [Mini-Radio-Control](https://github.com/dustinsterk/Mini-Radio-Control) - another community remote-control project hosted on GitHub. Introduced in [Discussion #101](https://github.com/esp32-si4732/ats-mini/discussions/101#discussioncomment-13848383).
* [ATS-MINI-Remote](https://github.com/Spectral-Source/ATS-MINI-Remote) - a web-based remote control with a Flask backend and a responsive interface for controlling the receiver from devices on the local network. Introduced in [Discussion #101](https://github.com/esp32-si4732/ats-mini/discussions/101#discussioncomment-14549132).
* [MemPuck for ATS Mini](https://github.com/n5nbd/mempuck-ats-mini-android/) - an Andoid BLE controller and authoritative VFO/memory app for the ATS Mini receiver.
