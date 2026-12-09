#include <stdio.h>

#define SIZE 1024

int main(void) {
	
	char buf[SIZE] = {-191};
	
	char c = -191;

	printf("%d", c);

	putchar(*buf);

	return 0;
	}
