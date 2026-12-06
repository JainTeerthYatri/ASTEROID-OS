#ifndef ASTEROID_TRUSTED_TIME_H
#define ASTEROID_TRUSTED_TIME_H

#include <stdint.h>
#include <asteroid/roughtime.h>

#define ASTEROID_TRUSTED_TIME_TICKS_PER_SECOND 100U
#define ASTEROID_TRUSTED_TIME_MAX_SNAPSHOT_AGE_TICKS 360000U
#define ASTEROID_TRUSTED_TIME_MAX_UNCERTAINTY_MILLISECONDS 60000U

typedef struct {
    uint64_t utc_midpoint_seconds;
    uint32_t uncertainty_seconds;
    uint64_t monotonic_ticks;
    uint64_t expires_at_ticks;
    uint64_t generation;
    uint32_t source_count;
    uint8_t server_key_id[32];
    uint32_t authenticated;
} asteroid_trusted_time_snapshot_t;

typedef struct {
    uint64_t utc_seconds;
    uint64_t earliest_utc_seconds;
    uint64_t latest_utc_seconds;
    uint64_t uncertainty_milliseconds;
} asteroid_trusted_time_now_t;

/* Accept a cryptographically verified Roughtime sample into an in-memory
   monotonic snapshot. The caller remains responsible for multi-server policy. */
int32_t asteroid_trusted_time_snapshot_accept(
    asteroid_trusted_time_snapshot_t *snapshot,
    const asteroid_roughtime_sample_t *sample,
    uint64_t current_monotonic_ticks,
    uint64_t maximum_snapshot_age_ticks);

/* Derive current UTC only from a live authenticated snapshot. No RTC, host
   clock, filesystem timestamp, DNS, DHCP, or unauthenticated NTP fallback. */
int32_t asteroid_trusted_time_snapshot_get(
    const asteroid_trusted_time_snapshot_t *snapshot,
    uint64_t current_monotonic_ticks,
    uint64_t maximum_uncertainty_milliseconds,
    asteroid_trusted_time_now_t *now);

#endif
