#ifndef YUTI_CALC_H
#define YUTI_CALC_H

#include <stdbool.h>
#include <yuti/linkage.h>

YUTI_BEGIN_DECLS
/*
 * Evaluate at most 255 expression bytes. Always writes a NUL-terminated
 * decimal result or error message given a 64-byte output buffer. Fixed
 * precision of six decimal places, round nearest with ties away from zero.
 * Supports + - * / ^ (integer powers), postfix ! %, sqrt, cbrt, abs, pi, e.
 * exp, ln, log (alias log10), sin, cos, tan, asin, acos and atan accept
 * one argument. calc_eval uses radians. calc_eval_angle also allows degrees
 * for trig inputs and inverse outputs. Tangent rejects exact degree poles
 * or distances of at most one millionth of a radian from a radian pole.
 * Use 0b, 0o, 0x for binary, octal, hex. Bitwise ~ & xor | << >> use
 * unsigned 32-bit operands with zero fill and discard shifted-out bits.
 */
bool calc_eval(const char *expr, char output[64]);
bool calc_eval_angle(const char *expr, bool degrees, char output[64]);

/* Width controls bitwise operations only. Ordinary arithmetic retains
 * fixed precision. Optional forms are empty for errors and for results
 * which are not unsigned integers representable at this width. */
struct calc_forms { char hex[9], oct[12], bin[33]; };
bool calc_eval_width(const char *expr, bool degrees, unsigned bits,
                     char output[64], struct calc_forms *forms);
YUTI_END_DECLS

#endif
