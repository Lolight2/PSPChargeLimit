#include "charge_logic.h"

static void clear_pending(ChargeState *state)
{
    state->pending_action = CHARGE_ACTION_NONE;
    state->pending_count = 0;
}

/*
 * Human-facing percentages are converted once at startup to conservative
 * single-cell lithium voltage thresholds.  Runtime decisions never use the
 * PSP's reported percentage.  Linear interpolation keeps every integer
 * percentage useful while preserving the deliberately wide 80/75 default
 * hysteresis (4050/3950 mV).
 */
int charge_percent_to_voltage_mv(int percent)
{
    static const int percent_points[] = {50, 55, 60, 65, 70, 75, 80, 85, 90};
    static const int voltage_points[] = {3700, 3750, 3800, 3850, 3900, 3950,
                                         4050, 4100, 4150};
    int i;

    if (percent < percent_points[0] || percent > percent_points[8]) return -1;
    for (i = 0; i < 8; ++i) {
        int low_percent = percent_points[i];
        int high_percent = percent_points[i + 1];
        if (percent <= high_percent) {
            int span_mv = voltage_points[i + 1] - voltage_points[i];
            return voltage_points[i] +
                   ((percent - low_percent) * span_mv) /
                   (high_percent - low_percent);
        }
    }
    return voltage_points[8];
}

int charge_config_is_safe(const ChargeConfig *config)
{
    if (config == 0) return 0;
    if (config->limit_percent < 70 || config->limit_percent > 90) return 0;
    if (config->resume_percent < 50 || config->resume_percent > 85) return 0;
    if (config->resume_percent > config->limit_percent - 3) return 0;
    if (config->stop_voltage_mv < 3900 || config->stop_voltage_mv > 4150) return 0;
    if (config->resume_voltage_mv < 3700 || config->resume_voltage_mv > 4100) return 0;
    if (config->resume_voltage_mv > config->stop_voltage_mv - 30) return 0;
    if (config->confirmation_samples < 2 || config->confirmation_samples > 5) return 0;
    return 1;
}

int charge_sample_is_valid(const ChargeSample *sample)
{
    /* The power APIs also return negative errors. Never treat those as true. */
    if (sample == 0 || sample->battery_exists != 1) return 0;
    if (sample->power_online != 0 && sample->power_online != 1) return 0;
    if (sample->charging != 0 && sample->charging != 1) return 0;
    /* Percentage is diagnostic only and may be coarse or invalid on a Go. */
    if (sample->voltage_mv < 3000 || sample->voltage_mv > 4400) return 0;
    return 1;
}

static ChargeAction confirmed_action(const ChargeConfig *config,
                                     ChargeState *state,
                                     ChargeAction wanted)
{
    if (wanted == CHARGE_ACTION_NONE) {
        clear_pending(state);
        return CHARGE_ACTION_NONE;
    }
    if (state->pending_action != wanted) {
        state->pending_action = wanted;
        state->pending_count = 1;
        return CHARGE_ACTION_NONE;
    }
    if (state->pending_count < config->confirmation_samples) {
        state->pending_count++;
    }
    if (state->pending_count >= config->confirmation_samples) {
        clear_pending(state);
        return wanted;
    }
    return CHARGE_ACTION_NONE;
}

ChargeAction charge_logic_step(const ChargeConfig *config,
                               const ChargeSample *sample,
                               ChargeState *state)
{
    ChargeAction wanted = CHARGE_ACTION_NONE;

    if (!charge_config_is_safe(config) || state == 0 ||
        !charge_sample_is_valid(sample)) {
        if (state != 0) clear_pending(state);
        return CHARGE_ACTION_NONE;
    }

    if (state->owns_forbid) {
        if (sample->voltage_mv <= config->resume_voltage_mv) {
            wanted = CHARGE_ACTION_PERMIT;
        }
        /* Forbid/Permit are counted on 6.60 and 6.61. A stale charging
           flag is not permission to acquire a second hold. */
    } else if (sample->power_online &&
               sample->voltage_mv >= config->stop_voltage_mv) {
        wanted = CHARGE_ACTION_FORBID;
    }

    return confirmed_action(config, state, wanted);
}

void charge_logic_commit(ChargeState *state, ChargeAction action, int succeeded)
{
    if (state == 0 || !succeeded) return;
    if (action == CHARGE_ACTION_FORBID) state->owns_forbid = 1;
    if (action == CHARGE_ACTION_PERMIT) state->owns_forbid = 0;
}
