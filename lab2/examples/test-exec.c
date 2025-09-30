#include <syscall.h>
#include <stdio.h>

int
main (void)
{
  printf("Parent: executing child 'echo hello'\n");
  int child_pid = exec("echo hello");
  printf("Parent: child pid = %d\n", child_pid);
  
  if (child_pid != -1) {
    printf("Parent: waiting for child\n");
    int exit_code = wait(child_pid);
    printf("Parent: child exited with code %d\n", exit_code);
  } else {
    printf("Parent: exec failed\n");
  }
  
  return 0;
}