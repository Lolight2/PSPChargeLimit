#ifndef GOCHARGELIMIT_CHARGE_LOGIC_H
#define GOCHARGELIMIT_CHARGE_LOGIC_H

typedef struct ChargeConfig {
    int limit_percent;
    int resume_percent;
    int stop_voltage_mv;
    int resume_voltage_mv;
    int confirmation_samples;
} ChargeConfig;

typedef struct ChargeSample {
    int battery_exists;
    int power_online;
    int charging;
    int percent;
    int voltage_mv;
} ChargeSample;

typedef enum ChargeAction {
    CHARGE_ACTION_NONE = 0,
    CHARGE_ACTION_FORBID = 1,
    CHARGE_ACTION_PERMIT = 2
} ChargeAction;

typedef struct ChargeState {
    int owns_forbid;
    ChargeAction pending_action;
    int pending_count;
} ChargeState;

int charge_config_is_safe(const ChargeConfig *config);
int charge_sample_is_valid(const ChargeSample *sample);
int charge_percent_to_voltage_mv(int percent);
ChargeAction charge_logic_step(const ChargeConfig *config,
                               const ChargeSample *sample,
                               ChargeState *state);
void charge_logic_commit(ChargeState *state, ChargeAction action, int succeeded);

#endif
