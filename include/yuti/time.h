#ifndef YUTI_TIME_H
#define YUTI_TIME_H

#include <stddef.h>
#include <yuti/platform.h>
#include <yuti/linkage.h>

YUTI_BEGIN_DECLS
/* Gregorian dates, years 1..9999 and months 1..12. */
unsigned month_days(unsigned year, unsigned month);   /* 0 on invalid input */
unsigned first_weekday(unsigned year, unsigned month); /* Monday = 0, invalid = 7 */
const char *month_name(unsigned month);               /* "" on invalid input */
bool shift_month(unsigned *year, unsigned *month, int delta); /* unchanged on error */

/* The PC CMOS reader supplies years 2000..2099. NULL or invalid gives "--:--". */
bool valid_rtc(const struct rtc_time *rtc);
void format_time(char *out, size_t cap, const struct rtc_time *rtc, bool use_24, bool seconds);

/* One-shot alarm on the emulated RTC. An equal or earlier minute means
 * tomorrow. A missed minute is reported on the first later valid sample. */
struct wall_alarm {
    struct rtc_time target;
    bool armed;
};

bool alarm_set(struct wall_alarm *a, const struct rtc_time *now, unsigned minute_of_day);
bool alarm_poll(struct wall_alarm *a, const struct rtc_time *now);

/* All times are PIT ticks. Set limit to zero for a stopwatch. While running,
 * elapsed holds only previously completed intervals. Clock polls on its
 * own stack before desktop input. Polling consumes each expiry once. */
struct timer {
    uint64_t start, elapsed, limit;
    bool running;
};

void timer_reset(struct timer *t, uint64_t limit);
void timer_toggle(struct timer *t, uint64_t now);
uint64_t timer_elapsed(const struct timer *t, uint64_t now);
bool timer_poll(struct timer *t, uint64_t now);
YUTI_END_DECLS

#endif
