#include <stdio.h>
#include <fcntl.h>
#define PATH "~/test"
#define SIZE 1024


int main(int argc, char **argv) {
	
	char *file_path = PATH;	
	if (argc <= 1) { // Remember: default is args of 1
		puts("No args inputted! Defaulting to PATH");
		} else {
		file_path = argv[1];
		}
	int fd = open(file_path, O_RDONLY);
	
	if (fd == -1) {	
		perror("Invalid file descriptor");
		return 1;
		}	

	char buf[SIZE];

	int len = read(fd, buf, SIZE-1);
	
	if (len <=0) {
		perror("Unable to write fully");
		return 2;
		}

	buf[len-1] = 0;
	
	puts(buf);

	return 0;

	}
