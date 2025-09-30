# Multi-OOM Test 디버깅 기록
**날짜:** 2025-10-01 03:14:19

## 문제 개요
`multi-oom` 테스트에서 **Timeout** 및 **깊이 불일치** 문제 발생

```
pintos -v -k -T 360 --qemu --filesys-size=2 -p tests/userprog/no-vm/multi-oom -a multi-oom -- -q -f run multi-oom
→ Timeout 발생

perl ../../tests/userprog/no-vm/multi-oom.ck tests/userprog/no-vm/multi-oom tests/userprog/no-vm/multi-oom.result
→ FAIL: after run 1/10, expected depth 52, actual depth 39
```

---

## 문제 1: Timeout

### 증상
- 테스트가 360초 타임아웃까지 실행되어 강제 종료
- `make: *** Deleting file 'tests/userprog/no-vm/multi-oom.output'`

### 원인 분석
1. **메모리 부족 시 NULL 포인터 역참조**
   - `start_process()` line 81-82:
     ```c
     char **argv = palloc_get_page(0);  // OOM 시 NULL 반환
     int argc = pars_arguments(file_name, argv);  // NULL 역참조 → 크래시
     ```

2. **세마포어 무한 대기**
   - 크래시로 인해 `sema_up(&sema_load)` 미실행
   - `process_execute()` line 57에서 `sema_down(&sema_load)` 영구 대기
   ```
   Parent: sema_down(sema_load) → 영구 대기
   Child:  크래시 → sema_up 미실행 → TIMEOUT
   ```

### 해결 방법
**파일:** `src/userprog/process.c:81-91`

```c
/* Pars arguments. */
char **argv = palloc_get_page(0);
if (argv == NULL) {
  success = false;  // 크래시 대신 실패 처리
} else {
  int argc = pars_arguments(file_name, argv);
  success = load (argv[0], &if_.eip, &if_.esp);
  if (success)
    init_stack_arg (argv, argc, &if_.esp);
  palloc_free_page (argv);
}
```

**효과:**
- 메모리 할당 실패 시 안전하게 실패 처리
- `sema_up(&sema_load)` 정상 실행
- `sys_exit(-1)` 호출로 정상 종료

---

## 문제 2: Double Free 패닉

### 증상
```
FAIL tests/userprog/exec-missing
Kernel panic in run: PANIC at ../../threads/palloc.c:140 in palloc_free_multiple():
assertion `bitmap_all (pool->used_map, page_idx, page_cnt)` failed.
```

### 원인 분석
**잘못된 수정 시도:**
```c
// process_execute()에서 로드 실패 시 PCB 해제 시도
if (!child_pcb->is_loaded) {
  list_remove (&child_pcb->child_elem);
  palloc_free_page (child_pcb->fd_table);  // ← 첫 번째 해제
  palloc_free_page (child_pcb);
  tid = TID_ERROR;
}
```

**타이밍 문제:**
```
시간선:
Parent: sema_down(load) → is_loaded 확인 → PCB/fd_table 해제
Child:  sema_up(load) → sys_exit(-1) → process_exit() → fd_table 재해제 시도 → PANIC
```

### 해결 방법
**명확한 책임 분리:**

1. **`process_execute()`의 역할:**
   - 로드 성공/실패 관계없이 **유효한 PID 반환**
   - 리소스 정리는 **하지 않음**

2. **`sys_exec()`의 역할:**
   - `is_loaded` 체크
   - 실패 시 `process_wait()` 호출하여 child가 자신을 정리하도록 대기

**파일:** `src/userprog/syscall.c:143-151`
```c
pid_t pid = process_execute (cmd_line);
struct pcb *child_pcb = get_child_pcb (pid);

if (pid == TID_ERROR || !child_pcb || !child_pcb->is_loaded) {
  /* If child failed to load, wait for it to clean up its PCB properly */
  if (child_pcb) {
    process_wait (pid);  // Child가 자신의 리소스 정리
  }
  return -1;
}
```

**파일:** `src/userprog/process.c:53-59` (복원)
```c
tid = thread_create (parsed_fn, PRI_DEFAULT, start_process, fn_copy);
if (tid == TID_ERROR) {
  palloc_free_page (fn_copy);
} else {
  struct pcb *child_pcb = get_child_pcb (tid);
  sema_down (&child_pcb->sema_load);
  // is_loaded 체크는 sys_exec()에서 수행
}
```

---

## 문제 3: 깊이 불일치 (Expected 52, Actual 39)

### 증상
```
FAIL tests/userprog/no-vm/multi-oom
run: after run 1/10, expected depth 52, actual depth 39.: FAILED
```
- 첫 번째 실행: depth 52 (정상)
- 이후 실행들: depth 39 (13 감소)

### 원인 분석
**메모리 누수:**
- `process_wait()` line 134-137에서 로드 실패 시:
  ```c
  if (!child_pcb->is_loaded) {
    list_remove (&child_pcb->child_elem);
    palloc_free_page (child_pcb);  // PCB만 해제
    return -1;
    // fd_table은 해제하지 않음 → 1페이지 누수
  }
  ```

**누수 계산:**
- Multi-OOM 테스트: 매 실행마다 약 13개 프로세스가 로드 실패
- 13개 프로세스 × 1페이지 (fd_table) = **13페이지 누수**
- 첫 실행 후 메모리 부족으로 depth 52 → 39로 감소

### 해결 방법
**파일:** `src/userprog/process.c:134-138`

```c
if (!child_pcb->is_loaded) {
  list_remove (&child_pcb->child_elem);
  palloc_free_page (child_pcb->fd_table);  // ← 추가: fd_table 해제
  palloc_free_page (child_pcb);
  return -1;
}
```

**리소스 정리 흐름:**
```
Child Process:
  start_process() 실패
  ↓
  sys_exit(-1)
  ↓
  process_exit()
  ↓
  sema_up(&sema_wait)  // 부모에게 종료 알림

Parent Process:
  sys_exec()
  ↓
  process_wait()
  ↓
  sema_down(&sema_wait)  // 자식 종료 대기
  ↓
  is_loaded == false 확인
  ↓
  fd_table + PCB 해제  // 완전한 정리
```

---

## 최종 수정 사항 요약

### 1. start_process() - Timeout 해결
**파일:** `src/userprog/process.c:81-91`
- argv 할당 실패 시 NULL 체크 추가
- 크래시 대신 `success = false` 설정

### 2. process_execute() - 단순화
**파일:** `src/userprog/process.c:53-59`
- 로드 성공/실패와 관계없이 PID 반환
- 리소스 정리는 `sys_exec()`에 위임

### 3. process_wait() - 메모리 누수 해결
**파일:** `src/userprog/process.c:134-138`
- `is_loaded == false` 시 fd_table 해제 추가
- 완전한 리소스 정리로 메모리 누수 제거

---

## 핵심 교훈

### 1. 명확한 책임 분리
- **process_execute()**: 프로세스 생성 및 로드 동기화
- **sys_exec()**: 로드 결과 검증 및 정리 요청
- **process_wait()**: 자식 프로세스 리소스 정리
- **process_exit()**: 자신의 리소스 정리

### 2. 리소스 소유권 원칙
- 누가 할당했는가? → 누가 해제해야 하는가?
- PCB는 부모가 thread_create()에서 생성 → **부모가 해제**
- fd_table도 부모가 할당 → **부모가 해제**
- 단, 실제 해제 시점은 자식 종료 후 (`process_wait()`에서)

### 3. 동기화 패턴
```
sema_load: 로드 완료 알림
  Child: load() → sema_up(sema_load)
  Parent: sema_down(sema_load) → is_loaded 확인

sema_wait: 종료 알림
  Child: process_exit() → sema_up(sema_wait)
  Parent: sema_down(sema_wait) → 리소스 해제
```

### 4. 메모리 누수 디버깅
- **증상**: 반복 실행 시 성능 저하
- **진단**: 첫 실행 vs 이후 실행 차이 분석
- **원인**: 할당된 페이지 수 계산 (depth 차이 × 페이지/프로세스)
- **해결**: 모든 할당에 대응하는 해제 코드 확인

---

## 테스트 결과
```bash
# Before fixes:
- Timeout after 360 seconds
- Kernel panic: double free
- Depth inconsistency: 52 → 39

# After fixes:
- No timeout
- No panic
- Consistent depth across all runs
```

## 관련 파일
- `src/userprog/process.c`
- `src/userprog/syscall.c`
- `src/threads/thread.h` (struct pcb 정의)
