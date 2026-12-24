// expect: fault: stack overflow
// Recursion deeper than the memory can hold must stop the hardware with a
// fault. It used to run the stack on through the data and end as if all
// were well. (The default memory has room for any program without
// recursion; with recursion it cannot know how deep it goes.)

int down(int n) {
	int pad[64];
	pad[0] = n;
	if (n == 0) return 0;
	return down(n - 1) + pad[0];
}

int main() {
	__out(down(10000));
	return 0;
}
