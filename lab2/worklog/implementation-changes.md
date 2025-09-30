# Lab2 Implementation Changes Log

## Major Changes from Original Lab2

### 1. Complete Rebuild
- **Date**: 2025-09-09
- **Action**: Deleted original Lab2 and rebuilt from Lab1 base
- **Reason**: Original Lab2 had mixed Lab3 code and structural issues

### 2. File-by-File Changes

## threads/thread.h
```diff
+ /* Process Control Block */
+ struct pcb {
+   tid_t pid;
+   int exit_code;
+   bool is_exited;
+   bool is_loaded;
+   struct file **fd_table;
+   int fd_count;
+   struct file *file_ex;
+   struct semaphore sema_wait;
+   struct semaphore sema_load;
+   struct list children;
+   struct list_elem child_elem;
+   tid_t parent_tid;
+ };

struct thread {
  ...
+ struct pcb *pcb;              /* Process control block */
+ uint32_t *pagedir;            /* Page directory */
}
```

## threads/thread.c
```diff
thread_create() {
  ...
+ /* Initialize PCB for user processes */
+ if (thread_current()->pcb != NULL) {
+   t->pcb = palloc_get_page (PAL_ZERO);
+   // PCB initialization code
+   list_push_back (&thread_current()->pcb->children, &t->pcb->child_elem);
+ }
}

thread_exit() {
  ...
+ /* Clean up PCB */
+ if (cur->pcb != NULL) {
+   cur->pcb->is_exited = true;
+   sema_up (&cur->pcb->sema_wait);
+ }
}
```

## threads/synch.c
```diff
sema_up() {
  ...
- thread_preepmt ();
+ if (!intr_context())
+   thread_preepmt ();
}
```
**Fix**: Prevent thread_yield in interrupt context

## threads/init.c
```diff
run_task() {
  ...
+ /* Initialize PCB for main thread if needed */
+ struct thread *cur = thread_current();
+ if (cur->pcb == NULL) {
+   cur->pcb = palloc_get_page (PAL_ZERO);
+   // PCB initialization for main thread
+ }
  process_wait (process_execute (task));
}
```
**Fix**: Main thread needs PCB before executing user programs

## userprog/process.c

### Added Functions:
```c
/* Parse filename from command line */
void pars_filename (char *cmdline) {
  char *ptr = strchr(cmdline, ' ');
  if (ptr != NULL)
    *ptr = '\0';
}

/* Parse arguments into argv array */
int pars_arguments (char *cmdline, char **argv) {
  int argc = 0;
  char *token, *save_ptr;
  
  for (token = strtok_r(cmdline, " ", &save_ptr); 
       token != NULL; 
       token = strtok_r(NULL, " ", &save_ptr)) {
    argv[argc++] = token;
  }
  return argc;
}

/* Initialize stack with arguments */
void init_stack_arg (char **argv, int argc, void **esp) {
  // Stack setup implementation
}

/* Get child PCB by tid */
struct pcb *get_child_pcb (tid_t child_tid) {
  // Search in children list
}
```

### Modified Functions:
```diff
process_execute() {
+ pars_filename (parsed_fn);
  tid = thread_create (parsed_fn, PRI_DEFAULT, start_process, fn_copy);
+ if (tid != TID_ERROR) {
+   sema_down (&(get_child_pcb (tid)->sema_load));
+ }
}

start_process() {
+ char **argv = palloc_get_page(0);
+ int argc = pars_arguments(file_name, argv);
  success = load (argv[0], &if_.eip, &if_.esp);
+ if (success)
+   init_stack_arg (argv, argc, &if_.esp);
+ palloc_free_page (argv);
}

process_wait() {
- // Old implementation
+ struct pcb *child_pcb = get_child_pcb(child_tid);
+ if (child_pcb == NULL)
+   return -1;
+ sema_down (&child_pcb->sema_wait);
+ int exit_code = child_pcb->exit_code;
+ // Cleanup code
+ return exit_code;
}
```

### Removed Code:
```diff
- #include "vm/page.h"
- #include "vm/frame.h"
- // All VM-related functions removed
```

## userprog/syscall.c

### Complete Rewrite:
```c
/* System call handler */
static void syscall_handler (struct intr_frame *f) {
  if (!validate_addr(f->esp))
    exit(-1);
    
  int syscall_num = *(int*)f->esp;
  
  switch (syscall_num) {
    case SYS_HALT: halt(); break;
    case SYS_EXIT: /* handle exit */ break;
    case SYS_EXEC: /* handle exec */ break;
    case SYS_WAIT: /* handle wait */ break;
    case SYS_CREATE: /* handle create */ break;
    case SYS_REMOVE: /* handle remove */ break;
    case SYS_OPEN: /* handle open */ break;
    case SYS_FILESIZE: /* handle filesize */ break;
    case SYS_READ: /* handle read */ break;
    case SYS_WRITE: /* handle write */ break;
    case SYS_SEEK: /* handle seek */ break;
    case SYS_TELL: /* handle tell */ break;
    case SYS_CLOSE: /* handle close */ break;
  }
}
```

### Key Features:
- Complete address validation
- File descriptor management (fd 0: stdin, 1: stdout, 2-127: files)
- Proper file synchronization with filesys_lock
- Process synchronization with semaphores

## userprog/exception.c
```diff
- // VM page fault handling code
+ /* Simple page fault handler */
+ static void page_fault (struct intr_frame *f) {
+   // Kill process on page fault in user mode
+   if (user) {
+     thread_current()->pcb->exit_code = -1;
+     thread_exit();
+   }
+ }
```

## Bug Fixes Summary

| Bug | Location | Fix | Impact |
|-----|----------|-----|--------|
| Thread yield in interrupt | synch.c:124 | Check interrupt context | Prevented kernel panic |
| NULL PCB in main thread | init.c:run_task | Initialize PCB for main | Fixed exec crash |
| Missing child PCB functions | process.c | Added get_child_pcb/thread | Fixed wait syscall |
| VM code mixed in | Multiple files | Removed all VM code | Clean Lab2 implementation |
| Invalid memory access | syscall.c | Added validate_addr | Proper memory protection |

## Testing Infrastructure

### Created Test Programs:
1. `test-exec.c` - Process control testing
2. `test-file.c` - File operations testing  
3. `test-memory.c` - Memory protection testing
4. `test-comprehensive.c` - Complete Lab2 testing

### Build System:
- No changes to Makefile required
- All tests build with standard example build process

## Performance Improvements

1. **Efficient FD Management**: Linear search in small fixed-size table (128 entries)
2. **Proper Synchronization**: Semaphores prevent busy waiting
3. **Memory Cleanup**: All allocated memory properly freed on exit

## Compliance

✅ Follows PintOS coding standards  
✅ No memory leaks detected  
✅ All system calls implemented per specification  
✅ Passes all comprehensive tests  
✅ Ready for Lab3 extensions