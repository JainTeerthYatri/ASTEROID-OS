#include <asteroid/trusted_time.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define ASTEROID_TIME_DRIFT_DENOMINATOR 1000U /* conservative 1000 ppm budget */

static int trusted_time_key_id_valid(const uint8_t key_id[32]) {
    uint8_t aggregate = 0U;
    for (size_t i = 0U; i < 32U; ++i) aggregate |= key_id[i];
    return aggregate != 0U;
}

static uint64_t trusted_time_drift_bound(uint64_t elapsed_seconds) {
    uint64_t drift = elapsed_seconds / ASTEROID_TIME_DRIFT_DENOMINATOR;
    if ((elapsed_seconds % ASTEROID_TIME_DRIFT_DENOMINATOR) != 0U)
        drift++;
    return drift;
}

int32_t asteroid_trusted_time_snapshot_accept(
    asteroid_trusted_time_snapshot_t *snapshot,
    const asteroid_roughtime_sample_t *sample,
    uint64_t current_monotonic_ticks,
    uint64_t maximum_snapshot_age_ticks) {
    if (snapshot == NULL || sample == NULL ||
        sample->server_count < 3U ||
        sample->server_count > ASTEROID_ROUGHTIME_MAX_SERVERS ||
        sample->radius_seconds == 0U ||
        (uint64_t)sample->radius_seconds * 1000U >
            ASTEROID_TRUSTED_TIME_MAX_UNCERTAINTY_MILLISECONDS ||
        sample->midpoint_utc_seconds <= sample->radius_seconds ||
        sample->midpoint_utc_seconds >
            UINT64_MAX - (uint64_t)sample->radius_seconds ||
        maximum_snapshot_age_ticks == 0U ||
        maximum_snapshot_age_ticks > ASTEROID_TRUSTED_TIME_MAX_SNAPSHOT_AGE_TICKS ||
        current_monotonic_ticks >
            UINT64_MAX - maximum_snapshot_age_ticks)
        return -22;
    uint8_t key_id_nonzero = 0U;
    for (size_t key_index = 0U; key_index < sizeof(sample->server_key_id);
         ++key_index)
        key_id_nonzero |= sample->server_key_id[key_index];
    if (key_id_nonzero == 0U) return -22;

    /* Snapshot state is security-sensitive: reject unknown state encodings
       and never wrap the generation counter back to one. */
    if (snapshot->authenticated > 1U ||
        (snapshot->authenticated == 0U && snapshot->generation != 0U))
        return -22;
    if (snapshot->authenticated == 1U &&
        !trusted_time_key_id_valid(snapshot->server_key_id))
        return -34;
    if (snapshot->authenticated == 1U &&
        snapshot->generation == UINT64_MAX)
        return -75; /* EOVERFLOW: preserve strict generation monotonicity. */

    uint64_t midpoint = sample->midpoint_utc_seconds;
    uint32_t radius = sample->radius_seconds;

    if (snapshot->authenticated == 1U) {
        if (snapshot->uncertainty_seconds == 0U ||
            snapshot->utc_midpoint_seconds <= snapshot->uncertainty_seconds ||
            snapshot->expires_at_ticks <= snapshot->monotonic_ticks ||
            snapshot->generation == 0U ||
            snapshot->source_count < 3U ||
            snapshot->source_count > ASTEROID_ROUGHTIME_MAX_SERVERS ||
            current_monotonic_ticks < snapshot->monotonic_ticks)
            return -34;
        uint64_t elapsed_ticks =
            current_monotonic_ticks - snapshot->monotonic_ticks;
        uint64_t elapsed_seconds =
            elapsed_ticks / ASTEROID_TRUSTED_TIME_TICKS_PER_SECOND;
        if (snapshot->utc_midpoint_seconds > UINT64_MAX - elapsed_seconds)
            return -34;
        uint64_t predicted_midpoint =
            snapshot->utc_midpoint_seconds + elapsed_seconds;
        uint64_t drift = trusted_time_drift_bound(elapsed_seconds);
        uint64_t old_uncertainty =
            (uint64_t)snapshot->uncertainty_seconds + drift;
        uint64_t expected_lower =
            predicted_midpoint > old_uncertainty
                ? predicted_midpoint - old_uncertainty : 0U;
        uint64_t expected_upper =
            predicted_midpoint > UINT64_MAX - old_uncertainty
                ? UINT64_MAX : predicted_midpoint + old_uncertainty;
        uint64_t sample_lower =
            sample->midpoint_utc_seconds - sample->radius_seconds;
        uint64_t sample_upper =
            sample->midpoint_utc_seconds + sample->radius_seconds;
        /* A new measurement must not place its entire interval behind the
           previous monotonic prediction. This prevents a published UTC point
           estimate from stepping backwards within overlapping uncertainty. */
        if (sample_upper < predicted_midpoint) return -34;
        uint64_t intersection_lower =
            sample_lower > expected_lower ? sample_lower : expected_lower;
        uint64_t intersection_upper =
            sample_upper < expected_upper ? sample_upper : expected_upper;
        if (intersection_lower > intersection_upper)
            return -34;

        uint64_t intersection_width =
            intersection_upper - intersection_lower;
        uint64_t intersection_radius;
        if (sample_lower <= predicted_midpoint) {
            midpoint = predicted_midpoint;
            uint64_t left_radius = midpoint - intersection_lower;
            uint64_t right_radius = intersection_upper - midpoint;
            intersection_radius = left_radius > right_radius
                ? left_radius : right_radius;
        } else {
            midpoint = intersection_lower + intersection_width / 2U;
            intersection_radius =
                intersection_width / 2U + intersection_width % 2U;
        }
        if (intersection_radius == 0U) intersection_radius = 1U;
        if (intersection_radius > UINT32_MAX ||
            intersection_radius * 1000U >
                ASTEROID_TRUSTED_TIME_MAX_UNCERTAINTY_MILLISECONDS)
            return -34;
        radius = (uint32_t)intersection_radius;
    }

    uint64_t next_generation = snapshot->authenticated == 1U
        ? snapshot->generation + 1U : 1U;
    snapshot->utc_midpoint_seconds = midpoint;
    snapshot->uncertainty_seconds = radius;
    snapshot->monotonic_ticks = current_monotonic_ticks;
    snapshot->expires_at_ticks =
        current_monotonic_ticks + maximum_snapshot_age_ticks;
    snapshot->generation = next_generation;
    snapshot->source_count = sample->server_count;
    memcpy(snapshot->server_key_id, sample->server_key_id,
           sizeof(snapshot->server_key_id));
    snapshot->authenticated = 1U;
    return 0;
}

int32_t asteroid_trusted_time_snapshot_get(
    const asteroid_trusted_time_snapshot_t *snapshot,
    uint64_t current_monotonic_ticks,
    uint64_t maximum_uncertainty_milliseconds,
    asteroid_trusted_time_now_t *now) {
    if (snapshot == NULL || now == NULL ||
        snapshot->authenticated != 1U ||
        !trusted_time_key_id_valid(snapshot->server_key_id) ||
        snapshot->source_count < 3U ||
        snapshot->source_count > ASTEROID_ROUGHTIME_MAX_SERVERS ||
        snapshot->uncertainty_seconds == 0U ||
        snapshot->utc_midpoint_seconds <= snapshot->uncertainty_seconds ||
        snapshot->generation == 0U ||
        snapshot->expires_at_ticks <= snapshot->monotonic_ticks ||
        current_monotonic_ticks < snapshot->monotonic_ticks ||
        current_monotonic_ticks >= snapshot->expires_at_ticks)
        return -11;
    if (maximum_uncertainty_milliseconds == 0U ||
        maximum_uncertainty_milliseconds >
            ASTEROID_TRUSTED_TIME_MAX_UNCERTAINTY_MILLISECONDS)
        return -22;

    uint64_t elapsed_ticks =
        current_monotonic_ticks - snapshot->monotonic_ticks;
    uint64_t elapsed_seconds =
        elapsed_ticks / ASTEROID_TRUSTED_TIME_TICKS_PER_SECOND;
    if (snapshot->utc_midpoint_seconds > UINT64_MAX - elapsed_seconds)
        return -34;
    uint64_t midpoint = snapshot->utc_midpoint_seconds + elapsed_seconds;
    uint64_t fractional_ticks =
        elapsed_ticks % ASTEROID_TRUSTED_TIME_TICKS_PER_SECOND;
    uint64_t drift = trusted_time_drift_bound(elapsed_seconds);
    if ((uint64_t)snapshot->uncertainty_seconds > UINT64_MAX - drift)
        return -34;
    uint64_t uncertainty_seconds =
        (uint64_t)snapshot->uncertainty_seconds + drift;
    uint64_t latest_extra_seconds = fractional_ticks != 0U ? 1U : 0U;
    if (uncertainty_seconds > UINT64_MAX - latest_extra_seconds)
        return -34;
    uint64_t upper_uncertainty_seconds =
        uncertainty_seconds + latest_extra_seconds;
    if (midpoint < uncertainty_seconds ||
        midpoint > UINT64_MAX - upper_uncertainty_seconds)
        return -34;
    /* The remaining fractional second is already conservatively rounded
       up by latest_extra_seconds; adding its milliseconds again would
       double-count that interval and overstate uncertainty. */
    if (upper_uncertainty_seconds > UINT64_MAX / 1000U)
        return -34;
    uint64_t uncertainty_milliseconds =
        upper_uncertainty_seconds * 1000U;
    if (uncertainty_milliseconds > maximum_uncertainty_milliseconds)
        return -34;

    now->utc_seconds = midpoint;
    now->earliest_utc_seconds = midpoint - uncertainty_seconds;
    now->latest_utc_seconds =
        midpoint + uncertainty_seconds + latest_extra_seconds;
    now->uncertainty_milliseconds = uncertainty_milliseconds;
    return 0;
}
