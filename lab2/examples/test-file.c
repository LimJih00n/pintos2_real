#include <syscall.h>
#include <stdio.h>

int
main (void)
{
  printf("Testing file operations\n");
  
  // Test create
  printf("Creating test.txt\n");
  if (!create("test.txt", 100)) {
    printf("ERROR: create failed\n");
    return 1;
  }
  
  // Test open
  printf("Opening test.txt\n");
  int fd = open("test.txt");
  if (fd < 0) {
    printf("ERROR: open failed\n");
    return 1;
  }
  printf("File descriptor: %d\n", fd);
  
  // Test write
  const char *msg = "Hello, PintOS!";
  printf("Writing '%s' to file\n", msg);
  int bytes_written = write(fd, msg, 14);
  printf("Wrote %d bytes\n", bytes_written);
  
  // Test seek and tell
  printf("Current position: %d\n", (int)tell(fd));
  seek(fd, 0);
  printf("After seek(0): %d\n", (int)tell(fd));
  
  // Test read
  char buffer[20];
  int bytes_read = read(fd, buffer, 14);
  buffer[bytes_read] = '\0';
  printf("Read %d bytes: '%s'\n", bytes_read, buffer);
  
  // Test filesize
  printf("File size: %d\n", filesize(fd));
  
  // Test close
  printf("Closing file\n");
  close(fd);
  
  // Test remove
  printf("Removing test.txt\n");
  if (!remove("test.txt")) {
    printf("ERROR: remove failed\n");
    return 1;
  }
  
  printf("All file operations completed successfully!\n");
  return 0;
}