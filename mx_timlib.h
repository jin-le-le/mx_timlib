/**
 * @file mx_timlib.h
 * @brief mx_timlib v3.1 - Lightweight timer wheel
 * @version 3.1.0
 * @note Define MX_ENTER_CRITICAL / MX_EXIT_CRITICAL before include.
 *       These macros are used only in main loop context (not in ISR).
 *       ISR execution is atomic by hardware.
 * @MIT License
 */

#ifndef MX_TIMLIB_H
#define MX_TIMLIB_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * Porting Layer Macros (must be defined by user)
 * ================================================================
 *
 * Method A (preferred): disable target timer interrupt only
 *   STM32:  #define MX_ENTER_CRITICAL()  NVIC_DisableIRQ(TIM2_IRQn)
 *           #define MX_EXIT_CRITICAL()   NVIC_EnableIRQ(TIM2_IRQn)
 *
 * Method B: global interrupt disable
 *   STM32:  #define MX_ENTER_CRITICAL()  __disable_irq()
 *           #define MX_EXIT_CRITICAL()   __enable_irq()
 *   ARM GCC:#define MX_ENTER_CRITICAL()  __asm__("cpsid i")
 *           #define MX_EXIT_CRITICAL()  __asm__("cpsie i")
 */
#ifndef MX_ENTER_CRITICAL
#error "MX_ENTER_CRITICAL must be defined!"
#define MX_ENTER_CRITICAL()
#endif

#ifndef MX_EXIT_CRITICAL
#define MX_EXIT_CRITICAL()
#endif

/* Max number of timers (pool mode) */
#ifndef MX_TIMER_TASK_MAX
#define MX_TIMER_TASK_MAX   8
#endif

/* ================================================================
 * Types
 * ================================================================ */

typedef enum {
    MX_OK       =  0,
    MX_ERROR    = -1,
    MX_INVALID  = -2,
} mx_status_t;

typedef enum {
    MX_TIMER_MODE_PERIODIC = 0,  /* auto-reload */
    MX_TIMER_MODE_ONCE     = 1,  /* one-shot */
} mx_timer_mode_t;

typedef uint8_t mx_timer_id_t;    /* returned by mx_timer_create(), MX_INVALID on error */

typedef void (*mx_timer_cb_t)(void *param);  /* callback signature */

/**
 * @brief Timer instance structure
 * @note For distributed mode, user statically defines this in their own .c file.
 *       Internal fields (next, expiry, backup, flag, in_list) are managed by library.
 *       DO NOT modify them directly.
 */
typedef struct mx_timer_s {
    struct mx_timer_s *next;     /* linked-list node (active list or expired queue) */
    uint32_t        reload;      /* period in ms */
    void           *param;      /* user parameter passed to callback */
    mx_timer_cb_t   callback;   /* callback function */
    mx_timer_mode_t mode;       /* PERIODIC or ONCE */
    uint32_t        expiry;     /* absolute expiry tick (valid when in_list=true) */
    uint32_t        backup;     /* remaining ticks saved by pause() */
    bool            flag;       /* expired flag (set by ISR, cleared by task handler) */
    bool            in_list;    /* whether timer is in active list */
} mx_timer_t;

/* ================================================================
 * Classic API (pool-based, compatible with v1.0)
 * ================================================================ */

mx_status_t mx_timer_init(void);

mx_timer_id_t mx_timer_create(uint32_t period_ms, mx_timer_mode_t mode,
                              mx_timer_cb_t cb, void *param);

mx_status_t mx_timer_start(mx_timer_id_t id);
mx_status_t mx_timer_stop(mx_timer_id_t id);
mx_status_t mx_timer_delete(mx_timer_id_t id);

/* ================================================================
 * Extended API (user-owned timer)
 * ================================================================ */

/* Initialize a user-owned timer (does NOT attach/start) */
mx_status_t mx_timer_init_ex(mx_timer_t *timer, uint32_t period_ms, mx_timer_mode_t mode,
                             mx_timer_cb_t cb, void *param);

/* Attach timer to management system (call before first start_ex) */
void mx_timer_attach(mx_timer_t *timer);

/* Detach and reset timer */
void mx_timer_detach(mx_timer_t *timer);

void mx_timer_start_ex(mx_timer_t *timer);
void mx_timer_stop_ex(mx_timer_t *timer);

/* ================================================================
 * Query & Modify API
 * ================================================================ */

uint32_t mx_timer_get_remaining(mx_timer_id_t id);
uint32_t mx_timer_get_remaining_ex(const mx_timer_t *timer);

mx_status_t mx_timer_set_period(mx_timer_id_t id, uint32_t new_period_ms);
mx_status_t mx_timer_set_period_ex(mx_timer_t *timer, uint32_t new_period_ms);

mx_status_t mx_timer_pause(mx_timer_id_t id);
mx_status_t mx_timer_pause_ex(mx_timer_t *timer);

mx_status_t mx_timer_resume(mx_timer_id_t id);
mx_status_t mx_timer_resume_ex(mx_timer_t *timer);

bool mx_timer_is_running(mx_timer_id_t id);
bool mx_timer_is_running_ex(const mx_timer_t *timer);

/* Reset timer to full period (re-count from now) */
mx_status_t mx_timer_reset_ex(mx_timer_t *timer);

/* ================================================================
 * Drive API
 * ================================================================ */

/* Call in 1ms timer ISR. O(1) head check - only processes expired timers. */
void mx_timer_irq_handler(void);

/* Call in main loop. Pops expired queue, fires callbacks, re-arms PERIODIC. */
void mx_timer_task_handler(void);

/* Get ticks until next timer expiry. 0 = no active timer.
 * Used for low-power wake interval configuration. */
uint32_t mx_timer_next_expiry(void);

#ifdef __cplusplus
}
#endif

#endif /* MX_TIMLIB_H */