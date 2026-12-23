#include "frame.h"

#include <string.h>

namespace actua {

uint16_t crc16(const uint8_t* data, size_t n) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < n; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int b = 0; b < 8; b++) crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }
    return crc;
}

size_t cobsEncode(const uint8_t* in, size_t n, uint8_t* out) {
    size_t read = 0, write = 1, codeIdx = 0;
    uint8_t code = 1;
    while (read < n) {
        if (in[read] == 0) {
            out[codeIdx] = code;
            code = 1;
            codeIdx = write++;
            read++;
        } else {
            out[write++] = in[read++];
            code++;
            if (code == 0xFF) {
                out[codeIdx] = code;
                code = 1;
                codeIdx = write++;
            }
        }
    }
    out[codeIdx] = code;
    return write;
}

size_t cobsDecode(const uint8_t* in, size_t n, uint8_t* out) {
    size_t read = 0, write = 0;
    while (read < n) {
        uint8_t code = in[read++];
        if (code == 0) return 0;
        for (uint8_t i = 1; i < code; i++) {
            if (read >= n) return 0;
            if (in[read] == 0) return 0;
            out[write++] = in[read++];
        }
        if (code != 0xFF && read < n) out[write++] = 0;
    }
    return write;
}

size_t packetToWire(const Packet& p, uint8_t* out, size_t cap) {
    if (p.len > MAX_PAYLOAD) return 0;
    uint8_t raw[MAX_PACKET];
    size_t n = 0;
    raw[n++] = (uint8_t)((PROTO_VERSION << 4) | (p.flags & 0x0F));
    raw[n++] = (uint8_t)p.type;
    raw[n++] = p.src;
    raw[n++] = p.dst;
    raw[n++] = (uint8_t)(p.seq & 0xFF);
    raw[n++] = (uint8_t)(p.seq >> 8);
    raw[n++] = (uint8_t)(p.id & 0xFF);
    raw[n++] = (uint8_t)(p.id >> 8);
    if (p.len) memcpy(raw + n, p.payload, p.len);
    n += p.len;
    uint16_t crc = crc16(raw, n);
    raw[n++] = (uint8_t)(crc & 0xFF);
    raw[n++] = (uint8_t)(crc >> 8);
    if (cap < n + n / 254 + 2) return 0;
    size_t w = cobsEncode(raw, n, out);
    out[w++] = 0x00;
    return w;
}

bool StreamDecoder::feed(uint8_t byte, Packet& out) {
    if (byte != 0x00) {
        if (n_ < sizeof(buf_)) {
            buf_[n_++] = byte;
        } else if (!overflow_) {
            overflow_ = true;  // too long to be a packet; drop until the next delimiter
            overflows_++;
        }
        return false;
    }
    // delimiter
    size_t n = n_;
    bool wasOverflow = overflow_;
    n_ = 0;
    overflow_ = false;
    if (n == 0 || wasOverflow) return false;

    uint8_t raw[MAX_WIRE];
    size_t rawLen = cobsDecode(buf_, n, raw);
    if (rawLen < HEADER_LEN + CRC_LEN || rawLen > MAX_PACKET) {
        badFrames_++;
        return false;
    }
    uint16_t want = (uint16_t)(raw[rawLen - 2] | (raw[rawLen - 1] << 8));
    if (crc16(raw, rawLen - CRC_LEN) != want) {
        crcErrors_++;
        return false;
    }
    if ((raw[0] >> 4) != PROTO_VERSION) {
        badFrames_++;
        return false;
    }
    out.flags = raw[0] & 0x0F;
    out.type = (Type)raw[1];
    out.src = raw[2];
    out.dst = raw[3];
    out.seq = (uint16_t)(raw[4] | (raw[5] << 8));
    out.id = (uint16_t)(raw[6] | (raw[7] << 8));
    out.len = (uint8_t)(rawLen - HEADER_LEN - CRC_LEN);
    if (out.len) memcpy(out.payload, raw + HEADER_LEN, out.len);
    return true;
}

}  // namespace actua
