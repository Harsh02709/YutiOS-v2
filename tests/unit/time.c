#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <yuti/time.h>

static void calendar(void) {
    assert(!month_days(0, 1) && !month_days(10000, 2));
    assert(!month_days(2024, 13) && !month_days(2024, 0));
    assert(month_days(1900, 2) == 28 && month_days(2000, 2) == 29);
    assert(month_days(2024, 2) == 29 && month_days(2100, 2) == 28);
    assert(month_days(2024, 4) == 30 && month_days(2024, 12) == 31);
    assert(!strcmp(month_name(9), "September") && !*month_name(13));
    assert(first_weekday(1, 1) == 0 && first_weekday(0, 0) == 7);
    assert(first_weekday(2000, 1) == 5 && first_weekday(2024, 3) == 4);
    assert(first_weekday(2026, 2) == 6);
    /* A full Gregorian cycle spans 146097 days and repeats its weekdays. */
    unsigned y = 2000, m = 1, days = 0;
    do {
        assert(first_weekday(y, m) == (5 + days) % 7);
        days += month_days(y, m);
        assert(shift_month(&y, &m, 1));
    } while (y != 2400);
    assert(days == 146097 && m == 1);
    assert(shift_month(&y, &m, -1) && y == 2399 && m == 12);
    assert(shift_month(&y, &m, 13) && y == 2401 && m == 1);
    assert(!shift_month(&y, &m, INT_MIN) && !shift_month(&y, &m, INT_MAX));
    assert(y == 2401 && m == 1);
    y = 1;
    assert(!shift_month(&y, &m, -1) && y == 1 && m == 1);
    y = 9999;
    m = 12;
    assert(!shift_month(&y, &m, 1) && y == 9999 && m == 12);
    assert(!shift_month(NULL, &m, 0) && !shift_month(&y, NULL, 0));
}

static void wall_clock(void) {
    struct rtc_time t = {2000, 2, 29, 0, 5, 9};
    char s[12];
    assert(valid_rtc(&t));
    format_time(s, sizeof s, &t, false, true);
    assert(!strcmp(s, "12:05:09 AM"));
    format_time(s, sizeof s, &t, true, false);
    assert(!strcmp(s, "00:05"));
    t.hour = 12;
    format_time(s, sizeof s, &t, false, false);
    assert(!strcmp(s, "12:05 PM"));
    t.hour = 23;
    format_time(s, sizeof s, &t, true, true);
    assert(!strcmp(s, "23:05:09"));
    format_time(s, sizeof s, &t, false, true);
    assert(!strcmp(s, "11:05:09 PM"));
    format_time(s, 4, &t, true, false);
    assert(!strcmp(s, "23:"));
    format_time(s, sizeof s, NULL, true, true);
    assert(!strcmp(s, "--:--"));
    const struct rtc_time invalid[] = {
        {1999, 1, 1, 0, 0, 0}, {2100, 1, 1, 0, 0, 0}, {2023, 2, 29, 0, 0, 0},
        {2024, 4, 31, 0, 0, 0}, {2024, 13, 1, 0, 0, 0}, {2024, 1, 0, 0, 0, 0},
        {2024, 1, 1, 24, 0, 0}, {2024, 1, 1, 1, 60, 0}, {2024, 1, 1, 1, 2, 60}
    };
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        assert(!valid_rtc(&invalid[i]));
        format_time(s, sizeof s, &invalid[i], false, true);
        assert(!strcmp(s, "--:--"));
    }
}

static void durations(void) {
    struct timer t = {0};
    assert(timer_elapsed(&t, 100) == 0 && !t.running);
    timer_toggle(&t, 100);
    assert(!timer_poll(&t, 500) && timer_elapsed(&t, 500) == 400);
    timer_toggle(&t, 509);
    assert(!t.running && timer_elapsed(&t, 3000) == 409);
    timer_toggle(&t, 3010);
    assert(timer_elapsed(&t, 3101) == 500);
    timer_reset(&t, 300);
    assert(!t.running && timer_elapsed(&t, 9999) == 0);
    timer_toggle(&t, 10000);
    timer_toggle(&t, 10100);
    assert(!timer_poll(&t, 15000) && timer_elapsed(&t, 15000) == 100);
    timer_toggle(&t, 15000);
    assert(!timer_poll(&t, 15199));
    assert(timer_elapsed(&t, 20000) == 300 && timer_poll(&t, 20000));
    assert(!t.running && !timer_poll(&t, 20001));
    timer_toggle(&t, 21000);
    assert(t.running && timer_elapsed(&t, 21001) == 1);
    timer_toggle(&t, 21300); /* expiry and input in the same tick */
    assert(timer_poll(&t, 21300) && !timer_poll(&t, 21300));
    timer_reset(&t, 10);
    timer_toggle(&t, UINT64_MAX - 4);
    assert(timer_elapsed(&t, 4) == 9 && timer_poll(&t, 5));
    timer_reset(&t, UINT64_MAX);
    timer_toggle(&t, 0);
    timer_toggle(&t, UINT64_MAX - 10);
    timer_toggle(&t, UINT64_MAX - 5);
    assert(timer_poll(&t, 7) && timer_elapsed(&t, 7) == UINT64_MAX);
}

static void alarms(void) {
    struct wall_alarm a = {0};
    struct rtc_time t = {2024,2,28,23,59,47};
    assert(!alarm_poll(&a,&t) && !alarm_set(&a,NULL,0));
    assert(!alarm_set(&a,&t,1440) && alarm_set(&a,&t,0));
    assert(a.target.day == 29 && a.target.month == 2 && !a.target.second);
    assert(!alarm_poll(&a,&t));
    t.day = 30;
    assert(!alarm_poll(&a,&t) && a.armed);
    t = (struct rtc_time){2024,2,29,0,1,9};
    assert(alarm_poll(&a,&t) && !alarm_poll(&a,&t));
    assert(alarm_set(&a,&t,1) && a.target.month == 3 && a.target.day == 1);
    assert(alarm_set(&a,&t,2) && a.target.day == 29);
    --t.day;
    assert(!alarm_poll(&a,&t));
    t = (struct rtc_time){2024,2,29,0,2,0};
    assert(alarm_poll(&a,&t) && !a.armed);
    t = (struct rtc_time){2025,12,31,23,59,59};
    assert(alarm_set(&a,&t,0) && a.target.year == 2026 && a.target.month == 1);
    t.year = 2099;
    assert(!alarm_set(&a,&t,0) && a.armed && a.target.year == 2026);
    a.armed = false;
    assert(!alarm_poll(&a,&t));
    puts("PASS one-shot alarm, leap day, missed sample, clock rollback and date limits");
}

int main(void) {
    alarms();
    calendar();
    wall_clock();
    durations();
    puts("PASS Gregorian calendar, RTC formatting and monotonic stopwatch/countdown");
    return 0;
}
