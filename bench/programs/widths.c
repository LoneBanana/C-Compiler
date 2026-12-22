typedef unsigned long long u64;
typedef long long i64;
typedef short s16, *s16p;
typedef int vec[4];
i64 big = -5000000000LL; u64 ubig = 0xfedcba9876543210ULL; short gs[5] = {1, -2, 30000, -30000};
char text[] = "hey"; unsigned short us = 65535; vec gv = {1, 2, 3, 4}; char *msg = "ok";
void show(u64 v) { __out((int) v); __out((int) (v >> 32)); }
i64 add3(char a, i64 b, short c, int d) { return a + b + c + d; }
u64 fact(int n) { return n <= 1 ? 1 : n * fact(n - 1); }
int main() {
    int x = 0x11223344; char *c = (char *) &x;
    __out(c[0]); __out(c[1]); __out(c[3]);
    short *h = (short *) &x; __out(h[0]); __out(h[1]);
    c[2] = 0x55; __out(x); h[0] = -1; __out(x);
    show(big); show(ubig); show((u64) big * (u64) big); show(ubig / 12345); show(ubig % 12345);
    show(big / 7); show(big % 7); show(-big); show(~ubig); show(ubig >> 13); show(big >> 13); show(ubig << 9);
    show(ubig & big); show(ubig | big); show(ubig ^ big); show(big + ubig); show(big - 17);
    __out(big < 0); __out(ubig < 0); __out(big > -6000000000LL); __out(big == -5000000000LL); __out(ubig >= (u64) big);
    show(fact(18)); show(add3(-3, big, -200, 9));
    __out(gs[0] + gs[1] + gs[2] + gs[3] + gs[4]); __out(us); __out((short) us); __out(gv[3] * gv[2]); __out(msg[1]); __out(text[2]);
    s16 a = 30000; a += 10000; __out(a); a++; __out(a); __out(--a);
    unsigned char uc = 250; uc += 10; __out(uc); uc = 0; uc--; __out(uc);
    i64 v = 0x7fffffff; v++; show(v); __out(v--); show(v); v *= 1000; show(v); v /= 3; show(v); v <<= 4; show(v); v >>= 2; show(v); v %= 1000; show(v);
    s16 sa[6] = {10, 20, 30}; s16p p = sa; p++; __out(*p); p += 1; __out(*p); __out(p - sa); __out(*--p);
    i64 la[3] = {1, -1}; i64 *lp = la + 1; show(*lp); __out(lp - la); show(la[2]);
    vec local = {9, 8, 7}; __out(local[0] + local[1] + local[2] + local[3]);
    typedef int T; T t = 3; { int T = 5; T * t; __out(T * t); } T *tp = &t; __out(*tp);
    unsigned u = 4000000000u; long l = -1; __out(u > l); __out((i64) u > l); show(u + 1LL); show((u64) -1);
    __out(!big); __out(big && 1); __out(0LL || 0); if (ubig) __out(1); while (v) { v = 0; __out(2); }
    char buf[10] = "abc"; __out(buf[0] + buf[3] + buf[9]); unsigned short uu[3] = {0}; uu[1] = 70000; __out(uu[1]);
    return (int) (fact(12) % 1000);
}
