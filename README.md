# Sky Radar

Turn a **Waveshare ESP32-C6-LCD-1.47** into a standalone flight tracker. It highlights the nearest reported or estimated arrival within six nautical miles of **San Francisco International Airport (SFO)** by default. Choose another airport, an address, or coordinates over USB. After setup, the board just needs power and 2.4 GHz Wi-Fi.

No API keys, accounts or always-on computer are needed. The public aircraft feed is for **personal, noncommercial use**. Coverage and freshness vary. Use this display for curiosity only.

## [Start setup on Mac or Windows →](https://leofaoro.github.io/esp32-sky-radar/)

You need the **Waveshare ESP32-C6-LCD-1.47**, a **USB data cable**, and desktop **Chrome or Edge**. The browser installer handles firmware and settings. No development tools or terminal commands are needed.

1. **Connect** the board directly to your computer. Unplug any other ESP boards.
2. **[Install Sky Radar](https://leofaoro.github.io/esp32-sky-radar/install.html)** if this is a new board. Installation replaces existing firmware. Choose the USB port and keep the board connected until verification finishes.
3. **[Set location and Wi-Fi](https://leofaoro.github.io/esp32-sky-radar/#configure)**. Keep SFO, search by airport code (LHR or EGLL), find an address, or enter coordinates. Check the selected result and choose a flight filter. Enter a 2.4 GHz network and password or select an open network.
4. **Save to tracker via USB**. Select the port again. Once the board restarts and shows a flight, **No matches** or **Clear skies**, you can close the browser and run it from USB power.

**Upgrading from the original nearby-only firmware?** [Install the update](https://leofaoro.github.io/esp32-sky-radar/install.html) once. Your saved Sky Radar location and Wi-Fi carry over. Airports default to arrivals. Addresses and coordinates retain nearby mode.

Already updated? Go straight to [settings](https://leofaoro.github.io/esp32-sky-radar/#configure) to move the tracker or change Wi-Fi. Select your location and filter each time you save. The page starts at SFO arrivals. Choose **Keep the network** if only the location is changing.

### Which flights appear?

| Filter | Aircraft shown within 6 nautical miles |
| --- | --- |
| Arrivals only (ARR) | Destination matches the airport or an unresolved flight is moving closer. Default for airports. |
| Departures only (DEP) | Origin matches the airport or an unresolved flight is moving away. |
| Airport traffic (BOTH) | Both reported and estimated arrivals and departures. |
| All nearby aircraft (ALL) | Includes overflights and unknown routes. Always used for addresses and coordinates. |

The board checks one uncached route per update. While a route is unknown, it compares three fresh positions from the same aircraft. Two consecutive distance changes in the same direction, each over 0.01 nautical miles and totaling at least 0.06 nautical miles, qualify as **Est. ARR** (closer) or **Est. DEP** (farther away). A reversal or a gap over ten seconds clears the estimate.

Callsign databases can describe an older flight. In airport modes the board checks local routes against the same aircraft’s distance and altitude. A conflicting direction requires at least four positions spanning six seconds, 0.18 nautical miles of consistent movement and 50 feet of supporting altitude change. Level flight requires 12 seconds and 0.45 nautical miles. When these checks pass, the board hides the disputed airport pair and marks the direction as estimated. Overflights and turns can still be misclassified. **No matches** means no fresh aircraft currently qualify. Choose **All nearby aircraft** to skip filtering. [Update the firmware](https://leofaoro.github.io/esp32-sky-radar/install.html) to enable estimates with your existing settings.

### Need help?

| What you see | What to do |
| --- | --- |
| Mac port picker | Allow the USB accessory if prompted. Look for USB JTAG/serial or `usbmodem`. Use Chrome or Edge instead of Safari. |
| Windows port picker | Look for USB JTAG/serial or a `COM` number. Check Device Manager under Ports (COM & LPT) while unplugging and reconnecting the board. |
| No port or connection fails | Try a data cable, close Serial Monitor and other setup tabs, and connect directly. For installation, hold BOOT while connecting USB, release it, and retry. Reconnect normally afterward. |
| Check Wi-Fi | Verify the password and 2.4 GHz network. Captive portals and enterprise authentication are unsupported. |
| Offline | Check internet access, network time and feed availability. |

## Reading the display

With **Airport traffic** selected, the badge beside the aircraft type reads **ARR** for an arrival or **DEP** for a departure. The route line marks estimates with **Est.** and the badge shows **---** if direction is ambiguous. The saved filter stays **BOTH**.

The north-up radar shows rings at about 2, 4 and 6 nautical miles. White marks the nearest match. Other aircraft are yellow, or turquoise when their direction is estimated. The proximity LED follows the highlighted aircraft. DIST NM measures horizontal distance from the chosen center. The display also shows callsign, aircraft type, route when available, altitude in feet, speed in knots, and heading or track in degrees.

At airports with a weather station, the amber reading gives wind in knots. For example, `12g23` means 12 knots gusting to 23. A missing or expired report shows `--`. Address and coordinate modes omit wind. The LED is blue during connection, amber offline and off for clear skies. It brightens teal as aircraft approach and pulses green inside one nautical mile.

The tracker aims to refresh every two seconds. Network delays and route lookups can slow updates. It filters ground traffic and positions older than ten seconds and keeps up to 128 aircraft per snapshot.

## Data and privacy

- Flight data provided by [adsb.fi](https://adsb.fi/). The board sends the selected coordinates with each query. Follow the [open data terms and request limits](https://github.com/adsbfi/opendata/blob/main/README.md).
- The board sends callsigns to [adsbdb](https://www.adsbdb.com/) and, when needed, [hexdb.io](https://hexdb.io/) for route estimates. Routes can be missing or incorrect. Airport weather comes from [Aviation Weather Center METARs](https://aviationweather.gov/data/api/) by station code.
- Airport search downloads the public-domain [OurAirports directory](https://ourairports.com/data/) to the browser. Address search sends the entered text to [Photon](https://github.com/komoot/photon), using © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright). Search only when needed. For privacy, choose a nearby landmark or use approximate coordinates.
- The setup page sends network details directly over USB. The board stores them and the selected location in unencrypted flash. No address text is stored on the board. Avoid sharing serial logs, which can include IP and aircraft location data.

## Optional manual build

Use a USB data cable and Arduino IDE 2. Install **esp32 by Espressif Systems** in Boards Manager and **Adafruit GFX Library** with **Adafruit BusIO** in Library Manager. The build was checked with versions 3.0.7, 1.11.11 and 1.16.2 respectively.

1. Download and extract the repository or clone it. Open [Flight/Flight.ino](Flight/Flight.ino) and keep all files in the Flight folder together.
2. Select **ESP32C6 Dev Module** and the board's USB port. Enable **USB CDC On Boot** and select **Huge APP** as the partition scheme.
3. Upload and wait for the setup screen. Close Serial Monitor before configuring.

With Arduino CLI and the dependencies installed, the equivalent build command is

```sh
arduino-cli compile --fqbn esp32:esp32:esp32c6:CDCOnBoot=cdc,PartitionScheme=huge_app Flight
```

After uploading, use [browser settings](https://leofaoro.github.io/esp32-sky-radar/#configure). To run the settings page locally, serve `docs` with `python3 -m http.server 8000 --bind 127.0.0.1 --directory docs` (use `py` on Windows) and visit [local settings](http://127.0.0.1:8000/#configure). The full web installer is built separately by [GitHub Actions](.github/workflows/pages.yml) using [Espressif esptool-js](https://github.com/espressif/esptool-js). The installer checks the chip type. Confirm the board model yourself before writing firmware.

## Diagnostics and tests

Open a 115200 baud serial terminal with newline endings. Use `HELLO` for setup state, `STATUS` for network and feed diagnostics, or `WIND`, `ROUTE` and `LED` for individual readings. ROUTE includes the selected aircraft ID, altitude in feet and distance in nautical miles from the same display update. Before configuring, `SELFTEST` runs a synthetic SFO parser check. Sending `RESET SETTINGS` clears this firmware's saved configuration and restarts. Before giving away a used device, erase all flash, including data left by previous firmware.

Run offline tests with a C++17 compiler and Node.js 18 or newer.

```sh
mkdir -p build
c++ -std=c++17 tests/settings.cpp -o build/check_settings && build/check_settings
node tests/setup.mjs
node tests/installer.mjs
```
