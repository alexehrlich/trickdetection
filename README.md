# Trickdetection

Records the motion of a skateboard while tricks are performed, and labels every recording with the trick name and a score.

An Arduino on the board reads the motion sensor (IMU). A phone app tells it over Bluetooth (BLE) which trick is coming and how well it went. The Arduino writes the labelled data to an SD card, and Python scripts on a computer download and plot it. A browser page can also show the board's orientation live over USB.

The project currently **collects labelled data**. It does not recognise tricks on its own yet. The phone app is not part of this repository; [BLE interface](#ble-interface) describes what it has to send.

## Overview

```mermaid
flowchart LR
    App[Phone app] -- "BLE: session, trick, score" --> Arduino
    IMU[IMU sensor] -- "motion data, 100 Hz" --> Arduino
    Arduino -- "session file" --> SD[(SD card)]
    SD -- "USB: read_sd.py" --> PC[Session file on computer]
    PC --> Plot[plot.py / parse_file.py]
    Arduino -- "USB: live stream" --> Viewer[viewer/index.html]
```

| Term | Meaning |
|---|---|
| **Session** | One file on the SD card, holding any number of measurements |
| **Measurement** | One trick attempt: trick name, sensor data, score |
| **Data point** | One sensor reading: timestamp, acceleration, rotation rate |

## Workflow

### 1. Set up (once)

Hardware: an Arduino Nano 33 BLE with a BMI270 IMU (the Rev2 / Sense Rev2 boards), and an SD card module on SPI with chip select on pin 10.

Flash the firmware with the PlatformIO extension in VS Code, or from the command line:

```sh
pio run --target upload
```

Install the Python packages:

```sh
cd python
python3 -m venv .venv
source .venv/bin/activate
pip install pyserial pandas matplotlib
```

Set `PORT` at the top of `read_sd.py` and `clear_sd.py` to your Arduino's serial port. `pio device list` shows it.

### 2. Record

Insert the SD card, then power the Arduino. It starts the IMU, BLE and SD card in that order. If one of them fails, it prints the reason on the serial port and stops until it is reset.

```mermaid
sequenceDiagram
    participant App as Phone app
    participant A as Arduino
    participant SD as SD card
    App->>A: session name, e.g. "PARK1"
    A->>SD: open PARK1.CSV
    loop for every trick attempt
        App->>A: trick, e.g. "kickflip"
        A->>SD: write header (trick, start time)
        Note over A,SD: every IMU reading is written to the file
        App->>A: score, e.g. "score:7"
        A->>SD: write score, measurement finished
    end
```

Keep to this order:

1. **Send the session name first.** Without an open session nothing is saved, even though the serial log still says `Measurement saved`.
2. **Send the trick** right before the attempt. Recording starts immediately.
3. **Send the score** after the attempt. Recording stops.

Session names may have **at most 8 characters** (letters, digits, `_`, `-`), because the SD library only supports short file names. Reusing a name appends to the existing file.

### 3. Download

Connect the Arduino over USB and close every other program that uses the port (serial monitor, live viewer). Then, in `python/`:

```sh
python read_sd.py
```

This saves all files from the SD card to the current folder.

> [!WARNING]
> `read_sd.py` **deletes each file from the SD card** once it has been downloaded completely, and it overwrites local files with the same name.

Downloading also closes the open session. Send a session name again before recording more tricks.

### 4. Analyse

```sh
python plot.py PARK1.CSV         # plots the tricks one after another; close a window to see the next
python parse_file.py PARK1.CSV   # splits the session into one CSV file per trick
```

`parse_file.py` names its files `<trick>_<start>_<score>.csv`, for example `kickflip_48210_7.csv`.

### Optional: live view

Open `viewer/index.html` in Chrome or Edge, click **Connect** and select the Arduino. The page needs an internet connection to load three.js, and the Arduino needs an SD card inserted to start up.

Lay the board flat with the nose pointing at the screen and press **Reset view**. If the model tilts around the wrong axis, press **Turn nose 90°**. The browser remembers how the sensor is mounted.

The live view needs no session or trick, and it can run during a recording.

## Firmware

`setup()` in [src/main.cpp](src/main.cpp) starts the components. `loop()` then repeats these steps:

1. Handle a command from USB, if there is one.
2. Fetch new BLE messages.
3. New session name: open the session file.
4. New trick: start a measurement and write its header. A measurement that is still running is dropped without a score.
5. New IMU reading: write it to the file if a measurement is running, and send it over USB if live mode is on.
6. New score: write it and end the measurement.

| File | Responsibility |
|---|---|
| [main.cpp](src/main.cpp) | Connects the components and controls the sequence above |
| [BLEController](src/BLEController.cpp) | Receives session name, trick and score |
| [IMUReader](src/IMUReader.cpp) | Reads acceleration and rotation rate |
| [Measurement](src/Measurement.hpp) | Defines tricks, scores and data points, and parses the app's messages |
| [DataPersistor](src/DataPersistor.cpp) | Writes session files, handles USB commands, sends the live stream |

Data points go straight to the SD card because the Arduino has too little memory to hold a whole measurement. Buffered data is flushed every 50 data points and at the end of each measurement.

## Interfaces

### BLE interface

Device name: `sk8ordie`. Service: `12345678-1234-1234-1234-123456789abc`. All characteristics are write-only text.

| Characteristic | UUID ends in | Max. bytes | Value |
|---|---|---|---|
| Session name | `…9ac1` | 24 | File name without extension, max. 8 characters |
| Trick | `…9abd` | 64 | `ollie`, `bs_180`, `fs_180`, `bs_pop_shuv`, `kickflip`, `heelflip` |
| Score | `…9abe` | 16 | `score:0` to `score:10`, or just the number. 0 = bailed, 1–10 = landed |

The UUIDs differ from the service UUID only in these last digits. An unrecognised trick is saved as `unknown`, an invalid score as 0.

### Session file

```text
---,kickflip,48210
ts,acc_x,acc_y,acc_z,gyr_x,gyr_y,gyr_z
48215,0.012,-0.034,0.998,1.221,-0.488,0.061
48225,0.015,-0.031,1.002,1.343,-0.427,0.122
result,7
```

| Line | Content |
|---|---|
| `---` | Start of a measurement: trick, start time |
| `ts,…` | Column names, repeated for every measurement |
| Data | `ts` in ms since the Arduino started, `acc_*` in g (range ±4 g), `gyr_*` in °/s (range ±2000 °/s) |
| `result` | End of the measurement: score |

The axes are stored as the Arduino IMU library reports them, which is a mirrored (left-handed) coordinate system. The live viewer corrects this; the Python scripts do not. See `parseLine` in [viewer/orientation.js](viewer/orientation.js) before calculating orientations from the files.

### USB commands

115200 baud, one command per line.

| Command | Effect | Reply |
|---|---|---|
| `list` | List the files | One name per line, then `EOF` |
| `get:<file>` | Send a file | `SIZE:<bytes>`, content, `EOF:<bytes>`; or `ERROR` |
| `delete:<file>` | Delete a file | `DELETED` or `ERROR` |
| `live` | Start the live stream | `L,<ts>,<acc x,y,z>,<gyr x,y,z>` per reading |
| `stop` | Stop the live stream | None |

Every command except `live` and `stop`, including unknown ones, ends the live stream and **closes the open session**.

## Python scripts

| Script | Purpose |
|---|---|
| `read_sd.py` | Download all files, then delete them from the SD card |
| `clear_sd.py` | Delete all files **without** downloading them; asks for confirmation |
| `plot.py` | Plot acceleration, rotation rate and rotation angle for each trick |
| `parse_file.py` | Split a session into one file per trick |
| `recorder.py` | Save 10 s of raw serial output to `record.csv`. Has its own `SERIAL_PORT` setting. It does not start the live stream, so it only captures log messages |

## Known limitations

- **A measurement without a score breaks the analysis.** If a new trick or a restart interrupts a measurement, `plot.py` fails with a `ValueError` and `parse_file.py` mixes its data into the next trick.
- **A score sent while nothing is being recorded is kept.** It ends the next measurement as soon as that one starts.
