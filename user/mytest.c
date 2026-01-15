#include "kernel/types.h"
#include "user/user.h"

/*
 * 测试通过时应输出：
 * "Before alloc,heap pos: [num]"
 * "After alloc,heap pos: [num+64]"
 * "Alloc again,heap pos: [num+128]"
 * 
 * Linux 中brk(0)只返回0，此处与Linux表现不同，应特殊说明。
 */
void test_brk(){
    TEST_START(__func__);
    intptr_t cur_pos, alloc_pos, alloc_pos_1;

    cur_pos = brk(0);
    printf("Before alloc,heap pos: %d\n", cur_pos);
    brk(cur_pos + 64);
    alloc_pos = brk(0);
    printf("After alloc,heap pos: %d\n",alloc_pos);
    brk(alloc_pos + 64);
    alloc_pos_1 = brk(0);
    printf("Alloc again,heap pos: %d\n",alloc_pos_1);
    TEST_END(__func__);
}


static char buffer[30];
void test_chdir(void){
    TEST_START(__func__);
    mkdir("test_chdir", 0666);
    int ret = chdir("test_chdir");
    printf("chdir ret: %d\n", ret);
    assert(ret == 0);
    getcwd(buffer, 30);
    printf("  current working dir : %s\n", buffer);
    TEST_END(__func__);
}


size_t stack[1024] = {0};
static int child_pid;

static int child_func(void){
    printf("  Child says successfully!\n");
    return 0;
}

void test_clone(void){
    TEST_START(__func__);
    int wstatus;
    child_pid = clone(child_func, NULL, stack, 1024, SIGCHLD);
    assert(child_pid != -1);
    if (child_pid == 0){
	exit(0);
    }else{
	if(wait(&wstatus) == child_pid)
	    printf("clone process successfully.\npid:%d\n", child_pid);
	else
	    printf("clone process error.\n");
    }

    TEST_END(__func__);
}


/*
 * 测试成功则输出：
 * "  close success."
 * 测试失败则输出：
 * "  close error."
 */

void test_close(void) {
    TEST_START(__func__);
    int fd = open("test_close.txt", O_CREATE | O_RDWR);
    //assert(fd > 0);
    const char *str = "  close error.\n";
    int str_len = strlen(str);
    //assert(write(fd, str, str_len) == str_len);
    write(fd, str, str_len);
    int rt = close(fd);	
    assert(rt == 0);
    printf("  close %d success.\n", fd);
	
    TEST_END(__func__);
}


/*
 * 测试通过时应输出：
 * "  new fd is 3."
 */

void test_dup(){
	TEST_START(__func__);
	int fd = dup(STDOUT);
	assert(fd >=0);
	printf("  new fd is %d.\n", fd);
	TEST_END(__func__);
}


int main(void) {
    test_brk();
    test_chdir();
    test_clone();
    test_close();
    test_dup();
    exit(0);
}

