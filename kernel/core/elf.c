#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <asteroid/elf.h>
#include <asteroid/pmm.h>
#include <asteroid/vmm.h>

#define ELF_PT_LOAD 1U
#define ELF_ET_EXEC 2U
#define ELF_EM_X86_64 62U
#define ELF_PF_X 1U
#define ELF_PF_W 2U
#define ELF_MAX_PHDRS 32U
#define ELF_USER_TOP 0x0000800000000000ULL
#define ELF_STACK_TOP 0x00007FFFFFFFF000ULL
#define ELF_STACK_PAGES 16U
#define ELF_STACK_PAGE (ELF_STACK_TOP - ((uint64_t)ELF_STACK_PAGES * ASTEROID_PAGE_SIZE))
#define ELF_AT_NULL 0U
#define ELF_AT_PAGESZ 6U
#define ELF_AT_ENTRY 9U
#define ELF_MAX_STRING 128U

typedef struct {
    unsigned char ident[16];
    uint16_t type, machine;
    uint32_t version;
    uint64_t entry, phoff, shoff;
    uint32_t flags;
    uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
} elf_ehdr_t;

typedef struct {
    uint32_t type, flags;
    uint64_t offset, vaddr, paddr, filesz, memsz, align;
} elf_phdr_t;

static bool range_inside(size_t total, uint64_t offset, uint64_t length) {
    return offset <= total && length <= (uint64_t)total - offset;
}

static size_t bounded_length(const char *value) {
    if (value == NULL) return 0;
    size_t length = 0;
    while (length < ELF_MAX_STRING && value[length] != '\0') length++;
    return length < ELF_MAX_STRING ? length + 1U : 0;
}

bool asteroid_elf64_load_with_args(asteroid_address_space_t *space,
                                   const void *source, size_t size,
                                   const char *const argv[],
                                   const char *const envp[],
                                   uintptr_t *entry_out,
                                   uintptr_t *stack_out) {
    if (space == NULL || source == NULL || entry_out == NULL ||
        stack_out == NULL || size < sizeof(elf_ehdr_t)) return false;
    size_t argc = 0, envc = 0;
    if (argv != NULL) {
        while (argc <= ASTEROID_ELF_MAX_ARGS && argv[argc] != NULL) argc++;
        if (argc > ASTEROID_ELF_MAX_ARGS) return false;
    }
    if (envp != NULL) {
        while (envc <= ASTEROID_ELF_MAX_ENVS && envp[envc] != NULL) envc++;
        if (envc > ASTEROID_ELF_MAX_ENVS) return false;
    }
    for (size_t i = 0; i < argc; i++) if (bounded_length(argv[i]) == 0) return false;
    for (size_t i = 0; i < envc; i++) if (bounded_length(envp[i]) == 0) return false;

    const uint8_t *image = (const uint8_t *)source;
    const elf_ehdr_t *eh = (const elf_ehdr_t *)image;
    if (eh->ident[0] != 0x7f || eh->ident[1] != 'E' ||
        eh->ident[2] != 'L' || eh->ident[3] != 'F' ||
        eh->ident[4] != 2 || eh->ident[5] != 1 || eh->ident[6] != 1 ||
        eh->type != ELF_ET_EXEC || eh->machine != ELF_EM_X86_64 ||
        eh->version != 1 || eh->ehsize != sizeof(*eh) ||
        eh->phentsize != sizeof(elf_phdr_t) || eh->phnum == 0 ||
        eh->phnum > ELF_MAX_PHDRS ||
        !range_inside(size, eh->phoff,
                      (uint64_t)eh->phnum * sizeof(elf_phdr_t))) return false;

    const elf_phdr_t *ph = (const elf_phdr_t *)(image + eh->phoff);
    bool executable_entry = false;
    uint32_t load_count = 0;
    for (uint16_t i = 0; i < eh->phnum; i++) {
        if (ph[i].type != ELF_PT_LOAD) continue;
        load_count++;
        if (ph[i].memsz == 0 || ph[i].filesz > ph[i].memsz ||
            !range_inside(size, ph[i].offset, ph[i].filesz) ||
            ph[i].vaddr >= ELF_USER_TOP ||
            ph[i].memsz > ELF_USER_TOP - ph[i].vaddr ||
            (ph[i].flags & (ELF_PF_W | ELF_PF_X)) == (ELF_PF_W | ELF_PF_X) ||
            (ph[i].align > 1 &&
             ((ph[i].align & (ph[i].align - 1)) != 0 ||
              ((ph[i].vaddr - ph[i].offset) & (ph[i].align - 1)) != 0)))
            return false;

        uint64_t first = ph[i].vaddr & ~(ASTEROID_PAGE_SIZE - 1ULL);
        uint64_t last = (ph[i].vaddr + ph[i].memsz - 1) &
                        ~(ASTEROID_PAGE_SIZE - 1ULL);
        if (last >= ELF_STACK_PAGE) return false;

        for (uint64_t va = first;; va += ASTEROID_PAGE_SIZE) {
            for (uint16_t prior = 0; prior < i; prior++) {
                if (ph[prior].type != ELF_PT_LOAD || ph[prior].memsz == 0) continue;
                uint64_t pfirst = ph[prior].vaddr & ~(ASTEROID_PAGE_SIZE - 1ULL);
                uint64_t plast = (ph[prior].vaddr + ph[prior].memsz - 1) &
                                 ~(ASTEROID_PAGE_SIZE - 1ULL);
                if (va >= pfirst && va <= plast) return false;
            }
            void *page = asteroid_pmm_alloc_page();
            if (page == NULL) return false;
            for (uint32_t b = 0; b < ASTEROID_PAGE_SIZE; b++) ((uint8_t *)page)[b] = 0;
            uint64_t flags = ASTEROID_VMM_USER;
            if ((ph[i].flags & ELF_PF_W) != 0) flags |= ASTEROID_VMM_WRITABLE;
            if ((ph[i].flags & ELF_PF_X) == 0) flags |= ASTEROID_VMM_NO_EXECUTE;
            if (!asteroid_address_space_map_allocated_page(space, va, page, flags)) {
                (void)asteroid_pmm_free_page(page);
                return false;
            }
            uint64_t file_end = ph[i].vaddr + ph[i].filesz;
            uint64_t copy_start = va > ph[i].vaddr ? va : ph[i].vaddr;
            uint64_t page_end = va + ASTEROID_PAGE_SIZE;
            uint64_t copy_end = page_end < file_end ? page_end : file_end;
            for (uint64_t address = copy_start; address < copy_end; address++)
                ((uint8_t *)page)[address - va] =
                    image[ph[i].offset + (address - ph[i].vaddr)];
            if (va == last) break;
        }
        if ((ph[i].flags & ELF_PF_X) != 0 &&
            eh->entry >= ph[i].vaddr && eh->entry < ph[i].vaddr + ph[i].memsz)
            executable_entry = true;
    }
    if (load_count == 0 || !executable_entry) return false;

    /* A single 4 KiB stack page is insufficient for vetted user-space
       crypto libraries. Map a bounded 64 KiB RW/NX stack and leave the page
       below it unmapped as a guard. */
    for (uint32_t page_index = 0; page_index < ELF_STACK_PAGES; ++page_index) {
        uint64_t stack_address =
            ELF_STACK_PAGE + (uint64_t)page_index * ASTEROID_PAGE_SIZE;
        void *stack_page = asteroid_pmm_alloc_page();
        if (stack_page == NULL) return false;
        for (uint32_t b = 0; b < ASTEROID_PAGE_SIZE; b++)
            ((uint8_t *)stack_page)[b] = 0U;
        if (!asteroid_address_space_map_allocated_page(
                space, stack_address, stack_page,
                ASTEROID_VMM_USER | ASTEROID_VMM_WRITABLE |
                ASTEROID_VMM_NO_EXECUTE)) {
            (void)asteroid_pmm_free_page(stack_page);
            return false;
        }
    }

    uint64_t argv_ptrs[ASTEROID_ELF_MAX_ARGS];
    uint64_t envp_ptrs[ASTEROID_ELF_MAX_ENVS];
    uint64_t sp = ELF_STACK_TOP;
    for (size_t i = envc; i > 0; i--) {
        size_t length = bounded_length(envp[i - 1U]);
        sp -= length;
        if (!asteroid_address_space_write(space, sp, envp[i - 1U], length)) return false;
        envp_ptrs[i - 1U] = sp;
    }
    for (size_t i = argc; i > 0; i--) {
        size_t length = bounded_length(argv[i - 1U]);
        sp -= length;
        if (!asteroid_address_space_write(space, sp, argv[i - 1U], length)) return false;
        argv_ptrs[i - 1U] = sp;
    }

    uint64_t words[1U + ASTEROID_ELF_MAX_ARGS + 1U +
                   ASTEROID_ELF_MAX_ENVS + 1U + 6U];
    size_t count = 0;
    words[count++] = argc;
    for (size_t i = 0; i < argc; i++) words[count++] = argv_ptrs[i];
    words[count++] = 0;
    for (size_t i = 0; i < envc; i++) words[count++] = envp_ptrs[i];
    words[count++] = 0;
    words[count++] = ELF_AT_PAGESZ; words[count++] = ASTEROID_PAGE_SIZE;
    words[count++] = ELF_AT_ENTRY; words[count++] = eh->entry;
    words[count++] = ELF_AT_NULL; words[count++] = 0;
    uint64_t bytes = count * sizeof(uint64_t);
    sp = (sp - bytes) & ~0xFULL;
    if (sp < ELF_STACK_PAGE ||
        !asteroid_address_space_write(space, sp, words, (size_t)bytes)) return false;

    *entry_out = (uintptr_t)eh->entry;
    *stack_out = (uintptr_t)sp;
    return true;
}

bool asteroid_elf64_load(asteroid_address_space_t *space, const void *image,
                         size_t image_size, uintptr_t *entry_out) {
    uintptr_t stack = 0;
    return asteroid_elf64_load_with_args(space, image, image_size, NULL, NULL,
                                         entry_out, &stack);
}
