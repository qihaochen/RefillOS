# Chapter4 系统调用

## 4.1 添加新的系统调用

本章节在上一章节的基础上添加了几个新的系统调用，以这几个系统调用为例，介绍添加系统调用的过程。

在syscall.h中添加新的系统调用的调用号：

```C
// 新添加的系统调用
#define SYS_brk    22
#define SYS_getcwd 23
#define SYS_clone  24
```

在syscall.c中添加系统调用内核态的声明，和在static uint64 (*syscalls[])(void)函数中添加对应入口：

```C
// 新添加的系统调用
extern uint64 sys_brk(void);
extern uint64 sys_getcwd(void);
extern uint64 sys_clone(void);
```

```C
// 新添加的系统调用
[SYS_brk]     sys_brk,
[SYS_getcwd]  sys_getcwd,
[SYS_clone]   sys_clone,
```

在user.h中添加系统调用用户态的声明：

```C
//新添加的系统调用
int brk(intptr_t);
int getcwd(char*, int);
int clone(int (*)(void), void*, void*, int, int);
```

在usys.pl添加新的编译入口：

```
entry("brk");
entry("getcwd");
entry("clone");
```

最后，开始进行系统调用底层逻辑的实现，根据是进程相关还是文件相关，添加到sysproc.c或sysfile.c中，以新添加的系统调用为例：

sysproc.c:

```C
// 新添加的系统调用
uint64 sys_brk(void) {
  uint64 addr;
  uint64 n;

  if (argaddr(0, &n) < 0)
    return -1;

  addr = myproc()->sz;
  if (n == 0) {
    return addr;
  }
  if (n >= addr) {
    if (growproc(n - addr) < 0)
      return -1;
    else
      return myproc()->sz;
  }
  return 0;
}
```

sysfile.c:

```C
// 新加的系统调用

#define MAXDEPTH 20

uint64 sys_getcwd(void) {
  char path[MAXPATH];
  uint64 user_buf;
  int size;
  struct proc *p = myproc();
  struct inode *ip, *parent;
  int off;
  
  // 获取参数
  if(argaddr(0, &user_buf) < 0 || argint(1, &size) < 0)
    return -1;
  
  if(size < 2)
    return -1;
  
  // 初始化路径
  memset(path, 0, sizeof(path));
  
  // 从当前目录开始
  ip = p->cwd;
  
  // 特殊情况：根目录
  if(ip->inum == ROOTINO) {
    strcpy(path, "/");
  } else {
    // 构建路径（反向）
    char tmp[MAXPATH];
    char *ptr = tmp + MAXPATH - 1;
    *ptr = '\0';
    
    while(ip->inum != ROOTINO) {
      // 查找父目录
      ilock(ip);
      parent = dirlookup(ip, "..", 0);
      if(!parent) {
        iunlock(ip);
        return -1;
      }
      
      // 在父目录中查找当前目录名
      ilock(parent);
      for(off = 0; off < parent->size; off += sizeof(struct dirent)) {
        struct dirent de;
        if(readi(parent, 0, (uint64)&de, off, sizeof(de)) != sizeof(de))
          break;
        
        if(de.inum == ip->inum && de.name[0] != 0) {
          de.name[DIRSIZ] = 0;
          
          // 添加目录名到临时路径
          int len = strlen(de.name);
          if(ptr - len - 1 < tmp) {
            iunlockput(parent);
            iunlockput(ip);
            return -1;
          }
          
          ptr -= len;
          memmove(ptr, de.name, len);
          *(--ptr) = '/';
          break;
        }
      }
      
      // 继续向上
      iunlockput(ip);
      ip = parent;
    }
    
    // 添加根目录
    *(--ptr) = '/';
    iunlockput(ip);
    
    // 复制到最终路径
    strcpy(path, ptr);
  }
  
  // 检查缓冲区大小并复制
  int pathlen = strlen(path) + 1;
  if(pathlen > size)
    return -1;
  
  if(copyout(p->pagetable, user_buf, path, pathlen) < 0)
    return -1;
  
  return 0;
}
```

## 4.2 添加oscomp初赛测试程序

根据oscomp官网提供的测试程序，在user中添加新的测试文件mytest.c，编译到文件系统镜像中，进行oscomp的系统调用测试：

![输入图片说明](imgs/4-2.png)



