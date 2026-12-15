#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../charge_logic.h"

static ChargeConfig defaults(void)
{
    ChargeConfig c = {80, 75, 4050, 3950, 2};
    return c;
}

static ChargeSample sample(int online, int charging, int percent, int mv)
{
    ChargeSample s = {1, online, charging, percent, mv};
    return s;
}

int main(void)
{
    ChargeConfig c = defaults();
    ChargeState st;
    ChargeSample s;
    ChargeAction a;

    assert(charge_config_is_safe(&c));
    assert(charge_percent_to_voltage_mv(50) == 3700);
    assert(charge_percent_to_voltage_mv(73) == 3930);
    assert(charge_percent_to_voltage_mv(75) == 3950);
    assert(charge_percent_to_voltage_mv(80) == 4050);
    assert(charge_percent_to_voltage_mv(90) == 4150);
    assert(charge_percent_to_voltage_mv(49) == -1);
    assert(charge_percent_to_voltage_mv(91) == -1);
    c.limit_percent = 70;
    c.resume_percent = 67;
    c.stop_voltage_mv = charge_percent_to_voltage_mv(c.limit_percent);
    c.resume_voltage_mv = charge_percent_to_voltage_mv(c.resume_percent);
    assert(charge_config_is_safe(&c));
    c.limit_percent = 90;
    c.resume_percent = 85;
    c.stop_voltage_mv = charge_percent_to_voltage_mv(c.limit_percent);
    c.resume_voltage_mv = charge_percent_to_voltage_mv(c.resume_percent);
    assert(charge_config_is_safe(&c));
    c = defaults();
    c.resume_percent = 79;
    assert(!charge_config_is_safe(&c));
    c = defaults();

    memset(&st, 0, sizeof(st));
    s = sample(1, 1, 79, 4000);
    assert(charge_logic_step(&c, &s, &st) == CHARGE_ACTION_NONE);
    /* Reported percentage alone never controls the charge gate. */
    s = sample(1, 1, 100, 4020);
    assert(charge_logic_step(&c, &s, &st) == CHARGE_ACTION_NONE);
    s = sample(1, 1, 0, 4050);
    assert(charge_logic_step(&c, &s, &st) == CHARGE_ACTION_NONE);
    assert(charge_logic_step(&c, &s, &st) == CHARGE_ACTION_FORBID);
    charge_logic_commit(&st, CHARGE_ACTION_FORBID, 1);
    assert(st.owns_forbid == 1);

    s = sample(1, 0, 100, 3980);
    assert(charge_logic_step(&c, &s, &st) == CHARGE_ACTION_NONE);
    s = sample(1, 0, 100, 3940);
    assert(charge_logic_step(&c, &s, &st) == CHARGE_ACTION_NONE);
    assert(charge_logic_step(&c, &s, &st) == CHARGE_ACTION_PERMIT);
    charge_logic_commit(&st, CHARGE_ACTION_PERMIT, 1);
    assert(st.owns_forbid == 0);

    /* Invalid or coarse Go percentage is harmless when voltage is valid. */
    memset(&st, 0, sizeof(st));
    s = sample(1, 1, -1, 4060);
    assert(charge_sample_is_valid(&s));
    assert(charge_logic_step(&c, &s, &st) == CHARGE_ACTION_NONE);
    assert(charge_logic_step(&c, &s, &st) == CHARGE_ACTION_FORBID);

    /* One-frame spikes and unplugged high readings do nothing. */
    memset(&st, 0, sizeof(st));
    s = sample(1, 1, 30, 4100);
    assert(charge_logic_step(&c, &s, &st) == CHARGE_ACTION_NONE);
    s = sample(1, 1, 30, 3900);
    assert(charge_logic_step(&c, &s, &st) == CHARGE_ACTION_NONE);
    s = sample(0, 0, 100, 4200);
    assert(charge_logic_step(&c, &s, &st) == CHARGE_ACTION_NONE);

    /* Invalid telemetry must fail closed to "do not touch hardware". */
    s = sample(1, 1, -1, 0);
    assert(!charge_sample_is_valid(&s));
    assert(charge_logic_step(&c, &s, &st) == CHARGE_ACTION_NONE);

    a = CHARGE_ACTION_FORBID;
    charge_logic_commit(&st, a, 0);
    assert(st.owns_forbid == 0);

    /* The charging flag can lag a successful pause. Never stack holds. */
    memset(&st, 0, sizeof(st));
    s = sample(1, 1, 0, 4100);
    assert(charge_logic_step(&c, &s, &st) == CHARGE_ACTION_NONE);
    s.power_online = -1;
    assert(!charge_sample_is_valid(&s));
    assert(charge_logic_step(&c, &s, &st) == CHARGE_ACTION_NONE);
    s.power_online = 1;
    assert(charge_logic_step(&c, &s, &st) == CHARGE_ACTION_NONE);
    assert(charge_logic_step(&c, &s, &st) == CHARGE_ACTION_FORBID);
    charge_logic_commit(&st, CHARGE_ACTION_FORBID, 1);
    for (int i = 0; i < 100; ++i) {
        s.charging = (i / 3) & 1;
        assert(charge_logic_step(&c, &s, &st) == CHARGE_ACTION_NONE);
    }
    s.charging = -1;
    assert(!charge_sample_is_valid(&s));
    s.charging = 0;
    s.battery_exists = -1;
    assert(!charge_sample_is_valid(&s));
    s.battery_exists = 0;
    assert(!charge_sample_is_valid(&s));
    s.battery_exists = 1;
    s.voltage_mv = 3950;
    assert(charge_logic_step(&c, &s, &st) == CHARGE_ACTION_NONE);
    assert(charge_logic_step(&c, &s, &st) == CHARGE_ACTION_PERMIT);
    charge_logic_commit(&st, CHARGE_ACTION_PERMIT, 0);
    assert(st.owns_forbid);
    charge_logic_commit(&st, CHARGE_ACTION_PERMIT, 1);
    assert(!st.owns_forbid);
    puts("charge logic tests passed");
    return 0;
}
