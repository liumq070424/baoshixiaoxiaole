#include "Test.h"

int g_testTotal = 0;	//断言总数
int g_testPassed = 0;	//通过数
int g_testFailed = 0;	//失败数

int main(void) {
	run_board_tests();
	run_match_tests();
	run_controller_tests();
	printf("total=%d passed=%d failed=%d\n", g_testTotal, g_testPassed, g_testFailed);
	return g_testFailed == 0 ? 0 : 1;
}
