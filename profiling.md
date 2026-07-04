# Profiling Investigation — `edge_demo` and Whole‑System

**Target:** `edge/services/edge_demo` (full offline pipeline: Mission Manager → Event Bus → C2 gate → Recorder + Health Manager, over an in‑process bus and a manual clock).
**Date:** 2026‑07‑04 · **Host kernel:** `7.0.12-arch1-1` · **Container:** Ubuntu 24.04.

> **TL;DR.** The demo is a **sub‑3 ms, fork/exec/loader‑bound** program. Roughly
> **80 % of every invocation is process start‑up** (dynamic‑linker symbol
> resolution/relocation + page‑faulting shared libraries into memory), **~13 %
> is `malloc`/`free`**, and the only meaningful *application* cost is
> **`nlohmann::json` parse/serialize** (record‑then‑re‑parse). The
> safety‑critical domain logic — `C2Policy::decide`, `MissionManager::step`,
> `HealthManager::evaluate` — is **< 0.1 % combined**, i.e. below the sampling
> noise floor. This is expected for a CI smoke test but means the demo is **not
> a representative profile of a long‑running service**.

---

## 1. Method & tooling

| Tool | Kind | What it gave us | Status on this host |
| --- | --- | --- | --- |
| `perf stat -r 50` | HW PMU counters | IPC, stalls, branch‑miss, page‑faults | ✅ full PMU access |
| `perf record -g` (fp) | Sampling profiler | Per‑function / per‑DSO hotspots | ✅ (via direct binary) |
| `perf record -a` | Whole‑system sampling | System‑wide CPU attribution | ✅ |
| `valgrind --tool=callgrind` | Instruction‑exact | In‑process hot functions (no loader/exec noise) | ✅ |
| `valgrind --tool=massif` | Heap profiler | Peak heap + allocation tree | ✅ |
| `strace -f -c` | ptrace syscall table | Per‑syscall counts/time per run | ✅ |
| `bpftrace` | eBPF (BTF/CO‑RE) | Syscall counts + on‑CPU kernel stacks | ✅ (BTF present) |
| BCC `profile-bpfcc` | eBPF (compiled) | — | ⚠️ **blocked**: needs kernel headers for `7.0.12-arch` (not in container). `bpftrace` used instead. |

**Environment notes / caveats**

- The Ubuntu `perf` wrapper (`/usr/bin/perf`) refuses to run because the running
  kernel is an Arch host kernel; the real binary
  (`/usr/lib/linux-tools-6.8.0-134/perf`, `perf 6.8.12`) works and was invoked
  directly.
- `LLC-loads` / `LLC-load-misses` are **not supported** by the (virtualised) PMU;
  L1‑dcache miss counting was multiplexed and noisy.
- BCC tools that compile BPF against kernel headers fail (no headers for the Arch
  host kernel). `bpftrace` succeeds because BTF (`/sys/kernel/btf/vmlinux`) is
  present and enables CO‑RE.
- The demo runs for **~3 ms**, so sampling profilers were run over a **loop of
  4 000–8 000 invocations** to accumulate statistically meaningful samples. That
  loop deliberately includes `fork`/`execve`/loader cost — realistic for the
  CI smoke test, but see §7 for how to profile the *steady‑state* pipeline.
- Profiling build: `RelWithDebInfo` + `-fno-omit-frame-pointer -g` in `/tmp`
  (the checked‑in `edge/build` is read‑only and owned by another user). The
  shipped default build is `Release` (`-O3`, frame pointers omitted).

---

## 2. Baseline cost per invocation

```
wall (2000 runs)   real 6.66 s → ~3.3 ms/run   user 2.53 s   sys 4.28 s
```

`sys > user` is the headline signal: **the kernel does more work than the
application**. `perf stat -r 50` on a single invocation:

| Counter | Value | Reading |
| --- | --- | --- |
| task‑clock | **1.63 ms** | on‑CPU time (< 3.3 ms wall → some off‑CPU/fork wait) |
| instructions | 5.38 M | tiny |
| IPC | **1.04** | mediocre for a "compute" workload |
| stalled‑cycles‑frontend | **33.8 %** | i‑cache/decode‑bound — cold code touched once |
| branch‑misses | **5.02 %** | high; lots of first‑time, unpredictable branches (loader, parser) |
| page‑faults | **143** | mapping libs + zero‑filled pages, per process |
| context‑switches | 0 | runs to completion on one CPU |

High frontend stalls + high branch‑miss + low IPC is the classic fingerprint of
a **short‑lived process that pays cold‑start costs once and exits**.

---

## 3. Where the time goes — per shared object (`perf record`, fp call‑graph)

Sampling across 4 000 invocations, self time by DSO:

| Share | DSO | Meaning |
| --- | --- | --- |
| **62.6 %** | `[kernel.kallsyms]` | page faults, `mmap`/`munmap`, page‑table setup, process teardown |
| **17.7 %** | `ld-linux-x86-64.so.2` | dynamic‑linker symbol lookup + relocation |
| **9.8 %** | `edge_demo` | the application itself (see §4) |
| **5.9 %** | `libc.so.6` | `malloc` / `free` / `memcpy` |
| **2.7 %** | `libstdc++.so.6` | `operator new`, streams |
| 0.9 % | `bash` | the driving loop |

Top self functions (flat):

```
 7.72%  ld-linux  _dl_lookup_symbol_x        ← dynamic symbol resolution
 3.07%  ld-linux  do_lookup_x
 2.33%  ld-linux  _dl_relocate_object
 2.03%  kernel    unmap_page_range           ← process teardown
 1.91%  kernel    set_pte_range              ← faulting pages in
 1.90%  edge_demo nlohmann::…::json_value::destroy   ← app hotspot #1
 1.61%  kernel    next_uptodate_folio
 1.49%  kernel    filemap_map_pages          ← mmap'ing the shared libs
 1.12%  edge_demo nlohmann::…::lexer::get            ← app hotspot #2 (JSON parse)
 1.02%  libc      _int_free
 0.85%  ld-linux  _dl_runtime_resolve_xsavec
 0.83%  libc      malloc
```

**Interpretation.** The dominant costs — dynamic‑linker lookup/relocation and
kernel page‑fault handling — are **process start‑up**, paid once per `execve`
and irrelevant to a persistent service. `srso_*` thunks visible in the kernel
frames are the Spectre/"Inception" return‑mitigation trampolines.

---

## 4. The application's own cost (`callgrind`, instruction‑exact)

`callgrind` excludes `execve`/loader page‑fault noise and counts *instructions
retired* inside the process (4.12 M Ir total per run):

| Ir share | Function | Bucket |
| --- | --- | --- |
| ~37 % | `do_lookup_x` + `_dl_lookup_symbol_x` + `_dl_relocate_object` + `check_match` + `strcmp` | dynamic linker (lazy‑bind + relocation) |
| ~13 % | `_int_free` + `free` + `malloc` + `_int_malloc` | libc allocator |
| **3.68 %** | `json_value::destroy` | **nlohmann: destroying temp JSON objects** |
| **3.57 %** | `lexer::get` | **nlohmann: JSON parse (replay analysis)** |
| **3.29 %** | `serializer::dump_escaped` | **nlohmann: JSON serialize (recording)** |
| 1.4 % | `operator new` (libstdc++) | allocation |

### The safety‑critical domain logic is negligible

Direct query of the C2/mission/health functions (instructions, % of 4.12 M):

| Function | Ir | Share |
| --- | --- | --- |
| `InProcessBus::publish` | 1,140 | 0.03 % |
| `HealthManager::evaluate` | 1,020 | 0.02 % |
| `Recorder::record` | 760 | 0.02 % |
| `MissionManager::step` | 732 | 0.02 % |
| `HealthManager::on_heartbeat` | 570 | 0.01 % |
| **`C2Policy::decide`** (the safety gate) | **439** | **0.01 %** |

The entire hand‑written domain layer is **< 0.15 %** of the program. All
measurable application cost is **JSON marshalling**, not decision logic.

---

## 5. Syscall profile (`strace -c` + eBPF `bpftrace`)

Per single invocation, `strace -f -c` sees **72 syscalls**:

| calls | syscall | why |
| --- | --- | --- |
| 22 | `mmap` | loader mapping `ld`, `libc`, `libstdc++`, `libm`, `libgcc_s` + heap arenas |
| 7 | `openat` | opening the 5 shared libs + the JSONL file (write, then re‑read) |
| 7 | `close` | matching closes |
| 6 | `mprotect` | RELRO / GOT hardening after relocation |
| 6 | `read` / 6 `fstat` | loader + file reads |
| 3 | `brk` | heap growth |
| 2 | `write` | the 38‑line recording + stdout summary |
| 1 each | `execve`, `access`, `arch_prctl`, `set_tid_address`, `getrandom`, … | process bring‑up |

**eBPF cross‑check** (`bpftrace`, `raw_syscalls:sys_enter`, `comm=="edge_demo"`,
3 000 execs): **216 000 syscalls total = exactly 72/run**, confirming the
`strace` table with near‑zero overhead. Top syscall id `9` (`mmap`) = 66 000
(22/run) — again pointing at loader/mapping, not runtime work.

---

## 6. Memory profile (`massif`)

Peak heap = **118 KB** (`mem_heap_B=118096`). Allocation tree at peak:

| Share | Bytes | Source |
| --- | --- | --- |
| **84.4 %** | 73,728 B | libstdc++ **global init** via `_dl_init` → `call_init` (iostream/locale statics — start‑up, one‑time) |
| 9.4 % | 8,192 B | `std::filebuf` buffer for the recording `ofstream` (`edge_demo.cpp:50`) |
| 1.0 % | 880 B | `nlohmann::json` `std::map` node emplace (the actual telemetry events) |
| ~4 % | ~3.7 KB | 36 sub‑threshold sites |

**The real domain data (the JSON events) is < 1 KB.** Heap, like CPU, is
dominated by C++ runtime start‑up, not the workload.

---

## 7. Whole‑system view (`perf record -a` + eBPF on‑CPU)

System‑wide sampling for 5 s while the loop ran:

| By command | Share | | By DSO | Share |
| --- | --- | --- | --- | --- |
| `swapper` (idle) | **81.5 %** | | `[kernel.kallsyms]` | 79.2 % |
| `edge_demo` | 13.2 % | | `[unknown]`/idle | 15.1 % |
| `bash` (loop) | 4.7 % | | `ld-linux` | 2.6 % |
| `node`, `perf`, … | < 0.5 % | | `edge_demo` | 1.5 % |

Even while hammering the binary thousands of times, the machine is **mostly
idle** — each run is too short and too serialized (one `bash` loop) to saturate
a core. eBPF on‑CPU stack sampling (`bpftrace profile:hz:499`, filtered to
`edge_demo`) ranks the kernel by:

```
do_user_addr_fault          ← page‑fault entry (mapping libs / COW pages)
_raw_spin_unlock_irqrestore
next_uptodate_folio         ← page‑cache walk for mmap'd libraries
kernel_init_pages           ← zeroing fresh pages for each new process
srso_safe_ret               ← CPU speculation mitigation thunk
unmap_page_range            ← teardown on exit
```

Every top kernel frame is **memory‑mapping / page‑fault / process‑lifecycle** —
consistent with §3–§5.

---

## 8. Findings & recommendations

### Findings
1. **`edge_demo` is start‑up‑bound, not compute‑bound.** ~80 % of wall time is
   loader + kernel page‑faults paid once per `execve`.
2. **The safety logic is essentially free** (< 0.15 % of instructions). Good news
   for correctness/latency; it also means this binary tells you nothing about the
   scaling behaviour of the C2 pipeline.
3. **The only application hotspot is `nlohmann::json`** (parse + serialize +
   destroy), driven by the record‑then‑re‑parse pattern.
4. **Redundant work:** the demo *serializes* every event to JSONL and then
   **re‑opens and re‑parses the same file** to compute `analyze()` — the JSON
   payload is paid for twice per run.

### Recommendations (highest‑leverage first)
- **Profile the steady state, not the cold start.** To characterise the actual
  pipeline, either (a) profile the long‑running `c2_service`, or (b) wrap the
  scripted mission in an in‑process `for (N) { … }` loop inside `edge_demo` so
  sampling captures the C2/bus/recorder path instead of `ld.so`. Then re‑run
  `perf record`/`callgrind`.
- **Kill the redundant JSON round‑trip.** Maintain the `ReplaySummary` counters
  incrementally in `Recorder` (or from the live bus subscription) instead of
  writing JSONL and re‑parsing it for `analyze()`. Removes the biggest
  application cost outright.
- **Reduce start‑up cost** (matters for CI smoke that spawns the binary often,
  and for edge cold‑boot): link with `-Wl,-z,now,-z,relro` to front‑load or
  `-Wl,--as-needed` to drop unused libs; consider `-static-libstdc++
  -static-libgcc` or a fully static build to eliminate `_dl_lookup_symbol_x` /
  `_dl_relocate_object` (the #1 hotspot) and cut `mmap` count.
- **Trim JSON allocation on hot telemetry paths.** `nlohmann::json`'s ordered
  `std::map` storage + per‑event temp objects drive `malloc`/`free` (13 %) and
  `json_value::destroy`. Options: reuse a single `json` scratch object across
  ticks, reserve strings, or adopt a lighter/So‑ordered serializer (or a binary
  record format) for the recorder's write path.

### Tooling gap to close
- Install kernel headers matching the running kernel (or run inside a
  privileged container whose kernel headers are mounted) to unlock the BCC tool
  suite (`profile-bpfcc`, `funclatency-bpfcc`, `offcputime-bpfcc`). Until then,
  `bpftrace` (BTF/CO‑RE) covers eBPF needs.

---

## 9. Reproduce

```bash
# Build a profile-friendly binary (Release + symbols + frame pointers)
cmake -S edge -B /tmp/edge_prof -G Ninja -DEDGE_BUILD_TESTS=OFF -DEDGE_BUILD_C2=OFF \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_CXX_FLAGS="-fno-omit-frame-pointer -g"
cmake --build /tmp/edge_prof
PERF=$(ls /usr/lib/linux-tools-*/perf | head -1)   # bypass the version wrapper

# Counters
$PERF stat -r 50 -d /tmp/edge_prof/services/edge_demo /tmp/out.jsonl

# Sampling hotspots (loop to accumulate samples)
$PERF record -F 4000 -g --call-graph fp -- \
  bash -c 'for i in $(seq 4000); do /tmp/edge_prof/services/edge_demo /tmp/out.jsonl >/dev/null; done'
$PERF report --stdio --no-children -g none --sort dso

# Instruction-exact + heap
valgrind --tool=callgrind --callgrind-out-file=cg.out /tmp/edge_prof/services/edge_demo /tmp/out.jsonl
callgrind_annotate cg.out
valgrind --tool=massif --massif-out-file=ms.out /tmp/edge_prof/services/edge_demo /tmp/out.jsonl
ms_print ms.out

# Syscalls (ptrace + eBPF)
strace -f -c /tmp/edge_prof/services/edge_demo /tmp/out.jsonl
bpftrace -e 'tracepoint:raw_syscalls:sys_enter /comm=="edge_demo"/ { @[args->id]=count(); }'
```
