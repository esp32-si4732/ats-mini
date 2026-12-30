# User Manual

## Main screen

![](_static/screenshot-main.png)

* **RSSI meter** (top left corner), also serves as a mono/stereo indicator in FM mode (one/two rows).
* **Settings save icon** (right after the RSSI meter). The settings are saved to non-volatile memory after 10 seconds of inactivity.
* **Bluetooth icon** (right after the save icon). Different colors indicate the connection status.
* **Wi-Fi icon** (top right area near the battery). Different colors indicate the connection status.
* **Battery status** (top right corner). It doesn't show the voltage when charged, see [#36](https://github.com/esp32-si4732/ats-mini/issues/36#issuecomment-2778356143). The only indication that the battery is charging is the hardware LED on the bottom of the receiver, which turns ON during charging.
* **Band name and modulation** (VHF & FM, top center). The rounded **A** or **B** indicator after the mode shows the active VFO slot. See the [Bands table](#bands-table) for more details.
* **Info panel** (the box on the left side), also **Menu**. The parameters are explained in the [Menu](#menu) section. It can also show the current time, or the date and time after a successful synchronization. When Off Timer is enabled, this row alternates with the remaining time as **Zzz: hh:mm**. If the clock is not set, only the countdown is shown.
* **Frequency** (center of the screen).
* **FM station name** (RDS PS) or **frequency name** (right below the frequency). A frequency name appears for some popular frequencies like FT8, SSTV, CB channels, or a shortwave [schedule](#schedule). Can also display current **menu option** using a bigger font when the Zoom Menu setting is enabled.
* **Tuning scale** (bottom of the screen). Can be replaced with additional RDS fields (RT, PTY) when extended RDS is enabled, or RSSI/SNR graphs in Scan mode.

## Alternative UI

![](_static/screenshot-smeter.png)

The differences are:

* **Stereo indicator** is on the right side of the VFO indicator.
* **Tuning scale** (right under the station name). Numbers on the left & right sides are the band limits.
* **S/N Meter** (in dB). The range is 0...127 and the visual indicator linearly displays this range.
* **RSSI & S-Meter** (the number is in dBµV, the meter is in S-points). Please note that the RSSI range is also 0...127 (no negative values) and according to [these tables](https://dl4zao.de/_downloads/Dezibel.pdf) any values below S4 on HF (rssi < 4) and below S7 on VHF (rssi < 2) are bogus. Thus it is very far from being precise, and also depends on the antenna impedance.

Both meters can be replaced with additional RDS fields (RT, PTY) when extended RDS is enabled, or RSSI/SNR graphs in Scan mode.

## Controls

Controls are implemented through the encoder knob:

| Gesture                | Result                                                                |
|------------------------|-----------------------------------------------------------------------|
| Rotate                 | Tunes frequency or adjusts volume in VFO mode, navigates menus, adjusts parameters.                  |
| Click (<0.5 sec)       | Opens menu, selects.                                                  |
| Short press (>0.5 sec) | Selects the other dial function in VFO mode, context-dependent action in other modes. |
| Long press (>2 sec)    | Sleep on/off.                                                         |
| Press and rotate       | Direct frequency input mode, fine tuning in Seek mode.                |

### Direct frequency input mode

* Press and rotate the encoder to select the step (digit or "half-digit").
* Rotate the encoder to adjust the frequency.
* Use short press to align frequency to the current step.
* To exit the mode, click the encoder or wait for a couple of seconds.

## Menu

The menu can be invoked by clicking the encoder button and is closed automatically after a couple of seconds.

* **Mode** - FM (only available on the VHF band); LSB, USB, AM (available on other bands). The receiver doesn't support the NFM mode (on any band, including the CB) due to limitations of the SI4732 chip.
* **Band** - List of [Bands](#bands-table).
* **Volume** - Hold the highlighted menu item for half a second to switch the main dial between frequency (default) and volume. The radio confirms and remembers the choice. An inverted **Vol:** label means the dial controls volume. A short press on the main screen selects the other function until you click or it times out. Click the Volume menu item to adjust volume from 0 (silent) to 63 (max). The headphone volume level can be low (compared to the built-in speaker) due to limitation of the initial hardware design. Use short press to mute/unmute.
* **VFO A/B** - Click to switch between two tuning slots, or short press (>0.5 sec) to copy the active slot into the inactive slot without switching. Both actions return to the main screen. Each slot remembers its frequency (including SSB fine tuning), band, mode, step, and bandwidth. Tuning and memory recall affect only the active slot; other settings and memory slots are shared. Both slots and the active selection are saved after 10 seconds of inactivity. Initially, both slots contain the current tuning position.
* **Step** - Tuning step (not every step is available on every band and mode).
* **Seek** - Seek up or down on AM/FM, normal tuning on LSB/USB (hardware seek function is not supported by SI4732 on SSB). Rotate or click the encoder to stop the seek. Use short press to switch between the seek and [schedule](#schedule) modes. Use press and rotate for manual fine tuning.
* **Scan** - Scan a frequency range and plot the RSSI (S) and SNR (N) graphs (unfortunately, these metrics are almost meaningless in SSB modes due to SI4732 patch limitations). Both graphs are normalized to 0.0 - 1.0 range. While the Scan mode is active, short press the encoder for 0.5 seconds to rescan. To abort a running scan process click or rotate the encoder.
* **Memory** - 99 slots to store favorite frequencies. Named slots show their name instead of the frequency and mode in the menu. A matching name also appears below the tuned frequency; a received RDS station name takes priority. Short press (>0.5 sec) on an empty slot to store the current frequency, short press to erase a slot, switch between stored slots by rotating the encoder, click to exit the menu. Edit memory slots using the receiver's **Memory** page over [Wi-Fi](#wi-fi) or via [remote control](remote.md). For older firmware, use the [legacy USB memory editor](memory.md).
* **Squelch** - mute the speaker when the selected RSSI (dBuV) or SNR (dB) level is lower than the defined threshold. The setting is saved separately for each mode (FM, LSB, USB, AM). When Off, short press the encoder button to switch between RSSI and SNR. When enabled, short press turns squelch Off. Unlikely to work in SSB mode.
* **Bandwidth** - Selects the bandwidth of the channel filter.
* **AGC/ATTN** - Automatic Gain Control (on/off) or Attenuation level. The attenuator is not applicable to SSB mode.
* **AVC** - Sets the maximum gain for automatic volume control (not applicable to FM mode). In LSB/USB, short press toggles Hold to disable AVC and hold the current gain. Rotate to resume automatic AVC and adjust the maximum gain. Hold is temporary and clears on band/mode reinitialization or restart; the displayed maximum gain is not a measurement of held gain.
* **SoftMute** - Sets softmute max attenuation (only applicable to AM/SSB).
* **Settings** - Settings submenu.

## Settings menu

* **Brightness** - Display brightness level (10...255). The minimal one draws about 80mA of the battery power, the default one about 100mA, the max level about 120mA.
* **Date/Time** - Set the UTC date and time with the encoder. Click to select the next field, or short press to set the clock and close the menu. A timeout closes the menu without changing the clock.
* **Time Signals** - Set the clock from a longwave time station, without Wi-Fi. See [Time Signals](#time-signals).
* **UTC Offset** - Affects the displayed date and time. Please note that automatic DST transitions are not supported; the offset needs to be adjusted manually.
* **Sleep Timer** - Automatic sleep interval in seconds (Off - disabled).
* **Sleep Mode** - Locked - lock the encoder rotation during sleep; Unlocked - allow the selected dial function while the screen is off; CPU Sleep - the maximum power saving mode. With the display being on, default brightness, and Wi-Fi the power consumption is about 170mA, without Wi-Fi 100mA, Locked/Unlocked modes draw about 70mA, CPU sleep mode draws about 40mA.
* **Off Timer** - Short press the menu entry to shut down immediately into deep sleep, or click to adjust the timer (5–240 minutes, in 5-minute steps). While adjusting, turn the encoder to start or restart the timer; short press to disable it (Off). The remaining time alternates with the date and time in the info panel. The timer works during sleep and restarts on each power-up. After shutdown, cycle the power switch or press reset to restart the receiver. This is not a true power-off state: the receiver still draws some current.
* **Theme** - Color theme.
* **UI Layout** - Alternative UI layouts. For now there is just one alternative UI with large S-meter and S/N-meter.
* **Zoom Menu** - Enlarge the selected item and show menu and info panel text in uppercase. Memory slot names keep their original spelling.
* **Scroll Dir.** - Menu scroll direction for clockwise encoder turn.
* **Enc. Accel.** - Increase tuning and adjustment speed when turning the encoder quickly (On by default). Disable for a constant step per click.
* **RDS** - Radio Data System options: PS - radio station name, CT - date and time, RT - text, PTY - genre, ALL (EU/US) - everything, OFF - turn RDS off. RDS CT should contain UTC date and time, but some stations incorrectly transmit local or completely bogus values. The clock is synchronized from RDS only once. To synchronize it again, disable and re-enable RDS CT or switch the receiver off and on.
* **FM Stereo** - **Auto** lets the receiver blend down to mono on its own as the signal gets worse, **Mono** forces mono audio, trading the stereo image for less hiss on a weak station.
* **FM Region** - FM de-emphasis time constant by region (50µs for EU/JP/AU and 75µs for the US).
* **Capacitor** - Automatically adjusts the antenna tuning capacitor on MW1, MW2, MW3, and 160 m bands. Off by default; only works on receivers without a Hi-Z input circuit.
* **Amp Class** - Select **AB** (default) or **D** on receivers with an NS4160 speaker amplifier. Class D can draw 10–30 mA less than Class AB, depending on volume. It may introduce noise when listening to weak stations. The LILYGO T-Embed SI4732 speaker amplifier is fixed at **D**.
* **Calibration** - SSB calibration offset (-2000...2000, per mode/band).
* **DSP Patches** - Select **Default** or an uploaded AM/SSB patch set. Manage these experimental patches on the web interface's **Patches** page.
* **Load EiBi** - download the EiBi [schedule](#schedule) (requires Wi-Fi internet connection).
* **Update FW** - **Check** shows the available firmware version; **Update** installs it (requires a Wi-Fi internet connection). See [updating over Wi-Fi](flash.md#update-over-wi-fi).
* **USB Port** - USB serial mode: Off (default), [Ad hoc](remote.md#ad-hoc-protocol), [CAT TS-2000](remote.md#kenwood-ts-2000-cat-protocol), or [FM-DX](remote.md#fm-dx-protocol). The selected protocol accepts [remote control](remote.md) commands over the USB serial port.
* **TCP Port** - TCP control mode: Off (default), [Ad hoc](remote.md#ad-hoc-protocol), [CAT TS-2000](remote.md#kenwood-ts-2000-cat-protocol), or [FM-DX](remote.md#fm-dx-protocol). One client can use the selected [remote control](remote.md#tcp-over-wi-fi) protocol over Wi-Fi on port 60000. Wi-Fi must be enabled separately.
* **Bluetooth** - Bluetooth LE mode: Off (default), [Ad hoc](remote.md#ad-hoc-protocol), [CAT TS-2000](remote.md#kenwood-ts-2000-cat-protocol), [FM-DX](remote.md#fm-dx-protocol), HID, or Unpair All. Ad hoc, CAT TS-2000, and FM-DX expose the selected [remote control](remote.md) protocol over BLE. HID makes the receiver act as a BLE HID central and connect to supported Bluetooth remotes/keyboards so their buttons can control tuning and menu actions. Unpair All clears all saved Bluetooth bonds and then switches Bluetooth to Off. WARNING: it is not recommended to enable both Bluetooth and Wi-Fi at the same time (the receiver might become unstable).
* **Wi-Fi** - Wi-Fi mode: Off (default), Access Point, Access Point + Connect, Connect, Sync Only. More details on that below.
* **About** - Informational screens (Help, Authors, System).

## Wi-Fi

There are a couple of modes (2.4GHz only):

* **Off** (default)
* **AP Only** - Access Point mode. The receiver creates its own access point (default name `ATS-Mini`) and starts the web server on <http://10.1.1.1>.
* **AP+Connect** - Access Point mode + try to connect to one of the three configured access points. If the connection succeeds, the receiver will synchronize the time every 4 hours and start the web server on both <http://10.1.1.1> and a dynamic IP address it got from the configured access point.
* **Connect** - try to connect to one of the three configured access points, start the web server on a dynamic IP, then synchronize the time every 4 hours.
* **Sync Only** - connect to synchronize the clock, then disable Wi-Fi. Wi-Fi is also disabled if connection or time synchronization times out.

```{warning}
Wi-Fi is off by default. In **AP Only** and **AP+Connect** modes, anyone within range can join the receiver's access point without a password. By default, the web interface has no login. Anyone who can reach it can read saved Wi-Fi names and passwords, see which frequency you are listening to, change settings, overwrite favorite stations, or replace the receiver's firmware.

Use the receiver only on trusted networks and keep its web and TCP control ports off the public internet. After setup, select **Connect** to turn off the receiver's access point. Set both a username and a password on the **Wi-Fi** page to protect the configuration pages. The web interface uses unencrypted HTTP even with a login.
```

### Initial configuration

These steps use the default receiver name. If you renamed the receiver under **Config → Connectivity**, use its configured Wi-Fi name and mDNS address.

1. Enable the **AP Only** mode (the receiver will briefly display its 10.1.1.1 IP address).
2. Connect to the `ATS-Mini` access point from your phone or computer. There is no internet connection available on this access point. When connecting from a phone, it might be necessary to switch off the mobile data connection and any VPN/firewall software.
3. Open a browser and visit the following URL: <http://10.1.1.1>. The status web page should open. Alternatively, you can try the mDNS address <http://ats-mini.local> in your browser.
4. Click the `Wi-Fi` link, enter the network name and password for your access point, and press `Save`.
5. Switch the Wi-Fi mode to **AP+Connect** or **Connect** (the receiver will briefly show its new dynamic IP address it got from a configured access point).
6. Connect your phone/computer to the same access point and open the receiver’s new IP address or <http://ats-mini.local> in your browser.

From now on you can switch the modes as you want and connect to your receiver either via the receiver’s internal access point (if enabled, mostly useful when there are no access points around), or via an external access point and a dynamic IP address. The default mDNS address is `ats-mini.local`.

```{hint}
When on the go, you can set up a mobile Wi-Fi hotspot on your smartphone and use it to connect the receiver to the internet.
```

### Web pages and settings

#### Status page

The `Status` page shows the network addresses, firmware version, date/time, band, frequency and mode, signal strength, signal-to-noise ratio, and battery voltage. Click `Download screenshot` to save an image of the receiver's display.

#### Memory page

The `Memory` page lets you edit slot names, bands, frequencies (in Hz), and modes. Use the up/down buttons to reorder slots, and press `Save` to apply changes to the receiver. `Export` downloads the current table as JSON; `Import` loads a previously exported file, including files from the legacy USB editor.

#### Config page

The `Config` page lets you set the UTC date/time manually or from the browser, and adjust display, radio, power, hardware, and USB/TCP/Bluetooth modes. See the [Settings menu](#settings-menu) for descriptions of shared settings.

##### Wi-Fi-only settings

* `Receiver Name` under **Connectivity** sets the Wi-Fi access point and Bluetooth name. The mDNS address uses the lowercase name with each space replaced by a hyphen, followed by `.local` (for example, `Shack Radio` becomes `shack-radio.local`). Enter up to 16 ASCII letters, digits, spaces or hyphens, starting and ending with a letter or digit. Clear the field to restore `ATS-Mini`. Save and restart the receiver to apply the name.
* `Half-step Encoder`: leave it off for the original EC11 20C20P encoder (20 clicks, 20 pulses), and enable it for an EC11 30C15P encoder (30 clicks, 15 pulses). Half-step mode is also required for the LILYGO T-Embed SI4732 hardware variant. See [discussion #87](https://github.com/esp32-si4732/ats-mini/discussions/87) for more information.
* `Audio Clamp`: disable it on receivers without an audio clamp circuit to help suppress clicks when changing bands or modes. Leave it enabled for receivers with the circuit. On LILYGO T-Embed SI4732 it defaults to disabled; the receiver uses amplifier muting regardless of this setting.
* `Splash Screen`: upload or delete an optional [splash image](_static/splash-outdoor.png) shown when the receiver starts.
* `Wi-Fi TX Power` defaults to 17 dBm and `Bluetooth LE TX Power` defaults to 0 dBm. Changes apply immediately and are saved across restarts. Lower power reduces range and may disconnect remote controls or the web interface.
* `Measured Battery Voltage` calibrates the battery ADC. Unplug USB and measure across the battery terminals with the receiver running. Under **Config → Power**, enter the reading (3.00–4.20 V) and click **Save**. Leave the field blank for other settings changes. To restore the default calibration, enter `0` and save.

#### Wi-Fi page

The `Wi-Fi` page lets you select the Wi-Fi mode, configure up to three access points the receiver will try to connect to and add optional login and password to protect the memory, settings, Wi-Fi, and firmware update pages. Enable `Scan Hidden SSIDs` only if one of the configured access points does not broadcast its network name; leaving it off makes Wi-Fi connection faster. Changing Wi-Fi mode may disconnect the browser; Off and Sync Only disable the web interface.

#### Update page

Firmware updates are available through **Settings → Update FW** or the web interface's **Update** page. See [updating over Wi-Fi](flash.md#update-over-wi-fi) for instructions.

#### Patches page

On the **Patches** page, upload and select experimental AM/SSB patches (see [discussion #377](https://github.com/esp32-si4732/ats-mini/discussions/377)):

1. Find the section for **Custom 1**, **Custom 2**, or **Custom 3** where you want to upload the patches.
2. Select **AM** or **SSB**, choose the matching `.bin` patch file (up to 32 KiB), and click **Save**. Repeat for the other mode if needed.
3. Activate the patch set on the web page or through **Settings → DSP Patches** on the receiver. Only sets with uploaded patches are selectable.

Missing modes use Default; FM is unaffected. To replace patches in the active set, activate another set or **Default** first.

To remove a patch set, check **Delete set** and click **Save**. Deletion takes priority over any selected upload.

## Time Signals

Time Signals sets the receiver's clock from longwave time stations in Europe, North America and East Asia, for places without Wi-Fi. Open **Settings → Time Signals**, wait until a station's time has come in, open that station and click **Set clock**. Receiving takes one to two minutes, longer with a weak signal (up to six minutes for RBU), and works best at night with an antenna suited to longwave. The receiver tries the stations of Europe and those of America and Asia in turn, two minutes each, or six when it hears a station. It stays with a group whose times come in and starts with it the next time. While Time Signals is open, the receiver is silent and **Sleep Timer** does not turn the display off. With the display off, receiving goes on. **CPU Sleep** returns to the radio. [Remote](remote.md) commands are refused, and settings changed on the web page take effect after returning to the radio.

| Station | Place                | Frequency | Also shows                                     |
|---------|----------------------|-----------|------------------------------------------------|
| MSF     | Anthorn, UK          | 60 kHz    | UT1, clock change                              |
| ALS162  | Allouis, France      | 162 kHz   | Public holiday today or tomorrow, clock change |
| DCF77   | Mainflingen, Germany | 77.5 kHz  | Transmitter state, clock change                |
| RBU     | Taldom, Russia       | 66.67 kHz | UT1                                            |
| WWVB    | Fort Collins, USA    | 60 kHz    | US summer or winter time                       |
| JJY     | Fukushima, Japan     | 40 kHz    | Planned outages                                |
| JJY     | Kyushu, Japan        | 60 kHz    | Planned outages                                |
| BPC     | Shangqiu, China      | 68.5 kHz  |                                                |

UT1 is time by the Earth's rotation. The stations send its difference from UTC.

### Map and list

* Rotate the encoder clockwise to go from station to station, from west to east. The selected one is shown below the map, with its time in the receiver's local time (see **UTC Offset** in the [Settings menu](#settings-menu)).
* A white dot is a station whose time has been received, a grey dot one whose time has not. Each second, a ripple spreads from every station that can be heard.
* Light land has day, dark land has night.
* The signal bars show how well a station is received. A single grey bar is too weak to read the time. Until the first time comes in, the line at the top fills with the minute being received.
* **List** at the top shows all stations side by side, **Map** goes back to the map.
* The small clock at the top is the receiver's own. It turns from grey to white when it has been set from a station.
* Click **Time Signals** at the top to return to the radio.

### Station page

Click a station to open its page. It shows the time and date as the station sends them, the signal level, and the code of the present minute, second by second. In the hour before summer time begins or ends, MSF, ALS162 and DCF77 announce the clock change. JJY announces when it will be off the air and for how long. **Planned outage** is shown when it then cannot be received.

* The time runs on when the station can no longer be received, for an hour at most.
* **Set clock** appears when the time has been received. Click it to set the receiver's clock. **UTC Offset** stays as it is.
* Click the station's name at the top to go back.

## Schedule

The receiver can download the [EiBi](http://eibispace.de/dx/eibi.txt) shortwave schedule and use it to display broadcasting stations, allowing you to quickly tune to them. Here’s how it works:

* The schedule only needs to be downloaded once via [Wi-Fi](#wi-fi). It will be stored in the receiver's flash memory so it doesn't need to be fetched every time the device powers on.
* To display scheduled stations correctly, the receiver’s clock must be set. You can set the UTC date/time from the Settings menu or the configuration web page, receive it from a [time station](#time-signals), or configure a Wi-Fi internet connection and use Sync Only mode for NTP synchronization. The UTC offset setting doesn’t affect the schedule. A less reliable alternative is to use RDS CT, but this requires finding a station that broadcasts UTC time (not local time).
* Once set up, the receiver will display station names currently broadcasting on specific frequencies (only scheduled times are considered; days of the week are ignored for now).
* You can quickly jump between stations using the Seek mode (marked by a clock icon). To switch between modes, short press the encoder while in Seek mode.

## Reset

To reset the receiver settings (current band, frequency, favorite stations, downloaded schedule, etc):

1. Switch off the receiver
2. Press and hold the encoder
3. Turn on the receiver
4. Release the encoder after the `Resetting Preferences` message appears


## Bands table

| Name | Min frequency | Max frequency | Default mode |
|------|---------------|---------------|--------------|
| VHF  | 64 MHz        | 108 MHz       | FM           |
| ALL  | 150 kHz       | 30000 kHz     | AM           |
| 11M  | 25600 kHz     | 26100 kHz     | AM           |
| 13M  | 21500 kHz     | 21900 kHz     | AM           |
| 15M  | 18900 kHz     | 19100 kHz     | AM           |
| 16M  | 17400 kHz     | 18100 kHz     | AM           |
| 19M  | 15100 kHz     | 15900 kHz     | AM           |
| 22M  | 13500 kHz     | 13900 kHz     | AM           |
| 25M  | 11000 kHz     | 13000 kHz     | AM           |
| 31M  | 9000 kHz      | 11000 kHz     | AM           |
| 41M  | 7000 kHz      | 9000 kHz      | AM           |
| 49M  | 5000 kHz      | 7000 kHz      | AM           |
| 60M  | 4000 kHz      | 5100 kHz      | AM           |
| 75M  | 3500 kHz      | 4000 kHz      | AM           |
| 90M  | 3000 kHz      | 3500 kHz      | AM           |
| MW3  | 1700 kHz      | 3500 kHz      | AM           |
| MW2  | 495 kHz       | 1701 kHz      | AM           |
| MW1  | 150 kHz       | 1800 kHz      | AM           |
| 160M | 1800 kHz      | 2000 kHz      | LSB          |
| 80M  | 3500 kHz      | 4000 kHz      | LSB          |
| 40M  | 7000 kHz      | 7300 kHz      | LSB          |
| 30M  | 10000 kHz     | 10200 kHz     | LSB          |
| 20M  | 14000 kHz     | 14400 kHz     | USB          |
| 17M  | 18000 kHz     | 18200 kHz     | USB          |
| 15M  | 21000 kHz     | 21500 kHz     | USB          |
| 12M  | 24800 kHz     | 25000 kHz     | USB          |
| 10M  | 28000 kHz     | 29700 kHz     | USB          |
| CB   | 25000 kHz     | 28000 kHz     | AM           |

## Remote control

Various remote control options are documented on the dedicated [Remote control](remote.md) page.
