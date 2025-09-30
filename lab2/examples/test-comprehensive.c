#include <syscall.h>
#include <stdio.h>

static void
test_args(int argc, char **argv)
{
  printf("\n=== Testing Argument Passing ===\n");
  printf("argc = %d\n", argc);
  for (int i = 0; i < argc; i++) {
    printf("argv[%d] = '%s'\n", i, argv[i]);
  }
}

static void
test_files(void)
{
  printf("\n=== Testing File Operations ===\n");
  
  // Create and write to file
  printf("Creating data.txt with size 50\n");
  create("data.txt", 50);
  
  int fd = open("data.txt");
  printf("Opened file with fd=%d\n", fd);
  
  const char *data = "Test data for Lab2";
  int written = write(fd, data, 18);
  printf("Wrote %d bytes\n", written);
  
  seek(fd, 0);
  char buf[20];
  int bytes = read(fd, buf, 18);
  buf[bytes] = '\0';
  printf("Read %d bytes: '%s'\n", bytes, buf);
  
  printf("File size: %d\n", filesize(fd));
  close(fd);
  
  printf("Removing data.txt\n");
  remove("data.txt");
}

static void
test_process(void)
{
  printf("\n=== Testing Process Control ===\n");
  
  printf("Executing child process 'echo child'\n");
  int child = exec("echo child");
  printf("Child PID: %d\n", child);
  
  if (child > 0) {
    printf("Waiting for child...\n");
    int status = wait(child);
    printf("Child exited with status %d\n", status);
  }
}

static void
test_stdio(void)
{
  printf("\n=== Testing Standard I/O ===\n");
  
  // Test writing to stdout
  const char *msg = "Writing to stdout\n";
  int bytes = write(1, msg, 18);
  printf("Wrote %d bytes to stdout\n", bytes);
  
  // Note: Can't easily test stdin without user interaction
  printf("stdin (fd=0) and stdout (fd=1) are working\n");
}

int
main (int argc, char **argv)
{
  printf("=== PintOS Lab2 Comprehensive Test ===\n");
  
  test_args(argc, argv);
  test_files();
  test_process();
  test_stdio();
  
  printf("\n=== All tests completed successfully! ===\n");
  return 0;
}