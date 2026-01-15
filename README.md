# Chapter1 内存管理

## 1.1 Sv48页表
Sv48为一种常见的虚拟地址格式，分为四级页表，每级页表项编码为9位，页大小为2^12B = 4KB，也就是页内偏移占12位，一共48位。LoongArch架构的虚拟地址遍历格式设置在pwcl和pwch寄存器中，如图所示：

![输入图片说明](imgs/1-1.png)

![输入图片说明](imgs/1-2.png)

```C
w_csr_pwcl((PTEWIDTH << 30)|(DIR2WIDTH << 25)|(DIR2BASE << 20)|
                (DIR1WIDTH << 15)|(DIR1BASE << 10)|
                (PTWIDTH << 5)|(PTBASE << 0));
w_csr_pwch((DIR4WIDTH << 18)|(DIR3WIDTH << 6)|(DIR3BASE << 0));
```

## 1.2 Buddy System简介

Buddy System算法是一种用于动态内存管理的分配算法，其核心思想是将可用内存划分为一系列大小为2的幂次方的块；当程序申请内存时，系统会分配一个不小于申请大小的最小块，如果该尺寸的块已用完，则将一个较大的块对半分裂为两个相等的“伙伴”块以供分配，并在后续释放内存时检查相邻的“伙伴”块是否空闲，若是则立即合并它们以组成更大的空闲块，从而有效减少内存碎片并提升分配与回收的效率。

## 1.3 伙伴系统的代码实现

对kalloc.c进行修改，buddy system所需的数据结构定义如下：

```C
// Buddy system constants
// 内核设计的内存BASE--STOP为128MB
#define MAX_ORDER       15      // Maximum order (2^15 pages = 128MB)
#define BUDDY_FREE      (1 << 0)
#define BUDDY_SPLIT     (1 << 1)

// Buddy block header (stored at beginning of each block)
struct buddy_block {
    uint8 order;        // Size of this block: 2^order pages
    uint8 flags;        // Block flags
};

struct buddy {
    struct spinlock lock;
    
    // Free lists for each order (0 to MAX_ORDER-1)
    struct buddy_block *free_lists[MAX_ORDER];
    
    // Memory statistics
    uint64 total_pages;
    uint64 free_pages;
    
    // Buddy metadata
    uint8 *page_map;           // Map to track page usage (one byte per page)
    struct buddy_block *first_block; // Pointer to first buddy block
};

struct buddy kmem;
```

核心就是通过order，在对数复杂度内进行内存的高效分配、释放。

buddy system的初始化、分配、释放操作的实现均在kalloc.c中进行了实现。这一章主要仅对kalloc.c作出修改，改变原来xv6简单的内存块的分配、释放逻辑，用buddy system算法替代原有实现，进行优化。


## 1.4 LoongArch的TLB重填过程

LoongArch架构的TLB不像RISCV、x86等那样对操作系统内核透明，而是需要操作系统内核对TLB重填进行软件维护，而TLB重填又是页表映射模式下极其频繁的操作，因此需要一段简洁的代码来实现，最好是一段较短的汇编代码。因此tlbrefill.S就负责在软件层面对TLB硬件重填过程进行维护，这也是LoongArch架构的硬性要求，详见Chapter0的内核启动与中断处理部分。