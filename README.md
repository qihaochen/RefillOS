# 🌕 RefillOS

> Yet another LoongArch operating system in C

## RefillOS简介

RefillOS基于已有的xv6-loongarch进行构建优化，是一个运行在LoongArch64架构上、主要由C语言编写的操作系统内核。

仓库地址 : [https://gitee.com/qhc24/refill-os/](https://gitee.com/qhc24/refill-os/)

RefillOS在xv6-loongarch的基础上所做的增量工作主要有：

1.使用伙伴系统(buddy system)分配算法优化动态内存管理，提高内存运用率并减少碎片。

2.使用多级反馈队列(MLFQ)算法替换原来基础的进程轮转调度，优化进程的动态管理。

3.提供了ext4文件系统的初步支持，由于xv6-loongarch原有的简易文件系统的磁盘布局与ext文件系统非常相似，因此复用了原有的文件系统，添加了对ext4格式超级块的处理。

4.添加了一些系统调用，添加了oscomp初赛的部分测试程序，并测试成功。

## 内核的编译运行

RefillOS运行在ubuntu22.04环境下，项目的qemu-loongarch-runenv文件夹下已经包含了运行内核的虚拟机环境。将项目克隆或下载到本地，进入项目根目录，执行以下命令：

```Bash
make clean; make all
```

即可编译RefillOS，生成fs.img镜像和内核elf文件，路径为kernel/kernel

接下来是内核的运行，进入qemu-loongarch-runenv：

```Bash
cd qemu-loongarch-runenv
```

首先请确保qemu虚拟机和运行脚本run_loongarch.sh有执行权限：

```Bash
chmod 755 qemu-system-loongarch64; chmod 755 run_loongarch.sh
```

执行以下命令，即可运行RefillOS：

```Bash
./run_loongarch.sh -k ../kernel/kernel
```

内核启动后进入shell，输入ls即可查看内核的文件系统中的文件，其中usertests是xv6-loongarch原来的测试文件，而mytest即为运行oscomp初赛测例的文件，输入mytest即可运行测试：

```Bash
mytest
```

测试结束后，执行`Ctrl+A`+`x`即可退出qemu虚拟机。

## 后续计划进行的工作：

1.继续添加系统调用，直到能够成功运行所有oscomp初赛的测试程序。

2.继续完善对ext4文件系统的支持，

## 文档目录

本文档将展示RefillOS从底层逻辑基于xv6-loongarch进行优化、添加功能的过程。

 当前章节教程进度：

- [x] Chapter0 xv6-loongarch简介
    - [x] 0.1 内核启动过程
    - [x] 0.2 中断处理
- [x] Chapter1 内存管理
    - [x] 1.1 Sv48页表
    - [x] 1.2 Buddy System简介
    - [x] 1.3 伙伴系统的代码实现
    - [x] 1.4 LoongArch的TLB重填过程
- [x] Chapter2 进程调度
    - [x] 2.1 MLFQ算法
    - [x] 2.2 进程控制块、调度核等对MLFQ的适配
    - [x] 2.3 MLFQ的代码实现
- [x] Chapter3 文件系统
    - [x] 3.1 对ext4格式的初步支持
    - [x] 3.2 修改mkfs
- [x] Chapter4 系统调用
    - [x] 4.1 添加新的系统调用
    - [x] 4.2 添加oscomp初赛测试程序