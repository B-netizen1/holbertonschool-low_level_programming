# Valgrind Analysis

Programs analyzed: `heap_example.c` and `aliasing_example.c`.

Command used for both:

```
valgrind --leak-check=full --show-leak-kinds=all --track-origins=yes ./<program>
```

- `--leak-check=full` gives the allocation stack of every leaked block.
- `--show-leak-kinds=all` also shows "still reachable" and "possibly lost", so no category is hidden.
- `--track-origins=yes` shows where an uninitialized value came from, if there is one.

Summary of what Valgrind reported:

| Program | Issue | Type | Line |
|---|---|---|---|
| heap_example | 6 bytes definitely lost | memory leak (lost ownership) | allocated at `heap_example.c:21` |
| aliasing_example | Invalid read of size 4 | use-after-free (read) | `aliasing_example.c:42` |
| aliasing_example | Invalid write of size 4 | use-after-free (write) | `aliasing_example.c:44` |
| aliasing_example | Invalid read of size 4 | use-after-free (read) | `aliasing_example.c:45` |

No "Conditional jump or move depends on uninitialised value(s)" or "Use of uninitialised value" was reported in either program, even with `--track-origins=yes`. Every byte that is read was written first: `person_new` writes all of `name` including the `'\0'`, and `make_numbers` writes all 5 ints before they are read.

---

## 1. heap_example.c

### Valgrind output (relevant part)

```
HEAP SUMMARY:
    in use at exit: 6 bytes in 1 blocks
  total heap usage: 5 allocs, 4 frees, 1,066 bytes allocated

6 bytes in 1 blocks are definitely lost in loss record 1 of 1
   at 0x4848899: malloc (...)
   by 0x109211: person_new (heap_example.c:21)
   by 0x1092FA: main (heap_example.c:51)

LEAK SUMMARY:
   definitely lost: 6 bytes in 1 blocks
   indirectly lost: 0 bytes in 0 blocks
```

### Accounting for every allocation

The numbers in the HEAP SUMMARY can be matched to the code exactly:

| # | Allocation | Line | Size | Freed? |
|---|---|---|---|---|
| 1 | `alice` struct `Person` | 14 (call from 51) | 16 bytes | yes, `person_free_partial(alice)` line 69 |
| 2 | `alice->name` ("Alice" + `'\0'`) | 21 (call from 51) | 6 bytes | **no** |
| 3 | `bob` struct `Person` | 14 (call from 52) | 16 bytes | yes, `free(bob)` line 67 |
| 4 | `bob->name` ("Bob" + `'\0'`) | 21 (call from 52) | 4 bytes | yes, `free(bob->name)` line 66 |
| 5 | stdout buffer (allocated by `printf`) | libc | 1024 bytes | yes, by libc at exit |

16 + 6 + 16 + 4 + 1024 = 1066 bytes, 5 allocs, 4 frees. This matches the report. `sizeof(Person)` is 16 because `name` is an 8-byte pointer and `age` is a 4-byte int, plus 4 bytes of padding for alignment.

### Issue 1: 6 bytes definitely lost

- **Type:** memory leak, "definitely lost", caused by **lost ownership**.
- **Memory object:** the 6-byte heap block holding `"Alice"`, allocated at line 21 when `person_new` was called from line 51. It is `alice->name`, not `bob->name`: Bob's name is only 4 bytes, and the size of the leaked block is 6.
- **What happened:**
  1. The only pointer to the 6-byte block is the `name` field, stored **inside** the `alice` struct on the heap.
  2. `person_free_partial(alice)` at line 69 calls `free(p)` on the struct only. It never calls `free(p->name)`.
  3. After that `free`, the struct's memory is no longer valid, so the `name` field that held the pointer is gone too.
  4. No other pointer to the block exists anywhere (not on the stack, not in globals, not in another heap block). The program can never free it again.
- **Why "definitely lost" and not "indirectly lost":** "indirectly lost" means a block is only reachable through another block that is itself leaked. Here the parent block (the `alice` struct) was **freed**, not leaked. So at exit there is no leaked parent that points to the name. The name block has no pointer to it at all, which is exactly the definition of "definitely lost". This is also why `indirectly lost` is 0.
- **Why Bob has no leak:** `main` frees in the correct order for Bob: first `free(bob->name)` (line 66), then `free(bob)` (line 67). The child is freed while the pointer to it is still readable. Alice goes through `person_free_partial`, which skips the child.
- **Ownership problem:** `person_new` creates two allocations, and the struct owns the name. The destructor that should match it (`person_free_partial`) only releases one of the two. Ownership of the name block is lost the moment the struct holding its pointer is freed.

---

## 2. aliasing_example.c

### Context from the code and memory maps (Task 0)

- `make_numbers(5)` allocates a 20-byte block (5 ints x 4 bytes) at line 12.
- `a` and `b` in `main` both hold the address of this block after `b = a`.
- `free(a)` at line 38 ends the block's lifetime. Both `a` and `b` become dangling.

Valgrind confirms all of this in each error: "block of size 20", "alloc'd at make_numbers (aliasing_example.c:12)", "free'd at main (aliasing_example.c:38)".

### Issue 2: Invalid read of size 4 at line 42

```
Invalid read of size 4
   at 0x1092F5: main (aliasing_example.c:42)
 Address 0x4a8c488 is 8 bytes inside a block of size 20 free'd
   by 0x1092D1: main (aliasing_example.c:38)
 Block was alloc'd at
   by 0x1091E4: make_numbers (aliasing_example.c:12)
```

- **Type:** use-after-free, read (MEM30-C).
- **Memory object:** the 20-byte int array, element `b[2]`.
- **Why "size 4":** one `int` is read.
- **Why "8 bytes inside":** `b[2]` is at offset 2 x 4 = 8 bytes from the start of the block. This matches the access in `printf("  reading b[2]=%d\n", b[2])`.
- **Lifetime violation:** the block's lifetime ended at line 38. `b` still holds its old address, but the object it pointed to no longer exists. Dereferencing `b` reads memory the program no longer owns.

### Issue 3: Invalid write of size 4 at line 44

```
Invalid write of size 4
   at 0x109315: main (aliasing_example.c:44)
 Address 0x4a8c48c is 12 bytes inside a block of size 20 free'd
```

- **Type:** use-after-free, write (MEM30-C).
- **Memory object:** the same freed block, element `b[3]`.
- **Why "12 bytes inside":** `b[3]` is at offset 3 x 4 = 12. The address is 0x4a8c48c, exactly 4 bytes after the address of issue 2 (0x4a8c488), one int further.
- **Lifetime violation:** same as issue 2, but this is a **write** (`b[3] = 1234`). A write is more dangerous than a read: without Valgrind, this memory belongs to the allocator after `free`, so writing into it can corrupt the allocator's internal data and cause a crash later, far from this line.

### Issue 4: Invalid read of size 4 at line 45

```
Invalid read of size 4
   at 0x109323: main (aliasing_example.c:45)
 Address 0x4a8c48c is 12 bytes inside a block of size 20 free'd
```

- **Type:** use-after-free, read (MEM30-C).
- **Memory object:** `b[3]` again, same address as issue 3.
- **Relation to issue 3:** line 45 reads back the value just written at line 44 (`printf(... b[3])`). This is a separate access, so Valgrind reports it separately, but the root cause is the same: `b` is used after `free(a)`. Issues 2, 3 and 4 have **one** root cause.

### What Valgrind did NOT report, and why

- **Line 40** prints `b` with `%p` after the free, but Valgrind reports nothing there. Printing the pointer only reads the variable `b`, which is a valid stack variable in `main`. It does not dereference it, so it does not touch the freed block. A dangling pointer is only an error when it is used to access memory.
- **No leak:** "All heap blocks were freed". The 2 allocs are the 20-byte array and the 1024-byte stdout buffer, and both were freed. The program's problem is freeing too early, not freeing too little.

### Why the output under Valgrind is different from a normal run

In Task 0, the normal run printed a different number for `b[2]` every time (for example 307340988), because glibc writes its own data into the freed block. Under Valgrind, `malloc` and `free` are replaced by Valgrind's own versions, which keep freed blocks aside instead of giving them back to the program right away. That is how Valgrind can still say "inside a block of size 20 free'd" and give the line where it was freed. So the printed value is not the same in both runs, but the error is.

---

## 3. Where the AI explanation was wrong

### Evidence given to the AI

In a new chat, I gave an AI tool the full code of `heap_example.c` and asked it to explain the allocations. Before I sent the real Valgrind output, it predicted what the HEAP SUMMARY should be.

### What the AI said

- 4 allocations: `alice` struct (16), `"Alice"` (6), `bob` struct (16), `"Bob"` (4). Total 42 bytes.
- 3 frees: `bob->name` (4), `bob` (16), `alice` struct (16). Total 36 bytes.
- Predicted summary: `total heap usage: 4 allocs, 3 frees, 42 bytes allocated`.
- The leaked block is `alice->name` (6 bytes), "definitely lost", because `person_free_partial` frees the struct that held the only pointer to it.

### What matches the evidence

- The leaked block is 6 bytes and it is `alice->name`: correct.
- It is "definitely lost", not "still reachable" or "indirectly lost": correct.
- `in use at exit: 6 bytes in 1 blocks`: correct.
- The sizes of the 4 `malloc` calls in the code (16, 6, 16, 4): correct.

### What is wrong

My real Valgrind output says:

```
total heap usage: 5 allocs, 4 frees, 1,066 bytes allocated
```

The AI predicted `4 allocs, 3 frees, 42 bytes`. All three numbers are wrong.

The AI only counted the `malloc` calls written in the source code. It missed one allocation that is not visible in the code: the **stdout buffer**. The first `printf` call makes the C library allocate a buffer for standard output, here 1024 bytes. Valgrind replaces `malloc` for the whole process, so it counts allocations done inside libc too, not only the ones in my code.

Check:

| | allocs | frees | bytes |
|---|---|---|---|
| AI prediction | 4 | 3 | 42 |
| + stdout buffer (allocated by `printf`, freed by libc at exit) | +1 | +1 | +1024 |
| = real Valgrind output | 5 | 4 | 1066 |

The numbers add up exactly. The same buffer also explains the `aliasing_example` report: `2 allocs, 2 frees, 1,044 bytes` = 20 (int array) + 1024 (stdout buffer).

### Follow-up: after seeing the real numbers

When I then gave the AI the real HEAP SUMMARY, it corrected itself and found the stdout buffer (16 + 6 + 16 + 4 + 1024 = 1066). That part is correct. But two new claims in the same answer were wrong:

1. **"1024 is glibc's standard `BUFSIZ` default."** Wrong. In glibc, `BUFSIZ` is 8192, not 1024. glibc sizes the stdout buffer from the block size reported for the output device (`st_blksize`), not from `BUFSIZ`. So 1024 is what this environment reported, not a fixed default.
2. **"Rerun with `--track-origins=yes` or `-s` to get the call site of allocation #5."** Wrong. `--track-origins=yes` only explains where an *uninitialized value* came from, and there are none in this program. `-s` only lists the error contexts. Neither flag prints the allocation stack of a block that was **freed** correctly: Valgrind only gives allocation stacks for leaked blocks or for blocks involved in an error. The stdout buffer is neither, so no flag will show its call site in this report.

### How I corrected it

- Kept the correct part: the leak is `alice->name`, 6 bytes, definitely lost, caused by `person_free_partial` freeing only the struct.
- Corrected the totals: 5 allocs, 4 frees, 1066 bytes. The extra allocation is libc's stdout buffer, which is freed at exit and is not a leak.
- Lesson: Valgrind reports what happens in the whole process at runtime, including library code. Counting `malloc` calls in the source is not enough to predict the HEAP SUMMARY.

The AI stated its numbers with confidence ("Valgrind should report ...") and even added a table, but it reasoned only from the source code instead of from the runtime evidence.
