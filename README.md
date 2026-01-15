# Chapter3 文件系统

## 3.1 对ext4格式的初步支持

本章节在上一章节基础上主要修改了fs.h和fs.c文件。

在fs.h中添加对ext4超级块的定义：

```C
struct ext4_super_block {
    // 基本字段
    uint32 s_inodes_count;        // 总inode数
    uint32 s_blocks_count_lo;     // 总块数
    uint32 s_r_blocks_count_lo;   // 保留块数
    uint32 s_free_blocks_count_lo; // 空闲块数
    uint32 s_free_inodes_count;   // 空闲inode数
    uint32 s_first_data_block;    // 第一个数据块
    uint32 s_log_block_size;      // 块大小
    uint32 s_log_cluster_size;    // 簇大小
    uint32 s_blocks_per_group;    // 每组的块数
    uint32 s_clusters_per_group;  // 每组的簇数
    uint32 s_inodes_per_group;    // 每组的inode数
    uint32 s_mtime;               // 挂载时间
    uint32 s_wtime;               // 写时间
    ushort s_mnt_count;           // 挂载计数
    ushort s_max_mnt_count;       // 最大挂载计数
    ushort s_magic;               // 魔数 0xEF53
    ushort s_state;               // 文件系统状态
    ushort s_errors;              // 错误处理
    ushort s_minor_rev_level;     // 次版本号
    uint32 s_lastcheck;           // 最后检查时间
    uint32 s_checkinterval;       // 检查间隔
    uint32 s_creator_os;          // 创建者操作系统
    uint32 s_rev_level;           // 版本级别
    ushort s_def_resuid;          // 默认保留uid
    ushort s_def_resgid;          // 默认保留gid
    uint32 s_first_ino;           // 第一个非保留inode
    ushort s_inode_size;          // inode大小
    ushort s_block_group_nr;      // 块组号
    uint32 s_feature_compat;      // 兼容特性
    uint32 s_feature_incompat;    // 不兼容特性
    uint32 s_feature_ro_compat;   // 只读兼容特性
    uchar  s_uuid[16];            // UUID
    char     s_volume_name[16];     // 卷名
    char     s_last_mounted[64];    // 最后挂载路径
    uint32 s_algorithm_usage_bitmap; // 算法使用位图
    
    // xv6兼容字段 (在Ext4超级块之后)
    uint32 xv6_size;              // 文件系统大小(blocks)
    uint32 xv6_nblocks;           // 数据块数
    uint32 xv6_ninodes;           // inode数
    uint32 xv6_nlog;              // 日志块数
    uint32 xv6_logstart;          // 日志起始块
    uint32 xv6_inodestart;        // inode表起始块
    uint32 xv6_bmapstart;         // 位图起始块
    uint32 xv6_blocks_per_group;  // 每组的块数
    uint32 xv6_inodes_per_group;  // 每组的inode数
    uint32 xv6_first_data_block;  // 第一个数据块
    uint32 xv6_desc_per_block;    // 每个块的组描述符数
    uint32 xv6_group_count;       // 块组数量
    
};
```

为保持兼容，仍使用原来的superblock结构体，但要进行部分修改：

```C
struct superblock {
  uint magic;        // Must be FSMAGIC (0xEF53 for ext4)
  uint size;         // Size of file system image (blocks)
  uint nblocks;      // Number of data blocks
  uint ninodes;      // Number of inodes
  uint nlog;         // Number of log blocks (保持兼容)
  uint logstart;     // Block number of first log block
  uint inodestart;   // Block number of first inode block
  uint bmapstart;    // Block number of first free map block
  
  // Ext4特有字段
  uint blocks_per_group;  // 每组的块数
  uint inodes_per_group;  // 每组的inode数
  uint first_data_block;  // 第一个数据块 (通常是0或1)
  uint desc_per_block;    // 每个块的组描述符数
  uint group_count;       // 块组数量
};
```

由于xv6原有的文件系统的磁盘布局与ext系列的文件系统有很大相似之处，因此目前RefillOS只添加了对ext4格式超级块的读取、处理，暂时复用了xv6原有文件系统操作底层函数。

## 3.2 修改mkfs

修改mkfs/mkfs.c，使其根据ext规范规定的超级块格式写入超级块、构建磁盘镜像，并能够被标准工具识别（如file命令），如图所示：

![输入图片说明](imgs/3-1.png)