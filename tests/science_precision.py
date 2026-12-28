"""Optional independent calculator check. Run with Python 3 and mpmath."""
import ctypes
from pathlib import Path
from random import Random
import subprocess
import tempfile

from mpmath import mp

ROOT = Path(__file__).resolve().parents[1]
SCALE = 1_000_000
LIMIT = (1 << 63) - 1
TRIG = ("sin", "cos", "tan")
INVERSE = ("asin", "acos", "atan")


def samples(rng, name, degrees):
    """Generate exact millionths, including points next to tangent poles."""
    if name in TRIG:
        for _ in range(2000):
            yield rng.randint(-LIMIT, LIMIT)
        if degrees:
            for delta in (-1, 0, 1):
                for n in range(-100, 100):
                    yield n * 90 * SCALE + delta
        else:
            for _ in range(500):
                turn = rng.randint(-2_800_000_000_000, 2_800_000_000_000)
                pole = (turn + mp.mpf("0.5")) * mp.pi
                yield int(mp.nint(pole * SCALE)) + rng.randint(-10, 10)
    elif name in ("asin", "acos"):
        for _ in range(2000):
            yield rng.randint(-SCALE, SCALE)
        yield from (-SCALE - 1, -SCALE, SCALE, SCALE + 1)
    elif name == "atan":
        for _ in range(2000):
            yield rng.randint(-1000 * SCALE, 1000 * SCALE)
    elif name == "exp":
        for _ in range(4000):
            yield rng.randint(-15 * SCALE, 30 * SCALE)
        yield from range(29_850_000, 29_852_769)  # last representable results
    else:
        for _ in range(2000):
            yield rng.randint(1, LIMIT)
        yield from (-1, 0, 1)


def decimal(raw):
    whole, fraction = divmod(abs(raw), SCALE)
    return f"{'-' if raw < 0 else ''}{whole}.{fraction:06d}"


def reference(name, degrees, raw):
    x = mp.mpf(raw) / SCALE
    if name in ("ln", "log10") and x <= 0:
        return False, "Log needs positive input"
    if name in ("asin", "acos") and abs(x) > 1:
        return False, "Input outside -1 to 1"
    if name == "tan":
        # The public six-place pi/2 can round to either adjacent millionth.
        if degrees and raw % (180 * SCALE) == 90 * SCALE:
            return False, "Undefined tangent"
        if not degrees and abs(x % mp.pi - mp.pi / 2) <= mp.mpf(1) / SCALE:
            return False, "Undefined tangent"
    y = getattr(mp, name)(mp.radians(x) if degrees and name in TRIG else x)
    if degrees and name in INVERSE:
        y = mp.degrees(y)
    # Round the high-precision result once, at the same six-place boundary
    # as the display. Rounding the magnitude sends ties away from zero.
    rounded = int(mp.floor(abs(y) * SCALE + mp.mpf("0.5")))
    if rounded > LIMIT:
        return False, "Overflow"
    return True, decimal(-rounded if y < 0 else rounded).rstrip("0").rstrip(".")


def check(path):
    evaluate = ctypes.CDLL(str(path)).calc_eval_angle
    evaluate.restype = ctypes.c_bool
    evaluate.argtypes = (ctypes.c_char_p, ctypes.c_bool, ctypes.c_char_p)
    rng = Random(6)
    finite = errors = 0
    for name in TRIG + INVERSE + ("exp", "ln", "log10"):
        for degrees in (False, True) if name in TRIG + INVERSE else (False,):
            for raw in samples(rng, name, degrees):
                expr = f"{name}({decimal(raw)})"
                out = ctypes.create_string_buffer(64)
                ok = evaluate(expr.encode("ascii"), degrees, out)
                actual = ok, out.value.decode("ascii")
                expected = reference(name, degrees, raw)
                if actual != expected:
                    raise AssertionError((expr, degrees, actual, expected))
                if ok:
                    finite += 1
                else:
                    errors += 1
    print(f"PASS calculator vs mpmath, {finite} finite and {errors} rejected inputs")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp, mp.workdps(50):
        library = Path(tmp) / "calculator.so"
        subprocess.run(["g++", "-std=c++17", "-O2", "-fPIC", "-shared", "-Iinclude",
                        "apps/calculator/eval.cpp", "-o", str(library)], cwd=ROOT, check=True)
        check(library)
