#pragma once
#include "../core/registry.h"
#include "kv_store.h"

namespace actua {

// Saves registry parameters flagged PARAM_PERSIST and restores them at boot.
// Each parameter is stored under the key "p<id>" as its raw bytes. A stored value that no longer fits the
// parameter (wrong size, or outside min/max after a firmware change) is ignored and the default stays.
class ParamStore {
public:
    explicit ParamStore(KvStore& kv) : kv_(kv) {}

    // Call once after every parameter has been added. Returns how many values were restored.
    size_t loadAll(Registry& reg);

    // Call from the registry's change hook. Does nothing for parameters that are not PARAM_PERSIST.
    bool save(const Param& p);

    // Forget every persisted parameter of the registry (the defaults return at the next boot).
    size_t eraseAll(const Registry& reg);

    uint32_t saveErrors() const { return saveErrors_; }

private:
    KvStore& kv_;
    uint32_t saveErrors_ = 0;
};

}  // namespace actua
