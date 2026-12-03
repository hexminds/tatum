#include "lang_asm_internal.h"

/* lang_wide_float.c: NASM 语义的 80/128 位浮点初值（ADR-0199 / TC-281）。
 *
 * 只把浮点字面量文本转成 IEEE 位模式：十进制走 M×10^E →
 * (M×5^E)×2^E，十六进制走 M×2^B；再用任意精度整数做一次带
 * round-half-even 的除法。全过程不经过 double/long double，避免 Windows
 * 上 long double 只有 53 位精度导致的低位字节差异（INV-08）。
 *
 * 80 位是 x87 扩展格式：sign 1 + exp 15 + mantissa 64（显式整数位）；
 * 128 位是四精度：sign 1 + exp 15 + mantissa 112（隐式整数位）。
 * 溢出写 Inf、下溢写 0/次正规，与 NASM 3.02 一致（NASM 的
 * `dt 1e4000` 是已知缺陷，不模仿）。
 *
 * 有效数字只保留前 WF_MAX_SIG 位，其余折叠成 sticky：截断误差远小于
 * 目标格式的 1 ulp，只在恰好半单位（2R == den）时参与判等。
 */

#define WF_MAX_SIG 8192     /* 保留的有效数字位数（十进制位） */
#define WF_EXP_LIMIT 2000000 /* 指数字面量的饱和上限 */

/* uint32 limb 的无符号大整数，小端；n 为有效 limb 数（无前导零）。 */
typedef struct {
    uint32_t *v;
    size_t    n;
    size_t    cap;
} Big;

static bool big_reserve(Big *b, size_t need) {
    if (need <= b->cap) {
        return true;
    }
    size_t cap = b->cap ? b->cap : 8;
    while (cap < need) {
        cap *= 2;
    }
    uint32_t *p = realloc(b->v, cap * sizeof *p);
    if (!p) {
        return false;
    }
    b->v = p;
    b->cap = cap;
    return true;
}

static void big_free(Big *b) {
    free(b->v);
    b->v = NULL;
    b->n = 0;
    b->cap = 0;
}

static bool big_is_zero(const Big *b) {
    return b->n == 0;
}

static bool big_is_odd(const Big *b) {
    return b->n > 0 && (b->v[0] & 1u) != 0;
}

static bool big_set_u64(Big *b, uint64_t x) {
    if (!big_reserve(b, x == 0 ? 1 : 2)) {
        return false;
    }
    b->n = 0;
    while (x != 0) {
        b->v[b->n++] = (uint32_t)x;
        x >>= 32;
    }
    return true;
}

static bool big_copy(Big *dst, const Big *src) {
    if (!big_reserve(dst, src->n ? src->n : 1)) {
        return false;
    }
    if (src->n) {
        memcpy(dst->v, src->v, src->n * sizeof *src->v);
    }
    dst->n = src->n;
    return true;
}

static bool big_add_one(Big *b) {
    if (!big_reserve(b, b->n + 1)) {
        return false;
    }
    size_t i = 0;
    while (i < b->n && b->v[i] == 0xFFFFFFFFu) {
        b->v[i] = 0;
        i++;
    }
    if (i < b->n) {
        b->v[i]++;
    } else {
        b->v[b->n++] = 1;
    }
    return true;
}

/* b = b * m + add；m 必须小于 2^16（解析字面量用）。 */
static bool big_mul_add_small(Big *b, uint32_t m, uint32_t add) {
    if (b->n == 0) {
        if (add == 0) {
            return true;
        }
        if (!big_reserve(b, 1)) {
            return false;
        }
        b->v[0] = add;
        b->n = 1;
        return true;
    }
    if (!big_reserve(b, b->n + 1)) {
        return false;
    }
    uint64_t carry = add;
    for (size_t i = 0; i < b->n; i++) {
        uint64_t t = (uint64_t)b->v[i] * m + carry;
        b->v[i] = (uint32_t)t;
        carry = t >> 32;
    }
    if (carry) {
        b->v[b->n++] = (uint32_t)carry;
    }
    return true;
}

/* b = b * m；m 小于 2^31。 */
static bool big_mul_small(Big *b, uint32_t m) {
    if (b->n == 0) {
        return true;
    }
    if (!big_reserve(b, b->n + 1)) {
        return false;
    }
    uint64_t carry = 0;
    for (size_t i = 0; i < b->n; i++) {
        uint64_t t = (uint64_t)b->v[i] * m + carry;
        b->v[i] = (uint32_t)t;
        carry = t >> 32;
    }
    if (carry) {
        b->v[b->n++] = (uint32_t)carry;
    }
    return true;
}

/* b *= 5^e；按 5^13（< 2^31）分批，减少乘法次数。 */
static bool big_mul_pow5(Big *b, uint64_t e) {
    static const uint32_t pow5[13] = {
        5u,       25u,       125u,       625u,       3125u,
        15625u,   78125u,    390625u,    1953125u,   9765625u,
        48828125u, 244140625u, 1220703125u
    };
    while (e >= 13) {
        if (!big_mul_small(b, pow5[12])) {
            return false;
        }
        e -= 13;
    }
    if (e > 0 && !big_mul_small(b, pow5[e - 1])) {
        return false;
    }
    return true;
}

static bool big_shl(Big *b, size_t bits) {
    if (b->n == 0 || bits == 0) {
        return true;
    }
    size_t limbs = bits / 32;
    size_t rem = bits % 32;
    if (!big_reserve(b, b->n + limbs + 2)) {
        return false;
    }
    if (rem) {
        uint32_t carry = 0;
        for (size_t i = 0; i < b->n; i++) {
            uint64_t t = ((uint64_t)b->v[i] << rem) | carry;
            b->v[i] = (uint32_t)t;
            carry = (uint32_t)(t >> 32);
        }
        b->v[b->n++] = carry;
    }
    if (limbs) {
        memmove(b->v + limbs, b->v, b->n * sizeof *b->v);
        memset(b->v, 0, limbs * sizeof *b->v);
        b->n += limbs;
    }
    while (b->n && b->v[b->n - 1] == 0) {
        b->n--;
    }
    return true;
}

/* 右移一位；低位丢弃（除法只对精确移位的数调用）。 */
static void big_shr1(Big *b) {
    uint32_t carry = 0;
    for (size_t i = b->n; i-- > 0;) {
        uint32_t nv = (b->v[i] >> 1) | (carry << 31);
        carry = b->v[i] & 1u;
        b->v[i] = nv;
    }
    while (b->n && b->v[b->n - 1] == 0) {
        b->n--;
    }
}

static size_t big_bitlen(const Big *b) {
    if (b->n == 0) {
        return 0;
    }
    uint32_t top = b->v[b->n - 1];
    size_t   bits = 0;
    while (top) {
        bits++;
        top >>= 1;
    }
    return (b->n - 1) * 32 + bits;
}

static int big_cmp(const Big *x, const Big *y) {
    if (x->n != y->n) {
        return x->n < y->n ? -1 : 1;
    }
    for (size_t i = x->n; i-- > 0;) {
        if (x->v[i] != y->v[i]) {
            return x->v[i] < y->v[i] ? -1 : 1;
        }
    }
    return 0;
}

/* x -= y，要求 x >= y。 */
static void big_sub(Big *x, const Big *y) {
    int64_t borrow = 0;
    for (size_t i = 0; i < x->n; i++) {
        int64_t t = (int64_t)x->v[i] -
                    (i < y->n ? (int64_t)y->v[i] : 0) - borrow;
        if (t < 0) {
            t += (int64_t)1 << 32;
            borrow = 1;
        } else {
            borrow = 0;
        }
        x->v[i] = (uint32_t)t;
    }
    while (x->n && x->v[x->n - 1] == 0) {
        x->n--;
    }
}

static bool big_is_pow2(const Big *b, size_t bit) {
    size_t limb = bit / 32;
    size_t off = bit % 32;
    if (b->n != limb + 1) {
        return false;
    }
    if (b->v[limb] != (uint32_t)1 << off) {
        return false;
    }
    for (size_t i = 0; i < limb; i++) {
        if (b->v[i] != 0) {
            return false;
        }
    }
    return true;
}

static void big_to_u128(const Big *b, uint64_t *lo, uint64_t *hi) {
    uint64_t v[4] = {0, 0, 0, 0};
    for (size_t i = 0; i < b->n && i < 4; i++) {
        v[i] = b->v[i];
    }
    *lo = v[0] | (v[1] << 32);
    *hi = v[2] | (v[3] << 32);
}

/* q = num / den、r = num % den。商只有约 p 位，逐位试减即可。 */
static bool big_div(const Big *num, const Big *den, Big *q, Big *r) {
    size_t nb = big_bitlen(num);
    size_t db = big_bitlen(den);
    q->n = 0;
    if (!big_copy(r, num)) {
        return false;
    }
    if (db == 0) {
        return false;
    }
    if (nb < db) {
        return true;
    }
    size_t shift = nb - db;
    Big    t;
    memset(&t, 0, sizeof t);
    if (!big_copy(&t, den) || !big_shl(&t, shift)) {
        big_free(&t);
        return false;
    }
    size_t qlimbs = shift / 32 + 1;
    if (!big_reserve(q, qlimbs)) {
        big_free(&t);
        return false;
    }
    memset(q->v, 0, qlimbs * sizeof *q->v);
    q->n = qlimbs;
    for (size_t i = shift + 1; i-- > 0;) {
        if (big_cmp(r, &t) >= 0) {
            big_sub(r, &t);
            q->v[i / 32] |= (uint32_t)1 << (i % 32);
        }
        if (i > 0) {
            big_shr1(&t);
        }
    }
    while (q->n && q->v[q->n - 1] == 0) {
        q->n--;
    }
    big_free(&t);
    return true;
}

/* 解析饱和的十进制指数字符串（可带符号），空串按 0。 */
static int64_t parse_exp(const char *s, size_t n) {
    size_t  i = 0;
    int64_t sign = 1;
    int64_t v = 0;
    if (i < n && (s[i] == '+' || s[i] == '-')) {
        sign = s[i] == '-' ? -1 : 1;
        i++;
    }
    for (; i < n; i++) {
        if (s[i] < '0' || s[i] > '9') {
            break;
        }
        v = v * 10 + (s[i] - '0');
        if (v > WF_EXP_LIMIT) {
            v = WF_EXP_LIMIT;
            break;
        }
    }
    return sign * v;
}

static void wf_set_inf(uint64_t *lo, uint64_t *hi, int width, bool neg) {
    if (width == 10) {
        *lo = 1ULL << 63; /* 显式整数位 */
        *hi = 0x7FFFULL | (neg ? 0x8000ULL : 0);
    } else {
        *lo = 0;
        *hi = (0x7FFFULL << 48) | (neg ? 1ULL << 63 : 0);
    }
}

static void wf_set_zero(uint64_t *lo, uint64_t *hi, int width, bool neg) {
    *lo = 0;
    *hi = width == 10 ? (neg ? 0x8000ULL : 0)
                      : (neg ? 1ULL << 63 : 0);
}

bool lang_wide_float_bits(const char *text, int width, bool neg,
                          uint64_t *lo, uint64_t *hi) {
    if (!text || !lo || !hi || (width != 10 && width != 16)) {
        return false;
    }
    const int     p = width == 10 ? 64 : 113;
    const int64_t emin = -16382;
    const int64_t emax = 16383;
    const int64_t bias = 16383;

    bool  ok = false;
    char *clean = NULL;
    Big   m, N, D, num, den, q, r, tmp, r2;
    memset(&m, 0, sizeof m);
    memset(&N, 0, sizeof N);
    memset(&D, 0, sizeof D);
    memset(&num, 0, sizeof num);
    memset(&den, 0, sizeof den);
    memset(&q, 0, sizeof q);
    memset(&r, 0, sizeof r);
    memset(&tmp, 0, sizeof tmp);
    memset(&r2, 0, sizeof r2);

    size_t tlen = strlen(text);
    clean = malloc(tlen + 1);
    if (!clean) {
        goto done;
    }
    size_t cn = 0;
    for (size_t i = 0; i < tlen; i++) {
        if (text[i] != '_') {
            clean[cn++] = text[i];
        }
    }
    clean[cn] = '\0';

    const char *s = clean;
    size_t      n = cn;
    size_t      i = 0;
    bool        is_hex = false;
    if (n >= 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        is_hex = true;
        i = 2;
    } else if (n >= 1 && s[0] == '$') {
        is_hex = true;
        i = 1;
    }

    size_t   frac = 0;
    size_t   kept = 0;
    size_t   dropped = 0;
    bool     dot = false;
    bool     any = false;
    bool     started = false;
    bool     sticky = false;
    uint32_t base = is_hex ? 16u : 10u;

    for (; i < n; i++) {
        char c = s[i];
        if (c == '.') {
            if (dot) {
                goto done;
            }
            dot = true;
            continue;
        }
        uint32_t d;
        if (is_hex) {
            if (c >= '0' && c <= '9') {
                d = (uint32_t)(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                d = (uint32_t)(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                d = (uint32_t)(c - 'A' + 10);
            } else {
                break;
            }
        } else {
            if (c < '0' || c > '9') {
                break;
            }
            d = (uint32_t)(c - '0');
        }
        any = true;
        if (dot) {
            frac++;
        }
        if (!started) {
            if (d == 0) {
                continue; /* 前导零不占有效位 */
            }
            started = true;
        }
        if (kept < WF_MAX_SIG) {
            if (!big_mul_add_small(&m, base, d)) {
                goto done;
            }
            kept++;
        } else {
            dropped++;
            if (d != 0) {
                sticky = true;
            }
        }
    }
    if (!any) {
        goto done;
    }

    int64_t expv = 0;
    if (i < n) {
        bool is_e = is_hex ? (s[i] == 'p' || s[i] == 'P')
                           : (s[i] == 'e' || s[i] == 'E');
        if (!is_e) {
            goto done;
        }
        i++;
        size_t st = i;
        if (i < n && (s[i] == '+' || s[i] == '-')) {
            i++;
        }
        while (i < n && s[i] >= '0' && s[i] <= '9') {
            i++;
        }
        if (i != n) {
            goto done;
        }
        expv = parse_exp(s + st, i - st);
    }

    if (kept == 0) {
        wf_set_zero(lo, hi, width, neg);
        ok = true;
        goto done;
    }

    int64_t B;
    if (!is_hex) {
        int64_t E = expv - (int64_t)frac + (int64_t)dropped;
        int64_t order = (int64_t)kept + E - 1;
        if (order > 5000) {
            wf_set_inf(lo, hi, width, neg);
            ok = true;
            goto done;
        }
        if (order < -5200) {
            wf_set_zero(lo, hi, width, neg);
            ok = true;
            goto done;
        }
        B = E;
        N = m;
        memset(&m, 0, sizeof m);
        if (!big_set_u64(&D, 1)) {
            goto done;
        }
        if (E > 0) {
            if (!big_mul_pow5(&N, (uint64_t)E)) {
                goto done;
            }
        } else if (E < 0) {
            if (!big_mul_pow5(&D, (uint64_t)(-E))) {
                goto done;
            }
        }
    } else {
        B = expv - (int64_t)frac * 4 + (int64_t)dropped * 4;
        N = m;
        memset(&m, 0, sizeof m);
        int64_t eh = (int64_t)big_bitlen(&N) - 1 + B;
        if (eh > 17000) {
            wf_set_inf(lo, hi, width, neg);
            ok = true;
            goto done;
        }
        if (eh < -17000) {
            wf_set_zero(lo, hi, width, neg);
            ok = true;
            goto done;
        }
        if (!big_set_u64(&D, 1)) {
            goto done;
        }
    }

    size_t  blN = big_bitlen(&N);
    size_t  blD = big_bitlen(&D);
    int64_t delta = (int64_t)blN - (int64_t)blD;
    int64_t fl;
    if (delta >= 0) {
        if (!big_copy(&tmp, &D) || !big_shl(&tmp, (size_t)delta)) {
            goto done;
        }
        fl = big_cmp(&N, &tmp) >= 0 ? delta : delta - 1;
        big_free(&tmp);
    } else {
        if (!big_copy(&tmp, &N) || !big_shl(&tmp, (size_t)(-delta))) {
            goto done;
        }
        fl = big_cmp(&tmp, &D) >= 0 ? delta : delta - 1;
        big_free(&tmp);
    }
    int64_t e = fl + B;
    if (e > emax) {
        wf_set_inf(lo, hi, width, neg);
        ok = true;
        goto done;
    }
    if (e < emin) {
        e = emin;
    }

    int64_t k = B - e + (int64_t)p - 1;
    num = N;
    memset(&N, 0, sizeof N);
    den = D;
    memset(&D, 0, sizeof D);
    if (k >= 0) {
        if (!big_shl(&num, (size_t)k)) {
            goto done;
        }
    } else {
        if (!big_shl(&den, (size_t)(-k))) {
            goto done;
        }
    }
    if (!big_div(&num, &den, &q, &r)) {
        goto done;
    }

    if (!big_copy(&r2, &r) || !big_shl(&r2, 1)) {
        goto done;
    }
    int  rc = big_cmp(&r2, &den);
    bool up = rc > 0 || (rc == 0 && (sticky || big_is_odd(&q)));
    if (up && !big_add_one(&q)) {
        goto done;
    }
    if (big_is_pow2(&q, (size_t)p)) {
        big_shr1(&q);
        e++;
        if (e > emax) {
            wf_set_inf(lo, hi, width, neg);
            ok = true;
            goto done;
        }
    }

    uint64_t qlo;
    uint64_t qhi;
    big_to_u128(&q, &qlo, &qhi);
    if (width == 10) {
        uint64_t expf = 0;
        uint64_t mant = 0;
        if (big_is_zero(&q)) {
            mant = 0;
        } else if (qlo < (1ULL << 63)) {
            mant = qlo; /* 次正规：显式整数位为 0 */
        } else {
            expf = (uint64_t)(e + bias);
            mant = qlo;
        }
        *lo = mant;
        *hi = expf | (neg ? 0x8000ULL : 0);
    } else {
        uint64_t expf = 0;
        uint64_t mlo = qlo;
        uint64_t mhi = qhi;
        if (big_is_zero(&q)) {
            mlo = 0;
            mhi = 0;
        } else if (qhi < (1ULL << 48)) {
            /* 次正规：Q < 2^112，尾数原样 */
        } else {
            expf = (uint64_t)(e + bias);
            mhi &= (1ULL << 48) - 1;
        }
        *lo = mlo;
        *hi = mhi | (expf << 48) | (neg ? 1ULL << 63 : 0);
    }
    ok = true;

done:
    free(clean);
    big_free(&m);
    big_free(&N);
    big_free(&D);
    big_free(&num);
    big_free(&den);
    big_free(&q);
    big_free(&r);
    big_free(&tmp);
    big_free(&r2);
    return ok;
}
