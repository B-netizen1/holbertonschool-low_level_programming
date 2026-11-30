# Memory Maps

Programs analyzed: `stack_example.c` and `aliasing_example.c`.
Both were built with the provided Makefile (`-Wall -Wextra -Werror -pedantic -std=gnu89 -g`, no optimization) and run normally, without Valgrind. All addresses below come from my own run. They change between runs (ASLR), but the distances between them stay the same.

---

## 1. stack_example.c

### What the program does

`main` calls `walk_stack(0, 3)`. `walk_stack` calls itself until `depth == 3`. At each level it calls `dump_frame("enter", depth)` before the recursive call and `dump_frame("exit", depth)` after it returns. There is no heap memory in this program. Everything is on the stack.

### Key execution points

1. `main` starts
2. `walk_stack(0)` entry, then `dump_frame("enter", 0)` entry and exit
3. Recursive calls `walk_stack(1)`, `walk_stack(2)`, `walk_stack(3)` (same pattern)
4. `depth == 3`: no more recursion, `dump_frame("exit", 3)`
5. Each `walk_stack` returns in reverse order (3, 2, 1, 0), each calling `dump_frame("exit", depth)` first
6. `main` returns

### Variables and where they live

| Variable | Function | Memory | Lifetime |
|---|---|---|---|
| `depth`, `max_depth` | `walk_stack` | stack (parameters) | one per call, until that call returns |
| `marker` | `walk_stack` | stack | one per call, until that call returns |
| `label`, `depth` | `dump_frame` | stack (parameters) | until `dump_frame` returns |
| `local_int` | `dump_frame` | stack | until `dump_frame` returns |
| `local_buf[16]` | `dump_frame` | stack, 16 bytes | until `dump_frame` returns |
| `p_local` | `dump_frame` | stack, holds `&local_int` | until `dump_frame` returns |
| `"enter"`, `"exit"` | string literals | read-only data, not stack or heap | whole program |

### Memory map at the deepest point (depth 3, during `dump_frame("enter", 3)`)

The stack grows toward lower addresses. Higher addresses are at the top.

```
STACK (higher addresses)
+------------------------------------------+
| main                                     |
+------------------------------------------+
| walk_stack(0)  marker = 0                |  &marker = 0x7ffe069e6c64
+------------------------------------------+
| walk_stack(1)  marker = 10               |  &marker = 0x7ffe069e6c34
+------------------------------------------+
| walk_stack(2)  marker = 20               |  &marker = 0x7ffe069e6c04
+------------------------------------------+
| walk_stack(3)  marker = 30               |  &marker = 0x7ffe069e6bd4
+------------------------------------------+
| dump_frame("enter", 3)                   |
|   local_buf[16]  [0]='D' [1]='\0'        |  0x7ffe069e6b90 .. 0x7ffe069e6b9f
|   local_int = 103                        |  0x7ffe069e6b84
|   p_local = 0x7ffe069e6b84 --------------+--> local_int (same frame)
+------------------------------------------+
STACK (lower addresses)

HEAP: nothing allocated
```

At this moment 5 frames are alive at the same time: `main` and four `walk_stack` frames, plus the current `dump_frame`. The four `marker` variables are four different objects, not one variable that changes. Each one has its own address and keeps its own value (0, 10, 20, 30) until its frame returns.

### What the addresses show

- **Each recursion level is 0x30 (48) bytes lower.** `&marker` goes 0x...6c64, 0x...6c34, 0x...6c04, 0x...6bd4. The same 48-byte step appears in `&local_int`: 0x...6c14, 0x...6be4, 0x...6bb4, 0x...6b84.
- **`[enter]` and `[exit]` at the same depth print the same addresses.** For depth 0, `&local_int` is 0x...6c14 both times. These are **two different calls** of `dump_frame`. The first one ended before the recursion started, so its `local_int` was destroyed. The second call is made from the same `walk_stack` frame, so the stack pointer is in the same place and the new frame lands on the same addresses. Same address does not mean same object.
- **Stack space is reused.** `dump_frame("enter", 0)` used the area just below `walk_stack(0)`. After it returned, the next call from `walk_stack(0)` was `walk_stack(1)`, which was placed in that same area (its `marker` is at 0x...6c34, right above where `dump_frame`'s locals were). A pointer saved to `local_int` after `dump_frame` returned would point into another function's data.
- **`p_local` is an alias inside the same frame.** `p_local == &local_int` in every call. Both die together when `dump_frame` returns, so the alias is always safe here. It would only become a dangling pointer if its value was returned or stored somewhere that lives longer.
- **Layout is not declaration order.** `local_int` is declared before `local_buf`, but `local_buf` (0x...6c20) is at a higher address than `local_int` (0x...6c14). The compiler decides the layout inside a frame.
- **`local_buf` is only partly initialized.** Only `[0]` and `[1]` are set. `[2]`..`[15]` hold indeterminate values. The program never reads them, so this is not a bug here, but reading them would be EXP33-C.

---

## 2. aliasing_example.c

### What the program does

`make_numbers(5)` allocates 5 ints on the heap and fills them with `i * 11` (0, 11, 22, 33, 44). `main` stores the pointer in `a`, copies it into `b`, frees the block through `a`, then reads and writes through `b`.

### Key execution points

1. `main` starts: `a = NULL`, `b = NULL`, `n = 5`
2. `make_numbers(5)` entry
3. `malloc(5 * sizeof(int))`: 20-byte heap block allocated
4. Loop writes 0, 11, 22, 33, 44
5. `make_numbers` returns: its frame (`i`, `arr`) is destroyed, the heap block is **not**
6. `a = <returned pointer>`
7. `b = a`: aliasing starts
8. `free(a)`: heap block lifetime ends
9. `b[2]` read: use-after-free (invalid read)
10. `b[3] = 1234` write: use-after-free (invalid write)
11. `main` returns

### Variables and where they live

| Variable | Function | Memory | Lifetime |
|---|---|---|---|
| `n` (parameter), `i`, `arr` | `make_numbers` | stack | until `make_numbers` returns |
| 20-byte int block | allocated in `make_numbers` | heap | from `malloc` until `free(a)` |
| `a`, `b`, `n` | `main` | stack | whole `main` |

The pointer variables are on the stack. The data they point to is on the heap. These have **different lifetimes**: `arr` dies at step 5, but the block it pointed to lives on until step 8.

### Memory map after step 7 (`b = a`)

```
STACK
+---------------------------------------------+
| main                                        |
|   n = 5                                     |
|   a = 0x55a4085b96b0  ----------+           |
|   b = 0x55a4085b96b0  ----------+           |
+---------------------------------|-----------+
| (make_numbers frame: gone)      |           |
                                  |
HEAP                              v
+---------------------------------------------+
| 0x55a4085b96b0   20 bytes, ALLOCATED        |
|  [0]=0  [1]=11  [2]=22  [3]=33  [4]=44      |
+---------------------------------------------+
```

`a` and `b` are two separate stack variables that hold the **same address**. There is one heap block and two pointers to it. Output confirms it: `a=0x55a4085b96b0 b=0x55a4085b96b0 a[2]=22 b[2]=22`.

Ownership: the block is created inside `make_numbers`, and ownership is transferred to `main` through the return value. In `main`, nothing in the code says whether `a` or `b` owns it. `b` is only a copy, but the code later uses it as if the memory were still valid.

### Memory map after step 8 (`free(a)`)

```
STACK
+---------------------------------------------+
| main                                        |
|   a = 0x55a4085b96b0  ----------+  dangling |
|   b = 0x55a4085b96b0  ----------+  dangling |
+---------------------------------|-----------+
                                  v
HEAP
+---------------------------------------------+
| 0x55a4085b96b0   FREED                      |
|  contents no longer belong to the program   |
+---------------------------------------------+
```

`free(a)` ends the lifetime of the **heap block**. It does not change `a` or `b`. Both still hold 0x55a4085b96b0. Output: `after free(a): b=0x55a4085b96b0 (dangling)`.

Both pointers are dangling, not only `b`. `a` is just never used again, so it causes no visible problem. Setting `a = NULL` after `free` would not protect `b`, because `b` is a separate copy.

### Steps 9 and 10: use-after-free

- **Step 9, `b[2]` read:** the program printed `reading b[2]=307340988`, not 22. The block was freed, and the allocator wrote its own bookkeeping into the first bytes of it during `free`, so the old value is gone. This is undefined behavior: in three runs I got three different values (307340988, -1771020482, -1791697138).
- **Step 10, `b[3] = 1234` write:** writes 4 bytes into memory that belongs to the allocator now. The program printed `wrote b[3]=1234` and did not crash, but it may have damaged allocator data. A crash could appear later, at another `malloc` or `free`, far from the real cause.

Both are MEM30-C violations (access to freed memory). The program finished with exit status 0, which shows that "it didn't crash" does not mean the memory use was correct.

---

## 3. Where the AI explanation was wrong

### Evidence given to the AI

I gave an AI tool the code of `aliasing_example.c` and asked what `reading b[2]` prints after `free(a)`.

### What the AI said

- Accessing `b[2]` after `free(a)` is undefined behavior.
- glibc tcache writes a 16-byte entry into the freed block at `free()` time: `next` at bytes 0-7 and `key` at bytes 8-15. `b[2]` is at offset 8, inside `key`.
- The value printed is "4 bytes of a pointer value (the tcache perthread-struct address)".
- The value is "reproducible across runs on the same glibc version/build despite ASLR".
- It said the `key` field exists since glibc 2.26.

### What matches the evidence

- UB: correct.
- The block is changed at `free()` time, not later: correct. `b[2]` was already different right after `free(a)`, with no other `malloc` in between.
- `b[2]` is at byte offset 8 (2 x 4 bytes): correct.

### What is wrong or unsupported

I checked with `ldd --version` (glibc 2.35) and ran the program three times:

| Run | heap block address | `b[2]` after free |
|---|---|---|
| 1 | 0x55a4085b96b0 | 307340988 |
| 2 | 0x555f226496b0 | -1771020482 |
| 3 | 0x556ea26936b0 | -1791697138 |

1. **"Reproducible across runs": wrong.** The value is different every run.
2. **"Slice of the perthread-struct address": not supported by the evidence.** The perthread struct is at the start of the heap, so its address is close to the block address. In run 1 the low 32 bits of a heap address are around 0x085b9xxx, but 307340988 is 0x1251A6BC. In run 2 the low 32 bits are around 0x2264xxxx, but -1771020482 is 0x96705F3E. The values do not look like heap addresses at all.
3. **Why:** in glibc 2.34 and later, `key` is no longer the perthread-struct address. It is a random value (`tcache_key`) generated once per process. This explains both observations: the value is not a heap address, and it changes every run. The AI described the behavior of older glibc versions.
4. **Version detail:** the `key` field was added in glibc 2.29, not 2.26 (2.26 introduced tcache itself).

### How I corrected it

- Kept: UB, change happens during `free`, offset 8 is inside the tcache `key` field.
- Replaced "pointer slice" with: on glibc 2.35, `b[2]` reads the low 4 bytes of a random per-process tcache key.
- Removed the reproducibility claim. The value is not reproducible, and a program must never depend on it.

The AI explanation sounded detailed and confident, but two of its specific claims were disproved by simply running the program twice and checking the glibc version.
