#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "vm.h"

#define PAGE_TABLES_TOP_LEVEL 2
#define ALLOWED_PTE_FLAGS (PTE_R | PTE_W | PTE_X | PTE_U | PTE_V | PTE_D | PTE_A | PTE_G)

uint64
sys_exit(void)
{
  int n;
  argint(0, &n);
  kexit(n);
  return 0; // not reached
}

uint64
sys_getpid(void)
{
  return myproc()->pid;
}

uint64
sys_fork(void)
{
  return kfork();
}

uint64
sys_wait(void)
{
  uint64 p;
  argaddr(0, &p);
  return kwait(p);
}

uint64
sys_sbrk(void)
{
  uint64 addr;
  int t;
  int n;

  argint(0, &n);
  argint(1, &t);
  addr = myproc()->sz;

  if (t == SBRK_EAGER || n < 0) {
    if (growproc(n) < 0) {
      return -1;
    }
  } else {
    // Lazily allocate memory for this process: increase its memory
    // size but don't allocate memory. If the processes uses the
    // memory, vmfault() will allocate it.
    if (addr + n < addr)
      return -1;
    if (addr + n > TRAPFRAME)
      return -1;
    myproc()->sz += n;
  }
  return addr;
}

uint64
sys_pause(void)
{
  int n;
  uint ticks0;

  argint(0, &n);
  if (n < 0)
    n = 0;
  acquire(&tickslock);
  ticks0 = ticks;
  while (ticks - ticks0 < n) {
    if (killed(myproc())) {
      release(&tickslock);
      return -1;
    }
    sleep_prepare(&ticks);
    release(&tickslock);
    sleep();
    acquire(&tickslock);
  }
  release(&tickslock);
  return 0;
}

uint64
sys_kill(void)
{
  int pid;

  argint(0, &pid);
  return kkill(pid);
}

// return how many clock tick interrupts have occurred
// since start.
uint64
sys_uptime(void)
{
  uint xticks;

  acquire(&tickslock);
  xticks = ticks;
  release(&tickslock);
  return xticks;
}

uint64
sys_add(void)
{
  int first_num;
  int second_num;

  argint(0, &first_num);
  argint(1, &second_num);

  printk("sys_add: складываем %d и %d\n", first_num, second_num);

  return first_num + second_num;
}

uint64
sys_memory_pages(void)
{
  struct proc *curproc = myproc();

  printk("PAGETABLE %p\n", curproc->pagetable);
  vm_print_pages(curproc->pagetable, PAGE_TABLES_TOP_LEVEL);

  return 0;
}

uint64
sys_clear_pte_flags(void)
{
  uint64 buffer_addr;
  int buffer_length;
  int flags;

  argaddr(0, &buffer_addr);
  argint(1, &buffer_length);
  argint(2, &flags);

  if ((flags & ~ALLOWED_PTE_FLAGS) != 0 || flags == 0) {
    return -1;
  }

  struct proc *curproc = myproc();
  uint64 end_of_buffer = buffer_addr + buffer_length;

  for (uint64 current_va = buffer_addr; current_va < end_of_buffer; current_va = PGROUNDUP(current_va + 1)) {
    pte_t *pte_pointer = walk(curproc->pagetable, current_va, 0);
    
    if (pte_pointer == 0 || (*pte_pointer & PTE_V) == 0) {
      return -1;
    }

    *pte_pointer &= ~flags;
  }

  return 0;
}

uint64
sys_check_pte_flags(void) {
  uint64 buffer_addr;
  int buffer_length;
  int flags;

  argaddr(0, &buffer_addr);
  argint(1, &buffer_length);
  argint(2, &flags);

  if ((flags & ~ALLOWED_PTE_FLAGS) != 0 || flags == 0) {
    return -1;
  }

  struct proc *curproc = myproc();
  uint64 end_of_buffer = buffer_addr + buffer_length;

  for (uint64 current_va = buffer_addr; current_va < end_of_buffer; current_va = PGROUNDUP(current_va + 1)) {
    pte_t *pte_pointer = walk(curproc->pagetable, current_va, 0);
    if (pte_pointer == 0 || (*pte_pointer & PTE_V) == 0) {
      return -1;
    }

    if ((*pte_pointer & flags) != 0) {
      return 1;
    }
  }

  return 0;
}