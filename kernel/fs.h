// On-disk file system format - Ext4兼容层
// 保持原有xv6接口，底层使用Ext4数据结构

#define ROOTINO  1   // ext4根inode通常是2
#define BSIZE 1024  // ext4使用4KB块
#define FSMAGIC 0xEF53  // ext4魔数


// Ext4 特性兼容性标志
#define EXT4_FEATURE_COMPAT_DIR_PREALLOC   0x0001
#define EXT4_FEATURE_COMPAT_IMAGIC_INODES  0x0002
#define EXT3_FEATURE_COMPAT_HAS_JOURNAL    0x0004
#define EXT4_FEATURE_COMPAT_EXT_ATTR       0x0008
#define EXT4_FEATURE_COMPAT_RESIZE_INODE   0x0010
#define EXT4_FEATURE_COMPAT_DIR_INDEX      0x0020

// Ext4 只读兼容特性标志
#define EXT4_FEATURE_RO_COMPAT_SPARSE_SUPER   0x0001
#define EXT4_FEATURE_RO_COMPAT_LARGE_FILE     0x0002
#define EXT4_FEATURE_RO_COMPAT_BTREE_DIR      0x0004
#define EXT4_FEATURE_RO_COMPAT_HUGE_FILE      0x0008
#define EXT4_FEATURE_RO_COMPAT_GDT_CSUM       0x0010
#define EXT4_FEATURE_RO_COMPAT_DIR_NLINK      0x0020
#define EXT4_FEATURE_RO_COMPAT_EXTRA_ISIZE    0x0040

// Ext4 不兼容特性标志（最重要！）
#define EXT4_FEATURE_INCOMPAT_COMPRESSION 0x0001
#define EXT4_FEATURE_INCOMPAT_FILETYPE    0x0002  // 目录条目中存储文件类型
#define EXT4_FEATURE_INCOMPAT_RECOVER     0x0004  // 需要恢复
#define EXT4_FEATURE_INCOMPAT_JOURNAL_DEV 0x0008  // 日志设备
#define EXT4_FEATURE_INCOMPAT_META_BG     0x0010  // 元数据块组
#define EXT4_FEATURE_INCOMPAT_EXTENTS     0x0040  // 扩展属性 - ext4 的关键特性
#define EXT4_FEATURE_INCOMPAT_64BIT       0x0080  // 64位支持
#define EXT4_FEATURE_INCOMPAT_MMP         0x0100  // 多挂载保护
#define EXT4_FEATURE_INCOMPAT_FLEX_BG     0x0200  // 灵活的块组
#define EXT4_FEATURE_INCOMPAT_EA_INODE    0x0400  // EA 在 inode 中
#define EXT4_FEATURE_INCOMPAT_DIRDATA     0x1000  // 目录数据
#define EXT4_FEATURE_INCOMPAT_CSUM_SEED   0x2000  // 校验和种子
#define EXT4_FEATURE_INCOMPAT_LARGEDIR    0x4000  // 大目录
#define EXT4_FEATURE_INCOMPAT_INLINE_DATA 0x8000  // 内联数据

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

// 磁盘布局 (ext4简化版):
// [ boot block | super block | group descriptors | data block bitmap | 
//   inode bitmap | inode table | data blocks ]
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

// Inode操作宏 (保持兼容)
#define NDIRECT 12
#define NINDIRECT (BSIZE / sizeof(uint))
#define MAXFILE (NDIRECT + NINDIRECT)

#define INODE_SIZE 64  // inode大小为64字节 ext2

// On-disk inode structure (Ext4简化版)
struct dinode {
  short type;           // File type
  short major;          // Major device number (T_DEVICE only)
  short minor;          // Minor device number (T_DEVICE only)
  short nlink;          // Number of links to inode in file system
  uint size;            // Size of file (bytes)
  uint addrs[NDIRECT+1];   // Data block addresses
  // uchar fill[192];
};


// Inodes per block.
#define IPB           (BSIZE / sizeof(struct dinode))

// Block containing inode i
#define IBLOCK(i, sb) (((i)-1) / IPB + sb.inodestart)

// Bitmap bits per block
#define BPB           (BSIZE*8)

// Block of free map containing bit for block b
#define BBLOCK(b, sb) ((b)/BPB + sb.bmapstart)

// Directory entry (ext4简化版，保持长度固定)
#define DIRSIZ 14  // ext4支持更长文件名

struct dirent {
  ushort inum;
  char name[DIRSIZ];
};