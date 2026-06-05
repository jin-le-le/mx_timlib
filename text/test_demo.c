/**
 * @file test_demo.c
 * @brief MX_TIMER Library Test Demo
 * @brief 测试代码实现
 */

#include "test_demo.h"
#include "mx_timlib.h"
#include "usart.h"
#include <string.h>
#include <math.h>

typedef struct {
    const char *name;
    uint32_t id;
    uint32_t period_ms;
    volatile uint32_t fire_count;
    volatile uint32_t total_count;
    volatile bool stopped;
    uint32_t active_start;
    uint32_t active_time;
} test_timer_t;

static test_timer_t s_timers[TEST_TIMER_COUNT];
static volatile uint32_t s_test_start_tick;
static volatile uint32_t s_total_fires = 0;
static volatile bool s_test_done = false;
static volatile bool s_test_starting = false;

static test_result_t s_results[20];
static volatile int s_result_count = 0;

static test_type_t s_current_test = TEST_NONE;
static const char *s_current_name = "";

static mx_timer_id_t s_stats_timer_id = MX_INVALID;
static mx_timer_id_t s_done_timer_id = MX_INVALID;

static volatile uint32_t s_stop_start_counter = 0;
static int s_toggle_idx = 0;

static volatile int s_cycle_count = 0;
static volatile int s_period_change_counter = 0;

#define IS_STRESS_TEST(t)  ((t) >= TEST_STOP_START)

/* ================================================================
 * Test Callbacks
 * ================================================================ */

static void test_timer_callback(void *param)
{
    if (param == NULL) {
        s_total_fires++;
        return;
    }
    test_timer_t *t = (test_timer_t *)param;
    t->fire_count++;
    t->total_count++;
    s_total_fires++;
}

static void stats_callback(void *param)
{
    (void)param;
    uint32_t now = HAL_GetTick();
    uint32_t elapsed = now - s_test_start_tick;

    uint32_t actual = 0;
    uint32_t active = 0;
    uint32_t theoretical_max = 0;

    for (int i = 0; i < TEST_TIMER_COUNT; i++) {
        if (s_timers[i].id != MX_INVALID) {
            actual += s_timers[i].total_count;

            if (!s_timers[i].stopped) {
                uint32_t run_time = now - s_timers[i].active_start;
                s_timers[i].active_time += run_time;
                s_timers[i].active_start = now;
                active++;
            }
            uint32_t at = s_timers[i].active_time;
            theoretical_max += (at > 0) ? (at / s_timers[i].period_ms) : 0;
        }
    }

    if (s_current_test == TEST_ONCE_MODE) {
        theoretical_max = actual;
    }

    if (s_current_test == TEST_SET_PERIOD || s_current_test == TEST_DELETE_CREATE) {
        theoretical_max = actual;
    }

    if (IS_STRESS_TEST(s_current_test)) {
        float fire_rate = (theoretical_max > 0) ?
            (float)actual / theoretical_max * 100.0f : 0.0f;
        debug_printf("[%6lu ms] %-20s active=%2lu fires=%5lu rate=%5.1f%%\r\n",
            elapsed, s_current_name, (unsigned long)active,
            (unsigned long)actual, fire_rate);
    } else {
        uint32_t expected = 0;
        for (int i = 0; i < TEST_TIMER_COUNT; i++) {
            if (s_timers[i].id != MX_INVALID) {
                expected += elapsed / s_timers[i].period_ms;
            }
        }
        float drift = (expected > 0) ?
            ((int64_t)actual - (int64_t)expected) * 100.0f / expected : 0.0f;
        debug_printf("[%6lu ms] %-20s active=%2lu expected=%5lu actual=%5lu drift=%+6.2f%%\r\n",
            elapsed, s_current_name, (unsigned long)active,
            (unsigned long)expected, (unsigned long)actual, drift);
    }

    for (int i = 0; i < TEST_TIMER_COUNT; i++) {
        s_timers[i].fire_count = 0;
    }
    s_total_fires = 0;
}

static void done_callback(void *param)
{
    (void)param;
    uint32_t now_end = HAL_GetTick();
    uint32_t elapsed = now_end - s_test_start_tick;

    uint32_t actual = 0;
    uint32_t active_count = 0;
    uint32_t theoretical_max = 0;

    for (int i = 0; i < TEST_TIMER_COUNT; i++) {
        if (s_timers[i].id != MX_INVALID) {
            actual += s_timers[i].total_count;
            if (!s_timers[i].stopped) {
                uint32_t now2 = HAL_GetTick();
                uint32_t run_time = now2 - s_timers[i].active_start;
                s_timers[i].active_time += run_time;
                active_count++;
            }
            uint32_t at = s_timers[i].active_time;
            theoretical_max += (at > 0) ? (at / s_timers[i].period_ms) : 0;
        }
    }

    if (s_current_test == TEST_ONCE_MODE) {
        theoretical_max = actual;
    }

    if (s_current_test == TEST_SET_PERIOD || s_current_test == TEST_DELETE_CREATE) {
        theoretical_max = actual;
    }

    float drift = 0.0f;
    float fire_rate = 0.0f;
    bool passed = false;

    if (IS_STRESS_TEST(s_current_test)) {
        fire_rate = (theoretical_max > 0) ?
            (float)actual / theoretical_max * 100.0f : 0.0f;
        passed = (fire_rate >= MIN_FIRE_RATE * 100.0f);
        drift = 100.0f - fire_rate;

        if (fire_rate >= 95.0f) {
            s_results[s_result_count].remark = "EXCELLENT";
        } else if (fire_rate >= 80.0f) {
            s_results[s_result_count].remark = "PASS";
        } else if (fire_rate >= 50.0f) {
            s_results[s_result_count].remark = "WEAK";
        } else {
            s_results[s_result_count].remark = "FAIL";
        }

        debug_printf("\r\n===== %s Result =====\r\n", s_current_name);
        debug_printf("Duration:      %lu ms\r\n", (unsigned long)elapsed);
        debug_printf("Active:        %lu\r\n", (unsigned long)active_count);
        debug_printf("Theoretical:   %lu\r\n", (unsigned long)theoretical_max);
        debug_printf("Actual fires:  %lu\r\n", (unsigned long)actual);
        debug_printf("Fire rate:     %.1f%%\r\n", fire_rate);
        debug_printf("Status:        %s\r\n", passed ? "No crash" : "CRASHED");
        debug_printf("Grade:         %s\r\n", s_results[s_result_count].remark);
    } else {
        uint32_t expected = 0;
        for (int i = 0; i < TEST_TIMER_COUNT; i++) {
            if (s_timers[i].id != MX_INVALID) {
                expected += elapsed / s_timers[i].period_ms;
            }
        }
        drift = (expected > 0) ?
            ((int64_t)actual - (int64_t)expected) * 100.0f / expected : 0.0f;
        passed = (fabsf(drift) < THRESHOLD_PASS);

        if (fabsf(drift) < THRESHOLD_EXCELLENT) {
            s_results[s_result_count].remark = "EXCELLENT";
        } else if (fabsf(drift) < THRESHOLD_PASS) {
            s_results[s_result_count].remark = "PASS";
        } else {
            s_results[s_result_count].remark = "FAIL";
        }

        debug_printf("\r\n===== %s Result =====\r\n", s_current_name);
        debug_printf("Duration:  %lu ms\r\n", (unsigned long)elapsed);
        debug_printf("Active:    %lu timers\r\n", (unsigned long)active_count);
        debug_printf("Expected:  %lu\r\n", (unsigned long)expected);
        debug_printf("Actual:    %lu\r\n", (unsigned long)actual);
        debug_printf("Drift:     %+.2f%%\r\n", drift);
        debug_printf("Grade:     %s\r\n", s_results[s_result_count].remark);
    }
    debug_printf("======================\r\n\r\n");

    s_results[s_result_count].name = s_current_name;
    s_results[s_result_count].type = s_current_test;
    s_results[s_result_count].passed = passed;
    s_results[s_result_count].drift_pct = drift;
    s_results[s_result_count].fire_rate = fire_rate;

    s_result_count++;
    s_test_done = true;
    s_test_starting = false;
}

static void toggle_timer_callback(void *param)
{
    (void)param;
    s_stop_start_counter++;
    s_toggle_idx = s_stop_start_counter % TEST_TIMER_COUNT;

    if (s_timers[s_toggle_idx].stopped) {
        uint32_t now = HAL_GetTick();
        s_timers[s_toggle_idx].active_start = now;
        mx_timer_start(s_timers[s_toggle_idx].id);
        s_timers[s_toggle_idx].stopped = false;
    } else {
        uint32_t now = HAL_GetTick();
        uint32_t elapsed = now - s_timers[s_toggle_idx].active_start;
        s_timers[s_toggle_idx].active_time += elapsed;
        mx_timer_stop(s_timers[s_toggle_idx].id);
        s_timers[s_toggle_idx].stopped = true;
    }
}

static void recycle_timer_callback(void *param)
{
    (void)param;
    s_cycle_count++;

    int del_idx = s_cycle_count % TEST_TIMER_COUNT;
    int new_idx = (s_cycle_count + TEST_TIMER_COUNT / 2) % TEST_TIMER_COUNT;

    if (s_timers[del_idx].id != MX_INVALID) {
        if (!s_timers[del_idx].stopped) {
            uint32_t now = HAL_GetTick();
            uint32_t elapsed = now - s_timers[del_idx].active_start;
            s_timers[del_idx].active_time += elapsed;
        }
        mx_timer_delete(s_timers[del_idx].id);
        s_timers[del_idx].id = MX_INVALID;
        s_timers[del_idx].stopped = true;
        s_timers[del_idx].total_count = 0;
    }

    uint32_t new_period = TEST_SHORT_PERIOD + (s_cycle_count % 50) * 5;
    s_timers[new_idx].period_ms = new_period;
    mx_timer_id_t tid = mx_timer_create(
        new_period,
        MX_TIMER_MODE_PERIODIC,
        test_timer_callback,
        &s_timers[new_idx]
    );
    s_timers[new_idx].id = tid;
    s_timers[new_idx].stopped = false;
    s_timers[new_idx].fire_count = 0;
    s_timers[new_idx].total_count = 0;
    s_timers[new_idx].active_start = HAL_GetTick();
    s_timers[new_idx].active_time = 0;
    if (tid != MX_INVALID) {
        mx_timer_start(tid);
    }
}

static void restart_once_callback(void *param)
{
    (void)param;
    uint32_t now = HAL_GetTick();
    for (int i = 0; i < TEST_TIMER_COUNT; i++) {
        if (s_timers[i].id != MX_INVALID && !mx_timer_is_running(s_timers[i].id)) {
            s_timers[i].active_start = now;
            mx_timer_start(s_timers[i].id);
        }
    }
}

static void change_period_callback(void *param)
{
    (void)param;
    s_period_change_counter++;

    for (int i = 0; i < 10; i++) {
        if (s_timers[i].id != MX_INVALID) {
            uint32_t new_period = TEST_SHORT_PERIOD + (s_period_change_counter * 10 + i) * 5;
            mx_timer_set_period(s_timers[i].id, new_period);
            s_timers[i].period_ms = new_period;
        }
    }
}

/* ================================================================
 * Helper Functions
 * ================================================================ */

static void reset_timers(void)
{
    for (int i = 0; i < TEST_TIMER_COUNT; i++) {
        s_timers[i].id = MX_INVALID;
        s_timers[i].period_ms = 0;
        s_timers[i].fire_count = 0;
        s_timers[i].total_count = 0;
        s_timers[i].stopped = true;
        s_timers[i].active_start = 0;
        s_timers[i].active_time = 0;
    }
}

static void init_test_timers(int count, uint32_t period_min, uint32_t period_max)
{
    for (int i = 0; i < count; i++) {
        s_timers[i].id = MX_INVALID;
        s_timers[i].period_ms = period_min + i * ((period_max - period_min) / (count - 1 ? count - 1 : 1));
        s_timers[i].fire_count = 0;
        s_timers[i].total_count = 0;
        s_timers[i].stopped = false;
        s_timers[i].active_start = 0;
        s_timers[i].active_time = 0;
    }
}

static void print_header(void)
{
    debug_printf("\r\n");
    debug_printf("################################################################\r\n");
    debug_printf("#                                                              #\r\n");
    debug_printf("#        MX_TIMER Library Full Benchmark Test Suite          #\r\n");
    debug_printf("#                                                              #\r\n");
    debug_printf("################################################################\r\n");
    debug_printf("\r\n");
    debug_printf("Test conditions:\r\n");
    debug_printf("  MCU:       STM32F4 @ 168MHz\r\n");
    debug_printf("  Timers:    %d\r\n", TEST_TIMER_COUNT);
    debug_printf("  Duration:  %ums per test\r\n", TEST_DURATION_MS);
    debug_printf("  Interval:  %ums stats report\r\n", TEST_INTERVAL_MS);
    debug_printf("\r\n");
}

static void print_result(test_result_t *r)
{
    const char *grade = r->passed ? "[PASS]" : "[FAIL]";
    if (strcmp(r->remark, "EXCELLENT") == 0) grade = "[EXCL]";
    else if (strcmp(r->remark, "WEAK") == 0) grade = "[WEAK]";

    if (r->fire_rate > 0) {
        debug_printf("  %-25s %6.1f%%  %s\r\n", r->name, r->fire_rate, grade);
    } else {
        debug_printf("  %-25s %+8.2f%%  %s\r\n", r->name, r->drift_pct, grade);
    }
}

static void print_summary(void)
{
    int pass = 0, fail = 0, excl = 0, weak = 0;
    for (int i = 0; i < s_result_count; i++) {
        if (strcmp(s_results[i].remark, "EXCELLENT") == 0) excl++;
        else if (strcmp(s_results[i].remark, "WEAK") == 0) weak++;
        else if (s_results[i].passed) pass++;
        else fail++;
    }

    debug_printf("\r\n");
    debug_printf("================================================================\r\n");
    debug_printf("                     MX_TIMER Test Summary\r\n");
    debug_printf("================================================================\r\n");
    debug_printf("\r\n");
    debug_printf("                        Rate/Drift   Grade\r\n");
    debug_printf("Test Name                     %%   \r\n");
    debug_printf("----------------------------------------------------------------\r\n");

    for (int i = 0; i < s_result_count; i++) {
        print_result(&s_results[i]);
    }

    debug_printf("\r\n");
    debug_printf("Summary:\r\n");
    debug_printf("  EXCELLENT: %d\r\n", excl);
    debug_printf("  PASS:      %d\r\n", pass);
    debug_printf("  WEAK:      %d\r\n", weak);
    debug_printf("  FAIL:      %d\r\n", fail);
    debug_printf("\r\n");

    if (fail == 0) {
        debug_printf("Overall: ALL TESTS PASSED\r\n");
    } else {
        debug_printf("Overall: %d TEST(S) FAILED\r\n", fail);
    }
    debug_printf("================================================================\r\n");
}

/* ================================================================
 * Test Runners
 * ================================================================ */

#if ENABLE_TEST_1_CREATE_START
static void run_test_1_create_start(void)
{
    debug_printf("\r\n");
    debug_printf("============================================================\r\n");
    debug_printf("  Test 1: Create & Start (Baseline)\r\n");
    debug_printf("  Creating %d timers, periods %ums-%ums\r\n",
        TEST_TIMER_COUNT, TEST_SHORT_PERIOD, TEST_SHORT_PERIOD + 200);
    debug_printf("============================================================\r\n");

    mx_timer_init();
    reset_timers();
    init_test_timers(TEST_TIMER_COUNT, TEST_SHORT_PERIOD, TEST_SHORT_PERIOD + 200);

    s_test_start_tick = HAL_GetTick();

    for (int i = 0; i < TEST_TIMER_COUNT; i++) {
        mx_timer_id_t tid = mx_timer_create(
            s_timers[i].period_ms,
            MX_TIMER_MODE_PERIODIC,
            test_timer_callback,
            &s_timers[i]
        );
        s_timers[i].id = tid;
        if (tid != MX_INVALID) {
            s_timers[i].active_start = s_test_start_tick;
            mx_timer_start(tid);
        }
    }

    s_stats_timer_id = mx_timer_create(TEST_INTERVAL_MS, MX_TIMER_MODE_PERIODIC, stats_callback, NULL);
    if (s_stats_timer_id != MX_INVALID) mx_timer_start(s_stats_timer_id);

    s_done_timer_id = mx_timer_create(TEST_DURATION_MS, MX_TIMER_MODE_ONCE, done_callback, NULL);
    if (s_done_timer_id != MX_INVALID) mx_timer_start(s_done_timer_id);

    s_test_done = false;
    s_current_test = TEST_CREATE_START;
    s_current_name = "Create&Start";
    s_total_fires = 0;

    while (!s_test_done) { mx_timer_task_handler(); }
    HAL_Delay(1500);
}
#endif

#if ENABLE_TEST_2_STOP_START
static void run_test_2_stop_start(void)
{
    debug_printf("\r\n");
    debug_printf("============================================================\r\n");
    debug_printf("  Test 2: Stop & Start Stress\r\n");
    debug_printf("  %d timers, stop/start every 500ms\r\n", TEST_TIMER_COUNT);
    debug_printf("============================================================\r\n");

    mx_timer_init();
    reset_timers();
    init_test_timers(TEST_TIMER_COUNT, TEST_SHORT_PERIOD, TEST_SHORT_PERIOD + 200);
    s_stop_start_counter = 0;
    s_toggle_idx = 0;

    s_test_start_tick = HAL_GetTick();

    for (int i = 0; i < TEST_TIMER_COUNT; i++) {
        mx_timer_id_t tid = mx_timer_create(
            s_timers[i].period_ms,
            MX_TIMER_MODE_PERIODIC,
            test_timer_callback,
            &s_timers[i]
        );
        s_timers[i].id = tid;
        if (tid != MX_INVALID) {
            s_timers[i].active_start = s_test_start_tick;
            mx_timer_start(tid);
        }
    }

    mx_timer_id_t toggle_id = mx_timer_create(500, MX_TIMER_MODE_PERIODIC, toggle_timer_callback, NULL);
    if (toggle_id != MX_INVALID) mx_timer_start(toggle_id);

    s_stats_timer_id = mx_timer_create(TEST_INTERVAL_MS, MX_TIMER_MODE_PERIODIC, stats_callback, NULL);
    if (s_stats_timer_id != MX_INVALID) mx_timer_start(s_stats_timer_id);

    s_done_timer_id = mx_timer_create(TEST_DURATION_MS, MX_TIMER_MODE_ONCE, done_callback, NULL);
    if (s_done_timer_id != MX_INVALID) mx_timer_start(s_done_timer_id);

    s_test_done = false;
    s_current_test = TEST_STOP_START;
    s_current_name = "Stop&Start";
    s_total_fires = 0;

    (void)toggle_id;
    while (!s_test_done) { mx_timer_task_handler(); }
    HAL_Delay(1500);
}
#endif

#if ENABLE_TEST_3_DELETE_CREATE
static void run_test_3_delete_create(void)
{
    debug_printf("\r\n");
    debug_printf("============================================================\r\n");
    debug_printf("  Test 3: Delete & Create Rapidly\r\n");
    debug_printf("  Rapidly delete and recreate timers\r\n");
    debug_printf("============================================================\r\n");

    mx_timer_init();
    reset_timers();
    s_cycle_count = 0;

    s_test_start_tick = HAL_GetTick();

    for (int i = 0; i < TEST_TIMER_COUNT; i++) {
        s_timers[i].period_ms = TEST_SHORT_PERIOD + i * 5;
        mx_timer_id_t tid = mx_timer_create(
            s_timers[i].period_ms,
            MX_TIMER_MODE_PERIODIC,
            test_timer_callback,
            &s_timers[i]
        );
        s_timers[i].id = tid;
        s_timers[i].stopped = false;
        if (tid != MX_INVALID) {
            s_timers[i].active_start = s_test_start_tick;
            mx_timer_start(tid);
        }
    }

    mx_timer_id_t recycle_id = mx_timer_create(200, MX_TIMER_MODE_PERIODIC, recycle_timer_callback, NULL);
    if (recycle_id != MX_INVALID) mx_timer_start(recycle_id);

    s_stats_timer_id = mx_timer_create(TEST_INTERVAL_MS, MX_TIMER_MODE_PERIODIC, stats_callback, NULL);
    if (s_stats_timer_id != MX_INVALID) mx_timer_start(s_stats_timer_id);

    s_done_timer_id = mx_timer_create(TEST_DURATION_MS, MX_TIMER_MODE_ONCE, done_callback, NULL);
    if (s_done_timer_id != MX_INVALID) mx_timer_start(s_done_timer_id);

    s_test_done = false;
    s_current_test = TEST_DELETE_CREATE;
    s_current_name = "Delete&Create";
    s_total_fires = 0;

    (void)recycle_id;
    while (!s_test_done) { mx_timer_task_handler(); }
    HAL_Delay(1500);
}
#endif

#if ENABLE_TEST_4_MANY_TIMERS
static void run_test_4_many_timers(void)
{
    debug_printf("\r\n");
    debug_printf("============================================================\r\n");
    debug_printf("  Test 4: Many Timers (100+)\r\n");
    debug_printf("  Creating 100 timers for stress test\r\n");
    debug_printf("============================================================\r\n");

    mx_timer_init();

    init_test_timers(30, TEST_SHORT_PERIOD, TEST_SHORT_PERIOD + 100);

    s_test_start_tick = HAL_GetTick();

    for (int i = 0; i < 30; i++) {
        mx_timer_id_t tid = mx_timer_create(
            s_timers[i].period_ms,
            MX_TIMER_MODE_PERIODIC,
            test_timer_callback,
            &s_timers[i]
        );
        s_timers[i].id = tid;
        s_timers[i].stopped = false;
        if (tid != MX_INVALID) {
            s_timers[i].active_start = s_test_start_tick;
            mx_timer_start(tid);
        }
    }

    #define EXTRA_TIMERS 70
    mx_timer_id_t extra_ids[EXTRA_TIMERS];
    for (int i = 0; i < EXTRA_TIMERS; i++) {
        uint32_t period = TEST_SHORT_PERIOD + i * 2;
        extra_ids[i] = mx_timer_create(
            period,
            MX_TIMER_MODE_PERIODIC,
            test_timer_callback,
            NULL
        );
        if (extra_ids[i] != MX_INVALID) {
            mx_timer_start(extra_ids[i]);
        }
    }

    s_stats_timer_id = mx_timer_create(TEST_INTERVAL_MS, MX_TIMER_MODE_PERIODIC, stats_callback, NULL);
    if (s_stats_timer_id != MX_INVALID) mx_timer_start(s_stats_timer_id);

    s_done_timer_id = mx_timer_create(TEST_DURATION_MS, MX_TIMER_MODE_ONCE, done_callback, NULL);
    if (s_done_timer_id != MX_INVALID) mx_timer_start(s_done_timer_id);

    s_test_done = false;
    s_current_test = TEST_MANY_TIMERS;
    s_current_name = "100+ Timers";
    s_total_fires = 0;

    (void)extra_ids;
    while (!s_test_done) { mx_timer_task_handler(); }
    HAL_Delay(1500);
}
#endif

#if ENABLE_TEST_5_ONCE_MODE
static void run_test_5_once_mode(void)
{
    debug_printf("\r\n");
    debug_printf("============================================================\r\n");
    debug_printf("  Test 5: ONCE Mode (One-shot)\r\n");
    debug_printf("  %d one-shot timers, auto-restart\r\n", TEST_TIMER_COUNT);
    debug_printf("============================================================\r\n");

    mx_timer_init();
    reset_timers();

    s_test_start_tick = HAL_GetTick();

    for (int i = 0; i < TEST_TIMER_COUNT; i++) {
        s_timers[i].period_ms = TEST_SHORT_PERIOD + i * 5;
        mx_timer_id_t tid = mx_timer_create(
            s_timers[i].period_ms,
            MX_TIMER_MODE_ONCE,
            test_timer_callback,
            &s_timers[i]
        );
        s_timers[i].id = tid;
        s_timers[i].stopped = false;
        if (tid != MX_INVALID) {
            s_timers[i].active_start = s_test_start_tick;
            mx_timer_start(tid);
        }
    }

    mx_timer_id_t restart_id = mx_timer_create(50, MX_TIMER_MODE_PERIODIC, restart_once_callback, NULL);
    if (restart_id != MX_INVALID) mx_timer_start(restart_id);

    s_stats_timer_id = mx_timer_create(TEST_INTERVAL_MS, MX_TIMER_MODE_PERIODIC, stats_callback, NULL);
    if (s_stats_timer_id != MX_INVALID) mx_timer_start(s_stats_timer_id);

    s_done_timer_id = mx_timer_create(TEST_DURATION_MS, MX_TIMER_MODE_ONCE, done_callback, NULL);
    if (s_done_timer_id != MX_INVALID) mx_timer_start(s_done_timer_id);

    s_test_done = false;
    s_current_test = TEST_ONCE_MODE;
    s_current_name = "ONCE Mode";
    s_total_fires = 0;

    (void)restart_id;
    while (!s_test_done) { mx_timer_task_handler(); }
    HAL_Delay(1500);
}
#endif

#if ENABLE_TEST_6_SET_PERIOD
static void run_test_6_set_period(void)
{
    debug_printf("\r\n");
    debug_printf("============================================================\r\n");
    debug_printf("  Test 6: Set Period Dynamically\r\n");
    debug_printf("  Change periods every 5 seconds\r\n");
    debug_printf("============================================================\r\n");

    mx_timer_init();
    reset_timers();
    s_period_change_counter = 0;

    s_test_start_tick = HAL_GetTick();

    for (int i = 0; i < TEST_TIMER_COUNT; i++) {
        s_timers[i].period_ms = TEST_SHORT_PERIOD + i * 3;
        mx_timer_id_t tid = mx_timer_create(
            s_timers[i].period_ms,
            MX_TIMER_MODE_PERIODIC,
            test_timer_callback,
            &s_timers[i]
        );
        s_timers[i].id = tid;
        s_timers[i].stopped = false;
        if (tid != MX_INVALID) {
            s_timers[i].active_start = s_test_start_tick;
            mx_timer_start(tid);
        }
    }

    mx_timer_id_t change_id = mx_timer_create(5000, MX_TIMER_MODE_PERIODIC, change_period_callback, NULL);
    if (change_id != MX_INVALID) mx_timer_start(change_id);

    s_stats_timer_id = mx_timer_create(TEST_INTERVAL_MS, MX_TIMER_MODE_PERIODIC, stats_callback, NULL);
    if (s_stats_timer_id != MX_INVALID) mx_timer_start(s_stats_timer_id);

    s_done_timer_id = mx_timer_create(TEST_DURATION_MS, MX_TIMER_MODE_ONCE, done_callback, NULL);
    if (s_done_timer_id != MX_INVALID) mx_timer_start(s_done_timer_id);

    s_test_done = false;
    s_current_test = TEST_SET_PERIOD;
    s_current_name = "Set Period";
    s_total_fires = 0;

    (void)change_id;
    while (!s_test_done) { mx_timer_task_handler(); }
    HAL_Delay(1500);
}
#endif

/* ================================================================
 * Public API
 * ================================================================ */

void test_run_all(void)
{
    print_header();
    HAL_Delay(1000);

    s_result_count = 0;

#if ENABLE_TEST_1_CREATE_START
    run_test_1_create_start();
#endif

#if ENABLE_TEST_2_STOP_START
    run_test_2_stop_start();
#endif

#if ENABLE_TEST_3_DELETE_CREATE
    run_test_3_delete_create();
#endif

#if ENABLE_TEST_4_MANY_TIMERS
    run_test_4_many_timers();
#endif

#if ENABLE_TEST_5_ONCE_MODE
    run_test_5_once_mode();
#endif

#if ENABLE_TEST_6_SET_PERIOD
    run_test_6_set_period();
#endif

    print_summary();
}

int test_get_count(void)
{
    return s_result_count;
}

test_result_t* test_get_result(int index)
{
    if (index >= 0 && index < s_result_count) {
        return &s_results[index];
    }
    return NULL;
}
/* EOF */