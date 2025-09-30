#include <syscall.h>
#include <stdio.h>

int
main (void)
{
  printf("Testing memory protection\n");
  
  // Test 1: NULL pointer access (should fail)
  printf("Test 1: Attempting to write to NULL pointer\n");
  printf("This should terminate the program with exit(-1)\n");
  int *null_ptr = NULL;
  *null_ptr = 42;  // This should cause the program to exit with -1
  
  printf("ERROR: Should not reach here!\n");
  return 1;
}