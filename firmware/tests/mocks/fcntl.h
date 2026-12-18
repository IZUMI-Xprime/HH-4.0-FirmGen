/* Host socket nonblocking control seam absent from Windows CRT fcntl. */
#ifndef TEST_FCNTL_H
#define TEST_FCNTL_H
#define F_SETFL 1
#define O_NONBLOCK 2
int fcntl(int descriptor, int command, ...);
#endif
