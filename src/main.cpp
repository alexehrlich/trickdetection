#include <Arduino.h>
#include "BLEController.hpp"
#include "DataPersistor.hpp"
#include "IMUReader.hpp"
#include "Measurement.hpp"


//define the chip select Pin on the Arduino Baord
const int CS_PIN = 10;

BLEController ble("sk8ordie");
DataPersistor persistor(CS_PIN);
IMUReader     imu;
Measurement*  current = nullptr;

//setup the uc - gets calles once at startup.
void setup() {

    //init the Serial for debugging and wait a bit until its established
    Serial.begin(115200);
    while (!Serial && millis() < 3000);

    if (!imu.begin()) {
        Serial.println("IMU init failed — halting");
        while (1);
    }
    Serial.println("IMU init successful");

    if (!ble.begin()) {
        Serial.println("BLE init failed — halting");
        while (1);
    }
    Serial.println("BLE init successful");

    if (!persistor.begin()) {
        Serial.println("SD init failed — halting");
        while (1);
    }

    Serial.println("All systems ready");
}

//This is no while(true) but gets called in the arduinos main loop function. Therefor the measurment has to be 
// tracked globally.
void loop() {

    //Check if the USB-cable is plugged in for data reading
    persistor.handleSerial();

    //Read new BLE messages
    ble.poll();

    //Check if a new session was crated via the app. Create a new file on the SD-Card.
    //Clears the session received state, to skipe the next loop call.
    if (ble.sessionReceived()) {
        persistor.openSession(ble.getSessionName());
        ble.clearSession();
    }

    //If a trick was sent over BLE, create a new measurement. If somehow there is an open measuremnt and a new
    // trick was sent (cannot happen over the app) then the current open measurment gets deletetd.
    if (ble.trickReceived()) {
        if (current != nullptr) {
            delete current;
            current = nullptr;
        }
        //create a new measurment on the heap since it needs to survive the loop function call.
        current = new Measurement(ble.getLastTrick(), ble.getLastTimestamp());
        persistor.writeMeasurementHeader(current->getTrick(), current->getStart());
        ble.clearTrick();
        Serial.println("Measurement started");
    }

    //If there is an open measurment (File and header created) and there is an IMU-Reading,
    // then write the Datapoint to the measurement. In live mode it is also sent to the viewer over USB.
    if ((current != nullptr || persistor.isLive()) && imu.isAvailable()) {
        DataPoint dp = imu.read();
        if (current != nullptr) persistor.writeDataPoint(dp);
        if (persistor.isLive()) persistor.streamDataPoint(dp);
    }

    if (ble.resultReceived() && current != nullptr) {
        current->setResult(ble.getLastResult());
        persistor.writeMeasurementFooter(current->getResult());
        delete current;
        current = nullptr;
        ble.clearResult();
        Serial.println("Measurement saved");
    }
}