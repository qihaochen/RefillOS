#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "loongarch.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"

struct cpu cpus[NCPU];

struct proc proc[NPROC];

struct proc *initproc;

int nextpid = 1;
struct spinlock pid_lock;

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

extern void forkret(void);
static void freeproc(struct proc *p);

// MLFQ相关函数声明
void mlfq_enqueue(struct proc *p);
void mlfq_dequeue(struct proc *p);
struct proc *mlfq_pick_next(void);
void mlfq_tick(void);
void mlfq_promote(struct proc *p);

// helps ensure that wakeups of wait()ing
// parents are not lost. helps obey the
// memory model when using p->parent.
// must be acquired before any p->lock.
struct spinlock wait_lock;

// Allocate a page for each process's kernel stack.
// Map it high in memory, followed by an invalid
// guard page.
void proc_mapstacks(pagetable_t kpgtbl)
{
    struct proc *p;

    for (p = proc; p < &proc[NPROC]; p++)
    {
        char *pa = kalloc();
        if (pa == 0)
            panic("kalloc");
        uint64 va = KSTACK((int)(p - proc));
        if (mappages(kpgtbl, va, PGSIZE, (uint64)pa, PTE_NX | PTE_P | PTE_W | PTE_MAT | PTE_D) != 0)
            panic("kvmmap");
    }
}

// initialize the proc table at boot time.
void procinit(void)
{
    struct proc *p;

    initlock(&pid_lock, "nextpid");
    initlock(&wait_lock, "wait_lock");
    initlock(&mlfq_lock, "mlfq_lock"); // 初始化MLFQ锁

    // 初始化MLFQ队列为空
    for (int i = 0; i < MLFQ_LEVELS; i++)
    {
        mlfq_queues[i] = 0;
    }

    for (p = proc; p < &proc[NPROC]; p++)
    {
        initlock(&p->lock, "proc");
        p->state = UNUSED;
        p->kstack = KSTACK((int)(p - proc));
        // 初始化MLFQ相关字段
        p->mlfq_level = 0;
        p->mlfq_ticks = 0;
        p->mlfq_wait_time = 0;
        p->next_in_queue = 0;
        p->time_slice_expired = 0;
    }
}

// Must be called with interrupts disabled,
// to prevent race with process being moved
// to a different CPU.
int cpuid()
{
    int id = r_tp();
    return id;
}

// Return this CPU's cpu struct.
// Interrupts must be disabled.
struct cpu *
mycpu(void)
{
    int id = cpuid();
    struct cpu *c = &cpus[id];
    return c;
}

// Return the current struct proc *, or zero if none.
struct proc *
myproc(void)
{
    push_off();
    struct cpu *c = mycpu();
    struct proc *p = c->proc;
    pop_off();
    return p;
}

int allocpid()
{
    int pid;

    acquire(&pid_lock);
    pid = nextpid;
    nextpid = nextpid + 1;
    release(&pid_lock);

    return pid;
}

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

// Look in the process table for an UNUSED proc.
// If found, initialize state required to run in the kernel,
// and return with p->lock held.
// If there are no free procs, or a memory allocation fails, return 0.
static struct proc *
allocproc(void)
{
    struct proc *p;

    for (p = proc; p < &proc[NPROC]; p++)
    {
        acquire(&p->lock);
        if (p->state == UNUSED)
        {
            goto found;
        }
        else
        {
            release(&p->lock);
        }
    }
    return 0;

found:
    p->pid = allocpid();
    p->state = USED;

    // 初始化MLFQ调度字段
    p->mlfq_level = 0; // 初始在最高优先级队列
    p->mlfq_ticks = 0;
    p->mlfq_wait_time = 0;
    p->next_in_queue = 0;
    p->time_slice_expired = 0;

    // Allocate a trapframe page.
    if ((p->trapframe = (struct trapframe *)kalloc()) == 0)
    {
        freeproc(p);
        release(&p->lock);
        return 0;
    }

    // An empty user page table.
    p->pagetable = proc_pagetable(p);
    if (p->pagetable == 0)
    {
        freeproc(p);
        release(&p->lock);
        return 0;
    }

    // Set up new context to start executing at forkret,
    // which returns to user space.
    memset(&p->context, 0, sizeof(p->context));
    p->context.ra = (uint64)forkret;
    p->context.sp = p->kstack + PGSIZE;

    return p;
}

// free a proc structure and the data hanging from it,
// including user pages.
// p->lock must be held.
static void
freeproc(struct proc *p)
{
    // 从MLFQ队列中移除
    mlfq_dequeue(p);

    if (p->trapframe)
        kfree((void *)p->trapframe);
    p->trapframe = 0;
    if (p->pagetable)
        proc_freepagetable(p->pagetable, p->sz);
    p->pagetable = 0;
    p->sz = 0;
    p->pid = 0;
    p->parent = 0;
    p->name[0] = 0;
    p->chan = 0;
    p->killed = 0;
    p->xstate = 0;
    p->state = UNUSED;

    // 重置MLFQ字段
    p->mlfq_level = 0;
    p->mlfq_ticks = 0;
    p->mlfq_wait_time = 0;
    p->next_in_queue = 0;
    p->time_slice_expired = 0;
}

// Create a user page table for a given process,
// with no user memory, but with kstack pages.

pagetable_t
proc_pagetable(struct proc *p)
{
    pagetable_t pagetable;

    // An empty page table.
    pagetable = uvmcreate();
    if (pagetable == 0)
        return 0;

    // map the trapframe beneath 2 pages of KSTACK, for uservec.S.
    if (mappages(pagetable, TRAPFRAME, PGSIZE,
                 (uint64)(p->trapframe), PTE_NX | PTE_P | PTE_W | PTE_MAT | PTE_D) < 0)
    {
        uvmfree(pagetable, 0);
        return 0;
    }

    return pagetable;
}

// Free a process's page table, and free the
// physical memory it refers to.
void proc_freepagetable(pagetable_t pagetable, uint64 sz)
{
    uvmunmap(pagetable, TRAPFRAME, 1, 0);
    uvmfree(pagetable, sz);
}

// a user program that calls exec("/init")
// od -t xC initcode
uchar initcode[] = {
    0x04,
    0x00,
    0x00,
    0x1c,
    0x84,
    0x00,
    0xc1,
    0x28,
    0x05,
    0x00,
    0x00,
    0x1c,
    0xa5,
    0x00,
    0xc1,
    0x28,
    0x0b,
    0x1c,
    0x80,
    0x03,
    0x00,
    0x00,
    0x2b,
    0x00,
    0x0b,
    0x08,
    0x80,
    0x03,
    0x00,
    0x00,
    0x2b,
    0x00,
    0xff,
    0xfb,
    0xff,
    0x57,
    0x2f,
    0x69,
    0x6e,
    0x69,
    0x74,
    0x00,
    0x00,
    0x00,
    0x24,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x24,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x2c,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
    0x00,
};

// Set up first user process.
void userinit(void)
{
    struct proc *p;

    p = allocproc();
    initproc = p;

    // allocate one user page and copy init's instructions
    // and data into it.
    uvminit(p->pagetable, initcode, sizeof(initcode));
    p->sz = PGSIZE;

    // prepare for the very first "return" from kernel to user.
    p->trapframe->era = 0;     // user program counter
    p->trapframe->sp = PGSIZE; // user stack pointer

    safestrcpy(p->name, "initcode", sizeof(p->name));
    p->cwd = namei("/");

    p->state = RUNNABLE;
    // 添加到MLFQ队列
    mlfq_enqueue(p);

    release(&p->lock);
}

// Grow or shrink user memory by n bytes.
// Return 0 on success, -1 on failure.
int growproc(int n)
{
    uint sz;
    struct proc *p = myproc();

    sz = p->sz;
    if (n > 0)
    {
        if (sz + n >= MAXVA - PGSIZE)
            return -1; // trampoline
        if ((sz = uvmalloc(p->pagetable, sz, sz + n)) == 0)
        {
            return -1;
        }
    }
    else if (n < 0)
    {
        sz = uvmdealloc(p->pagetable, sz, sz + n);
    }
    p->sz = sz;
    return 0;
}

// Create a new process, copying the parent.
// Sets up child kernel stack to return as if from fork() system call.
int fork(void)
{
    int i, pid;
    struct proc *np;
    struct proc *p = myproc();

    // Allocate process.
    if ((np = allocproc()) == 0)
    {
        return -1;
    }

    // Copy user memory from parent to child.
    if (uvmcopy(p->pagetable, np->pagetable, p->sz) < 0)
    {
        freeproc(np);
        release(&np->lock);
        return -1;
    }
    np->sz = p->sz;

    // copy saved user registers.
    *(np->trapframe) = *(p->trapframe);

    // Cause fork to return 0 in the child.
    np->trapframe->a0 = 0;

    // increment reference counts on open file descriptors.
    for (i = 0; i < NOFILE; i++)
        if (p->ofile[i])
            np->ofile[i] = filedup(p->ofile[i]);
    np->cwd = idup(p->cwd);

    safestrcpy(np->name, p->name, sizeof(p->name));

    pid = np->pid;

    release(&np->lock);

    acquire(&wait_lock);
    np->parent = p;
    release(&wait_lock);

    acquire(&np->lock);
    np->state = RUNNABLE;
    // 添加到MLFQ队列
    mlfq_enqueue(np);
    release(&np->lock);

    return pid;
}

// Pass p's abandoned children to init.
// Caller must hold wait_lock.
void reparent(struct proc *p)
{
    struct proc *pp;

    for (pp = proc; pp < &proc[NPROC]; pp++)
    {
        if (pp->parent == p)
        {
            pp->parent = initproc;
            wakeup(initproc);
        }
    }
}

// Exit the current process.  Does not return.
// An exited process remains in the zombie state
// until its parent calls wait().
void exit(int status)
{
    struct proc *p = myproc();

    if (p == initproc)
        panic("init exiting");

    // Close all open files.
    for (int fd = 0; fd < NOFILE; fd++)
    {
        if (p->ofile[fd])
        {
            struct file *f = p->ofile[fd];
            fileclose(f);
            p->ofile[fd] = 0;
        }
    }

    begin_op();
    iput(p->cwd);
    end_op();
    p->cwd = 0;

    acquire(&wait_lock);

    // Give any children to init.
    reparent(p);

    // Parent might be sleeping in wait().
    wakeup(p->parent);

    acquire(&p->lock);

    p->xstate = status;
    p->state = ZOMBIE;

    release(&wait_lock);

    // Jump into the scheduler, never to return.
    sched();
    panic("zombie exit");
}

// Wait for a child process to exit and return its pid.
// Return -1 if this process has no children.
int wait(uint64 addr)
{
    struct proc *np;
    int havekids, pid;
    struct proc *p = myproc();

    acquire(&wait_lock);

    for (;;)
    {
        // Scan through table looking for exited children.
        havekids = 0;
        for (np = proc; np < &proc[NPROC]; np++)
        {
            if (np->parent == p)
            {
                // make sure the child isn't still in exit() or swtch().
                acquire(&np->lock);

                havekids = 1;
                if (np->state == ZOMBIE)
                {
                    // Found one.
                    pid = np->pid;
                    if (addr != 0 && copyout(p->pagetable, addr, (char *)&np->xstate,
                                             sizeof(np->xstate)) < 0)
                    {
                        release(&np->lock);
                        release(&wait_lock);
                        return -1;
                    }
                    freeproc(np);
                    release(&np->lock);
                    release(&wait_lock);
                    return pid;
                }
                release(&np->lock);
            }
        }

        // No point waiting if we don't have any children.
        if (!havekids || p->killed)
        {
            release(&wait_lock);
            return -1;
        }

        // Wait for a child to exit.
        sleep(p, &wait_lock); // DOC: wait-sleep
    }
}

// Per-CPU process scheduler.
// Each CPU calls scheduler() after setting itself up.
// Scheduler never returns.  It loops, doing:
//  - choose a process to run.
//  - swtch to start running that process.
//  - eventually that process transfers control
//    via swtch back to the scheduler.
void scheduler(void)
{
    struct proc *p;
    struct cpu *c = mycpu();

    c->proc = 0;
    for (;;)
    {
        // Avoid deadlock by ensuring that devices can interrupt.
        intr_on();

        // MLFQ: 使用MLFQ算法选择下一个进程
        p = mlfq_pick_next();

        if (p != 0)
        {
            acquire(&p->lock);
            if (p->state == RUNNABLE)
            {
                // Switch to chosen process.  It is the process's job
                // to release its lock and then reacquire it
                // before jumping back to us.
                p->state = RUNNING;
                c->proc = p;
                swtch(&c->context, &p->context);

                // Process is done running for now.
                // It should have changed its p->state before coming back.
                c->proc = 0;

                // 现在进程已经切换回来了，我们需要获取锁来修改其状态
                // 注意：此时锁可能已经被释放了，需要重新获取

                // 先释放当前可能持有的锁（如果有的话）
                release(&p->lock);

                // 重新获取锁以更新进程状态
                acquire(&p->lock);

                // MLFQ: 检查时间片是否用完，决定是否降级
                if (p->time_slice_expired && p->state == RUNNABLE)
                {
                    // 降级到下一队列（除非已经在最低优先级）
                    if (p->mlfq_level < MLFQ_LEVELS - 1)
                    {
                        p->mlfq_level++;
                    }
                    p->time_slice_expired = 0;
                }

                // 如果进程仍然是RUNNABLE，重新入队
                if (p->state == RUNNABLE)
                {
                    mlfq_enqueue(p);
                }

                release(&p->lock);
            }
            else
            {
                // 如果进程不再是RUNNABLE，但我们在MLFQ队列中选择了它
                // 需要将它重新放回队列（因为mlfq_pick_next已经将它移除了）
                if (p->state == RUNNABLE)
                {
                    mlfq_enqueue(p);
                }
                release(&p->lock);
            }
        }
    }
}

// Switch to scheduler.  Must hold only p->lock
// and have changed proc->state. Saves and restores
// intena because intena is a property of this
// kernel thread, not this CPU. It should
// be proc->intena and proc->noff, but that would
// break in the few places where a lock is held but
// there's no process.
void sched(void)
{
    int intena;
    struct proc *p = myproc();

    if (!holding(&p->lock))
        panic("sched p->lock");
    if (mycpu()->noff != 1)
        panic("sched locks");
    if (p->state == RUNNING)
        panic("sched running");
    if (intr_get())
        panic("sched interruptible");

    intena = mycpu()->intena;
    swtch(&p->context, &mycpu()->context);
    mycpu()->intena = intena;
}

// Give up the CPU for one scheduling round.
void yield(void)
{
    struct proc *p = myproc();
    acquire(&p->lock);
    if (p->state == RUNNING)
    {
        p->state = RUNNABLE;
        // MLFQ: 重新入队而不是直接变为RUNNABLE
        mlfq_enqueue(p);
        sched();
    }
    release(&p->lock);
}

// A fork child's very first scheduling by scheduler()
// will swtch to forkret.

void forkret(void)
{
    static int first = 1;

    // Still holding p->lock from scheduler.
    release(&myproc()->lock);

    if (first)
    {
        // File system initialization must be run in the context of a
        // regular process (e.g., because it calls sleep), and thus cannot
        // be run from main().
        first = 0;
        fsinit(ROOTDEV);
    }

    usertrapret();
}

// Atomically release lock and sleep on chan.
// Reacquires lock when awakened.
void sleep(void *chan, struct spinlock *lk)
{
    struct proc *p = myproc();

    // Must acquire p->lock in order to
    // change p->state and then call sched.
    // Once we hold p->lock, we can be
    // guaranteed that we won't miss any wakeup
    // (wakeup locks p->lock),
    // so it's okay to release lk.

    acquire(&p->lock); // DOC: sleeplock1
    release(lk);

    // Go to sleep.
    p->chan = chan;
    p->state = SLEEPING;

    // MLFQ: 从队列中移除睡眠进程
    mlfq_dequeue(p);

    sched();

    // Tidy up.
    p->chan = 0;

    // Reacquire original lock.
    release(&p->lock);
    acquire(lk);
}

// Wake up all processes sleeping on chan.
// Must be called without any p->lock.
void wakeup(void *chan)
{
    struct proc *p;

    for (p = proc; p < &proc[NPROC]; p++)
    {
        if (p != myproc())
        {
            acquire(&p->lock);
            if (p->state == SLEEPING && p->chan == chan)
            {
                p->state = RUNNABLE;
                // MLFQ: 唤醒后重新入队，并根据I/O行为提升优先级
                if (p->mlfq_level > 0)
                {
                    // 对于I/O密集型进程，适当提升优先级
                    p->mlfq_level--;
                }
                mlfq_enqueue(p);
            }
            release(&p->lock);
        }
    }
}

// Kill the process with the given pid.
// The victim won't exit until it tries to return
// to user space (see usertrap() in trap.c).
int kill(int pid)
{
    struct proc *p;

    for (p = proc; p < &proc[NPROC]; p++)
    {
        acquire(&p->lock);
        if (p->pid == pid)
        {
            p->killed = 1;
            if (p->state == SLEEPING)
            {
                // Wake process from sleep().
                p->state = RUNNABLE;
                // MLFQ: 从队列中移除然后重新入队
                mlfq_dequeue(p);
                mlfq_enqueue(p);
            }
            release(&p->lock);
            return 0;
        }
        release(&p->lock);
    }
    return -1;
}

// Copy to either a user address, or kernel address,
// depending on usr_dst.
// Returns 0 on success, -1 on error.
int either_copyout(int user_dst, uint64 dst, void *src, uint64 len) // todo
{
    struct proc *p = myproc();
    if (user_dst)
    {
        return copyout(p->pagetable, dst, src, len);
    }
    else
    {
        memmove((char *)dst, src, len);
        return 0;
    }
}

// Copy from either a user address, or kernel address,
// depending on usr_src.
// Returns 0 on success, -1 on error.
int either_copyin(void *dst, int user_src, uint64 src, uint64 len) // todo
{
    struct proc *p = myproc();
    if (user_src)
    {
        return copyin(p->pagetable, dst, src, len);
    }
    else
    {
        memmove(dst, (char *)src, len);
        return 0;
    }
}

// Print a process listing to console.  For debugging.
// Runs when user types ^P on console.
// No lock to avoid wedging a stuck machine further.
void procdump(void)
{
    static char *states[] = {
        [UNUSED] "unused",
        [SLEEPING] "sleep ",
        [RUNNABLE] "runble",
        [RUNNING] "run   ",
        [ZOMBIE] "zombie"};
    struct proc *p;
    char *state;

    printf("\n");
    for (p = proc; p < &proc[NPROC]; p++)
    {
        if (p->state == UNUSED)
            continue;
        if (p->state >= 0 && p->state < NELEM(states) && states[p->state])
            state = states[p->state];
        else
            state = "???";
        printf("%d %s %s (MLFQ: level=%d, ticks=%d, wait=%d)",
               p->pid, state, p->name, p->mlfq_level, p->mlfq_ticks, p->mlfq_wait_time);
        printf("\n");
    }
}