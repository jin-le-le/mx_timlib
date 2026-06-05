# mx_timlib

A lightweight timer wheel component for embedded systems. Supports bare-metal (STM32, GD32, etc.) and RTOS environments.

## Features

- **O(1) expiry check** - Ordered linked list, only head timer is checked in ISR
- **Dual-queue design** - Active list (timing) + expired queue (pending callbacks), fully decoupled
- **Two timer modes** - PERIODIC (auto-reload) and ONCE (one-shot)
- **Distributed mode** - User can statically define `mx_timer_t` in their own .c file, no internal pool dependency
- **Rich query API** - Get remaining time, pause/resume, change period on the fly
- **Low-power support** - `mx_timer_next_expiry()` returns ticks until next wake-up
- **Interrupt-safe** - ISR and main loop operate on separate queues, no blocking in ISR
- **No external dependencies** - Pure C, compiles to just a few KB

## Architecture

```
1ms Timer ISR (mx_timer_irq_handler)
    ↓ tick++
    ↓ check active_head only (O(1))
    ↓ expired timers → expired_queue (push head)
    ↓ PERIODIC: pre-calculate next expiry

Main Loop (mx_timer_task_handler)
    ↓ pop from expired_queue
    ↓ fire callback (outside critical section, blocking allowed)
    ↓ PERIODIC: re-insert into active_list (after callback)
```

Critical section (`MX_ENTER/EXIT_CRITICAL`) is only used in main loop context, not in ISR. ISR execution is atomic by hardware.

## File Structure

```
mx_timlib/
├── mx_timlib.h      # Public header with types and API declarations
├── mx_timlib.c      # Core implementation
├── mx_timer_demo.c  # PC simulation demo (validates all features)
├── CMakeLists.txt   # CMake build file
├── Makefile         # GNU Make build file
├── LICENSE          # MIT open source license
├── README.md        # English documentation (this file)
└── README_zh.md    # Chinese documentation
```

## Quick Start

### 1. Port Critical Section Macros

Define the following macros **before** including `mx_timlib.h`:

**Method A (recommended): only disable target timer interrupt**
```c
// STM32: only masks TIM2, other peripheral interrupts are not affected
#define MX_ENTER_CRITICAL()  NVIC_DisableIRQ(TIM2_IRQn)
#define MX_EXIT_CRITICAL()   NVIC_EnableIRQ(TIM2_IRQn)
```

**Method B: global interrupt disable**
```c
// STM32 HAL
#define MX_ENTER_CRITICAL()  __disable_irq()
#define MX_EXIT_CRITICAL()   __enable_irq()

// Bare-metal ARM GCC
#define MX_ENTER_CRITICAL()  __asm__("cpsid i")
#define MX_EXIT_CRITICAL()   __asm__("cpsie i")
```

### 2. Initialize

```c
#include "mx_timlib.h"

int main(void) {
    mx_timer_init();  // Call once at startup
    // ... create and start timers ...
}
```

### 3. Create and Start Timers

```c
// Periodic timer: LED toggle every 1000ms
mx_timer_id_t id = mx_timer_create(1000, MX_TIMER_MODE_PERIODIC, led_toggle, NULL);
mx_timer_start(id);

// One-shot timer: fire once after 500ms, then stops automatically
mx_timer_id_t id2 = mx_timer_create(500, MX_TIMER_MODE_ONCE, uart_send, NULL);
mx_timer_start(id2);
```

### 4. Drive the Timers

**In 1ms timer ISR:**
```c
void TIM2_IRQHandler(void) {
    mx_timer_irq_handler();
    // Clear interrupt flag (varies by chip)
}
```

**In main loop:**
```c
while (1) {
    mx_timer_task_handler();
    // Other business logic
}
```

## Dual API Design

### Classic API (pool-based)

Internal timer pool, ID returned by `mx_timer_create()`. Simple but limited by `MX_TIMER_TASK_MAX`.

```c
mx_timer_id_t id = mx_timer_create(500, MX_TIMER_MODE_PERIODIC, callback, NULL);
mx_timer_start(id);
mx_timer_stop(id);
mx_timer_delete(id);
```

### Extended API (user-owned timer)

User statically defines `mx_timer_t` in their own .c file. No pool dependency, unlimited count.

```c
static mx_timer_t my_timer;  /* user-owned, not from pool */

mx_timer_init_ex(&my_timer, 500, MX_TIMER_MODE_PERIODIC, callback, NULL);
mx_timer_attach(&my_timer);
mx_timer_start_ex(&my_timer);
mx_timer_stop_ex(&my_timer);
mx_timer_detach(&my_timer);  /* detach to release */
```

## Full API Reference

### Initialization

| Function | Description |
| --- | --- |
| `mx_timer_init()` | Initialize component (pool mode) |
| `mx_timer_init_ex(timer, period_ms, mode, cb, param)` | Initialize user-owned timer |

### Lifecycle

| Function | Description |
| --- | --- |
| `mx_timer_create(period_ms, mode, cb, param)` | Create pool timer, returns ID |
| `mx_timer_start(id)` / `mx_timer_start_ex(timer)` | Start timer |
| `mx_timer_stop(id)` / `mx_timer_stop_ex(timer)` | Stop timer |
| `mx_timer_delete(id)` | Delete pool timer, free slot |
| `mx_timer_detach(timer)` | Detach user-owned timer |
| `mx_timer_attach(timer)` | Attach user-owned timer to system |

### Query

| Function | Description |
| --- | --- |
| `mx_timer_get_remaining(id)` | Get remaining ticks (pool) |
| `mx_timer_get_remaining_ex(timer)` | Get remaining ticks (user) |
| `mx_timer_is_running(id)` | Check if timer is active |
| `mx_timer_is_running_ex(timer)` | Check if timer is active |
| `mx_timer_next_expiry()` | Ticks until next timer fires (for low-power) |

### Modify

| Function | Description |
| --- | --- |
| `mx_timer_set_period(id, ms)` | Change period and restart (pool) |
| `mx_timer_set_period_ex(timer, ms)` | Change period and restart (user) |
| `mx_timer_pause(id)` | Pause timer, save remaining time |
| `mx_timer_pause_ex(timer)` | Pause timer, save remaining time |
| `mx_timer_resume(id)` | Resume paused timer |
| `mx_timer_resume_ex(timer)` | Resume paused timer |
| `mx_timer_reset_ex(timer)` | Reset to full period, re-count from now |

### Drive

| Function | Description |
| --- | --- |
| `mx_timer_irq_handler()` | Call in 1ms timer ISR (O(1) head check) |
| `mx_timer_task_handler()` | Call in main loop (dispatch callbacks) |

## Configuration Macros

| Macro | Default | Description |
| --- | --- | --- |
| `MX_TIMER_TASK_MAX` | 8 | Max timers in pool mode |
| `MX_ENTER_CRITICAL` | undefined | Critical section enter (required) |
| `MX_EXIT_CRITICAL` | undefined | Critical section exit (required) |

## Build

**CMake:**
```bash
mkdir build && cd build
cmake ..
make
```

**Make:**
```bash
make
```

**Demo (Linux/macOS/Windows with gcc):**
```bash
gcc -Wall -Wextra -o demo mx_timlib.c mx_timer_demo.c && ./demo
```

## Callback Function

Signature: `void callback(void *param)`

The callback is invoked in `mx_timer_task_handler()`, running in main loop context (not ISR). Blocking operations are allowed. The callback is copied to a local variable before invocation, so the timer can be safely stopped/deleted inside its own callback (zombie guard).

## License

This project is licensed under the [MIT License](LICENSE).