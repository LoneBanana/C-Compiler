// Sieve of Eratosthenes: sends every prime below 50 to the output port.
int main() {
    char composite[50] = {0};
    int count = 0;
    for (int i = 2; i < 50; i++) {
        if (composite[i]) continue;
        __out(i);
        count++;
        for (int j = i * i; j < 50; j += i) composite[j] = 1;
    }
    return count;
}
