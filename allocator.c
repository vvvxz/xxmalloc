#define _GNU_SOURCE

#include <assert.h>
#include <malloc.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

// The minimum size returned by malloc
#define MIN_MALLOC_SIZE 16

// Round a value x up to the next multiple of y
#define ROUND_UP(x, y) ((x) % (y) == 0 ? (x) : (x) + ((y) - (x) % (y)))

// The size of a single page of memory, in bytes
#define PAGE_SIZE 0x1000

// Header struct
typedef struct __attribute__((packed)) header {
  long int magic;
  char fl_index;
} header_t;

// Array of freelists
void** freelist[8];

// Initialize the freelist as NULL pointers.
__attribute__((constructor)) void init() {
  for (int i = 0; i < 8; i++) {
    freelist[i] = NULL;
  }
}

/**
 * Round an int to the nearest greater power of 2.
 * If below 16, round to 16.
 * \param num  The number to be rounded
 * \returns    The power of two
 *
 */
int round_power_two(unsigned int num) {
  if (num <= 16) {
    return 16;
  }

  // Travel through the int in binary form until a 1 is found.
  // Result is given a 1 in the same bit index.
  int bitmask = 0x80000000;
  int result;
  for (int i = 0; i < 4 * 8; i++) {
    if (bitmask & num) {
      result = bitmask & num;
      bitmask = ~bitmask;
      num = bitmask & num;
      break;
    }
    bitmask = bitmask >> 1;
  }

  // If a 1 is found after the first 1, round up.
  if (num) {
    result = result << 1;
  }

  return result;
}

// A utility logging function that definitely does not call malloc or free
void log_message(char* message);

/**
 * Allocate space on the heap.
 * \param size  The minimium number of bytes that must be allocated
 * \returns     A pointer to the beginning of the allocated space.
 *              This function may return NULL when an error occurs.
 */
void* xxmalloc(size_t size) {
  // If size is greater than our allocator's max, just mmap.
  if (size > 2048) {
    void* p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
    return p;
  }

  // Round the size up to the next multiple of the page size
  size = round_power_two(size);

  // Convert the size to freelist array index.
  // Take log2() then sub 4
  int log = 0;
  while (size >>= 1) log++;
  int index = log - 4;

  // Get the top of the stack of the desired freelist.
  void* ptr = freelist[index];

  // If the stack is empty
  if (ptr == NULL) {
    // Request memory from the operating system in page-sized chunks
    void* p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);

    // Check for errors
    if (p == MAP_FAILED) {
      log_message("mmap failed! Giving up.\n");
      exit(2);
    }

    // Set the header values
    ((header_t*)p)->magic = 0xba5eba11;
    ((header_t*)p)->fl_index = index;

    // Add the new objects into the freelist.
    for (void* pi = p + size; pi < p + PAGE_SIZE; pi += size) {
      *(void**)pi = freelist[index];
      freelist[index] = pi;
    }

    // Take the first item from the freelist.
    ptr = freelist[index];
  }

  // Set the first item to the next free address.
  freelist[index] = *(void**)ptr;
  return ptr;
}

/**
 * Free space occupied by a heap object.
 * \param ptr   A pointer somewhere inside the object that is being freed
 */
void xxfree(void* ptr) {
  // Don't free NULL!
  if (ptr == NULL) return;

  // Get a pointer to the start of the page.
  uintptr_t bitmask = 0xFFF;
  bitmask = ~bitmask;
  void* page = (void*)(((uintptr_t)ptr) & bitmask);
  // If the header is incorrect, ignore free call.
  if (((header_t*)page)->magic != 0xba5eba11) return;

  // Get a pointer to the start of the object.
  int index = ((header_t*)page)->fl_index;
  bitmask = (0x1 << (index + 4)) - 1;
  ptr = (void*)(((uintptr_t)ptr) & ~bitmask);

  // Add the object to the specified freelist.
  *(void**)ptr = freelist[index];
  freelist[index] = ptr;
}

/**
 * Get the available size of an allocated object. This function should return the amount of space
 * that was actually allocated by malloc, not the amount that was requested.
 * \param ptr   A pointer somewhere inside the allocated object
 * \returns     The number of bytes available for use in this object
 */
size_t xxmalloc_usable_size(void* ptr) {
  // If ptr is NULL always return zero
  if (ptr == NULL) {
    return 0;
  }

  // Get a pointer to the start of the page.
  uintptr_t bitmask = 0xFFF;
  bitmask = ~bitmask;
  ptr = (void*)(((uintptr_t)ptr) & bitmask);

  // Get the size of the object from the page header.
  int val = 1 << (((header_t*)ptr)->fl_index + 4);

  return val;
}

/**
 * Print a message directly to standard error without invoking malloc or free.
 * \param message   A null-terminated string that contains the message to be printed
 */
void log_message(char* message) {
  // Get the message length
  size_t len = 0;
  while (message[len] != '\0') {
    len++;
  }

  // Write the message
  if (write(STDERR_FILENO, message, len) != len) {
    // Write failed. Try to write an error message, then exit
    char fail_msg[] = "logging failed\n";
    write(STDERR_FILENO, fail_msg, sizeof(fail_msg));
    exit(2);
  }
}
