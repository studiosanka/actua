// Turns a request packet into a reply packet. Transport-independent.
//
// Reserved command ids (below 0x0100):
//   0x0001 PING          payload echoed back
//   0x0002 HELLO         reply: proto, node id, firmware string
//   0x0003 SCHEMA_READ   request: offset u16. reply: total u16, then up to SCHEMA_CHUNK bytes of JSON
//   0x0010 PARAM_GET     request: param id u16. reply: value bytes
//   0x0011 PARAM_SET     request: param id u16, value bytes
// Commands from 0x0100 up come from the registry. Every reply starts with a Status byte.
#pragma once
#include "frame.h"
#include "registry.h"

namespace actua {

constexpr uint16_t CMD_PING = 0x0001;
constexpr uint16_t CMD_HELLO = 0x0002;
constexpr uint16_t CMD_SCHEMA_READ = 0x0003;
constexpr uint16_t CMD_PARAM_GET = 0x0010;
constexpr uint16_t CMD_PARAM_SET = 0x0011;

class Dispatcher {
public:
    static constexpr size_t SCHEMA_MAX = 6144;
    static constexpr size_t SCHEMA_CHUNK = 192;

    Dispatcher(Registry& reg, uint8_t nodeId, const char* fwVersion)
        : reg_(reg), node_(nodeId), fw_(fwVersion) {}

    uint8_t nodeId() const { return node_; }
    void setNodeId(uint8_t id) { node_ = id; }

    // Returns true and fills `reply` if `in` is a request for this node.
    bool handle(const Packet& in, Packet& reply);

    // Number of commands addressed to this node (or broadcast) so far. Used as the host heartbeat: the safety
    // code stops motion when this stops counting up.
    uint32_t handled() const { return handled_; }

private:
    Registry& reg_;
    uint8_t node_;
    const char* fw_;
    char schema_[SCHEMA_MAX];
    size_t schemaLen_ = 0;
    uint32_t handled_ = 0;
};

}  // namespace actua
