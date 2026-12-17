#include "DataPersistor.hpp"

DataPersistor::DataPersistor(int csPin)
    : _csPin(csPin), _ready(false), _live(false), _writeCount(0)
{
    _currentFilename[0] = '\0';
}

bool DataPersistor::begin() {
    _ready = SD.begin(_csPin);
    if (!_ready) Serial.println("SD init failed");
    return _ready;
}

void DataPersistor::handleSerial() {
    //Stop streaming if the viewer closed the port or the cable was unplugged
    if (_live && !Serial) _live = false;

    if (!Serial.available()) return;

    String cmd = Serial.readStringUntil('\n');
    cmd.trim();

    //Live mode does not touch the SD-Card, so an open session can keep recording
    if (cmd == "live") {
        _live = true;
        return;
    }
    if (cmd == "stop") {
        _live = false;
        return;
    }

    //Every other command expects a clean stream and exclusive access to the SD-Card
    _live = false;
    closeSession();

    if (cmd == "list") {
        File root = SD.open("/");
        while (true) {
            File entry = root.openNextFile();
            if (!entry) break;
            if (!entry.isDirectory()) {
                Serial.println(entry.name());
            }
            entry.close();
        }
        root.close();
        Serial.println("EOF");
        return;
    }

    if (cmd.startsWith("get:")) {
        String filename = cmd.substring(4);
        File f = SD.open(filename.c_str(), FILE_READ);
        if (!f) {
            Serial.println("ERROR");
            return;
        }
        Serial.println("SIZE:" + String(f.size()));
        uint8_t buf[512];
        int n;
        size_t sent = 0;
        while ((n = f.read(buf, sizeof(buf))) > 0) {
            Serial.write(buf, n);
            sent += n;
        }
        f.close();
        Serial.print("\nEOF:");
        Serial.println(sent);
        return;
    }

    if (cmd.startsWith("delete:")) {
        String filename = cmd.substring(7);
        if (filename.equalsIgnoreCase(_currentFilename)) {
            Serial.println("ERROR: file in use");
            return;
        }
        if (SD.remove(filename.c_str())) {
            Serial.println("DELETED");
        } else {
            Serial.println("ERROR");
        }
        return;
    }
}

bool DataPersistor::openSession(String sessionName) {
    if (!_ready) return false;

    char filename[24];
    snprintf(filename, sizeof(filename), "%s.CSV", sessionName.c_str());

    _file = SD.open(filename, FILE_WRITE);
    if (!_file) {
        Serial.println("Failed to open session file");
        return false;
    }

    strncpy(_currentFilename, filename, sizeof(_currentFilename));
    _currentFilename[sizeof(_currentFilename) - 1] = '\0';

    Serial.print("Session opened: ");
    Serial.println(filename);
    return true;
}

void DataPersistor::writeMeasurementHeader(Trick trick, unsigned long start) {
    const char* header = "ts,acc_x,acc_y,acc_z,gyr_x,gyr_y,gyr_z\r\n";
    char buf[64];
    snprintf(buf, sizeof(buf), "---,%s,%lu\n", trickToString(trick), start);
    _file.write(buf, strlen(buf));
    _file.write(header, strlen(header));
}

void DataPersistor::writeDataPoint(DataPoint dp) {
    char buf[80];
    snprintf(buf, sizeof(buf), "%lu,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f\n",
        dp.ts,
        dp.acc_x, dp.acc_y, dp.acc_z,
        dp.gyr_x, dp.gyr_y, dp.gyr_z
    );
    printf(buf);
    _file.write(buf, strlen(buf));

    if (++_writeCount % 50 == 0) flush();
}

//Sends the datapoint over USB to the live viewer (viewer/index.html). The "L," prefix separates the
// datapoints from the other messages on the serial port.
void DataPersistor::streamDataPoint(DataPoint dp) {
    char buf[96];
    int n = snprintf(buf, sizeof(buf), "L,%lu,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f\n",
        dp.ts,
        dp.acc_x, dp.acc_y, dp.acc_z,
        dp.gyr_x, dp.gyr_y, dp.gyr_z
    );
    if (n > 0 && n < (int)sizeof(buf)) Serial.write(buf, n);
}

void DataPersistor::writeMeasurementFooter(Result result) {
    char buf[24];
    snprintf(buf, sizeof(buf), "result,%d\n", static_cast<int>(result));
    _file.write(buf, strlen(buf));
    flush();
}

void DataPersistor::closeSession() {
    if (_file) {
        _file.close();
        _currentFilename[0] = '\0';
    }
}

bool DataPersistor::isReady() const { return _ready; }

bool DataPersistor::isLive() const { return _live; }

void DataPersistor::flush() { _file.flush(); }