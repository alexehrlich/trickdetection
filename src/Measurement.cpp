#include "Measurement.hpp"

Measurement::Measurement(Trick trick, unsigned long start)
    : _trick(trick), _start(start), _result(Result::_0)
{}

Trick         Measurement::getTrick()  const { return _trick; }
unsigned long Measurement::getStart()  const { return _start; }
Result        Measurement::getResult() const { return _result; }

void Measurement::setResult(Result result) {
    _result = result;
}

Trick Measurement::parseTrick(const String& s) {
    if (s == "ollie")       return Trick::OLLIE;
    if (s == "bs_180")      return Trick::BS_180;
    if (s == "fs_180")      return Trick::FS_180;
    if (s == "bs_pop_shuv") return Trick::BS_POP_SHUV;
    if (s == "kickflip")    return Trick::KICKFLIP;
    if (s == "heelflip")    return Trick::HEELFLIP;
    return Trick::UNDEFINED;
}

// The app sends the result as "score:<0-10>"; a bare number is accepted as well.
Result Measurement::parseResult(const String& s) {
    const String prefix = "score:";
    String value = s.startsWith(prefix) ? s.substring(prefix.length()) : s;
    value.trim();

    for (int i = 0; i <= 10; i++) {
        if (value == String(i)) return static_cast<Result>(i);
    }

    Serial.println("Unknown result, saving as 0: " + s);
    return Result::_0;
}