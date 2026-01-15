# Chapter 2 进程调度

## 2.1 MLFQ算法

MLFQ（多级反馈队列）算法是一种通过维护多个不同优先级的就绪队列来优化调度性能的算法，新进程首先进入最高优先级队列并执行一个较短的时间片，若在此时间内未能完成则被移入下一级低优先级队列并获得更长的时间片，以此类推；同时，系统会周期性地将所有进程重新提升至最高优先级队列，以防止低优先级进程长期饥饿，从而在兼顾短任务快速响应的同时，也让长任务能获得足够的执行时间。

## 2.2 进程控制块、调度核等对MLFQ的适配

本章节在上一章节的基础上，主要修改了proc.h、proc.c和trap.c文件，对原有进程控制块和调度函数的底层结构逻辑进行了对MLFQ的适配。

在proc.h定义的进程控制块struct proc中添加如下MLFQ所需字段：

```C
// MLFQ Scheduling Fields
int mlfq_level;             // Current MLFQ queue level (0 highest)
int mlfq_ticks;             // Ticks used in current time slice
int mlfq_wait_time;         // Waiting time for aging mechanism
struct proc *next_in_queue; // Next process in MLFQ queue (linked list)
int time_slice_expired;     // Flag: time slice expired (需要添加)

// 其他可能存在的字段（根据系统需要）
uint64 created_time;  // Process creation time (可选)
uint64 total_runtime; // Total runtime for accounting (可选)

// 用于系统调用的字段
int mask; // Signal mask (如果系统支持信号)

// 性能统计字段（可选）
uint64 start_time; // When process started running
uint64 cpu_time;   // Total CPU time used
```

在proc.c中添加如下MLFQ的变量、声明：

```C
// MLFQ队列定义
#define MLFQ_LEVELS 5
#define TIME_SLICE_0 10 // 最高优先级队列时间片
#define TIME_SLICE_1 20
#define TIME_SLICE_2 40
#define TIME_SLICE_3 80
#define TIME_SLICE_4 160     // 最低优先级队列时间片
#define AGING_THRESHOLD 1000 // 老化阈值

struct proc *mlfq_queues[MLFQ_LEVELS]; // MLFQ队列数组
struct spinlock mlfq_lock;             // MLFQ队列锁

// MLFQ相关函数声明
void mlfq_enqueue(struct proc *p);
void mlfq_dequeue(struct proc *p);
struct proc *mlfq_pick_next(void);
void mlfq_tick(void);
void mlfq_promote(struct proc *p);
```

最后在trap.c的时钟中断处理函数中添加MLFQ的时钟中断触发时的处理：

```C
if (which_dev == 2) //判断时钟中断
{
    mlfq_tick(); //添加MLFQ算法在时钟中断触发时的动作
    yield();
}
```

## 2.3 MLFQ的代码实现

将进程添加到相应队列:

```C
// MLFQ: 将进程添加到相应队列
void mlfq_enqueue(struct proc *p)
{
    acquire(&mlfq_lock);

    // 将进程添加到对应队列的尾部
    struct proc *prev = 0;
    struct proc *curr = mlfq_queues[p->mlfq_level];

    if (curr == 0)
    {
        // 队列为空
        mlfq_queues[p->mlfq_level] = p;
    }
    else
    {
        // 找到队列尾部
        while (curr != 0)
        {
            prev = curr;
            curr = curr->next_in_queue;
        }
        prev->next_in_queue = p;
    }
    p->next_in_queue = 0;

    // 重置时间片计数
    p->mlfq_ticks = 0;
    p->time_slice_expired = 0;

    release(&mlfq_lock);
}
```

从队列中移除进程:

```C
// MLFQ: 从队列中移除进程
void mlfq_dequeue(struct proc *p)
{
    acquire(&mlfq_lock);

    int level = p->mlfq_level;
    struct proc *prev = 0;
    struct proc *curr = mlfq_queues[level];

    // 遍历队列找到并移除进程
    while (curr != 0 && curr != p)
    {
        prev = curr;
        curr = curr->next_in_queue;
    }

    if (curr == p)
    {
        if (prev == 0)
        {
            // 进程在队列头部
            mlfq_queues[level] = p->next_in_queue;
        }
        else
        {
            prev->next_in_queue = p->next_in_queue;
        }
        p->next_in_queue = 0;
    }

    release(&mlfq_lock);
}
```

选择下一个要运行的进程：

```C
// MLFQ: 选择下一个要运行的进程
struct proc *
mlfq_pick_next(void)
{
    acquire(&mlfq_lock);

    struct proc *p = 0;

    // 从最高优先级队列开始查找
    for (int i = 0; i < MLFQ_LEVELS; i++)
    {
        if (mlfq_queues[i] != 0)
        {
            p = mlfq_queues[i];
            // 从队列头部移除
            mlfq_queues[i] = p->next_in_queue;
            p->next_in_queue = 0;
            break;
        }
    }

    release(&mlfq_lock);
    return p;
}
```

时钟中断处理：

```C
// MLFQ: 时钟中断处理
void mlfq_tick(void)
{
    struct proc *p = myproc();

    if (p && p->state == RUNNING)
    {
        acquire(&p->lock);
        p->mlfq_ticks++;

        // 获取当前队列的时间片
        int time_slice;
        switch (p->mlfq_level)
        {
        case 0:
            time_slice = TIME_SLICE_0;
            break;
        case 1:
            time_slice = TIME_SLICE_1;
            break;
        case 2:
            time_slice = TIME_SLICE_2;
            break;
        case 3:
            time_slice = TIME_SLICE_3;
            break;
        case 4:
            time_slice = TIME_SLICE_4;
            break;
        default:
            time_slice = TIME_SLICE_4;
        }

        // 检查时间片是否用完
        if (p->mlfq_ticks >= time_slice)
        {
            p->time_slice_expired = 1;
        }

        release(&p->lock);
    }

    // 老化机制：增加所有就绪进程的等待时间
    acquire(&mlfq_lock);
    for (int i = 0; i < MLFQ_LEVELS; i++)
    {
        struct proc *curr = mlfq_queues[i];
        while (curr != 0)
        {
            acquire(&curr->lock);
            if (curr->state == RUNNABLE)
            {
                curr->mlfq_wait_time++;
                // 如果等待时间过长，提升优先级
                if (curr->mlfq_wait_time > AGING_THRESHOLD && curr->mlfq_level > 0)
                {
                    release(&curr->lock);
                    mlfq_dequeue(curr);
                    acquire(&curr->lock);
                    curr->mlfq_level--;
                    curr->mlfq_wait_time = 0;
                    release(&curr->lock);
                    mlfq_enqueue(curr);
                    // curr已被重新入队，需要重新获取队列指针
                    curr = mlfq_queues[i];
                    continue;
                }
            }
            release(&curr->lock);
            if (curr != 0)
            {
                curr = curr->next_in_queue;
            }
        }
    }
    release(&mlfq_lock);
}
```

提升进程优先级（用于I/O完成等情况）：

```C
// MLFQ: 提升进程优先级（用于I/O完成等情况）
void mlfq_promote(struct proc *p)
{
    acquire(&p->lock);
    if (p->mlfq_level > 0)
    {
        mlfq_dequeue(p);
        p->mlfq_level--;
        p->mlfq_wait_time = 0;
        mlfq_enqueue(p);
    }
    release(&p->lock);
}
```

