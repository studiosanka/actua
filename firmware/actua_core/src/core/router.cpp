#include "router.h"

namespace actua {

bool Router::addTransport(Transport* t) {
    if (n_ >= MAX_TRANSPORTS || !t) return false;
    tr_[n_++] = t;
    return true;
}

bool Router::sendOn(size_t i, const Packet& p) {
    uint8_t wire[MAX_WIRE];
    size_t n = packetToWire(p, wire, sizeof(wire));
    return n && tr_[i]->write(wire, n);
}

// Send toward p.dst: the learned transport if there is one, otherwise all but `exceptIdx`.
void Router::sendToward(const Packet& p, size_t exceptIdx) {
    if (p.dst != ADDR_BROADCAST && route_[p.dst] != NONE) {
        size_t i = route_[p.dst];
        if (i != exceptIdx) sendOn(i, p);
        return;
    }
    for (size_t i = 0; i < n_; i++)
        if (i != exceptIdx) sendOn(i, p);
}

void Router::handle(const Packet& p, size_t from) {
    if (p.src != ADDR_BROADCAST) route_[p.src] = (uint8_t)from;

    bool forMe = (p.dst == disp_.nodeId()) || (p.dst == ADDR_BROADCAST);
    if (!forMe || p.dst == ADDR_BROADCAST) {
        // Not ours, or a broadcast that every other link should see too.
        Packet copy = p;
        sendToward(copy, from);
        forwarded_++;
    }
    if (forMe) {
        Packet reply;
        if (disp_.handle(p, reply)) sendOn(from, reply);
    }
}

void Router::poll() {
    for (size_t i = 0; i < n_; i++) {
        for (size_t k = 0; k < MAX_BYTES_PER_POLL; k++) {
            int b = tr_[i]->read();
            if (b < 0) break;
            Packet p;
            if (dec_[i].feed((uint8_t)b, p)) handle(p, i);
        }
    }
}

bool Router::send(Packet p) {
    p.src = disp_.nodeId();
    sendToward(p, MAX_TRANSPORTS);  // no transport excluded
    return true;
}

}  // namespace actua
