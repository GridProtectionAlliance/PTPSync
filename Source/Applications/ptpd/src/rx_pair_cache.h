/* Bounded PTPv2 two-step matching cache for Windows.
 * Caller validates parent, domain, and message lengths before submission.
 * TimeInternal must be defined by the including client. */
#ifndef PTPD_RX_PAIR_CACHE_H
#define PTPD_RX_PAIR_CACHE_H
#include <stdint.h>
#include <string.h>

#define RX_PAIR_CAPACITY 8
#define RX_PAIR_MAX_AGE_MS 4000ULL
enum RxPairPart { RX_PART_SYNC = 1, RX_PART_FOLLOW = 2 };
enum RxPairStatus { RX_PAIR_STORED, RX_PAIR_COMPLETE, RX_PAIR_DUPLICATE, RX_PAIR_LATE };

typedef struct {
    uint64_t created;
    uint16_t seq;
    unsigned parts;
    TimeInternal syncReceive, syncCorrection, followOrigin, followCorrection;
} RxPairSlot;

typedef struct {
    RxPairSlot slot[RX_PAIR_CAPACITY];
    uint16_t lastCompleted;
    unsigned hasCompleted;
} RxPairCache;

typedef struct {
    enum RxPairStatus status;
    unsigned expired, evicted, superseded, reordered;
    RxPairSlot pair;
} RxPairResult;

static void rxPairCacheReset(RxPairCache *cache)
{
    memset(cache, 0, sizeof(*cache));
}

/* RFC-style serial arithmetic: 65535 -> 0 is forward, duplicates and
 * sequences one half-space behind are not. Reset after loss/master change. */
static int rxPairIsNewer(uint16_t seq, uint16_t previous)
{
    uint16_t distance = (uint16_t)(seq - previous);
    return distance != 0 && distance < 0x8000U;
}

static unsigned rxPairExpire(RxPairCache *cache, uint64_t now)
{
    unsigned i, expired = 0;
    for (i = 0; i < RX_PAIR_CAPACITY; i++) {
        RxPairSlot *s = &cache->slot[i];
        if (s->parts && now - s->created >= RX_PAIR_MAX_AGE_MS) {
            s->parts = 0;
            expired++;
        }
    }
    return expired;
}

static unsigned rxPairPending(const RxPairCache *cache)
{
    unsigned i, pending = 0;
    for (i = 0; i < RX_PAIR_CAPACITY; i++)
        if (cache->slot[i].parts) pending++;
    return pending;
}

static unsigned rxPairCommit(RxPairCache *cache, uint16_t seq)
{
    unsigned i, superseded = 0;
    cache->hasCompleted = 1;
    cache->lastCompleted = seq;
    for (i = 0; i < RX_PAIR_CAPACITY; i++) {
        RxPairSlot *s = &cache->slot[i];
        if (s->parts && !rxPairIsNewer(s->seq, seq)) {
            s->parts = 0;
            superseded++;
        }
    }
    return superseded;
}

static RxPairResult rxPairSubmit(RxPairCache *cache, uint16_t seq,
    enum RxPairPart part, const TimeInternal *stamp,
    const TimeInternal *correction, uint64_t now)
{
    RxPairResult result;
    unsigned i;
    RxPairSlot *s = 0, *empty = 0, *oldest = 0;
    memset(&result, 0, sizeof(result));
    result.expired = rxPairExpire(cache, now);
    if (cache->hasCompleted && !rxPairIsNewer(seq, cache->lastCompleted)) {
        result.status = seq == cache->lastCompleted ? RX_PAIR_DUPLICATE : RX_PAIR_LATE;
        return result;
    }
    for (i = 0; i < RX_PAIR_CAPACITY; i++) {
        RxPairSlot *candidate = &cache->slot[i];
        if (candidate->parts && candidate->seq == seq) { s = candidate; break; }
        if (!candidate->parts) { if (!empty) empty = candidate; }
        else if (!oldest || candidate->created < oldest->created) oldest = candidate;
    }
    if (!s) {
        s = empty ? empty : oldest;
        if (!empty) result.evicted = 1;
        memset(s, 0, sizeof(*s));
        s->seq = seq;
        s->created = now;
    }
    if (s->parts & (unsigned)part) {
        result.status = RX_PAIR_DUPLICATE;
        return result;
    }
    if (part == RX_PART_SYNC) {
        s->syncReceive = *stamp;
        s->syncCorrection = *correction;
        result.reordered = (s->parts & RX_PART_FOLLOW) != 0;
    } else {
        s->followOrigin = *stamp;
        s->followCorrection = *correction;
    }
    s->parts |= (unsigned)part;
    if (s->parts != (RX_PART_SYNC | RX_PART_FOLLOW)) {
        result.status = RX_PAIR_STORED;
        return result;
    }
    result.pair = *s;
    result.status = RX_PAIR_COMPLETE;
    s->parts = 0;
    /* Never apply an older pair after a newer completed update. */
    result.superseded = rxPairCommit(cache, seq);
    return result;
}
#endif
