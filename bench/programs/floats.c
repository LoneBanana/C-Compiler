typedef float real; typedef double wide, *widep;
float gf = 1.5f; double gd = -2.25, ga[4] = {1, 2.5, 1e-3}; int gi = 3.9; double gc = 1.0 / 3; float gfc = 100000000.0f * 3 + 1;
unsigned gu = 3000000000.0; long long gl = -1e12; char gch = 'A' + 1.5;
void bits(double d) { unsigned *p = (unsigned *) &d; __out(p[0]); __out(p[1]); }
void bitsf(float f) { __out(*(int *) &f); }
double area(double r) { return 3.14159265358979 * r * r; }
float avg(float a, int b) { return (a + b) / 2; }
double mix(char c, float f, long long l, double d, short s) { return c * f - l / d + s; }
double newton(double x) { double g = x; for (int i = 0; i < 6; i++) g = (g + x / g) / 2; return g; }
int main() {
    bits(area(2)); bitsf(avg(3.5f, 4)); bits(mix(-7, 2.5f, 100, 8.0, -3)); bits(newton(2.0));
    bits(gf); bits(gd); bits(ga[0] + ga[1] + ga[2] + ga[3]); __out(gi); bits(gc); bitsf(gfc); __out(gu); __out((int) (gl / 1000)); __out(gch);
    real x = 0.1f; wide y = 0.1; __out(x == y); __out(x == 0.1f); __out(x > y); __out(x < y); __out(x != y);
    bitsf(x + x + x); bits(y + y + y); __out(y + y + y == 0.3);
    double z = 0.0, inf = 1.0 / z, nan = z / z;
    __out(inf > 1e308); __out(nan == nan); __out(nan != nan); __out(nan < 1); __out(nan > 1); __out(nan <= 1); __out(nan >= 1); __out(-z == z);
    __out(!z); __out(!-z); __out(!0.5); __out(nan && 1); __out(-z || 0); if (-0.0f) __out(111); else __out(222);
    bits(-y); bitsf(-x); bits(z - y); __out((int) -3.99); __out((int) 3.99f); __out((char) 65.7); __out((short) -1234.5);
    bits(1u << 31); bits((unsigned) 3000000000u); bits(-5); bits(123456789012345678LL); bitsf(16777217); bitsf(123456789012345678ULL);
    long long big = 1e18; __out((int) (big >> 32)); __out((int) big);
    float acc = 0; for (int i = 0; i < 40; i++) acc += 0.1f; bitsf(acc);
    double e = 1, term = 1; for (int k = 1; k < 12; ++k) { term /= k; e += term; } bits(e);
    float h = 2.5f; h++; bitsf(h); bitsf(h++); bitsf(--h); h *= 3; h -= 0.25; h /= 7; bitsf(h);
    int n = 10; n *= 0.55; __out(n); n += 2.9; __out(n); char cc = 100; cc += 0.9; __out(cc); long long ll = 7; ll /= 0.5; __out((int) ll);
    float arr[5] = {1, 2, 3}; float s = 0; for (int i = 0; i < 5; i++) s += arr[i] * arr[i]; bitsf(s);
    widep p = ga; p++; bits(*p); *p += 0.5; bits(ga[1]); __out(*p > 2); bits(n > 3 ? 1 : 2.5);
    return area(10) + 0.5;
}
