/* CSE220 Lab 2: 3C miss classification for the dcache.
 *
 * Implements the C-callable API declared in dcache_3c.h.
 *
 * Classification rules (for each dcache *access*):
 *   - If the access hits the real dcache -> "dcache_hit".
 *   - If the access was satisfied by the store-forwarding buffer ->
 *     "store_buffer_hit" (separate bucket; timing-sensitive, per lab note).
 *   - Else the access missed the dcache. We classify the miss as:
 *       - compulsory : first time this line address is ever observed.
 *       - capacity   : not compulsory, and a same-sized fully-associative
 *                      LRU cache would *also* have missed.
 *       - conflict   : not compulsory, and the FA model would have hit.
 *
 * Only updates on the dcache path (caller's responsibility) and only
 * commits the line to the FA model + ever_seen set when insert_succeeded is
 * true (per the lab note about L2 back-pressure causing failed insertions
 * that retry next cycle).
 */

#include "dcache_3c.h"

#include <cstdint>
#include <cstdio>
#include <list>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace {

struct ThreeCState {
  uint32_t num_lines = 0;
  uint32_t line_size = 0;

  /* Set of line addresses we've ever observed an access to.  Used only to
   * distinguish compulsory from capacity/conflict. */
  std::unordered_set<uint64_t> ever_seen;

  /* Fully-associative LRU cache model with `num_lines` slots.
   * MRU at front, LRU at back.  A companion map gives O(1) lookup. */
  std::list<uint64_t> fa_order;
  std::unordered_map<uint64_t, std::list<uint64_t>::iterator> fa_index;

  /* Counters. */
  uint64_t accesses = 0;
  uint64_t hits = 0;
  uint64_t misses = 0;
  uint64_t compulsory = 0;
  uint64_t capacity = 0;
  uint64_t conflict = 0;
  uint64_t store_buffer_hits = 0;

  bool initialized = false;
};

ThreeCState g_state;

inline bool fa_lookup(uint64_t line_addr) {
  auto it = g_state.fa_index.find(line_addr);
  if (it == g_state.fa_index.end())
    return false;
  /* Move to front = MRU. */
  g_state.fa_order.splice(g_state.fa_order.begin(), g_state.fa_order, it->second);
  it->second = g_state.fa_order.begin();
  return true;
}

inline void fa_insert(uint64_t line_addr) {
  /* No-op if already present (touched by fa_lookup).  Otherwise insert at MRU
   * and evict the LRU tail if we're over capacity. */
  if (g_state.fa_index.count(line_addr))
    return;

  g_state.fa_order.push_front(line_addr);
  g_state.fa_index[line_addr] = g_state.fa_order.begin();

  if (g_state.fa_order.size() > g_state.num_lines) {
    uint64_t evicted = g_state.fa_order.back();
    g_state.fa_order.pop_back();
    g_state.fa_index.erase(evicted);
  }
}

}  // anonymous namespace

extern "C" void dcache_3c_init(uint32_t num_lines, uint32_t line_size_bytes) {
  g_state = ThreeCState{};
  g_state.num_lines = num_lines;
  g_state.line_size = line_size_bytes;
  g_state.fa_index.reserve(num_lines * 2 + 16);
  g_state.ever_seen.reserve(1u << 20);
  g_state.initialized = true;
}

extern "C" void dcache_3c_record_access(uint64_t line_addr, uint8_t was_hit,
                                        uint8_t store_buffer_hit,
                                        uint8_t insert_succeeded) {
  if (!g_state.initialized || g_state.num_lines == 0)
    return;

  g_state.accesses++;

  if (store_buffer_hit) {
    /* Served by store-forwarding buffer: count separately and don't update
     * the 3C models (the access never touched the dcache data). */
    g_state.store_buffer_hits++;
    return;
  }

  if (was_hit) {
    g_state.hits++;
    /* Update the FA model's LRU ordering; guaranteed to be present because
     * the real dcache is smaller-or-equal in the sets that map here. */
    fa_lookup(line_addr);
    /* Real hits don't trigger insertions, but we should mark the line as
     * seen so a later eviction + re-access isn't wrongly flagged as
     * compulsory. (A hit implies a prior successful insert.) */
    g_state.ever_seen.insert(line_addr);
    return;
  }

  /* Miss path.
   * If the insertion into the real dcache did not succeed (L2 back-pressure
   * retry), don't credit this miss anywhere - the access will be re-attempted
   * next cycle and we'll count it then. */
  if (!insert_succeeded)
    return;

  g_state.misses++;

  const bool seen_before = g_state.ever_seen.count(line_addr) != 0;
  const bool fa_hit = fa_lookup(line_addr);

  if (!seen_before) {
    g_state.compulsory++;
  } else if (!fa_hit) {
    g_state.capacity++;
  } else {
    g_state.conflict++;
  }

  /* Commit the line to both models. */
  g_state.ever_seen.insert(line_addr);
  fa_insert(line_addr);
}

extern "C" void dcache_3c_dump_csv(const char* path) {
  if (!g_state.initialized)
    return;

  FILE* f = std::fopen(path, "w");
  if (!f)
    return;

  std::fprintf(f, "metric,value\n");
  std::fprintf(f, "num_lines,%u\n", g_state.num_lines);
  std::fprintf(f, "line_size_bytes,%u\n", g_state.line_size);
  std::fprintf(f, "accesses,%lu\n", static_cast<unsigned long>(g_state.accesses));
  std::fprintf(f, "hits,%lu\n", static_cast<unsigned long>(g_state.hits));
  std::fprintf(f, "misses,%lu\n", static_cast<unsigned long>(g_state.misses));
  std::fprintf(f, "compulsory,%lu\n", static_cast<unsigned long>(g_state.compulsory));
  std::fprintf(f, "capacity,%lu\n", static_cast<unsigned long>(g_state.capacity));
  std::fprintf(f, "conflict,%lu\n", static_cast<unsigned long>(g_state.conflict));
  std::fprintf(f, "store_buffer_hits,%lu\n",
               static_cast<unsigned long>(g_state.store_buffer_hits));
  std::fclose(f);
}
