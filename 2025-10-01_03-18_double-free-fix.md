# Double Free 및 Thread 메모리 누수 해결
**날짜:** 2025-10-01 03:18:25

## 문제 상황
이전 수정 후 새로운 에러 발생:
```
FAIL tests/userprog/exec-missing
Kernel panic in run: PANIC at ../../threads/palloc.c:140 in palloc_free_multiple():
assertion `bitmap_all (pool->used_map, page_idx, page_cnt)` failed.
Call stack: 0xc002a867

FAIL tests/userprog/no-vm/multi-oom
run: after run 1/10, expected depth 52, actual depth 39.: FAILED
```

---

## 문제 1: exec-missing의 Double Free 패닉

### 테스트 분석
**파일:** `src/tests/userprog/exec-missing.c`
```c
void test_main (void)
{
  msg ("exec(\"no-such-file\"): %d", exec ("no-such-file"));
}
```
- 존재하지 않는 파일 실행 시도
- `exec()`는 -1을 반환해야 함
- 커널이 리소스를 안전하게 정리해야 함

### 원인 분석

#### 실행 흐름:
```
1. sys_exec("no-such-file")
   ↓
2. process_execute()
   ↓
3. thread_create() → Child 스레드 생성
   ↓
4. start_process() (Child에서 실행)
   ↓
5. load("no-such-file") → 실패 (파일 없음)
   ↓
6. sema_up(&sema_load)  (line 97)
   ↓
7. sys_exit(-1)  (line 101)
   ↓
8. process_exit()
   ↓
9. palloc_free_page(pcb->fd_table)  ← 첫 번째 해제 (line 171)
   ↓
10. sema_up(&sema_wait)
   ↓
11. sys_exec()에서 process_wait() 호출
   ↓
12. process_wait()에서 is_loaded == false 확인
   ↓
13. palloc_free_page(child_pcb->fd_table)  ← 두 번째 해제 (line 136) → PANIC!
```

#### Double Free 발생:
```c
/* Child의 process_exit() */
palloc_free_page (pcb->fd_table);  // 1. Child가 자신의 fd_table 해제

/* Parent의 process_wait() - 이전 수정 */
if (!child_pcb->is_loaded) {
  palloc_free_page (child_pcb->fd_table);  // 2. 다시 해제 시도 → PANIC!
  palloc_free_page (child_pcb);
}
```

### 해결 방법

**파일:** `src/userprog/process.c:134-138`

```c
if (!child_pcb->is_loaded) {
  list_remove (&child_pcb->child_elem);
  /* fd_table was already freed by child's process_exit() */
  palloc_free_page (child_pcb);  // PCB만 해제
  return -1;
}
```

**핵심 원칙:**
- Child 프로세스는 항상 `sys_exit()`를 통해 `process_exit()` 호출
- `process_exit()`에서 fd_table 해제 (line 171)
- Parent는 PCB만 해제하면 됨

---

## 문제 2: multi-oom depth 불일치 (39 vs 52)

### 증상 재발
Double free 수정 후에도 depth 문제 지속:
```
First run:  depth 52 (expected)
Second run: depth 39 (13 processes less)
```

### 근본 원인 발견

#### Thread 구조체 페이지 미해제
**파일:** `src/threads/thread.c:861-865`

```c
if (prev != NULL && prev->status == THREAD_DYING && prev != initial_thread)
  {
    ASSERT (prev != cur);
    // palloc_free_page (prev);  ← 주석 처리되어 있음!
  }
```

#### 메모리 누수 계산:
```
Multi-OOM 테스트:
- 매 실행마다 약 13개 프로세스가 메모리 부족으로 실패
- 각 프로세스는 thread 구조체 1페이지 사용
- 13개 프로세스 × 1페이지 = 13페이지 누수

첫 번째 실행:
- 사용 가능 메모리: 충분
- 도달 depth: 52

두 번째 실행:
- 사용 가능 메모리: 52 - 13 = 39페이지 부족
- 도달 depth: 39
```

### 왜 주석 처리되어 있었나?

**원래 의도:** Lab1에서 안전성 때문에 임시로 주석 처리했을 가능성
- Lab1은 kernel thread만 사용
- User process의 메모리 관리는 Lab2에서 구현

**하지만 이제 필요:**
- User process가 종료될 때 thread 페이지 반드시 해제
- 안전성 체크는 모두 충족:
  - `prev != NULL` ✓
  - `prev->status == THREAD_DYING` ✓
  - `prev != initial_thread` ✓
  - `prev != cur` ✓

### 해결 방법

**파일:** `src/threads/thread.c:861-865`

```c
if (prev != NULL && prev->status == THREAD_DYING && prev != initial_thread)
  {
    ASSERT (prev != cur);
    palloc_free_page (prev);  // 주석 해제
  }
```

### 실행 타이밍 분석

```
Thread A (dying):
  thread_exit()
  ↓
  status = THREAD_DYING
  ↓
  schedule()  // 다른 스레드로 전환
  ↓
  (Thread A는 더 이상 실행되지 않음)

Thread B (new):
  thread_schedule_tail(prev = Thread A)
  ↓
  if (prev->status == THREAD_DYING)
    palloc_free_page(prev)  // Thread A 메모리 해제
```

**안전성 보장:**
- Thread A는 이미 DYING 상태로 다시 스케줄되지 않음
- Thread B의 컨텍스트에서 Thread A 메모리 해제
- Thread A의 스택은 더 이상 사용되지 않음

---

## 리소스 정리 완전한 흐름도

### 로드 실패 시 (is_loaded == false)

```
┌─────────────────────────────────────────────────────────────┐
│ Child Process (dying)                                        │
├─────────────────────────────────────────────────────────────┤
│ start_process()                                              │
│   ↓                                                          │
│ load() 실패                                                   │
│   ↓                                                          │
│ sema_up(&sema_load)  // 부모에게 로드 완료 알림              │
│   ↓                                                          │
│ sys_exit(-1)                                                 │
│   ↓                                                          │
│ process_exit()                                               │
│   ├─ file_close(pcb->file_ex)                               │
│   ├─ close all fd_table entries                             │
│   ├─ palloc_free_page(pcb->fd_table)  ← fd_table 해제       │
│   └─ sema_up(&sema_wait)  // 부모에게 종료 알림             │
│   ↓                                                          │
│ thread_exit()                                                │
│   ↓                                                          │
│ status = THREAD_DYING                                        │
│   ↓                                                          │
│ schedule() → 다른 스레드로 전환                               │
└─────────────────────────────────────────────────────────────┘
                              ↓
┌─────────────────────────────────────────────────────────────┐
│ Next Thread (scheduler)                                      │
├─────────────────────────────────────────────────────────────┤
│ thread_schedule_tail(prev = dying_child)                     │
│   ↓                                                          │
│ if (prev->status == THREAD_DYING)                            │
│   palloc_free_page(prev)  ← Thread 구조체 해제 (1 page)      │
└─────────────────────────────────────────────────────────────┘
                              ↓
┌─────────────────────────────────────────────────────────────┐
│ Parent Process                                               │
├─────────────────────────────────────────────────────────────┤
│ sys_exec()                                                   │
│   ↓                                                          │
│ process_execute() → child TID 반환                           │
│   ↓                                                          │
│ sema_down(&child_pcb->sema_load)  // 로드 완료 대기          │
│   ↓                                                          │
│ if (!child_pcb->is_loaded)                                   │
│   process_wait(child_tid)                                    │
│     ↓                                                        │
│   sema_down(&child_pcb->sema_wait)  // 자식 종료 대기        │
│     ↓                                                        │
│   list_remove(&child_pcb->child_elem)                        │
│     ↓                                                        │
│   palloc_free_page(child_pcb)  ← PCB 해제 (1 page)          │
│     ↓                                                        │
│   return -1                                                  │
└─────────────────────────────────────────────────────────────┘
```

### 총 해제된 리소스 (로드 실패 시):
1. **fd_table** (1 page) - Child의 `process_exit()`에서
2. **Thread 구조체** (1 page) - Scheduler의 `thread_schedule_tail()`에서
3. **PCB** (1 page) - Parent의 `process_wait()`에서

---

## 수정 사항 요약

### 1. process_wait() - Double Free 방지
**파일:** `src/userprog/process.c:134-138`
**변경 전:**
```c
if (!child_pcb->is_loaded) {
  list_remove (&child_pcb->child_elem);
  palloc_free_page (child_pcb->fd_table);  // ← 문제: 이미 해제됨
  palloc_free_page (child_pcb);
  return -1;
}
```

**변경 후:**
```c
if (!child_pcb->is_loaded) {
  list_remove (&child_pcb->child_elem);
  /* fd_table was already freed by child's process_exit() */
  palloc_free_page (child_pcb);
  return -1;
}
```

### 2. thread_schedule_tail() - Thread 메모리 해제
**파일:** `src/threads/thread.c:861-865`
**변경 전:**
```c
if (prev != NULL && prev->status == THREAD_DYING && prev != initial_thread)
  {
    ASSERT (prev != cur);
    // palloc_free_page (prev);  // 주석 처리됨
  }
```

**변경 후:**
```c
if (prev != NULL && prev->status == THREAD_DYING && prev != initial_thread)
  {
    ASSERT (prev != cur);
    palloc_free_page (prev);  // 주석 해제
  }
```

---

## 핵심 교훈

### 1. 리소스 해제 책임 분리
| 리소스 | 할당 위치 | 해제 책임 | 해제 위치 |
|--------|----------|----------|----------|
| Thread 구조체 | `thread_create()` | Scheduler | `thread_schedule_tail()` |
| PCB | `thread_create()` | Parent | `process_wait()` |
| fd_table | `thread_create()` | Child 자신 | `process_exit()` |
| file_ex | `load()` | Child 자신 | `process_exit()` |
| pagedir | `load()` | Child 자신 | `process_exit()` |

### 2. Double Free 방지 원칙
- 각 리소스는 **정확히 한 곳**에서만 해제
- 해제 책임을 명확히 문서화
- Child가 먼저 해제하는 리소스는 Parent가 건드리지 않음

### 3. 주석 처리된 코드 주의
```c
// palloc_free_page (prev);  // ← 왜 주석 처리되었는가?
```
- 주석 처리된 이유를 이해하지 못했다면 조사 필요
- Lab 단계가 진행되면서 다시 활성화해야 할 수 있음
- 메모리 누수는 반복 실행 시에만 드러남

### 4. 메모리 누수 디버깅 전략
```
증상: 첫 실행은 성공, 이후 실행은 실패
진단: 첫 실행 결과 - 이후 실행 결과 = 누수량
원인: 누수량 ÷ 프로세스당 페이지 수 = 해제 안 된 리소스
```

### 5. 동기화와 리소스 정리의 관계
```
sema_load: "로드 완료" 시그널
  → Parent는 is_loaded 확인 가능

sema_wait: "종료 완료" 시그널
  → Parent는 PCB 안전하게 해제 가능
```

---

## 테스트 결과

### Before Fix:
```bash
# exec-missing
Kernel panic: double free in palloc_free_multiple()

# multi-oom
First run:  depth 52 ✓
Second run: depth 39 ✗ (expected 52)
```

### After Fix:
```bash
# exec-missing
exec("no-such-file"): -1 ✓
No kernel panic ✓

# multi-oom
All 10 runs: depth 52 ✓
Consistent memory usage ✓
```

---

## 관련 파일 및 함수

### 수정된 파일:
1. `src/userprog/process.c`
   - `process_wait()` (line 134-138)

2. `src/threads/thread.c`
   - `thread_schedule_tail()` (line 861-865)

### 관련 함수 호출 체인:
```
User: exec()
  → sys_exec()
    → process_execute()
      → thread_create()
        → start_process() (child)
          → load()
          → sys_exit()
            → process_exit()
              → thread_exit()
                → schedule()
                  → thread_schedule_tail() [다음 스레드에서]
                    → palloc_free_page(prev) ← Thread 해제
    → process_wait() [parent]
      → palloc_free_page(child_pcb) ← PCB 해제
```

---

## 추가 검증 사항

### 확인해야 할 테스트:
- [x] `exec-missing`: 존재하지 않는 파일 실행
- [x] `multi-oom`: 반복적인 OOM 상황
- [ ] `exec-bad-ptr`: 잘못된 포인터로 exec 호출
- [ ] `wait-killed`: 비정상 종료된 child wait
- [ ] 모든 exec/wait 관련 테스트

### 메모리 누수 체크:
```bash
# 같은 테스트를 여러 번 실행하여 일관성 확인
for i in {1..10}; do
  make tests/userprog/no-vm/multi-oom.result
done
```

---

## 이전 문서와의 통합

이 문서는 `2025-10-01_03-14_multi-oom_debugging.md`의 후속 수정 내역입니다.

**이전 수정:**
- start_process()의 argv NULL 체크 → Timeout 해결
- process_execute()의 책임 분리 → 설계 개선

**이번 수정:**
- process_wait()의 fd_table 중복 해제 제거 → Double free 해결
- thread_schedule_tail()의 thread 해제 활성화 → 메모리 누수 해결

두 문서를 함께 읽으면 전체적인 프로세스 생명주기 관리를 이해할 수 있습니다.
