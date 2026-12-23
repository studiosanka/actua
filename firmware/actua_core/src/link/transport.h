// A transport moves bytes. It knows nothing about packets, commands or nodes.
// USB serial, BLE, WebSocket and CAN each implement this; the Router does the rest.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace actua {

class Transport {
public:
    virtual ~Transport() {}
    virtual const char* name() const = 0;
    // Queue bytes for sending. Returns false if they could not all be accepted.
    virtual bool write(const uint8_t* data, size_t n) = 0;
    // Next received byte, or -1 if none is waiting. Must not block.
    virtual int read() = 0;
};

}  // namespace actua
