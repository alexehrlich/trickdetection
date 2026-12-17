"""Delete all files from the SD card, over the Arduino's serial connection.

Nothing is downloaded first: run read_sd.py if you still need the data.
"""
import sys
import time

import serial

PORT = "/dev/cu.usbmodem101"  # adjust to your port
BAUD = 115200
TIMEOUT = 10  # seconds to wait for a reply; deleting large files can be slow


def read_reply(ser):
    line = ser.readline()
    if not line.endswith(b"\n"):
        raise TimeoutError(f"no complete reply from device within {TIMEOUT}s")
    return line.decode(errors="replace").strip()


def list_files(ser):
    ser.write(b"list\n")
    files = []
    while (line := read_reply(ser)) != "EOF":
        if line:
            files.append(line)
    return files


def main():
    with serial.Serial(PORT, BAUD, timeout=TIMEOUT) as ser:
        time.sleep(2)  # wait for a possible Arduino reset
        ser.reset_input_buffer()  # drop startup messages

        files = list_files(ser)
        if not files:
            print("No files on the SD card.")
            return 0

        print(f"{len(files)} file(s) on the SD card:")
        for name in files:
            print(f"  {name}")
        if input("Permanently delete ALL of them? Type 'yes' to confirm: ").strip() != "yes":
            print("Aborted, nothing deleted.")
            return 1

        for name in files:
            ser.write(f"delete:{name}\n".encode())
            reply = read_reply(ser)
            print(f"  {name}: {reply}")

        remaining = list_files(ser)
        if remaining:
            print(f"WARNING: still on the SD card: {remaining}")
            return 1
        print("Done, all files deleted.")
        return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (serial.SerialException, TimeoutError) as e:
        sys.exit(f"Error: {e}")
