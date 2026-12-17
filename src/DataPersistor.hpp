#ifndef DATAPERSISTOR_HPP
#define DATAPERSISTOR_HPP

#include <SD.h>
#include "Measurement.hpp"
#include <string>

class DataPersistor {
public:
    DataPersistor(int csPin);

    bool begin();
    bool openSession(String sessionName);
    void writeMeasurementHeader(Trick trick, unsigned long start);
    void writeDataPoint(DataPoint dp);
    void writeMeasurementFooter(Result result);
    void closeSession();
    void handleSerial();
    void streamDataPoint(DataPoint dp);

    bool isReady() const;
    bool isLive() const;

private:
    int  _csPin;
    File _file;
    bool _ready;
    bool _live;
    int  _writeCount;
    char _currentFilename[24];

    void flush();
    static void sanitizeShortName(const String& sessionName, char* out, size_t outSize);
};

#endif