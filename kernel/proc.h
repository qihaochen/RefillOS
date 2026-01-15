struct context
{
    uint64 ra;
    uint64 sp;

    // callee-saved
    uint64 s0;
    uint64 s1;
    uint64 s2;
    uint64 s3;
    uint64 s4;
    uint64 s5;
    uint64 s6;
    uint64 s7;
    uint64 s8;
    uint64 fp;
};

struct cpu
{
    struct proc *proc;      // The process running on this cpu, or null.
    struct context context; // swtch() here to enter scheduler().
    int noff;               // Depth of push_off() nesting.
    int intena;             // Were interrupts enabled before push_off()?
};

extern struct cpu cpus[NCPU];

struct trapframe
{
    /*   0 */ uint64 ra;
    /*   8 */ uint64 tp;
    /*  16 */ uint64 sp;
    /*  24 */ uint64 a0;
    /*  32 */ uint64 a1;
    /*  40 */ uint64 a2;
    /*  48 */ uint64 a3;
    /*  56 */ uint64 a4;
    /*  64 */ uint64 a5;
    /*  72 */ uint64 a6;
    /*  80 */ uint64 a7;
    /*  88 */ uint64 t0;
    /*  96 */ uint64 t1;
    /* 104 */ uint64 t2;
    /* 112 */ uint64 t3;
    /* 120 */ uint64 t4;
    /* 128 */ uint64 t5;
    /* 136 */ uint64 t6;
    /* 144 */ uint64 t7;
    /* 152 */ uint64 t8;
    /* 160 */ uint64 r21;
    /* 168 */ uint64 fp;
    /* 176 */ uint64 s0;
    /* 184 */ uint64 s1;
    /* 192 */ uint64 s2;
    /* 200 */ uint64 s3;
    /* 208 */ uint64 s4;
    /* 216 */ uint64 s5;
    /* 224 */ uint64 s6;
    /* 232 */ uint64 s7;
    /* 240 */ uint64 s8;
    /* 248 */ uint64 kernel_sp;     // top of process's kernel stack
    /* 256 */ uint64 kernel_trap;   // usertrap()
    /* 264 */ uint64 era;           // saved user program counter
    /* 272 */ uint64 kernel_hartid; // saved kernel tp
    /* 280 */ uint64 kernel_pgdl;   // saved kernel pagetable
};

enum procstate
{
    UNUSED,
    USED,
    SLEEPING,
    RUNNABLE,
    RUNNING,
    ZOMBIE
};

struct proc
{
    struct spinlock lock;

    // p->lock must be held when using these:
    enum procstate state; // Process state
    void *chan;           // If non-zero, sleeping on chan
    int killed;           // If non-zero, have been killed
    int xstate;           // Exit status to be returned to parent's wait
    int pid;              // Process ID

    // wait_lock must be held when using this:
    struct proc *parent; // Parent process

    // these are private to the process, so p->lock need not be held.
    uint64 kstack;               // Virtual address of kernel stack
    uint64 sz;                   // Size of process memory (bytes)
    pagetable_t pagetable;       // User page table
    struct trapframe *trapframe; // data page for trampoline.S
    struct context context;      // swtch() here to run process
    struct file *ofile[NOFILE];  // Open files
    struct inode *cwd;           // Current directory
    char name[16];               // Process name (debugging)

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
};