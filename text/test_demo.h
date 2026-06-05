/**
 * @file test_demo.h
 * @brief MX_TIMER Library Test Demo
 * @brief 测试代码头文件
 */
#ifndef TEST_DEMO_H
#define TEST_DEMO_H

#include <stdint.h>
#include <stdbool.h>

/* Test configuration */
#define TEST_TIMER_COUNT     30
#define TEST_SHORT_PERIOD    10
#define TEST_LONG_PERIOD      100
#define TEST_INTERVAL_MS     5000
#define TEST_DURATION_MS     30000

/* Enable individual tests (1 = enable, 0 = disable) */
#define ENABLE_TEST_1_CREATE_START   1
#define ENABLE_TEST_2_STOP_START     1
#define ENABLE_TEST_3_DELETE_CREATE   1
#define ENABLE_TEST_4_MANY_TIMERS    1
#define ENABLE_TEST_5_ONCE_MODE      1
#define ENABLE_TEST_6_SET_PERIOD      1

/* Threshold for pass/fail (baseline tests only) */
#define THRESHOLD_EXCELLENT  0.1f   /* < 0.1% drift */
#define THRESHOLD_PASS        1.0f   /* < 1% drift */

/* Stress test thresholds */
#define MIN_FIRE_RATE        0.5f   /* at least 50% of theoretical max fires */

typedef enum {
    TEST_NONE = 0,
    TEST_CREATE_START,     /* baseline: measures accuracy */
    TEST_STOP_START,      /* stress: stop/start operations */
    TEST_DELETE_CREATE,   /* stress: rapid delete/create */
    TEST_PAUSE_RESUME,     /* stress: pause/resume operations */
    TEST_SET_PERIOD,       /* stress: dynamic period changes */
    TEST_MANY_TIMERS,      /* stress: 100+ timers */
    TEST_ONCE_MODE,        /* stress: one-shot auto-restart */
    TEST_CONCURRENT,      /* stress: concurrent operations */
    TEST_ALL
} test_type_t;

typedef struct {
    const char *name;
    test_type_t type;
    bool passed;
    float drift_pct;
    float fire_rate;
    const char *remark;
} test_result_t;

/**
 * @brief Run all mx_timlib tests
 * @note Call this from main() after mx_timer_init()
 */
void test_run_all(void);

/**
 * @brief Get test count
 */
int test_get_count(void);

/**
 * @brief Get test result by index
 */
test_result_t* test_get_result(int index);

#endif /* TEST_DEMO_H */
/* EOF */