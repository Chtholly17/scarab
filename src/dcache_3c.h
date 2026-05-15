/* CSE220 Lab 2: 3C miss classification for the dcache.
 *
 * Classifies every dcache miss as compulsory / capacity / conflict using an
 * auxiliary fully-associative LRU cache model plus a set of "lines ever
 * touched".  Store-buffer hits are tracked as a separate bucket so timing-
 * sensitive store-buffer probes don't pollute the miss breakdown.
 *
 * This header is C-callable (extern "C" on the C++ side) so it can be used
 * from dcache_stage.c while keeping the implementation in a .cc file that
 * uses std::unordered_set / std::list.
 */

#ifndef __DCACHE_3C_H__
#define __DCACHE_3C_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

void dcache_3c_init(uint32_t num_lines, uint32_t line_size_bytes);

/* Called on every non-speculative dcache access on the dcache path.
 *   line_addr          : dcache line address (paddr >> log2(line_size))
 *   was_hit            : 1 if the real dcache hit, 0 on miss
 *   store_buffer_hit   : 1 if the op was satisfied by the store forwarding
 *                        buffer instead of the dcache (counts in the SB
 *                        bucket and skips 3C bookkeeping)
 *   insert_succeeded   : 1 if the miss triggered a successful line insertion
 *                        into the dcache (L2 back-pressure may cause the
 *                        insert to retry - we only count those that stuck)
 */
void dcache_3c_record_access(uint64_t line_addr, uint8_t was_hit,
                             uint8_t store_buffer_hit,
                             uint8_t insert_succeeded);

/* Dump per-core 3C counters to path in CSV form. */
void dcache_3c_dump_csv(const char* path);

#ifdef __cplusplus
}
#endif

#endif /* __DCACHE_3C_H__ */
