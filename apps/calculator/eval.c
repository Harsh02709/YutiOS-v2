#include <yuti/calc.h>
#include <stdint.h>
#include <stddef.h>

/* Fixed-point values are symmetric around zero, so negation always fits.
 * Wide intermediates cover products of two full-range magnitudes. */
typedef int64_t fixed;
typedef unsigned __int128 wide;
enum { SCALE = 1000000, MAX_DEPTH = 32, XOR = 256 };

struct parser {
    const char *at;
    const char *error;
    bool degrees;
    unsigned bits;
    uint32_t mask;
};

static fixed fail(struct parser *p, const char *message) {
    if (!p->error)
        p->error = message;
    return 0;
}

static uint64_t magnitude(fixed x) {
    return (uint64_t)(x < 0 ? -x : x);
}

/* Floor division for unsigned wide intermediates and nonzero divisors.
 * Avoid hosted 128-bit division helpers in the freestanding kernel. */
static wide divide(wide value, wide divisor) {
    if (value < divisor)
        return 0;
    if (value <= UINT64_MAX)
        return (uint64_t)value / (uint64_t)divisor;
    wide place = 1, result = 0;
    while (divisor <= value / 2) {
        divisor <<= 1;
        place <<= 1;
    }
    while (place) {
        if (value >= divisor) {
            value -= divisor;
            result |= place;
        }
        divisor >>= 1;
        place >>= 1;
    }
    return result;
}

/* Compute a*b/d in raw units with one rounding step. */
static fixed ratio(struct parser *p, fixed a, fixed b, fixed d) {
    if (!d)
        return fail(p, "Division by zero");
    uint64_t divisor = magnitude(d);
    wide value = (wide)magnitude(a) * magnitude(b) + divisor / 2;
    wide result = divide(value, divisor);
    if (result > INT64_MAX)
        return fail(p, "Overflow");
    bool negative = (a < 0) ^ (b < 0) ^ (d < 0);
    return negative ? -(fixed)result : (fixed)result;
}

static fixed power(struct parser *p, fixed base, fixed exponent) {
    if (exponent % SCALE)
        return fail(p, "Integer exponent required");
    if (!base && !exponent)
        return fail(p, "Undefined power");
    uint64_t n = magnitude(exponent) / SCALE;
    if (exponent < 0)
        base = ratio(p, SCALE, SCALE, base);
    fixed result = SCALE;
    while (n && !p->error) {
        if (n & 1)
            result = ratio(p, result, base, SCALE);
        n >>= 1;
        if (n)
            base = ratio(p, base, base, SCALE);
    }
    return result;
}

static fixed factorial(struct parser *p, fixed value) {
    if (value < 0 || value % SCALE)
        return fail(p, "Factorial needs a nonnegative integer");
    fixed result = SCALE;
    for (fixed n = value / SCALE; n > 1; --n) {
        if (result > INT64_MAX / n)
            return fail(p, "Overflow");
        result *= n;
    }
    return result;
}

static wide raised(wide x, bool cube) {
    return cube ? x * x * x : x * x;
}

/* Cube targets below 2^103, square targets below 2^113 including
 * inverse-trig guard digits. The mid-point rounding test also fits. */
static fixed nearest_root(wide target, bool cube) {
    uint64_t low = 0, high = UINT64_C(1) << (cube ? 35 : 57);
    while (high - low > 1) {
        uint64_t mid = (low + high) / 2;
        if (raised(mid, cube) <= target)
            low = mid;
        else
            high = mid;
    }
    if (raised(2 * low + 1, cube) <= target * (cube ? 8 : 4))
        ++low;
    return (fixed)low;
}

static fixed root(struct parser *p, fixed value, bool cube) {
    if (!cube && value < 0)
        return fail(p, "Negative square root");
    wide target = (wide)magnitude(value) * SCALE;
    if (cube)
        target *= SCALE;
    fixed result = nearest_root(target, cube);
    return value < 0 ? -result : result;
}

/* Keep eleven guard digits within each function. Public expression
 * operations still round to millionths after each step. */
static const fixed unit = INT64_C(100000000000000000);
static const fixed pi = INT64_C(314159265358979324);

static fixed natural_log(struct parser *p, fixed x, bool decimal) {
    if (x <= 0)
        return fail(p, "Log needs positive input");
    /* x = m * 2^k, 1 <= m < 2. Compute ln(m) = 2 atanh((m-1)/(m+1)).
     * The series argument is less than 1/3, including at the input bounds. */
    int k = 0;
    fixed d = SCALE;
    while (x < d) {
        x *= 2;
        --k;
    }
    while (x / 2 >= d) {
        d *= 2;
        ++k;
    }
    fixed m = ratio(p, x, unit, d);
    fixed z = ratio(p, m - unit, unit, m + unit);
    fixed square = ratio(p, z, z, unit);
    fixed sum = 0;
    for (int i = 1; z && i <= 39; i += 2) {
        sum += z / i;
        z = ratio(p, z, square, unit);
    }
    fixed ln = k * INT64_C(69314718055994531) + 2 * sum;
    return ratio(p, ln, SCALE, decimal ? INT64_C(230258509299404568) : unit);
}

static fixed exponential(struct parser *p, fixed x) {
    if (x >= 30 * SCALE)
        return fail(p, "Overflow");
    if (x <= -15 * SCALE)
        return 0;
    /* Taylor terms use 18 decimal places. For |x| < 30 the peak term
     * before division is below 30^30 / 29! * 10^24 < 2^125.
     * Negative arguments alternate to avoid overflowing a reciprocal. */
    wide term = UINT64_C(1000000000000000000);
    __int128 sum = term;
    for (int i = 1; term && i <= 160; ++i) {
        unsigned d = i * SCALE;
        term = divide(term * magnitude(x) + d / 2, d);
        if (x < 0 && (i & 1))
            sum -= (__int128)term;
        else
            sum += (__int128)term;
    }
    wide out = divide((wide)sum + UINT64_C(500000000000), UINT64_C(1000000000000));
    if (out > INT64_MAX)
        return fail(p, "Overflow");
    return (fixed)out;
}

/* Positive atan(n/d), including d == 0 for asin(1). Reciprocal symmetry
 * and a pi/4 offset reduce the series to |z| <= sqrt(2)-1. */
static fixed arctangent(struct parser *p, fixed n, fixed d) {
    bool reciprocal = n > d;
    fixed z = reciprocal ? ratio(p, d, unit, n) : ratio(p, n, unit, d);
    fixed angle = 0;
    if (z > INT64_C(41421356237309505)) {
        angle = pi / 4;
        z = ratio(p, z - unit, unit, z + unit);
    }
    fixed square = ratio(p, z, z, unit);
    for (int i = 1; z && i <= 49; i += 2) {
        angle += z / i;
        z = -ratio(p, z, square, unit);
    }
    return reciprocal ? pi / 2 - angle : angle;
}

enum function { GROUP, SQRT, CBRT, ABS, EXP, LN, LOG, SIN, COS, TAN, ASIN, ACOS, ATAN };

static fixed inverse(struct parser *p, enum function fn, fixed x) {
    fixed angle;
    if (fn == ATAN) {
        angle = arctangent(p, magnitude(x), SCALE);
    } else {
        if (magnitude(x) > SCALE)
            return fail(p, "Input outside -1 to 1");
        /* Retain guard digits through sqrt(1-x^2) near either endpoint. */
        fixed n = magnitude(x) * (unit / SCALE);
        fixed d = nearest_root((wide)(unit - n) * (unit + n), false);
        angle = arctangent(p, n, d);
    }
    if (x < 0)
        angle = -angle;
    if (fn == ACOS)
        angle = pi / 2 - angle;
    return p->degrees ? ratio(p, angle, 180 * SCALE, pi) : ratio(p, angle, SCALE, unit);
}

static fixed trig(struct parser *p, enum function fn, fixed x) {
    /* Reduce radians with 35 decimal places before retaining 25.
     * A trillion turns amplify pi error, especially near tangent poles. */
    const wide pi35 = (wide)INT64_C(314159265358979323) * INT64_C(1000000000000000000)
                      + INT64_C(846264338327950288);
    const wide half_turn = divide(pi35 + INT64_C(5000000000), INT64_C(10000000000));
    const uint64_t micro = UINT64_C(10000000000000000000);
    wide a;
    if (p->degrees) {
        a = divide((magnitude(x) % (360 * SCALE)) * half_turn, 180 * SCALE);
    } else {
        a = (wide)magnitude(x) * micro;
        /* Scale the last ten digits modulo a turn to avoid overflowing
         * wide. Each step needs at most nine subtractions. */
        a -= divide(a, 2 * pi35) * (2 * pi35);
        for (int i = 0; i < 10; ++i) {
            a *= 10;
            while (a >= 2 * pi35)
                a -= 2 * pi35;
        }
        a = divide(a + INT64_C(5000000000), INT64_C(10000000000));
    }
    bool negative_sin = x < 0, negative_cos = false;
    if (a > half_turn) {
        a = 2 * half_turn - a;
        negative_sin = !negative_sin;
    }
    if (a > half_turn / 2) {
        a = half_turn - a;
        negative_cos = true;
    }
    bool swap = a > half_turn / 4;
    if (swap)
        a = half_turn / 2 - a;
    /* At most pi/4. Compute sin(t)/t and cos(t) directly so a small
     * distance from a tangent pole is never lost to cancellation. */
    fixed t = divide(a + 50000000, 100000000);
    fixed square = ratio(p, t, t, unit);
    fixed sinc = unit, c = unit, u = unit, v = unit;
    for (int i = 2; i <= 20 && (u || v); i += 2) {
        u = -ratio(p, u, square, unit) / (i * (i + 1));
        v = -ratio(p, v, square, unit) / (i * (i - 1));
        sinc += u;
        c += v;
    }
    fixed s = ratio(p, t, sinc, unit);
    if (fn == SIN)
        return ratio(p, swap ? c : s, negative_sin ? -SCALE : SCALE, unit);
    if (fn == COS)
        return ratio(p, swap ? s : c, negative_cos ? -SCALE : SCALE, unit);
    fixed result;
    if (swap) {
        /* In radians the public pi/2 can round to either adjacent
         * millionth. Degree poles are representable exactly. */
        if (!a || (!p->degrees && a <= micro))
            return fail(p, "Undefined tangent");
        wide cot = (wide)ratio(p, c, unit, sinc) * INT64_C(100000000000000);
        result = divide(cot + a / 2, a);
    } else {
        result = ratio(p, s, SCALE, c);
    }
    return negative_sin == negative_cos ? result : -result;
}

static bool unsigned_word(const struct parser *p, fixed x) {
    return x >= 0 && x % SCALE == 0 && x / SCALE <= p->mask;
}

static fixed bad_word(struct parser *p) {
    return fail(p, p->bits == 8 ? "Unsigned 8-bit integer required" :
                   p->bits == 16 ? "Unsigned 16-bit integer required" :
                                   "Unsigned 32-bit integer required");
}

static fixed apply(struct parser *p, int op, fixed x, fixed y) {
    switch (op) {
    case '+':
    case '-': {
        __int128 sum = (__int128)x + (op == '-' ? -y : y);
        if (sum > INT64_MAX || sum < -INT64_MAX)
            return fail(p, "Overflow");
        return (fixed)sum;
    }
    case '*': return ratio(p, x, y, SCALE);
    case '/': return ratio(p, x, SCALE, y);
    case '^': return power(p, x, y);
    }

    if (!unsigned_word(p, x) || !unsigned_word(p, y))
        return bad_word(p);
    uint32_t a = x / SCALE, b = y / SCALE;
    if ((op == '<' || op == '>') && b >= p->bits)
        return fail(p, p->bits == 8 ? "Shift outside 0..7" :
                       p->bits == 16 ? "Shift outside 0..15" : "Shift outside 0..31");
    switch (op) {
    case '<': return (fixed)((a << b) & p->mask) * SCALE;
    case '>': return (fixed)(a >> b) * SCALE;
    case '&': return (fixed)(a & b) * SCALE;
    case '|': return (fixed)(a | b) * SCALE;
    case XOR: return (fixed)(a ^ b) * SCALE;
    default: return fail(p, "Unknown operator");
    }
}

static void spaces(struct parser *p) {
    while (*p->at == ' ' || *p->at == '\t' || *p->at == '\n' || *p->at == '\r')
        ++p->at;
}

static bool take(struct parser *p, const char *token) {
    const char *s = p->at;
    while (*token)
        if (*s++ != *token++)
            return false;
    p->at = s;
    return true;
}

static int digit(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return 16;
}

static fixed number(struct parser *p) {
    int base = 10;
    if (take(p, "0x") || take(p, "0X"))
        base = 16;
    else if (take(p, "0b") || take(p, "0B"))
        base = 2;
    else if (take(p, "0o") || take(p, "0O"))
        base = 8;

    fixed whole = 0, fraction = 0;
    bool digits = false;
    while (digit(*p->at) < base) {
        int n = digit(*p->at++);
        if (whole > (INT64_MAX / SCALE - n) / base)
            return fail(p, "Overflow");
        whole = whole * base + n;
        digits = true;
    }
    if (base == 10 && take(p, ".")) {
        fixed place = SCALE;
        while (digit(*p->at) < 10) {
            int n = digit(*p->at++);
            place /= 10;
            if (!place && n)
                return fail(p, "At most six decimal places");
            fraction += n * place;
            digits = true;
        }
    }
    if (!digits)
        return fail(p, "Expected number");
    if (whole * SCALE > INT64_MAX - fraction)
        return fail(p, "Overflow");
    return whole * SCALE + fraction;
}

static int precedence(int op) {
    switch (op) {
    case '|': return 1;
    case XOR: return 2;
    case '&': return 3;
    case '<': case '>': return 4;
    case '+': case '-': return 5;
    case '*': case '/': return 6;
    /* Prefix signs bind at 7, below exponentiation. */
    case '^': return 8;
    case '!': case '%': return 9;
    default: return 0;
    }
}

static fixed expression(struct parser *p, int min_rank, unsigned depth);

static fixed atom(struct parser *p, unsigned depth) {
    spaces(p);
    if (take(p, "+"))
        return expression(p, 7, depth);
    if (take(p, "-"))
        return -expression(p, 7, depth);
    if (take(p, "~")) {
        fixed value = expression(p, 7, depth);
        if (!unsigned_word(p, value))
            return bad_word(p);
        return (fixed)(~(uint32_t)(value / SCALE) & p->mask) * SCALE;
    }
    if (take(p, "pi"))
        return 3141593;
    static const char *const functions[] = {
        [SQRT] = "sqrt", [CBRT] = "cbrt", [ABS] = "abs", [EXP] = "exp",
        [LN] = "ln", [LOG] = "log", [SIN] = "sin", [COS] = "cos", [TAN] = "tan",
        [ASIN] = "asin", [ACOS] = "acos", [ATAN] = "atan"
    };
    enum function fn = GROUP;
    for (unsigned i = SQRT; i <= ATAN; ++i) {
        if (take(p, functions[i])) {
            fn = i;
            if (fn == LOG)
                take(p, "10");
            break;
        }
    }
    if (fn == GROUP && take(p, "e"))
        return 2718282;
    spaces(p);
    if (!take(p, "(")) {
        if (fn != GROUP)
            return fail(p, "Expected (");
        return number(p);
    }
    fixed value = expression(p, 1, depth);
    if (!take(p, ")"))
        return fail(p, "Expected )");
    if (p->error)
        return 0;
    switch (fn) {
    case SQRT: case CBRT: return root(p, value, fn == CBRT);
    case ABS: return (fixed)magnitude(value);
    case LN: case LOG: return natural_log(p, value, fn == LOG);
    case EXP: return exponential(p, value);
    case SIN: case COS: case TAN: return trig(p, fn, value);
    case ASIN: case ACOS: case ATAN: return inverse(p, fn, value);
    default: return value;
    }
}

/* Precedence climbing. Only powers associate right. The bound also covers
 * deeply nested parentheses, long chains of signs and function calls. */
static fixed expression(struct parser *p, int min_rank, unsigned depth) {
    if (depth >= MAX_DEPTH)
        return fail(p, "Expression too deep");
    fixed left = atom(p, depth + 1);
    while (!p->error) {
        spaces(p);
        int op = *p->at;
        if (op == 'x')
            op = XOR;
        int rank = precedence(op);
        if (rank < min_rank)
            break;
        if (op == '<' || op == '>' || op == XOR) {
            if (!take(p, op == '<' ? "<<" : op == '>' ? ">>" : "xor"))
                return fail(p, "Invalid operator");
        } else {
            ++p->at;
        }
        if (op == '!')
            left = factorial(p, left);
        else if (op == '%')
            left = ratio(p, left, 1, 100);
        else {
            /* Allow the same rank on the right only for powers. This gives
             * 2^3^2 = 2^(3^2), while 8-3-1 groups as (8-3)-1. */
            fixed right = expression(p, rank + (op != '^'), depth + 1);
            if (!p->error)
                left = apply(p, op, left, right);
        }
    }
    return left;
}

static void format(fixed value, char *out) {
    uint64_t whole = magnitude(value) / SCALE;
    uint64_t fraction = magnitude(value) % SCALE;
    if (value < 0)
        *out++ = '-';
    char reverse[20];
    unsigned n = 0;
    do {
        reverse[n++] = '0' + whole % 10;
        whole /= 10;
    } while (whole);
    while (n)
        *out++ = reverse[--n];
    if (fraction)
        *out++ = '.';
    for (unsigned place = SCALE / 10; fraction; place /= 10) {
        *out++ = '0' + fraction / place;
        fraction %= place;
    }
    *out = 0;
}

/* Fixed-length groups show high zero bits too. The leading octal digit
 * may cover fewer than three bits. */
static void digits(char *s, uint32_t word, unsigned bits, unsigned group) {
    unsigned n = (bits + group - 1) / group;
    s[n] = 0;
    while (n) {
        s[--n] = "0123456789ABCDEF"[word & ((1u << group) - 1)];
        word >>= group;
    }
}

bool calc_eval_width(const char *expr, bool degrees, unsigned bits,
                     char output[64], struct calc_forms *forms) {
    if (forms) *forms = (struct calc_forms){0};
    if (!output)
        return false;
    struct parser p = { .at = expr ? expr : "", .degrees = degrees, .bits = bits };
    if (bits == 8 || bits == 16 || bits == 32)
        p.mask = UINT32_MAX >> (32 - bits);
    else
        fail(&p, "Choose 8, 16 or 32 bits");
    unsigned length = 0;
    while (length < 256 && p.at[length])
        ++length;
    if (length == 256) fail(&p, "Expression too long");
    fixed value = p.error ? 0 : expression(&p, 1, 0);
    if (!p.error && *p.at)
        fail(&p, "Unexpected input");
    if (p.error) {
        do {
            *output++ = *p.error;
        } while (*p.error++);
        return false;
    }
    format(value, output);
    if (forms && unsigned_word(&p, value)) {
        uint32_t word = value / SCALE;
        digits(forms->hex, word, bits, 4);
        digits(forms->oct, word, bits, 3);
        digits(forms->bin, word, bits, 1);
    }
    return true;
}

bool calc_eval_angle(const char *expr, bool degrees, char output[64]) {
    return calc_eval_width(expr, degrees, 32, output, NULL);
}

bool calc_eval(const char *expr, char output[64]) {
    return calc_eval_angle(expr, false, output);
}
