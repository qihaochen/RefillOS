# Chapter0 内核启动与中断处理

## xv6-loongarch内核的启动

1.QEMU加载内核镜像到内存的 0x9000000000200000 地址，此地址根据LoongArch的窗口映射规则，对应的物理地址为0x200000，也就是entry.S中整个内核的入口点被加载到0x200000物理地址处。

2.经过entry.S的准备工作，跳转到内核中的main函数，内核开始工作：

```
.section .text
.global _entry
_entry:
        la.global   $t0, 0f
        jirl        $zero, $t0, 0
0:      li.d        $t0, 0x9000000000000011   # CA, PLV0, 0x9000 xxxx xxxx xxxx
        csrwr       $t0, LOONGARCH_CSR_DMWIN0
        li.d        $t0, 0x0000000000000000   
        csrwr       $t0, LOONGARCH_CSR_DMWIN1
        csrwr       $t0, LOONGARCH_CSR_DMWIN2
        csrwr       $t0, LOONGARCH_CSR_DMWIN3
        csrwr       $t0, LOONGARCH_CSR_TLBRENTRY	
        li.w	    $t0, 0xb0		      # PLV=0, IE=0, PG=1
	csrwr	    $t0, LOONGARCH_CSR_CRMD
        invtlb      0x0,$zero,$zero
	# set up a stack for C.
        # stack0 is declared in start.c,
        # with a 4096-byte stack per CPU.
        # sp = stack0 + (hartid * 4096)
     
        la          $sp, stack0
        li.d        $a0, 1024*4
	csrrd       $a1, LOONGARCH_CSR_CPUID
        addi.d      $tp, $a1, 0
        addi.d      $a1, $a1, 1
        mul.d       $a0, $a0, $a1
        add.d       $sp, $sp, $a0
	# jump to start() in start.c
        bl          main
spin:
        b           spin
```

3.在内核main函数中完成内核各模块的初始化工作，并创建第一个用户态进程init进程，加入到调度队列中，然后运行调度核，内核开始动态调度进程：

```C
void main()
{
   if(cpuid() == 0){
    consoleinit();
    printfinit();
    
    kinit();         // physical page allocator
    vminit();        // create kernel page table
    procinit();      // process table
    trapinit();      // trap vectors
    apic_init();     // set up LS7A1000 interrupt controller
    extioi_init();   // extended I/O interrupt controller
    binit();         // buffer cache
    iinit();         // inode table
    fileinit();      // file table
    ramdiskinit();   // emulated hard disk
    userinit();      // first user process
    __sync_synchronize();
    started = 1;
  } else {
    while(started == 0)
      ;
    __sync_synchronize();
    printf("hart %d starting\n", cpuid());
  }
    // 调度核开始运行
    scheduler(); 
}
```

4.由init进程执行系统调用，读取文件系统镜像文件fs.img，并加载信息，执行sh用户进程，进入shell，到此内核启动完毕

## LoongArch的中断处理

LoongArch架构中，异常被叫做例外，LoongArch架构的操作系统内核必须要进行中断和例外的处理。

LoongArch的例外分为三种：普通例外、TLB重填例外、机器错误例外，这三种例外分别有三个不同的CSR寄存器：EENTRY、TLBRENTRY、MERRENTRY，分别记录不同的例外处理函数入口。LoongArch的中断被包括在普通例外中，因此所有中断的入口都在普通例外入口处，中断的处理由普通例外统一进行处理。

LoongArch要求实现TLB重填例外的处理函数，由于TLB重填请求非常频繁，因此一般使用一段较规范的、简短的汇编代码进行实现：

```
.align 12       #保证地址11:0位均为0  符合手册中tlbrentry的11:0只读恒为0的规定
tlbrHandler:
        // 保存t0寄存器
	csrwr		t0, LOONGARCH_CSR_TLBRSAVE
	csrrd		t0, LOONGARCH_CSR_PGD
        // 符合Sv48虚拟地址格式，逐级访问页目录项
        lddir		t0, t0, 3
        lddir		t0, t0, 2
        lddir		t0, t0, 1
	/**
	 * 取回偶数号页表项
	 */
	ldpte		t0, 0
	/**
	 * 取回奇数号页表项
	 */
	ldpte		t0, 1
        // 更新TLBELO0和TLBELO1寄存器
        csrrd		t0, LOONGARCH_CSR_TLBRELO1
        csrwr           t0, LOONGARCH_CSR_TLBELO1
        csrrd		t0, LOONGARCH_CSR_TLBRELO0
        csrwr           t0, LOONGARCH_CSR_TLBELO0
        // TLB重填
	tlbfill
        // 恢复t0寄存器的数据
	csrrd		t0, LOONGARCH_CSR_TLBRSAVE
	ertn
```

对于机器例外，只设置入口，处理函数暂时不做实现，仅打印出错信息。
