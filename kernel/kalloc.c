// Physical memory allocator, for user processes,
// kernel stacks, page-table pages,
// and pipe buffers. Allocates whole 4096-byte pages.
// Implementation: Buddy System Allocator

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "loongarch.h"
#include "defs.h"

void freerange(void *pa_start, void *pa_end);

// 伙伴系统分配器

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

// Helper functions
static uint64 get_order(uint64 size) {
    uint64 order = 0;
    uint64 pages = (size + PGSIZE - 1) / PGSIZE;
    
    while ((1UL << order) < pages) {
        order++;
    }
    return order;
}

static uint64 get_buddy_index(uint64 index, uint8 order) {
    return index ^ (1 << order);  // XOR with bit at order position
}

// static int is_power_of_two(uint64 n) {
//     return n && !(n & (n - 1));
// }

static uint64 align_to_order(uint64 addr, uint8 order) {
    uint64 mask = (1ULL << (order + PGSHIFT)) - 1;
    return (addr + mask) & ~mask;
}

// Initialize buddy system
void
buddy_init(void *pa_start, void *pa_end)
{
    initlock(&kmem.lock, "kmem");
    
    uint64 start = (uint64)pa_start;
    uint64 end = (uint64)pa_end;
    
    // Calculate total pages
    kmem.total_pages = (end - start) / PGSIZE;
    kmem.free_pages = 0;
    
    // Initialize free lists
    for (int i = 0; i < MAX_ORDER; i++) {
        kmem.free_lists[i] = 0;
    }
    
    // Allocate space for page map (one byte per page)
    uint64 map_size = kmem.total_pages * sizeof(uint8);
    kmem.page_map = (uint8*)start;
    start += (map_size + PGSIZE - 1) & ~(PGSIZE - 1);
    
    // Clear page map
    memset(kmem.page_map, 0, map_size);
    
    // First buddy block starts here
    kmem.first_block = (struct buddy_block*)start;
    
    // Create initial free block covering all remaining memory
    uint64 free_start = start;
    uint64 free_end = end;
    
    // Align to MAX_ORDER boundary
    free_start = align_to_order(free_start, MAX_ORDER - 1);
    
    if (free_start < free_end) {
        uint64 block_size = free_end - free_start;
        uint64 pages = block_size / PGSIZE;
        
        // Find largest order that fits
        uint8 order = 0;
        while ((1ULL << (order + 1)) <= pages && order < MAX_ORDER - 1) {
            order++;
        }
        
        // Create block
        struct buddy_block *block = (struct buddy_block*)free_start;
        block->order = order;
        block->flags = BUDDY_FREE;
        
        // Add to free list
        acquire(&kmem.lock);
        block->flags = BUDDY_FREE;
        *(struct buddy_block**)(block + 1) = kmem.free_lists[order];
        kmem.free_lists[order] = block;
        kmem.free_pages += (1 << order);
        release(&kmem.lock);
        
        // Mark pages as used by buddy metadata
        uint64 meta_start = (uint64)pa_start;
        uint64 meta_end = free_start;
        for (uint64 p = meta_start; p < meta_end; p += PGSIZE) {
            uint64 page_idx = (p - (uint64)pa_start) / PGSIZE;
            if (page_idx < kmem.total_pages) {
                kmem.page_map[page_idx] = 1;  // Mark as used
            }
        }
    }
}

void
kinit()
{
    buddy_init((void*)RAMBASE, (void*)RAMSTOP);
}

void
freerange(void *pa_start, void *pa_end)
{
    // In buddy system, we initialize everything in buddy_init
    // This function is kept for compatibility
    char *p = (char*)PGROUNDUP((uint64)pa_start);
    for(; p + PGSIZE <= (char*)pa_end; p += PGSIZE) {
        // Don't free pages used by buddy metadata
        if (p < (char*)kmem.first_block) {
            continue;
        }
        kfree(p);
    }
}

// Free a page of physical memory
void
kfree(void *pa)
{
    if (((uint64)pa % PGSIZE) != 0 || (uint64)pa < RAMBASE || (uint64)pa >= RAMSTOP)
        panic("kfree");
    
    // Find which block this page belongs to
    uint64 page_idx = ((uint64)pa - RAMBASE) / PGSIZE;
    if (page_idx >= kmem.total_pages) {
        panic("kfree: page index out of range");
    }
    
    // Check if this page is already free
    if (kmem.page_map[page_idx] == 0) {
        panic("kfree: double free");
    }
    
    // Fill with junk
    memset(pa, 1, PGSIZE);
    
    // Mark page as free in page map
    kmem.page_map[page_idx] = 0;
    
    // For simplicity in this basic implementation, we'll just find
    // the smallest block that can contain this page and free it
    // In a full implementation, we would merge with buddies
    
    acquire(&kmem.lock);
    
    // Find order 0 block starting at this page
    struct buddy_block *block = (struct buddy_block*)((uint64)pa & ~(PGSIZE - 1));
    block->order = 0;
    block->flags = BUDDY_FREE;
    
    // Add to free list
    *(struct buddy_block**)(block + 1) = kmem.free_lists[0];
    kmem.free_lists[0] = block;
    kmem.free_pages += 1;
    
    // Try to merge with buddies
    for (int order = 0; order < MAX_ORDER - 1; order++) {
        uint64 block_addr = (uint64)block;
        uint64 block_idx = (block_addr - RAMBASE) / PGSIZE;
        uint64 buddy_idx = get_buddy_index(block_idx, order);
        uint64 buddy_addr = RAMBASE + buddy_idx * PGSIZE;
        
        // Check if buddy is free and at same order
        struct buddy_block *buddy = (struct buddy_block*)buddy_addr;
        
        // Find if buddy is in free list
        struct buddy_block *prev = 0;
        struct buddy_block *curr = kmem.free_lists[order];
        int found = 0;
        
        while (curr) {
            if (curr == buddy && buddy->order == order && (buddy->flags & BUDDY_FREE)) {
                found = 1;
                break;
            }
            prev = curr;
            curr = *(struct buddy_block**)(curr + 1);
        }
        
        if (!found) break;
        
        // Remove buddy from free list
        if (prev) {
            *(struct buddy_block**)(prev + 1) = *(struct buddy_block**)(curr + 1);
        } else {
            kmem.free_lists[order] = *(struct buddy_block**)(curr + 1);
        }
        
        // Remove block from free list
        prev = 0;
        curr = kmem.free_lists[order];
        while (curr) {
            if (curr == block) {
                if (prev) {
                    *(struct buddy_block**)(prev + 1) = *(struct buddy_block**)(curr + 1);
                } else {
                    kmem.free_lists[order] = *(struct buddy_block**)(curr + 1);
                }
                break;
            }
            prev = curr;
            curr = *(struct buddy_block**)(curr + 1);
        }
        
        // Create merged block at lower address
        if (block_addr < buddy_addr) {
            block->order = order + 1;
        } else {
            block = buddy;
            block->order = order + 1;
        }
        
        // Add merged block to higher order free list
        block->flags = BUDDY_FREE;
        *(struct buddy_block**)(block + 1) = kmem.free_lists[order + 1];
        kmem.free_lists[order + 1] = block;
    }
    
    release(&kmem.lock);
}

// Allocate one 4096-byte page of physical memory
void *
kalloc(void)
{
    return kalloc_order(0);  // Order 0 = 1 page
}

// Extended allocation function for different sizes
void *
kalloc_order(uint8 order)
{
    if (order >= MAX_ORDER) {
        return 0;
    }
    
    acquire(&kmem.lock);
    
    // Find first non-empty free list starting from requested order
    uint8 alloc_order = order;
    while (alloc_order < MAX_ORDER && !kmem.free_lists[alloc_order]) {
        alloc_order++;
    }
    
    if (alloc_order >= MAX_ORDER) {
        release(&kmem.lock);
        return 0;  // No memory available
    }
    
    // Remove block from free list
    struct buddy_block *block = kmem.free_lists[alloc_order];
    kmem.free_lists[alloc_order] = *(struct buddy_block**)(block + 1);
    
    // Split block down to requested order if necessary
    while (alloc_order > order) {
        alloc_order--;
        
        // Create buddy block
        uint64 block_addr = (uint64)block;
        uint64 block_size = 1 << (alloc_order + PGSHIFT);
        uint64 buddy_addr = block_addr ^ block_size;
        
        struct buddy_block *buddy = (struct buddy_block*)buddy_addr;
        buddy->order = alloc_order;
        buddy->flags = BUDDY_FREE;
        
        // Add buddy to free list
        *(struct buddy_block**)(buddy + 1) = kmem.free_lists[alloc_order];
        kmem.free_lists[alloc_order] = buddy;
        
        // Update current block
        block->order = alloc_order;
        block->flags = BUDDY_SPLIT;
    }
    
    // Mark block as allocated
    block->flags &= ~BUDDY_FREE;
    
    // Update free pages count
    kmem.free_pages -= (1 << order);
    
    // Mark all pages in this block as used
    uint64 block_addr = (uint64)block;
    uint64 pages = 1 << order;
    for (uint64 i = 0; i < pages; i++) {
        uint64 page_addr = block_addr + i * PGSIZE;
        uint64 page_idx = (page_addr - RAMBASE) / PGSIZE;
        if (page_idx < kmem.total_pages) {
            kmem.page_map[page_idx] = 1;
        }
    }
    
    release(&kmem.lock);
    
    // Fill with junk
    memset(block, 5, PGSIZE * (1 << order));
    
    return (void*)block;
}

// Helper function to allocate contiguous pages
void *
kalloc_npages(int npages)
{
    uint8 order = get_order(npages * PGSIZE);
    return kalloc_order(order);
}

// Debug function to print buddy system status
void
buddy_dump(void)
{
    acquire(&kmem.lock);
    
    printf("Buddy System Status:\n");
    printf("Total pages: %d\n", kmem.total_pages);
    printf("Free pages: %d\n", kmem.free_pages);
    
    for (int i = 0; i < MAX_ORDER; i++) {
        int count = 0;
        struct buddy_block *block = kmem.free_lists[i];
        while (block) {
            count++;
            block = *(struct buddy_block**)(block + 1);
        }
        printf("Order %d (%d pages): %d free blocks\n", i, 1 << i, count);
    }
    
    release(&kmem.lock);
}