#include <asteroid/trusted_time.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static asteroid_roughtime_sample_t sample_at(uint64_t midpoint, uint32_t radius) {
    asteroid_roughtime_sample_t sample;
    memset(&sample, 0, sizeof(sample));
    sample.midpoint_utc_seconds = midpoint;
    sample.radius_seconds = radius;
    sample.server_count = 3U;
    sample.server_key_id[0] = 0xA5U;
    return sample;
}

int main(void) {
    const uint64_t base_utc = 1800000000ULL;
    const uint64_t max_age = ASTEROID_TRUSTED_TIME_MAX_SNAPSHOT_AGE_TICKS;
    asteroid_trusted_time_snapshot_t snapshot = {0};
    asteroid_trusted_time_now_t now = {0};
    asteroid_roughtime_sample_t sample = sample_at(base_utc, 2U);

    if (asteroid_trusted_time_snapshot_accept(&snapshot, &sample, 1000U,
                                               max_age) != 0 ||
        snapshot.authenticated != 1U || snapshot.generation != 1U)
        return 1;
    if (asteroid_trusted_time_snapshot_get(&snapshot, 1000U,
            ASTEROID_TRUSTED_TIME_MAX_UNCERTAINTY_MILLISECONDS, &now) != 0 ||
        now.utc_seconds != base_utc)
        return 2;

    sample = sample_at(base_utc + 1U, 2U);
    if (asteroid_trusted_time_snapshot_accept(&snapshot, &sample, 1100U,
                                               max_age) != 0 ||
        snapshot.generation != 2U ||
        snapshot.utc_midpoint_seconds < base_utc + 1U)
        return 3;

    asteroid_trusted_time_snapshot_t before_replay = snapshot;
    sample = sample_at(base_utc, 1U);
    if (asteroid_trusted_time_snapshot_accept(&snapshot, &sample, 1200U,
                                               max_age) != -34 ||
        memcmp(&snapshot, &before_replay, sizeof(snapshot)) != 0)
        return 4;

    asteroid_trusted_time_snapshot_t malformed = {0};
    malformed.authenticated = 2U;
    sample = sample_at(base_utc, 2U);
    if (asteroid_trusted_time_snapshot_accept(&malformed, &sample, 1000U,
                                               max_age) != -22)
        return 5;

    memset(&malformed, 0, sizeof(malformed));
    malformed.generation = 7U;
    if (asteroid_trusted_time_snapshot_accept(&malformed, &sample, 1000U,
                                               max_age) != -22)
        return 6;

    malformed = snapshot;
    malformed.generation = UINT64_MAX;
    asteroid_trusted_time_snapshot_t before_overflow = malformed;
    sample = sample_at(base_utc + 2U, 2U);
    if (asteroid_trusted_time_snapshot_accept(&malformed, &sample, 1200U,
                                               max_age) != -75 ||
        memcmp(&malformed, &before_overflow, sizeof(malformed)) != 0)
        return 7;


    /* Snapshot reads must advance UTC from monotonic ticks and account for
       both the configured drift bound and sub-second elapsed ticks. */
    asteroid_trusted_time_snapshot_t live = {0};
    live.utc_midpoint_seconds = base_utc;
    live.uncertainty_seconds = 2U;
    live.monotonic_ticks = 1000U;
    live.expires_at_ticks = 5000U;
    live.generation = 9U;
    live.source_count = 3U;
    live.server_key_id[0] = 0xA5U;
    live.authenticated = 1U;

    /* A snapshot whose authenticated quorum identity was erased is invalid. */
    asteroid_trusted_time_snapshot_t missing_identity = live;
    memset(missing_identity.server_key_id, 0, sizeof(missing_identity.server_key_id));
    asteroid_trusted_time_now_t identity_untouched = {
        .utc_seconds = 21U, .earliest_utc_seconds = 22U,
        .latest_utc_seconds = 23U, .uncertainty_milliseconds = 24U
    };
    now = identity_untouched;
    if (asteroid_trusted_time_snapshot_get(&missing_identity, 1100U,
            ASTEROID_TRUSTED_TIME_MAX_UNCERTAINTY_MILLISECONDS, &now) != -11 ||
        memcmp(&now, &identity_untouched, sizeof(now)) != 0)
        return 16;
    missing_identity = live;
    memset(missing_identity.server_key_id, 0, sizeof(missing_identity.server_key_id));
    sample = sample_at(base_utc + 2U, 2U);
    if (asteroid_trusted_time_snapshot_accept(&missing_identity, &sample,
            1200U, max_age) != -34)
        return 17;
    memset(&now, 0, sizeof(now));
    if (asteroid_trusted_time_snapshot_get(&live, 1150U,
            ASTEROID_TRUSTED_TIME_MAX_UNCERTAINTY_MILLISECONDS, &now) != 0 ||
        now.utc_seconds != base_utc + 1U ||
        now.earliest_utc_seconds != base_utc - 2U ||
        now.latest_utc_seconds != base_utc + 5U ||
        now.uncertainty_milliseconds != 4000U)
        return 8;

    /* Expiry and monotonic rollback must fail without publishing partial data. */
    asteroid_trusted_time_now_t untouched = {
        .utc_seconds = 11U, .earliest_utc_seconds = 12U,
        .latest_utc_seconds = 13U, .uncertainty_milliseconds = 14U
    };
    now = untouched;
    if (asteroid_trusted_time_snapshot_get(&live, live.expires_at_ticks,
            ASTEROID_TRUSTED_TIME_MAX_UNCERTAINTY_MILLISECONDS, &now) != -11 ||
        memcmp(&now, &untouched, sizeof(now)) != 0)
        return 9;
    now = untouched;
    if (asteroid_trusted_time_snapshot_get(&live, live.monotonic_ticks - 1U,
            ASTEROID_TRUSTED_TIME_MAX_UNCERTAINTY_MILLISECONDS, &now) != -11 ||
        memcmp(&now, &untouched, sizeof(now)) != 0)
        return 10;

    /* Reject invalid caller uncertainty policy and snapshots over its ceiling. */
    if (asteroid_trusted_time_snapshot_get(&live, 1100U, 0U, &now) != -22 ||
        asteroid_trusted_time_snapshot_get(&live, 1100U,
            ASTEROID_TRUSTED_TIME_MAX_UNCERTAINTY_MILLISECONDS + 1U, &now) != -22)
        return 11;
    live.uncertainty_seconds = 60U;
    if (asteroid_trusted_time_snapshot_get(&live, 1100U,
            ASTEROID_TRUSTED_TIME_MAX_UNCERTAINTY_MILLISECONDS, &now) != -34)
        return 12;

    /* UTC arithmetic must fail closed at the upper representable boundary. */
    live.utc_midpoint_seconds = UINT64_MAX - 1U;
    live.uncertainty_seconds = 1U;
    live.monotonic_ticks = 1000U;
    live.expires_at_ticks = 5000U;
    now = untouched;
    if (asteroid_trusted_time_snapshot_get(&live, 1100U,
            ASTEROID_TRUSTED_TIME_MAX_UNCERTAINTY_MILLISECONDS, &now) != -34 ||
        memcmp(&now, &untouched, sizeof(now)) != 0)
        return 13;

    /* Invalid authentication metadata and malformed lifetime are unavailable. */
    live.utc_midpoint_seconds = base_utc;
    live.monotonic_ticks = 1000U;
    live.expires_at_ticks = 1000U;
    if (asteroid_trusted_time_snapshot_get(&live, 1000U,
            ASTEROID_TRUSTED_TIME_MAX_UNCERTAINTY_MILLISECONDS, &now) != -11)
        return 14;
    live.expires_at_ticks = 5000U;
    live.authenticated = 2U;
    if (asteroid_trusted_time_snapshot_get(&live, 1100U,
            ASTEROID_TRUSTED_TIME_MAX_UNCERTAINTY_MILLISECONDS, &now) != -11)
        return 15;

    puts("TRUSTED_TIME_ANTIROLLBACK_GENERATION_OK");
    return 0;
}
