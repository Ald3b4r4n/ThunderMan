// ThunderMan - rewind: recent save states kept as a compact backwards chain
//
// The newest state is kept whole. Each older one is stored only as what changed
// between it and the state after it (XOR, with the runs of unchanged bytes
// squeezed out), so a few seconds of play cost a few megabytes instead of five
// per state. Rewinding walks the chain backwards; the oldest steps are dropped
// when the memory budget is reached.
#pragma once
#include "core/common.h"
#include <deque>
#include <vector>

namespace thunder {

class Rewind {
public:
    void clear();
    // A new state, the newest. `state` is taken over (left empty).
    void push(std::vector<u8>& state);
    // The newest state still kept (the one pushed last, then the ones before it).
    // False when there is nothing left to go back to.
    bool pop(std::vector<u8>& out);
    bool empty() const { return !have_; }
    size_t bytes() const { return bytes_ + cur_.size(); }
    size_t steps() const { return have_ ? deltas_.size() + 1 : 0; }

    size_t budget = size_t(192) << 20;  // memory for the older steps
    size_t max_steps = 0;               // most steps kept, 0 = only the budget counts

private:
    static void encode(const std::vector<u8>& older, const std::vector<u8>& newer, std::vector<u8>& out);
    static void decode(const std::vector<u8>& newer, const std::vector<u8>& delta, std::vector<u8>& out);

    std::vector<u8> cur_;                   // newest state, whole
    bool have_ = false;
    std::deque<std::vector<u8>> deltas_;    // back(): turns cur_ into the state before it
    size_t bytes_ = 0;                      // sum of the deltas' sizes
    std::vector<u8> scratch_;
};

}  // namespace thunder
