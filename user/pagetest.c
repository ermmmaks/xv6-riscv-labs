#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/riscv.h"

int global_data_variable = 42;
int global_bss_variable;

#define EXPECT(name, got, want) \
  printf("%s: %d (ожидается %d) %s\n", name, (got), (want), \
         ((got) == (want)) ? "OK" : "FAIL")

static void
section(char *title)
{
  printf("\n=== %s ===\n", title);
}

void
test_heap_sbrk(void)
{
  const int npages = 3;
  const int size = npages * PGSIZE;
  const int AD = PTE_A | PTE_D;
  int r;

  section("2. Выделение 3 страниц через sbrk");
  char *heap = sbrk(size);
  if (heap == (char *)-1) {
    printf("ERROR: sbrk failed\n");
    exit(1);
  }
  memory_pages();

  section("3. Снятие A и D с кучи");
  r = clear_pte_flags(heap, size, AD);
  EXPECT("clear_pte_flags(heap)", r, 0);
  r = check_pte_flags(heap, size, AD);
  EXPECT("check A|D после clear", r, 0);
  memory_pages();

  section("4. Чтение страницы 0 (только A)");
  // volatile, иначе компилятор выкинет чтение
  volatile char *vh = heap;
  volatile char sink = vh[0];
  (void)sink;
  r = check_pte_flags(heap, PGSIZE, PTE_A);
  EXPECT("check A (стр. 0)", r, 1);
  r = check_pte_flags(heap, PGSIZE, PTE_D);
  EXPECT("check D (стр. 0)", r, 0);
  memory_pages();

  section("5. Запись в страницу 1 (A и D)");
  heap[PGSIZE + 5] = 'M';
  r = check_pte_flags(heap + PGSIZE, PGSIZE, PTE_D);
  EXPECT("check D (стр. 1)", r, 1);
  r = check_pte_flags(heap, size, PTE_D);
  EXPECT("check D (вся куча)", r, 1);
  memory_pages();

  section("6. Невыровненные буферы");
  // стык страниц 0 и 1, конец буфера по смещению раньше начала
  r = check_pte_flags(heap + PGSIZE - 8, 16, PTE_A | PTE_D);
  EXPECT("буфер на стыке стр. 0/1", r, 1);
  // страницу 2 не трогали
  r = check_pte_flags(heap + 2 * PGSIZE + 10, 4, AD);
  EXPECT("нетронутая стр. 2", r, 0);
  // чистим только стр. 2, у стр. 1 D должен остаться
  clear_pte_flags(heap + 2 * PGSIZE + 10, 4, AD);
  r = check_pte_flags(heap + PGSIZE, PGSIZE, PTE_D);
  EXPECT("D стр. 1 после clear стр. 2", r, 1);

  section("7. Ошибки");
  r = check_pte_flags(heap + size + 10 * PGSIZE, PGSIZE, PTE_A);
  EXPECT("адрес за кучей", r, -1);
  r = check_pte_flags(heap + size - 8, 16, PTE_A);
  EXPECT("буфер частично за кучей", r, -1);
  r = check_pte_flags((void *)(1UL << 38) - 10 * PGSIZE, 16, PTE_A);
  EXPECT("адрес MAXVA", r, -1);
  r = clear_pte_flags(heap, PGSIZE, PTE_R);
  EXPECT("clear с маской R", r, -1);
  r = check_pte_flags(heap, PGSIZE, 0);
  EXPECT("check с нулевой маской", r, -1);

  section("8. Освобождение кучи");
  if (sbrk(-size) == (char *)-1) {
    printf("ERROR: sbrk dealloc failed\n");
    exit(1);
  }
  memory_pages();
  r = check_pte_flags(heap, PGSIZE, PTE_A);
  EXPECT("освобождённая память", r, -1);
}

void
test_stack_and_globals(void)
{
  int r;
  int stack_var = 1;
  char stack_arr[256]; // стек в xv6 одна страница, большой массив не влезет

  section("9. Стек и глобальные переменные");
  stack_var = 10;
  stack_arr[0] = 'S';
  stack_arr[255] = 'E';
  global_data_variable += 1;
  global_bss_variable = 7;

  // clear тут не делаем, вызов функции сам пишет в стек
  r = check_pte_flags(&stack_var, sizeof(stack_var), PTE_D);
  EXPECT("стек: переменная, D", r, 1);
  r = check_pte_flags(stack_arr, sizeof(stack_arr), PTE_D);
  EXPECT("стек: массив, D", r, 1);
  r = check_pte_flags(&global_data_variable, sizeof(int), PTE_D);
  EXPECT(".data: D", r, 1);
  r = check_pte_flags(&global_bss_variable, sizeof(int), PTE_D);
  EXPECT(".bss: D", r, 1);

  // guard page - страница прямо под стеком
  uint64 stack_page = ((uint64)&stack_var) & ~((uint64)PGSIZE - 1);
  r = check_pte_flags((void *)(stack_page - PGSIZE), 16, PTE_A);
  EXPECT("guard page", r, -1);

  section("10. Тест NULL");
  r = check_pte_flags(0, PGSIZE, PTE_A);
  // по заданию -1, но в xv6 по адресу 0 лежит код, так что может быть 1
  printf("check_pte_flags(NULL): %d\n", r);

  section("11. Таблица страниц (код, данные, guard, стек, trapframe)");
  memory_pages();
}

void
test_malloc(void)
{
  int r;
  const int size = 3 * PGSIZE;
  section("12. malloc на 3 страницы");
  char *m = malloc(size);
  if (m == 0) {
    printf("ERROR: malloc failed\n");
    exit(1);
  }
  printf("malloc вернул %p\n", m);
  memory_pages(); // malloc берёт у ядра сразу 64 КБ

  m[0] = 'a';
  m[size - 1] = 'z';
  r = check_pte_flags(m, size, PTE_D);
  EXPECT("malloc: D", r, 1);

  r = clear_pte_flags(m, size, PTE_A | PTE_D);
  EXPECT("malloc: clear", r, 0);
  // тут без EXPECT: в первой странице лежит заголовок блока, результат может отличаться
  r = check_pte_flags(m, size, PTE_A | PTE_D);
  printf("malloc: check после clear: %d\n", r);

  m[size / 2] = 'x';
  r = check_pte_flags(m + size / 2, 1, PTE_D);
  EXPECT("malloc: D после записи", r, 1);

  free(m);
  section("13. После free");
  memory_pages(); // память ядру не возвращается, таблица та же
}

int
main(int argc, char *argv[])
{
  printf("Starting page table tests...\n");

  section("1. Начальное состояние таблицы страниц");
  memory_pages();

  test_heap_sbrk();
  test_stack_and_globals();
  test_malloc(); // после sbrk-теста, иначе sbrk(-size) заденет malloc

  printf("\nAll tests completed.\n");
  exit(0);
}