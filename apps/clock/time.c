#include <yuti/time.h>
#include <yuti/log.h>

enum { MAX_YEAR = 9999 };

const char *month_name(unsigned month) {
    static const char *const names[] = {
        "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December"
    };
    return month >= 1 && month <= 12 ? names[month - 1] : "";
}

unsigned month_days(unsigned year, unsigned month) {
    static const unsigned days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (!year || year > MAX_YEAR || !month || month > 12) return 0;
    bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    return days[month - 1] + (month == 2 && leap);
}

unsigned first_weekday(unsigned year, unsigned month) {
    if (!month_days(year, month)) return 7;
    /* Count from Monday 1 January 1, including leap days in completed years. */
    unsigned y = year - 1;
    unsigned days = y * 365 + y / 4 - y / 100 + y / 400;
    for (unsigned m = 1; m < month; ++m)
        days += month_days(year, m);
    return days % 7;
}

bool shift_month(unsigned *year, unsigned *month, int delta) {
    if (!year || !month || !month_days(*year, *month)) return false;
    int64_t index = (*year - 1) * 12 + *month - 1;
    index += delta;
    if (index < 0 || index >= MAX_YEAR * 12) return false;
    *year = index / 12 + 1;
    *month = index % 12 + 1;
    return true;
}

bool valid_rtc(const struct rtc_time *rtc) {
    return rtc && rtc->year >= 2000 && rtc->year <= 2099 &&
           rtc->day && rtc->day <= month_days(rtc->year, rtc->month) &&
           rtc->hour < 24 && rtc->minute < 60 && rtc->second < 60;
}

void format_time(char *out, size_t cap, const struct rtc_time *rtc, bool use_24, bool seconds) {
    if (!valid_rtc(rtc)) {
        format(out, cap, "--:--");
        return;
    }
    unsigned hour = use_24 ? rtc->hour : (rtc->hour + 11) % 12 + 1;
    const char *suffix = use_24 ? "" : rtc->hour < 12 ? " AM" : " PM";
    if (seconds)
        format(out, cap, "%02u:%02u:%02u%s", hour, rtc->minute, rtc->second, suffix);
    else
        format(out, cap, "%02u:%02u%s", hour, rtc->minute, suffix);
}

void timer_reset(struct timer *t, uint64_t limit) {
    *t = (struct timer){.limit = limit};
}

uint64_t timer_elapsed(const struct timer *t, uint64_t now) {
    if (!t->running) return t->elapsed;
    /* Unsigned subtraction permits a tick counter wrap during this interval.
     * Clamp before addition, even for the longest representable countdown. */
    uint64_t delta = now - t->start;
    uint64_t cap = t->limit ? t->limit : UINT64_MAX;
    return delta >= cap - t->elapsed ? cap : t->elapsed + delta;
}

void timer_toggle(struct timer *t, uint64_t now) {
    if (t->running) {
        uint64_t elapsed = timer_elapsed(t, now);
        if (t->limit && elapsed == t->limit) return; /* leave expiry for timer_poll */
        t->elapsed = elapsed;
        t->running = false;
    } else {
        if (t->elapsed == t->limit) t->elapsed = 0;
        t->start = now;
        t->running = true;
    }
}

bool timer_poll(struct timer *t, uint64_t now) {
    if (!t->running || !t->limit || timer_elapsed(t, now) < t->limit) return false;
    t->elapsed = t->limit;
    t->running = false;
    return true;
}

bool alarm_set(struct wall_alarm *a, const struct rtc_time *now, unsigned minute_of_day) {
    if (!a || !valid_rtc(now) || minute_of_day >= 24 * 60) return false;
    struct rtc_time t = *now;
    if (minute_of_day <= now->hour * 60 + now->minute) {
        if (++t.day > month_days(t.year,t.month)) {
            t.day = 1;
            if (!shift_month(&t.year,&t.month,1) || t.year > 2099) return false;
        }
    }
    t.hour = minute_of_day / 60;
    t.minute = minute_of_day % 60;
    t.second = 0;
    *a = (struct wall_alarm){.target=t, .armed=true};
    return true;
}

/* This key preserves calendar order. Gaps between months are harmless
 * because this comparison never measures an elapsed interval. */
static unsigned minute_key(const struct rtc_time *t) {
    unsigned days = ((t->year - 2000) * 12 + t->month) * 32 + t->day;
    return (days * 24 + t->hour) * 60 + t->minute;
}

/* The clock worker can wake after the requested minute. Fire on the
 * first valid reading at or past the target, then disarm immediately. */
bool alarm_poll(struct wall_alarm *a, const struct rtc_time *now) {
    if (!a || !a->armed || !valid_rtc(now) || minute_key(now) < minute_key(&a->target))
        return false;
    a->armed = false;
    return true;
}
