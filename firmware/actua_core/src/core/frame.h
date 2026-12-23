// Actua wire format: one packet layout for every transport.
//
// Raw packet (little-endian):
//   [0] ver<<4 | flags     version in the high nibble, flags in the low nibble
//   [1] type               Type enum
//   [2] src                sender address
//   [3] dst                destination address
//   [4..5] seq             request counter, echoed in the reply
//   [6..7] id              command / parameter / stream id
//   [8..]  payload         0..MAX_PAYLOAD bytes
//   [last 2] crc16         CRC-16/CCITT-FALSE over everything before it
//
// On byte streams (USB serial, BLE, WebSocket) the raw packet is COBS-encoded and
// terminated with a 0x00 byte, so a receiver can resynchronise after any garbage.
// See docs/firmware-architecture.md.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace actua {

constexpr uint8_t PROTO_VERSION = 1;
constexpr size_t HEADER_LEN = 8;
constexpr size_t CRC_LEN = 2;
constexpr size_t MAX_PAYLOAD = 200;
constexpr size_t MAX_PACKET = HEADER_LEN + MAX_PAYLOAD + CRC_LEN;
// COBS adds at most 1 byte per 254, plus 1 leading code byte, plus the 0x00 delimiter.
constexpr size_t MAX_WIRE = MAX_PACKET + MAX_PACKET / 254 + 2;

constexpr uint8_t ADDR_HOST = 0x00;
constexpr uint8_t ADDR_BROADCAST = 0xFF;

enum class Type : uint8_t {
    Cmd = 1,     // request, expects a Reply
    Reply = 2,   // answer to a Cmd; payload[0] is a Status
    Event = 3,   // unsolicited, one-off (fault, state change)
    Stream = 4,  // periodic telemetry
    Log = 5,     // text for the console
};

constexpr uint8_t FLAG_ERROR = 0x1;  // reply carries a non-zero Status

struct Packet {
    uint8_t flags = 0;
    Type type = Type::Cmd;
    uint8_t src = 0;
    uint8_t dst = 0;
    uint16_t seq = 0;
    uint16_t id = 0;
    uint8_t len = 0;
    uint8_t payload[MAX_PAYLOAD] = {};
};

uint16_t crc16(const uint8_t* data, size_t n);

// COBS. cobsEncode needs out capacity >= n + n/254 + 1. cobsDecode returns 0 on malformed input.
size_t cobsEncode(const uint8_t* in, size_t n, uint8_t* out);
size_t cobsDecode(const uint8_t* in, size_t n, uint8_t* out);

// Serialise a packet to wire bytes, including the trailing 0x00. Returns 0 if cap is too small.
size_t packetToWire(const Packet& p, uint8_t* out, size_t cap);

// Incremental decoder for a byte stream. Feed it any chunking of bytes.
class StreamDecoder {
public:
    // Returns true when `out` holds a complete, valid packet.
    bool feed(uint8_t byte, Packet& out);
    uint32_t crcErrors() const { return crcErrors_; }
    uint32_t badFrames() const { return badFrames_; }
    uint32_t overflows() const { return overflows_; }

private:
    uint8_t buf_[MAX_WIRE];
    size_t n_ = 0;
    bool overflow_ = false;
    uint32_t crcErrors_ = 0, badFrames_ = 0, overflows_ = 0;
};

}  // namespace actua
