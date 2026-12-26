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

    puts("TRUSTED_TIME_ANTIROLLBACK_GENERATION_OK");
    return 0;
}
