#ifndef GEM_TEST_H
#define GEM_TEST_H

#include <stdio.h>
#include <string.h>

//三个模块的测试入口，分别由 test_board.c / test_match.c / test_controller.c 实现
void run_board_tests(void);
void run_match_tests(void);
void run_controller_tests(void);

//断言计数，定义在 test_main.c
extern int g_testTotal;
extern int g_testPassed;
extern int g_testFailed;

//通用断言：条件为真就算过
#define TEST_ASSERT(cond) do { \
	g_testTotal++; \
	if (cond) { \
		g_testPassed++; \
	} \
	else { \
		g_testFailed++; \
		printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
	} \
} while (0)

//整数相等断言：失败时打印期望值和实际值
#define TEST_ASSERT_EQ(expected, actual) do { \
	long long testExp = (long long)(expected); \
	long long testAct = (long long)(actual); \
	g_testTotal++; \
	if (testExp == testAct) { \
		g_testPassed++; \
	} \
	else { \
		g_testFailed++; \
		printf("  FAIL %s:%d: %s == %s (expected %lld, actual %lld)\n", __FILE__, __LINE__, #expected, #actual, testExp, testAct); \
	} \
} while (0)

//字符串相等断言：空指针也算失败
#define TEST_ASSERT_STR_EQ(expected, actual) do { \
	const char* testExp = (expected); \
	const char* testAct = (actual); \
	g_testTotal++; \
	if (testExp && testAct && strcmp(testExp, testAct) == 0) { \
		g_testPassed++; \
	} \
	else { \
		g_testFailed++; \
		printf("  FAIL %s:%d: %s == %s (expected \"%s\", actual \"%s\")\n", __FILE__, __LINE__, #expected, #actual, testExp ? testExp : "(null)", testAct ? testAct : "(null)"); \
	} \
} while (0)

#endif
