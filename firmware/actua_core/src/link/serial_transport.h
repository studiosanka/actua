#pragma once
// Transport over an Arduino Stream (the C6's native USB CDC "Serial", or a UART). Bytes only: framing and
// packets are the core's job, so nothing else may print to this port.
#include <Arduino.h>

#include "transport.h"

namespace actua {

class SerialTransport : public Transport {
public:
    explicit SerialTransport(Stream& s, const char* name = "usb") : s_(s), name_(name) {}
    const char* name() const override { return name_; }
    // Each write is one whole frame. A leading 0x00 ends any stray text (boot messages, library logs) that is
    // still in front of it, so the receiver never glues that text onto the frame. Empty frames are ignored.
    bool write(const uint8_t* data, size_t n) override {
        s_.write((uint8_t)0x00);
        return s_.write(data, n) == n;
    }
    int read() override { return s_.available() ? s_.read() : -1; }

private:
    Stream& s_;
    const char* name_;
};

}  // namespace actua
