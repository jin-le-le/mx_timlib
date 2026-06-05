# mx_timlib 定时器组件

一款轻量级的嵌入式定时器轮片（timer wheel）组件，适用于裸机（STM32、GD32 等）和 RTOS 环境。

## 特性

- **O(1) 到期检查** - 有序链表，ISR 只检查表头，不遍历全表
- **双队列设计** - 活跃队列（计时）+ 到期队列（待执行），ISR 与主循环完全解耦
- **两种模式** - PERIODIC（周期自动重载）和 ONCE（单次触发后停止）
- **分布式模式** - 用户可在自己的 .c 文件中静态定义 `mx_timer_t`，不依赖内部池
- **丰富的查询 API** - 查询剩余时间、暂停/恢复、动态修改周期
- **低功耗支持** - `mx_timer_next_expiry()` 返回距下次唤醒的 tick 数
- **中断安全** - ISR 操作活跃队列，主循环操作到期队列，各自在临界区保护下运行
- **零依赖** - 纯 C 代码，编译后仅数 KB

## 架构原理

```
1ms 定时器中断 (mx_timer_irq_handler)
    ↓ tick++
    ↓ 只检查 active_head（O(1)）
    ↓ 到期 timer → 移入 expired_queue（待执行）
    ↓ PERIODIC：预计算下次到期时间（不移入）

主循环 (mx_timer_task_handler)
    ↓ 从 expired_queue 弹出节点
    ↓ 执行回调（在临界区外，允许耗时操作）
    ↓ PERIODIC：回调执行完毕后重新插入 active_list
```

临界区宏（`MX_ENTER/EXIT_CRITICAL`）仅在主循环中使用，ISR 由硬件保证原子性，不需要临界区保护。

## 文件结构

```
mx_timlib/
├── mx_timlib.h      # 公共头文件，包含类型定义和 API 声明
├── mx_timlib.c      # 核心实现
├── mx_timer_demo.c  # PC 仿真演示（验证所有功能）
├── CMakeLists.txt   # CMake 构建文件
├── Makefile         # GNU Make 构建文件
├── LICENSE          # MIT 开源许可证
├── README.md        # 英文说明文档
└── README_zh.md    # 中文说明文档（本文件）
```

## 快速开始

### 1. 移植临界区宏

在包含 `mx_timlib.h` **之前**定义以下宏：

**方案 A（推荐）：只屏蔽目标定时器中断**
```c
// STM32：只屏蔽 TIM2，不影响其他外设中断
#define MX_ENTER_CRITICAL()  NVIC_DisableIRQ(TIM2_IRQn)
#define MX_EXIT_CRITICAL()   NVIC_EnableIRQ(TIM2_IRQn)
```

**方案 B：全局关中断**
```c
// STM32 HAL
#define MX_ENTER_CRITICAL()  __disable_irq()
#define MX_EXIT_CRITICAL()   __enable_irq()

// 裸机 ARM GCC
#define MX_ENTER_CRITICAL()  __asm__("cpsid i")
#define MX_EXIT_CRITICAL()   __asm__("cpsie i")
```

### 2. 初始化

```c
#include "mx_timlib.h"

int main(void) {
    mx_timer_init();  // 初始化（只需调用一次）
    // ... 创建和启动定时器 ...
}
```

### 3. 创建和启动定时器

```c
// 周期定时器：LED 每 1000ms 翻转一次
mx_timer_id_t id = mx_timer_create(1000, MX_TIMER_MODE_PERIODIC, led_toggle, NULL);
mx_timer_start(id);

// 单次定时器：500ms 后触发一次，然后自动停止
mx_timer_id_t id2 = mx_timer_create(500, MX_TIMER_MODE_ONCE, uart_send, NULL);
mx_timer_start(id2);
```

### 4. 驱动定时器

**在 1ms 定时器中断中调用：**
```c
void TIM2_IRQHandler(void) {
    mx_timer_irq_handler();
    // 清除中断标志（根据具体芯片）
}
```

**在主循环中调用：**
```c
while (1) {
    mx_timer_task_handler();
    // 其他业务逻辑
}
```

## 双 API 设计

### Classic API（池化模式）

内部定时器池，由 `mx_timer_create()` 分配 ID。简单直接，受 `MX_TIMER_TASK_MAX` 限制。

```c
mx_timer_id_t id = mx_timer_create(500, MX_TIMER_MODE_PERIODIC, callback, NULL);
mx_timer_start(id);
mx_timer_stop(id);
mx_timer_delete(id);
```

### Extended API（用户自有模式）

用户在自己的 .c 文件中静态定义 `mx_timer_t`，不占用内部池，数量无限制。

```c
static mx_timer_t my_timer;  /* 用户自有，不从池中分配 */

mx_timer_init_ex(&my_timer, 500, MX_TIMER_MODE_PERIODIC, callback, NULL);
mx_timer_attach(&my_timer);       /* 接入管理系统 */
mx_timer_start_ex(&my_timer);
mx_timer_stop_ex(&my_timer);
mx_timer_detach(&my_timer);       /* 脱离并释放 */
```

## 完整 API 参考

### 初始化

| 函数 | 说明 |
| --- | --- |
| `mx_timer_init()` | 初始化组件（池化模式） |
| `mx_timer_init_ex(timer, period_ms, mode, cb, param)` | 初始化用户自有定时器 |

### 生命周期

| 函数 | 说明 |
| --- | --- |
| `mx_timer_create(period_ms, mode, cb, param)` | 创建池化定时器，返回 ID |
| `mx_timer_start(id)` / `mx_timer_start_ex(timer)` | 启动定时器 |
| `mx_timer_stop(id)` / `mx_timer_stop_ex(timer)` | 停止定时器 |
| `mx_timer_delete(id)` | 删除池化定时器，释放槽位 |
| `mx_timer_detach(timer)` | 脱离用户自有定时器 |
| `mx_timer_attach(timer)` | 将用户自有定时器接入系统 |

### 查询

| 函数 | 说明 |
| --- | --- |
| `mx_timer_get_remaining(id)` | 获取剩余 tick 数（池化） |
| `mx_timer_get_remaining_ex(timer)` | 获取剩余 tick 数（用户） |
| `mx_timer_is_running(id)` | 查询定时器是否运行中 |
| `mx_timer_is_running_ex(timer)` | 查询定时器是否运行中 |
| `mx_timer_next_expiry()` | 距下次到期的 tick 数（用于低功耗唤醒） |

### 修改

| 函数 | 说明 |
| --- | --- |
| `mx_timer_set_period(id, ms)` | 修改周期并重新启动（池化） |
| `mx_timer_set_period_ex(timer, ms)` | 修改周期并重新启动（用户） |
| `mx_timer_pause(id)` | 暂停定时器，保存剩余时间 |
| `mx_timer_pause_ex(timer)` | 暂停定时器，保存剩余时间 |
| `mx_timer_resume(id)` | 恢复已暂停的定时器 |
| `mx_timer_resume_ex(timer)` | 恢复已暂停的定时器 |
| `mx_timer_reset_ex(timer)` | 重置定时器，从完整周期重新开始 |

### 驱动

| 函数 | 说明 |
| --- | --- |
| `mx_timer_irq_handler()` | 在 1ms 定时器 ISR 中调用（O(1) 表头检查） |
| `mx_timer_task_handler()` | 在主循环中调用（弹出到期定时器，执行回调） |

## 配置宏

| 宏 | 默认值 | 说明 |
| --- | --- | --- |
| `MX_TIMER_TASK_MAX` | 8 | 池化模式最大定时器数量 |
| `MX_ENTER_CRITICAL` | 未定义 | 临界区进入（必须由用户定义） |
| `MX_EXIT_CRITICAL` | 未定义 | 临界区退出（必须由用户定义） |

## 编译

**CMake：**
```bash
mkdir build && cd build
cmake ..
make
```

**Make：**
```bash
make
```

**演示程序（Linux/macOS/Windows gcc）：**
```bash
gcc -Wall -Wextra -o demo mx_timlib.c mx_timer_demo.c && ./demo
```

## 回调函数

签名：`void callback(void *param)`

回调在 `mx_timer_task_handler()` 中被调用，执行在主循环上下文（不在 ISR 中），允许阻塞操作。回调函数指针在调用前被拷贝到局部变量，因此可以在回调内部安全地停止或删除当前定时器（zombie guard）。

## 开源协议

本项目采用 [MIT License](LICENSE) 开源。