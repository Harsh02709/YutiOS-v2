#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <yuti/calc.h>

static void check(const char *expr, const char *expected) {
    char out[64];
    bool ok = calc_eval(expr, out);
    if (ok != (expected != NULL) || (ok && strcmp(out, expected)) || !out[0]) {
        fprintf(stderr, "calc '%s' returned '%s', expected '%s'\n",
                expr ? expr : "(null)", out, expected ? expected : "error");
        assert(0);
    }
}

static void degrees(const char *expr, const char *expected) {
    char out[64];
    bool ok = calc_eval_angle(expr, true, out);
    if (ok != (expected != NULL) || (ok && strcmp(out, expected)) || !out[0]) {
        fprintf(stderr, "degrees '%s' returned '%s', expected '%s'\n",
                expr, out, expected ? expected : "error");
        assert(0);
    }
}

static void scientific(void) {
    check("exp(0)", "1");
    check("exp(1)", "2.718282");
    check("exp(-1)", "0.367879");
    check("exp(-14.508657)", "0.000001");
    check("exp(-14.508658)", "0");
    check("exp(-9223372036854.775807)", "0");
    check("exp(29.852761)", "9223364498482.624091");
    check("exp(29.852762)", NULL);
    check("exp(9223372036854.775807)", NULL);
    check("ln(1)", "0");
    check("ln(2)", "0.693147");
    check("ln(.000001)", "-13.815511");
    check("ln(9223372036854.775807)", "29.852762");
    check("log(0.01)", "-2");
    check("log10 (1000)", "3");
    check("ln(exp(2))", "2");
    check("ln(-1)", NULL);
    check("log(0)", NULL);
    check("exp()", NULL);
    check("ex", NULL);

    check("sin(pi/6)", "0.5");
    check("sin(pi/2)", "1");
    check("cos(pi)", "-1");
    check("tan(-pi/4)", "-1");
    check("tan(pi/2)", NULL);
    check("tan(-1.570796)", NULL);
    check("tan(1.570795)", "753695.995174");
    check("sin(9223372036854.775807)", "0.003852");
    check("cos(-9223372036854.775807)", "0.999993");
    check("tan(8600964705694.760989)", "-941426.547619");
    check("asin(-1)", "-1.570796");
    check("acos(1)", "0");
    check("atan(1)", "0.785398");
    check("atan(-9223372036854.775807)", "-1.570796");
    check("asin(-1.000001)", NULL);
    check("acos(1.000001)", NULL);
    check("atan(1/0)", NULL);
    check("sin 0", NULL);
    check("cos(0", NULL);

    degrees("sin(30)", "0.5");
    degrees("cos(-60)", "0.5");
    degrees("sin(-450)", "-1");
    degrees("tan(45+90)", "-1");
    degrees("tan(90)", NULL);
    degrees("tan(-270)", NULL);
    degrees("tan(89.999999)", "57295779.513082");
    degrees("tan(90.000001)", "-57295779.513082");
    degrees("sin(9223372036854.775807)", "0.816901");
    degrees("asin(.5)", "30");
    degrees("acos(-.5)", "120");
    degrees("atan(-1)", "-45");
    degrees("asin(.999999)", "89.918972");
    degrees("acos(-1)", "180");
    degrees("atan(9223372036854.775807)", "90");
    degrees("sin(acos(0))", "1");
    degrees("atan(1)+asin(.5)", "75");
    degrees("acos(-2)", NULL);
    check("sin(30)", "-0.988032"); /* a UI evaluation never changes shell units */
    assert(!calc_eval_angle("sin(0)", true, NULL));
}

static void width(unsigned bits, const char *expr, const char *want) {
    char out[64];
    bool ok = calc_eval_width(expr, false, bits, out, NULL);
    assert(ok == (want != NULL) && *out);
    if (ok) assert(!strcmp(out, want));
}

static void programmer(void) {
    width(8, "~0", "255");
    width(8, "~0x0F & 0b11000011", "192");
    /* The left shift drops bit 7 immediately. Applying the width only
     * at the end would incorrectly bring that bit back. */
    width(8, "0x81 << 1 >> 1", "1");
    width(8, "0xff >> 7", "1");
    width(8, "0o77 xor 0x0f | 1", "49");
    width(8, "1 << 7+1", NULL);
    width(8, "1 >> -1", NULL);
    width(8, "1 | 0x100", NULL);
    width(8, "(255+1) & 1", NULL);
    width(8, "~0.5", NULL);
    width(16, "~0", "65535");
    width(16, "0x8001 << 1", "2");
    width(16, "0x8000 >> 15", "1");
    width(16, "~65536", NULL);
    width(16, "1 >> 16", NULL);
    width(32, "~0", "4294967295");
    width(32, "1 << 31", "2147483648");
    width(32, "1 << 32", NULL);
    width(0, "~0", NULL);
    width(64, "~0", NULL);
    check("~1", "4294967294");

    struct calc_forms forms;
    char out[64], literal[40];
    for (unsigned i = 0; i < 256; ++i) {
        snprintf(literal, sizeof literal, "%u", i);
        assert(calc_eval_width(literal, false, 8, out, &forms));
        assert(strlen(forms.hex) == 2 && strlen(forms.oct) == 3 && strlen(forms.bin) == 8);
        snprintf(literal, sizeof literal, "0x%s", forms.hex);
        check(literal, out);
        snprintf(literal, sizeof literal, "0o%s", forms.oct);
        check(literal, out);
        snprintf(literal, sizeof literal, "0b%s", forms.bin);
        check(literal, out);
    }
    assert(calc_eval_width("~0", false, 32, out, &forms));
    assert(!strcmp(forms.hex, "FFFFFFFF") && !strcmp(forms.oct, "37777777777"));
    assert(!strcmp(forms.bin, "11111111111111111111111111111111"));
    assert(calc_eval_width("255+1", false, 8, out, &forms) && !strcmp(out, "256"));
    assert(!*forms.hex && !*forms.oct && !*forms.bin);
    assert(calc_eval_width("1/2", false, 16, out, &forms) && !*forms.bin);
    assert(!calc_eval_width("1/0", false, 32, out, &forms) && !*forms.bin);
}

int main(void) {
    programmer();
    scientific();
    /* For NULL expectations, check() requires a nonempty error message. */
    check("2 + 3 * 4", "14");
    check("(2 + 3) * 4", "20");
    check("-5 * -3", "15");
    check("0.1 + 0.2", "0.3");
    check("10 / 0", NULL);
    check("2 ^ 8", "256");
    check("sqrt(144)", "12");
    check("5!", "120");
    check("0b1010", "10");

    check(" 1 - 2 - 3 \t", "-4");
    check("12 / 2 / 3", "2");
    check(" .5000 + 2. ", "2.5");
    check("1/3", "0.333333");
    check("-2/3", "-0.666667");
    check("1 / -2000000", "-0.000001");
    check("-.000001 * -.5", "0.000001");
    check("2 ^ 3 ^ 2", "512");
    check("-2^2", "-4");
    check("(-2)^2", "4");
    check("2^-3", "0.125");
    check("200 * 15%", "30");
    check("0!", "1");
    check("2^3!", "64");
    check("15!", "1307674368000");
    check("sqrt(2)", "1.414214");
    check("sqrt ( 3^2 + 4^2 )", "5");
    check("cbrt(-125)", "-5");
    check("cbrt(.000002)", "0.012599");
    check("abs(-pi)", "3.141593");
    check("e", "2.718282");

    check("0xFf + 0o10", "263");
    check("~0", "4294967295");
    check("0x80000000 >> 31", "1");
    check("0xff << 28", "4026531840");
    check("0b1100 xor 0xA", "6");
    check("2 | 1 & 2", "2");
    check("1 << 2+1", "8");

    check("9223372036854.775807", "9223372036854.775807");
    check("-9223372036854.775807 * -1", "9223372036854.775807");
    check("9000000000000 / 9000000000000", "1");
    check("9000000000000 * 0.5", "4500000000000");
    check("sqrt(9000000000000)", "3000000");
    check("cbrt(8000000000000)", "20000");

    const char *invalid[] = {
        "", " \t", ".", "2..5", "3 4", "2 +", "+", "10/(1-1)", "1/(2",
        "(1))", "()","sqrt(-1)", "sqrt 4", "sqrt()", "(-1)!", "1.5!",
        "16!", "0^-1", "0^0", "2^.2", "1e2", "0x", "0b102", "0o8", "0xZZ",
        "1 < 3", "1 << 32", "1 >> -1", "1 & -1", "~0.5", "~4294967296",
        "1.0000001", "9223372036854.775808", "9223372036855", "33333333333333",
        "9223372036854.775807 + 0.000001", "-9223372036854.775807 - 0.000001",
        "9223372036854.775807 / .000001", "9223372036854.775807 * 2",
        "9000000000000 ^ 2", "2^9223372036854", "99999999999999999999999999",
        "----------------------------------1",
    };
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i)
        check(invalid[i], NULL);
    char limit[257];
    memset(limit, '0', 256);
    limit[256] = 0;
    check(limit, NULL);
    limit[255] = 0;
    check(limit, "0");
    check(NULL, NULL);
    puts("calc: arithmetic, scientific functions, degrees, radians, bitwise and bounds passed");
    return 0;
}
