// Connects the transports to the dispatcher and forwards packets between transports.
// This is what makes any board a gateway: a packet for another node is sent on, not dropped.
//
// Routing is learned: every received packet teaches the router that its `src` address is
// reachable through the transport it arrived on. A packet for an unknown address is sent to
// every other transport. Loops are not detected, so do not wire two gateways in a ring.
#pragma once
#include "../link/transport.h"
#include "dispatcher.h"
#include "frame.h"

namespace actua {

class Router {
public:
    static constexpr size_t MAX_TRANSPORTS = 4;
    static constexpr size_t MAX_BYTES_PER_POLL = 256;  // per transport, so one busy link cannot starve the rest

    explicit Router(Dispatcher& d) : disp_(d) {
        for (size_t i = 0; i < 256; i++) route_[i] = NONE;
    }

    bool addTransport(Transport* t);

    // Call from the main loop. Reads, decodes, dispatches and forwards.
    void poll();

    // Send a locally generated packet (event, stream, log). Sets `src` to this node.
    bool send(Packet p);

    uint32_t forwarded() const { return forwarded_; }
    const StreamDecoder& decoder(size_t i) const { return dec_[i]; }

private:
    static constexpr uint8_t NONE = 0xFF;
    void handle(const Packet& p, size_t from);
    bool sendOn(size_t i, const Packet& p);
    void sendToward(const Packet& p, size_t exceptIdx);

    Dispatcher& disp_;
    Transport* tr_[MAX_TRANSPORTS] = {};
    StreamDecoder dec_[MAX_TRANSPORTS];
    uint8_t route_[256];  // address -> transport index
    size_t n_ = 0;
    uint32_t forwarded_ = 0;
};

}  // namespace actua
