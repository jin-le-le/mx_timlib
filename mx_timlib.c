/**
 * @file mx_timlib.c
 * @brief mx_timlib v3.1 core implementation
 * @version 3.1.0
 * @author jl
 * @MIT License
 */

#include "mx_timlib.h"
#include <string.h>

/* Internal globals */
static struct {
    volatile uint32_t tick;       /* system tick, written by ISR */
    uint32_t    next_expiry;      /* cached next expiry tick */
    bool        next_valid;
    mx_timer_t *active_head;     /* ordered active list (ascending by expiry) */
    mx_timer_t *expired_head;    /* expired queue (pending callbacks) */
    mx_timer_t  pool[MX_TIMER_TASK_MAX];
} g_tim;

static void update_next_expiry(void) {
    g_tim.next_valid = (g_tim.active_head != NULL);
    if (g_tim.next_valid) g_tim.next_expiry = g_tim.active_head->expiry;
}

/* Insert into active list ordered by expiry (ascending) */
static void list_insert_active(mx_timer_t *timer) {
    timer->in_list = true;
    timer->next = NULL;

    if (g_tim.active_head == NULL || timer->expiry <= g_tim.active_head->expiry) {
        timer->next = g_tim.active_head;
        g_tim.active_head = timer;
    } else {
        mx_timer_t *prev = g_tim.active_head;
        while (prev->next != NULL && prev->next->expiry <= timer->expiry) {
            prev = prev->next;
        }
        timer->next = prev->next;
        prev->next = timer;
    }
    update_next_expiry();
}

/* Remove timer from active list */
static void list_remove_active(mx_timer_t *timer) {
    if (!timer->in_list) return;
    if (g_tim.active_head == timer) {
        g_tim.active_head = timer->next;
    } else {
        mx_timer_t *prev = g_tim.active_head;
        while (prev != NULL && prev->next != timer) prev = prev->next;
        if (prev != NULL) prev->next = timer->next;
    }
    timer->in_list = false;
    timer->next = NULL;
    update_next_expiry();
}

/* Remove timer from expired queue */
static void queue_remove_expired(mx_timer_t *timer) {
    if (!timer->flag) return;
    if (g_tim.expired_head == timer) {
        g_tim.expired_head = timer->next;
    } else {
        mx_timer_t *prev = g_tim.expired_head;
        while (prev != NULL && prev->next != timer) prev = prev->next;
        if (prev != NULL) prev->next = timer->next;
    }
    timer->flag = false;
    timer->next = NULL;
}

/* ================================================================
 * Classic API (pool-based)
 * ================================================================ */

mx_status_t mx_timer_init(void) {
    memset(&g_tim, 0, sizeof(g_tim));
    for (uint8_t i = 0; i < MX_TIMER_TASK_MAX; i++) {
        g_tim.pool[i].next = NULL;
        g_tim.pool[i].in_list = false;
        g_tim.pool[i].flag = false;
    }
    return MX_OK;
}

mx_timer_id_t mx_timer_create(uint32_t period_ms, mx_timer_mode_t mode,
                              mx_timer_cb_t cb, void *param) {
    if (period_ms == 0 || (mode == MX_TIMER_MODE_PERIODIC && cb == NULL)) {
        return MX_INVALID;
    }

    MX_ENTER_CRITICAL();
    for (uint8_t i = 0; i < MX_TIMER_TASK_MAX; i++) {
        mx_timer_t *t = &g_tim.pool[i];
        if (!t->in_list && !t->flag && t->callback == NULL && t->reload == 0) {
            t->reload   = period_ms;
            t->callback = cb;
            t->param    = param;
            t->mode     = mode;
            t->flag     = false;
            t->in_list  = false;
            t->next     = NULL;
            MX_EXIT_CRITICAL();
            return i;
        }
    }
    MX_EXIT_CRITICAL();
    return MX_INVALID;
}

mx_status_t mx_timer_start(mx_timer_id_t id) {
    if (id >= MX_TIMER_TASK_MAX) return MX_INVALID;
    mx_timer_start_ex(&g_tim.pool[id]);
    return MX_OK;
}

mx_status_t mx_timer_stop(mx_timer_id_t id) {
    if (id >= MX_TIMER_TASK_MAX) return MX_INVALID;
    mx_timer_stop_ex(&g_tim.pool[id]);
    return MX_OK;
}

mx_status_t mx_timer_delete(mx_timer_id_t id) {
    if (id >= MX_TIMER_TASK_MAX) return MX_INVALID;
    mx_timer_detach(&g_tim.pool[id]);
    return MX_OK;
}

/* ================================================================
 * Extended API (user-owned timer)
 * ================================================================ */

mx_status_t mx_timer_init_ex(mx_timer_t *timer, uint32_t period_ms, mx_timer_mode_t mode,
                             mx_timer_cb_t cb, void *param) {
    if (timer == NULL || period_ms == 0 || (mode == MX_TIMER_MODE_PERIODIC && cb == NULL)) {
        return MX_INVALID;
    }
    memset(timer, 0, sizeof(mx_timer_t));
    timer->reload   = period_ms;
    timer->callback = cb;
    timer->param    = param;
    timer->mode     = mode;
    return MX_OK;
}

void mx_timer_attach(mx_timer_t *timer) {
    if (timer == NULL) return;
    timer->in_list = false;
    timer->flag    = false;
    timer->next    = NULL;
}

void mx_timer_detach(mx_timer_t *timer) {
    if (timer == NULL) return;
    MX_ENTER_CRITICAL();
    list_remove_active(timer);
    queue_remove_expired(timer);
    timer->callback = NULL;
    timer->reload   = 0;
    MX_EXIT_CRITICAL();
}

void mx_timer_start_ex(mx_timer_t *timer) {
    if (timer == NULL || timer->reload == 0) return;
    MX_ENTER_CRITICAL();
    if (timer->in_list) list_remove_active(timer);
    queue_remove_expired(timer);
    timer->expiry = g_tim.tick + timer->reload;
    timer->flag   = false;
    list_insert_active(timer);
    MX_EXIT_CRITICAL();
}

void mx_timer_stop_ex(mx_timer_t *timer) {
    if (timer == NULL) return;
    MX_ENTER_CRITICAL();
    list_remove_active(timer);
    queue_remove_expired(timer);
    timer->backup = 0;
    MX_EXIT_CRITICAL();
}

/* ================================================================
 * Query & Modify API
 * ================================================================ */

uint32_t mx_timer_get_remaining_ex(const mx_timer_t *timer) {
    if (timer == NULL) return 0;
    uint32_t rem = 0;
    MX_ENTER_CRITICAL();
    if (timer->in_list) {
        rem = (timer->expiry > g_tim.tick) ? (timer->expiry - g_tim.tick) : 0;
    }
    MX_EXIT_CRITICAL();
    return rem;
}

uint32_t mx_timer_get_remaining(mx_timer_id_t id) {
    if (id >= MX_TIMER_TASK_MAX) return 0;
    return mx_timer_get_remaining_ex(&g_tim.pool[id]);
}

mx_status_t mx_timer_set_period_ex(mx_timer_t *timer, uint32_t new_period_ms) {
    if (timer == NULL || new_period_ms == 0) return MX_INVALID;
    MX_ENTER_CRITICAL();
    timer->reload = new_period_ms;
    if (timer->in_list) {
        timer->expiry = g_tim.tick + new_period_ms;
        timer->flag   = false;
        list_remove_active(timer);
        list_insert_active(timer);
    }
    MX_EXIT_CRITICAL();
    return MX_OK;
}

mx_status_t mx_timer_set_period(mx_timer_id_t id, uint32_t new_period_ms) {
    if (id >= MX_TIMER_TASK_MAX) return MX_INVALID;
    return mx_timer_set_period_ex(&g_tim.pool[id], new_period_ms);
}

mx_status_t mx_timer_pause_ex(mx_timer_t *timer) {
    if (timer == NULL) return MX_INVALID;
    MX_ENTER_CRITICAL();
    if (timer->in_list) {
        timer->backup = (timer->expiry > g_tim.tick) ? (timer->expiry - g_tim.tick) : 0;
        list_remove_active(timer);
    }
    MX_EXIT_CRITICAL();
    return MX_OK;
}

mx_status_t mx_timer_pause(mx_timer_id_t id) {
    if (id >= MX_TIMER_TASK_MAX) return MX_INVALID;
    return mx_timer_pause_ex(&g_tim.pool[id]);
}

mx_status_t mx_timer_resume_ex(mx_timer_t *timer) {
    if (timer == NULL) return MX_INVALID;
    MX_ENTER_CRITICAL();
    if (!timer->in_list && timer->backup > 0) {
        timer->expiry = g_tim.tick + timer->backup;
        timer->flag   = false;
        list_insert_active(timer);
    }
    MX_EXIT_CRITICAL();
    return MX_OK;
}

mx_status_t mx_timer_resume(mx_timer_id_t id) {
    if (id >= MX_TIMER_TASK_MAX) return MX_INVALID;
    return mx_timer_resume_ex(&g_tim.pool[id]);
}

bool mx_timer_is_running_ex(const mx_timer_t *timer) {
    if (timer == NULL) return false;
    bool running;
    MX_ENTER_CRITICAL();
    running = timer->in_list;
    MX_EXIT_CRITICAL();
    return running;
}

bool mx_timer_is_running(mx_timer_id_t id) {
    if (id >= MX_TIMER_TASK_MAX) return false;
    return mx_timer_is_running_ex(&g_tim.pool[id]);
}

mx_status_t mx_timer_reset_ex(mx_timer_t *timer) {
    if (timer == NULL) return MX_INVALID;
    MX_ENTER_CRITICAL();
    timer->backup = 0;
    if (timer->in_list) {
        timer->expiry = g_tim.tick + timer->reload;
        timer->flag = false;
        list_remove_active(timer);
        list_insert_active(timer);
    }
    MX_EXIT_CRITICAL();
    return MX_OK;
}

/* ================================================================
 * Drive API
 * ================================================================ */

/* 1ms timer ISR handler. ISR is atomic; no critical section needed. */
void mx_timer_irq_handler(void) {
    g_tim.tick++;

    while (g_tim.active_head != NULL && g_tim.tick >= g_tim.active_head->expiry) {
        mx_timer_t *expired = g_tim.active_head;
        g_tim.active_head = expired->next;
        expired->in_list = false;
        expired->next = NULL;

        if (expired->mode == MX_TIMER_MODE_PERIODIC) {
            expired->expiry = g_tim.tick + expired->reload;
        }

        expired->next = g_tim.expired_head;
        g_tim.expired_head = expired;
        expired->flag = true;
    }
    update_next_expiry();
}

/* Main loop handler. Pops expired queue, fires callbacks, re-arms PERIODIC. */
void mx_timer_task_handler(void) {
    while (1) {
        mx_timer_t *node = NULL;

        MX_ENTER_CRITICAL();
        if (g_tim.expired_head != NULL) {
            node = g_tim.expired_head;
            g_tim.expired_head = node->next;
            node->next = NULL;
            node->flag = false;
        }
        MX_EXIT_CRITICAL();

        if (node == NULL) break;

        if (node->callback != NULL) {
            node->callback(node->param);
        }

        /* Re-arm PERIODIC after callback (zombie guard: check reload && callback) */
        if (node->mode == MX_TIMER_MODE_PERIODIC && node->reload > 0 && node->callback != NULL) {
            MX_ENTER_CRITICAL();
            list_insert_active(node);
            MX_EXIT_CRITICAL();
        }
    }
}

/* Get ticks until next timer expiry. 0 = no active timer. */
uint32_t mx_timer_next_expiry(void) {
    uint32_t rem = 0;
    MX_ENTER_CRITICAL();
    if (g_tim.next_valid) {
        rem = (g_tim.next_expiry > g_tim.tick) ? (g_tim.next_expiry - g_tim.tick) : 0;
    }
    MX_EXIT_CRITICAL();
    return rem;
}