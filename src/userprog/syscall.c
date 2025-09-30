#include "userprog/syscall.h"
#include <stdio.h>
#include <syscall-nr.h>
#include "threads/interrupt.h"
#include "threads/thread.h"
#include "filesys/filesys.h"
#include "filesys/file.h"
#include "threads/synch.h"
#include "threads/vaddr.h"
#include "userprog/process.h"
#include "devices/shutdown.h"
#include "devices/input.h"
#include "userprog/pagedir.h"
#include <string.h>

static void syscall_handler (struct intr_frame *);
struct lock file_lock;

void
syscall_init (void)
{
  intr_register_int (0x30, 3, INTR_ON, syscall_handler, "syscall");

  lock_init (&file_lock);
}

bool validate_addr (void *addr)
{
  if (addr == NULL ||
      !is_user_vaddr(addr) ||
      pagedir_get_page(thread_current()->pagedir, addr) == NULL)
    return false;
  return true;
}

void
get_argument (int *esp, int *arg, int count)
{
  int i;
  for (i = 0; i < count; i++)
  {
    if (!validate_addr(esp + 1 + i)) { sys_exit(-1); }
    arg[i] = *(esp + 1 + i);
  }
}

static void
syscall_handler (struct intr_frame *f)
{
  if (!validate_addr (f->esp))
  {
    sys_exit (-1);
  }

  int argv[3];

  switch (*(int *)f->esp)
  {
    case SYS_HALT:
      sys_halt ();
      break;

    case SYS_EXIT:
      get_argument (f->esp, &argv[0], 1);
      sys_exit (argv[0]);
      break;

    case SYS_EXEC:
      get_argument (f->esp, &argv[0], 1);
      f->eax = sys_exec ((const char *) argv[0]);
      break;
    case SYS_WAIT:
      get_argument (f->esp, &argv[0], 1);
      f->eax = sys_wait (argv[0]);
      break;
    case SYS_CREATE:
      get_argument (f->esp, &argv[0], 2);
      f->eax = sys_create ((const char *) argv[0], (unsigned) argv[1]);
      break;
    case SYS_REMOVE:
      get_argument (f->esp, &argv[0], 1);
      f->eax = sys_remove ((const char *) argv[0]);
      break;
    case SYS_OPEN:
      get_argument (f->esp, &argv[0], 1);
      f->eax = sys_open ((const char *) argv[0]);
      break;
    case SYS_FILESIZE:
      get_argument (f->esp, &argv[0], 1);
      f->eax = sys_filesize (argv[0]);
      break;
    case SYS_READ:
      get_argument (f->esp, &argv[0], 3);
      f->eax = sys_read (argv[0], (void *) argv[1], argv[2]);
      break;
    case SYS_WRITE:
      get_argument (f->esp, &argv[0], 3);
      if (!validate_addr ((void*) argv[1]))
        sys_exit (-1);

      f->eax = sys_write ((int) argv[0], (const void*) argv[1], (unsigned) argv[2]);
      break;

    case SYS_SEEK:
      get_argument (f->esp, &argv[0], 2);
      sys_seek (argv[0], argv[1]);
      break;
    case SYS_TELL:
      get_argument (f->esp, &argv[0], 1);
      f->eax = sys_tell (argv[0]);
      break;
    case SYS_CLOSE:
      get_argument (f->esp, &argv[0], 1);
      sys_close (argv[0]);
      break;
  }
}

void
sys_halt (void)
{
  shutdown_power_off ();
}

void
sys_exit (int status)
{
  struct thread *t = thread_current ();
  if (t->pcb != NULL) {
    t->pcb->exit_code = status;
  }

  printf ("%s: exit(%d)\n", t->name, status);
  thread_exit ();
}

pid_t
sys_exec (const char *cmd_line)
{
  if (!validate_addr((void *) cmd_line))
    sys_exit(-1);

  pid_t pid = process_execute (cmd_line);
  struct pcb *child_pcb = get_child_pcb (pid);

  if (pid == TID_ERROR || !child_pcb || !child_pcb->is_loaded) {
    /* If child failed to load, wait for it to clean up its PCB properly */
    if (child_pcb) {
      process_wait (pid);
    }
    return -1;
  }

  return pid;
}

int
sys_wait (pid_t pid)
{
  return process_wait (pid);
}

bool
sys_create (const char *file, unsigned initial_size)
{
  if (file == NULL || !validate_addr ((void *) file)) {
    sys_exit (-1);
  }

  return filesys_create (file, initial_size);
}

bool
sys_remove (const char *file)
{
  if (file == NULL || !validate_addr ((void *) file)) {
    sys_exit (-1);
  }

  return filesys_remove (file);
}

int
sys_open (const char *file)
{
  struct file *file_;
  struct thread *t = thread_current ();
  int fd;

  if (file == NULL || !validate_addr ((void *) file))
  {
    sys_exit (-1);
  }

  if (t->pcb == NULL)
    return -1;

  lock_acquire (&file_lock);

  file_ = filesys_open (file);
  if (file_ == NULL)
  {
    lock_release (&file_lock);
    return -1;
  }

  /* Deny write to executable */
  if (t->pcb->file_ex && (strcmp (t->name, file) == 0))
    file_deny_write (file_);

  /* Find empty fd slot */
  for (fd = 2; fd < 128; fd++)
  {
    if (t->pcb->fd_table[fd] == NULL)
    {
      t->pcb->fd_table[fd] = file_;
      if (fd >= t->pcb->fd_count)
        t->pcb->fd_count = fd + 1;
      t->pcb->open_files++;
      lock_release (&file_lock);
      return fd;
    }
  }

  lock_release (&file_lock);
  file_close(file_);
  return -1;
}

int
sys_filesize (int fd)
{
  struct thread *t = thread_current ();
  struct file *file;

  if (fd < 2 || fd >= 128)
    return -1;

  if (t->pcb == NULL)
    return -1;

  file = t->pcb->fd_table[fd];
  if (file == NULL)
    return -1;

  return file_length (file);
}

int
sys_read (int fd, void *buffer, unsigned size)
{
  if (!validate_addr(buffer)) {
    sys_exit (-1);
  }

  int bytes_read = 0;
  struct file *file;

  if (fd == 0) {
    /* Read from stdin */
    unsigned i;
    uint8_t *buf = buffer;
    for (i = 0; i < size; i++) {
      buf[i] = input_getc();
    }
    return size;
  }

  if (fd < 0 || fd >= 128 || fd == 1)
    return -1;

  if (thread_current()->pcb == NULL)
    return -1;

  file = thread_current()->pcb->fd_table[fd];
  if (file == NULL)
    return -1;

  lock_acquire (&file_lock);
  bytes_read = file_read (file, buffer, size);
  lock_release (&file_lock);

  return bytes_read;
}

int
sys_write (int fd, const void *buffer, unsigned size)
{
  if (!validate_addr((void *) buffer))
    sys_exit(-1);

  if (fd == 1)
  {
    /* Write to stdout */
    putbuf(buffer, size);
    return size;
  }

  if (fd <= 0 || fd >= 128)
    return -1;

  if (thread_current ()->pcb == NULL)
    return -1;

  struct file *file = thread_current ()->pcb->fd_table[fd];
  if (file == NULL)
    return -1;

  lock_acquire (&file_lock);
  int bytes_written = file_write (file, buffer, size);
  lock_release (&file_lock);

  return bytes_written;
}

void
sys_seek (int fd, unsigned position)
{
  struct file *file;

  if (fd < 2 || fd >= 128)
    return;

  if (thread_current ()->pcb == NULL)
    return;

  file = thread_current ()->pcb->fd_table[fd];
  if (file != NULL)
    file_seek (file, position);
}

unsigned
sys_tell (int fd)
{
  struct file *file;

  if (fd < 2 || fd >= 128)
    return -1;

  if (thread_current ()->pcb == NULL)
    return -1;

  file = thread_current ()->pcb->fd_table[fd];
  if (file == NULL)
    return -1;

  return file_tell (file);
}

void
sys_close (int fd)
{
  struct file *file;
  struct thread *t = thread_current();

  if (fd < 2 || fd >= 128)
    return;

  if (t->pcb == NULL)
    return;

  file = t->pcb->fd_table[fd];
  if (file == NULL)
    return;

  file_close(file);
  t->pcb->fd_table[fd] = NULL;
  t->pcb->open_files--;
}