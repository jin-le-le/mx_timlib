/**
 * @file mx_timer_demo.c
 * @brief mx_timlib v3.1 PC simulation demo
 *
 * Compile (Linux/macOS):
 *   gcc -Wall -Wextra -o demo mx_timlib.c mx_timer_demo.c && ./demo
 */

#include <stdio.h>
#include <unistd.h>

/* PC simulation: empty critical section */
#define MX_ENTER_CRITICAL()
#define MX_EXIT_CRITICAL()

#include "mx_timlib.h"

static volatile uint32_t g_tick = 0;

void sim_isr(void) {
    g_tick++;
    mx_timer_irq_handler();
}

/* Classic API callback: LED toggle */
void cb_led(void *p) {
    (void)p;
    static int s = 0;
    s = !s;
    printf("[T+%04lu] LED %s\n", (unsigned long)g_tick, s ? "ON " : "OFF");
}

/* ONCE callback */
void cb_once(void *p) {
    (void)p;
    printf("[T+%04lu] ONCE fired!\n", (unsigned long)g_tick);
}

/* Heartbeat callback (pause/resume test) */
void cb_hb(void *p) {
    (void)p;
    printf("[T+%04lu] Heartbeat\n", (unsigned long)g_tick);
}

/* Distributed timer (user-owned) */
static mx_timer_t g_sensor;

void cb_sensor(void *p) {
    (void)p;
    static int v = 20;
    v = (v >= 30) ? 20 : v + 1;
    printf("[T+%04lu] Sensor=%dC\n", (unsigned long)g_tick, v);
}

int main(void) {
    printf("=== mx_timlib v3.1 Validation ===\n");

    mx_timer_init();

    /* Classic API: LED 500ms PERIODIC, ONCE 300ms */
    mx_timer_id_t id_led  = mx_timer_create(500, MX_TIMER_MODE_PERIODIC, cb_led, NULL);
    mx_timer_id_t id_once = mx_timer_create(300, MX_TIMER_MODE_ONCE, cb_once, NULL);
    mx_timer_start(id_led);
    mx_timer_start(id_once);

    /* Distributed API: sensor 200ms PERIODIC */
    mx_timer_init_ex(&g_sensor, 200, MX_TIMER_MODE_PERIODIC, cb_sensor, NULL);
    mx_timer_attach(&g_sensor);
    mx_timer_start_ex(&g_sensor);

    /* Dynamic test: heartbeat 100ms (pause/resume/set_period demo) */
    mx_timer_t hb;
    mx_timer_init_ex(&hb, 100, MX_TIMER_MODE_PERIODIC, cb_hb, NULL);
    mx_timer_attach(&hb);
    mx_timer_start_ex(&hb);

    /* Simulation loop */
    for (int i = 0; i <= 1500; i++) {
        sim_isr();

        if (i % 100 == 0 && i > 0) {
            printf("  [Q] LED_rem=%lu next=%lu\n",
                   (unsigned long)mx_timer_get_remaining(id_led),
                   (unsigned long)mx_timer_next_expiry());
        }

        if (i == 600) {
            printf("\n>>> Pause heartbeat\n\n");
            mx_timer_pause_ex(&hb);
        }
        if (i == 900) {
            printf("\n>>> Resume heartbeat\n\n");
            mx_timer_resume_ex(&hb);
        }
        if (i == 1200) {
            printf("\n>>> LED period -> 1000ms\n\n");
            mx_timer_set_period(id_led, 1000);
        }

        mx_timer_task_handler();
        usleep(50);
    }

    printf("\n=== Done ===\n");
    return 0;
}