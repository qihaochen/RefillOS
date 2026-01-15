#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <assert.h>
#include <time.h>

#define stat xv6_stat // avoid clash with host struct stat
#include "kernel/types.h"
#include "kernel/fs.h"
#include "kernel/stat.h"
#include "kernel/param.h"

#ifndef static_assert
#define static_assert(a, b) \
    do                      \
    {                       \
        switch (0)          \
        case 0:             \
        case (a):;          \
    } while (0)
#endif

#define NINODES 200

// Disk layout:
// [ boot block | sb block | log | inode blocks | free bit map | data blocks ]

int nbitmap = FSSIZE / (BSIZE * 8) + 1;
int ninodeblocks = NINODES / IPB + 1;
int nlog = LOGSIZE;
int nmeta;   // Number of meta blocks (boot, sb, nlog, inode, bitmap)
int nblocks; // Number of data blocks

int fsfd;
struct superblock sb;
char zeroes[BSIZE];
uint freeinode = 1;
uint freeblock;

void balloc(int);
void wsect(uint, void *);
void winode(uint, struct dinode *);
void rinode(uint inum, struct dinode *ip);
void rsect(uint sec, void *buf);
uint ialloc(ushort type);
void iappend(uint inum, void *p, int n);
void die(const char *);
void create_ext4_superblock(void);

// convert to intel byte order
ushort
xshort(ushort x)
{
    ushort y;
    uchar *a = (uchar *)&y;
    a[0] = x;
    a[1] = x >> 8;
    return y;
}

uint xint(uint x)
{
    uint y;
    uchar *a = (uchar *)&y;
    a[0] = x;
    a[1] = x >> 8;
    a[2] = x >> 16;
    a[3] = x >> 24;
    return y;
}

int main(int argc, char *argv[])
{
    int i, cc, fd;
    uint rootino, inum, off;
    struct dirent de;
    char buf[BSIZE];
    struct dinode din;

    static_assert(sizeof(int) == 4, "Integers must be 4 bytes!");

    if (argc < 2)
    {
        fprintf(stderr, "Usage: mkfs fs.img files...\n");
        exit(1);
    }

    assert((BSIZE % sizeof(struct dinode)) == 0);
    assert((BSIZE % sizeof(struct dirent)) == 0);

    fsfd = open(argv[1], O_RDWR | O_CREAT | O_TRUNC, 0666);
    if (fsfd < 0)
        die(argv[1]);

    // 1 fs block = 1 disk sector
    nmeta = 2 + nlog + ninodeblocks + nbitmap;
    nblocks = FSSIZE - nmeta;

    // 得保持后续操作
    sb.magic = FSMAGIC;
    sb.size = xint(FSSIZE);
    sb.nblocks = xint(nblocks);
    sb.ninodes = xint(NINODES);
    sb.nlog = xint(nlog);
    sb.logstart = xint(2);
    sb.inodestart = xint(2+nlog);
    sb.bmapstart = xint(2+nlog+ninodeblocks);

    printf("nmeta %d (boot, super, log blocks %u inode blocks %u, bitmap blocks %u) blocks %d total %d\n",
           nmeta, nlog, ninodeblocks, nbitmap, nblocks, FSSIZE);

    freeblock = nmeta; // the first free block that we can allocate

    for (i = 0; i < FSSIZE; i++)
        wsect(i, zeroes);

    create_ext4_superblock();

    //   memset(buf, 0, sizeof(buf));
    //   memmove(buf, &sb, sizeof(sb));
    //   wsect(1, buf);

    rootino = ialloc(T_DIR);
    assert(rootino == ROOTINO);

    bzero(&de, sizeof(de));
    de.inum = xshort(rootino);
    strcpy(de.name, ".");
    iappend(rootino, &de, sizeof(de));

    bzero(&de, sizeof(de));
    de.inum = xshort(rootino);
    strcpy(de.name, "..");
    iappend(rootino, &de, sizeof(de));

    for (i = 2; i < argc; i++)
    {
        // get rid of "user/"
        char *shortname;
        if (strncmp(argv[i], "user/", 5) == 0)
            shortname = argv[i] + 5;
        else
            shortname = argv[i];

        assert(index(shortname, '/') == 0);

        if ((fd = open(argv[i], 0)) < 0)
            die(argv[i]);

        // Skip leading _ in name when writing to file system.
        // The binaries are named _rm, _cat, etc. to keep the
        // build operating system from trying to execute them
        // in place of system binaries like rm and cat.
        if (shortname[0] == '_')
            shortname += 1;

        inum = ialloc(T_FILE);

        bzero(&de, sizeof(de));
        de.inum = xshort(inum);
        strncpy(de.name, shortname, DIRSIZ);
        iappend(rootino, &de, sizeof(de));

        while ((cc = read(fd, buf, sizeof(buf))) > 0)
            iappend(inum, buf, cc);

        close(fd);
    }

    // fix size of root inode dir
    rinode(rootino, &din);
    off = xint(din.size);
    off = ((off / BSIZE) + 1) * BSIZE;
    din.size = xint(off);
    winode(rootino, &din);

    balloc(freeblock);

    exit(0);
}

void wsect(uint sec, void *buf)
{
    if (lseek(fsfd, sec * BSIZE, 0) != sec * BSIZE)
        die("lseek");
    if (write(fsfd, buf, BSIZE) != BSIZE)
        die("write");
}

void winode(uint inum, struct dinode *ip)
{
    char buf[BSIZE];
    uint bn;
    struct dinode *dip;

    bn = IBLOCK(inum, sb);
    rsect(bn, buf);
    dip = ((struct dinode *)buf) + (inum % IPB);
    *dip = *ip;
    wsect(bn, buf);
}

void rinode(uint inum, struct dinode *ip)
{
    char buf[BSIZE];
    uint bn;
    struct dinode *dip;

    bn = IBLOCK(inum, sb);
    rsect(bn, buf);
    dip = ((struct dinode *)buf) + (inum % IPB);
    *ip = *dip;
}

void rsect(uint sec, void *buf)
{
    if (lseek(fsfd, sec * BSIZE, 0) != sec * BSIZE)
        die("lseek");
    if (read(fsfd, buf, BSIZE) != BSIZE)
        die("read");
}

uint ialloc(ushort type)
{
    uint inum = freeinode++;
    struct dinode din;

    bzero(&din, sizeof(din));
    din.type = xshort(type);
    din.nlink = xshort(1);
    din.size = xint(0);
    winode(inum, &din);
    return inum;
}

void create_ext4_superblock(void)
{
    struct buf
    {
        char data[BSIZE];
    };

    struct buf *bp = (struct buf *)malloc(sizeof(struct buf));
    memset(bp->data, 0, BSIZE);

    // 超级块在块1(1024字节偏移)处 (Ext4标准)
    char *sb_start = bp->data;
    struct ext4_super_block *ext4_sb = (struct ext4_super_block *)sb_start;
    time_t now = time(NULL);

    // 设置Ext4标准字段
    ext4_sb->s_inodes_count = xint(NINODES);
    ext4_sb->s_blocks_count_lo = xint(FSSIZE);
    ext4_sb->s_r_blocks_count_lo = xint(0);
    ext4_sb->s_free_blocks_count_lo = xint(FSSIZE - nmeta);
    ext4_sb->s_free_inodes_count = xint(NINODES - 1);
    ext4_sb->s_first_data_block = xint(1); // 对于4KB块，这是1；对于1KB块，这是0
    ext4_sb->s_log_block_size = xint(0);   // 0=1KB块，1=2KB，2=4KB
    ext4_sb->s_log_cluster_size = xint(0);
    ext4_sb->s_blocks_per_group = xint(FSSIZE);
    ext4_sb->s_clusters_per_group = xint(0);
    ext4_sb->s_inodes_per_group = xint(NINODES);
    ext4_sb->s_mtime = xint(now);
    ext4_sb->s_wtime = xint(now);
    ext4_sb->s_mnt_count = xshort(0);
    ext4_sb->s_max_mnt_count = xshort(0xFFFF);
    ext4_sb->s_magic = xshort(FSMAGIC);
    ext4_sb->s_state = xshort(1);
    ext4_sb->s_errors = xshort(1);
    ext4_sb->s_minor_rev_level = xshort(0);
    ext4_sb->s_lastcheck = xint(now);
    ext4_sb->s_checkinterval = xint(0);
    ext4_sb->s_creator_os = xint(0); // Linux
    ext4_sb->s_rev_level = xint(1);  // 动态
    ext4_sb->s_def_resuid = xshort(0);
    ext4_sb->s_def_resgid = xshort(0);
    ext4_sb->s_first_ino = xint(1);
    ext4_sb->s_inode_size = xshort(sizeof(struct dinode));
    ext4_sb->s_block_group_nr = xshort(0);
    ext4_sb->s_feature_compat = xint(0);
    ext4_sb->s_feature_incompat = xint(EXT4_FEATURE_INCOMPAT_EXTENTS);
    ext4_sb->s_feature_ro_compat = xint(0);

    // UUID (简化的随机值)
    for (int i = 0; i < 16; i++)
    {
        ext4_sb->s_uuid[i] = i;
    }

    // 卷名 - 使用memcpy避免警告，并确保以null结尾
    memset(ext4_sb->s_volume_name, 0, 16);
    // 方法1: 使用memcpy拷贝3个字符，第4个位置留给null终止符
    memcpy(ext4_sb->s_volume_name, "ext4", 4); // 拷贝4个字符，包括null

    // 最后挂载路径
    memset(ext4_sb->s_last_mounted, 0, 64);

    ext4_sb->s_algorithm_usage_bitmap = xint(0);

    // 设置xv6兼容字段
    ext4_sb->xv6_size = xint(FSSIZE);
    ext4_sb->xv6_nblocks = xint(nblocks);
    ext4_sb->xv6_ninodes = xint(NINODES);
    ext4_sb->xv6_nlog = xint(LOGSIZE);
    ext4_sb->xv6_logstart = xint(2);
    ext4_sb->xv6_inodestart = xint(2 + nlog);
    ext4_sb->xv6_bmapstart = xint(2 + nlog + ninodeblocks);
    ext4_sb->xv6_blocks_per_group = xint(FSSIZE);
    ext4_sb->xv6_inodes_per_group = xint(NINODES);
    ext4_sb->xv6_first_data_block = xint(1);
    ext4_sb->xv6_desc_per_block = xint(BSIZE / 32);
    ext4_sb->xv6_group_count = xint(0);

    // 写入超级块
    wsect(1, bp->data);
    free(bp);

    printf("Ext4 superblock created at block 1 (offset 1024)\r\n");
}

void balloc(int used)
{
    uchar buf[BSIZE];
    int i;

    printf("balloc: first %d blocks have been allocated\n", used);
    assert(used < BSIZE * 8);
    bzero(buf, BSIZE);
    for (i = 0; i < used; i++)
    {
        buf[i / 8] = buf[i / 8] | (0x1 << (i % 8));
    }
    printf("balloc: write bitmap block at sector %d\n", sb.bmapstart);
    wsect(sb.bmapstart, buf);
}

#define min(a, b) ((a) < (b) ? (a) : (b))

void iappend(uint inum, void *xp, int n)
{
    char *p = (char *)xp;
    uint fbn, off, n1;
    struct dinode din;
    char buf[BSIZE];
    uint indirect[NINDIRECT];
    uint x;

    rinode(inum, &din);
    off = xint(din.size);
    // printf("append inum %d at off %d sz %d\n", inum, off, n);
    while (n > 0)
    {
        fbn = off / BSIZE;
        assert(fbn < MAXFILE);
        if (fbn < NDIRECT)
        {
            if (xint(din.addrs[fbn]) == 0)
            {
                din.addrs[fbn] = xint(freeblock++);
            }
            x = xint(din.addrs[fbn]);
        }
        else
        {
            if (xint(din.addrs[NDIRECT]) == 0)
            {
                din.addrs[NDIRECT] = xint(freeblock++);
            }
            rsect(xint(din.addrs[NDIRECT]), (char *)indirect);
            if (indirect[fbn - NDIRECT] == 0)
            {
                indirect[fbn - NDIRECT] = xint(freeblock++);
                wsect(xint(din.addrs[NDIRECT]), (char *)indirect);
            }
            x = xint(indirect[fbn - NDIRECT]);
        }
        n1 = min(n, (fbn + 1) * BSIZE - off);
        rsect(x, buf);
        bcopy(p, buf + off - (fbn * BSIZE), n1);
        wsect(x, buf);
        n -= n1;
        off += n1;
        p += n1;
    }
    din.size = xint(off);
    winode(inum, &din);
}

void die(const char *s)
{
    perror(s);
    exit(1);
}
