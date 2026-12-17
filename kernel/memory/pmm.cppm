export module gloxor.memory.pmm;
import std;
import glox;
import gloxor.types;
import gloxor.initgraph;

#if defined(__GNUC__) && !defined(__clang__)
#define MALLOC_ATTRIBUTE(...) malloc(__VA_ARGS__)
#else
#define MALLOC_ATTRIBUTE(...)
#endif

export namespace gx {
/**
 * @brief use this incase you need access to internals of pmm,
 * its temporary workaround of not having proper initilalization functions
 */
constexpr usize PMM_CHUNK_SIZE = 0x1000;

void* boot_alloc(usize size, usize alignment = alignof(std::max_align_t));
void* boot_alloc_z(usize size, usize alignment = alignof(std::max_align_t));
void boot_dealloc(void* ptr, usize size);
void boot_reclaim(glox::function_ref<void(void* ptr, usize size)> cb);
/**
 * @brief use this after adding all memory chunks with pmmAddChunk
 */
// void pmmFinalize();
/**
 * @brief Adds memory chunk to PMM
 */
void boot_add_chunk(void* base, usize length);
/**
 * @brief Free the allocated page
 * @param ptr Pointer previously obtained from pmm::alloc
 */
void page_dealloc(void* ptr, usize pageCount = 1);
/**
 * @brief Allocate pageCount amount of pages
 * @return pointer to allocated page, nullptr on out of memory
 */
// [[using gnu: malloc,
//     mallocAttribute(gx::page_dealloc, 1),
//     alloc_size(1),
//     aligned(gx::pmmChunkSize)]]
void* page_alloc(usize pageCount = 1);
/**
 * @brief Allocate single page and zero it
 * @return pointer to allocated page, nullptr on out of memory
 */
// [[using gnu: malloc,
//     mallocAttribute(gx::page_dealloc, 1),
//     alloc_size(1),
//     aligned(gx::pmmChunkSize)]]
void* page_alloc_z(usize pageCount = 1);

glox::initgraph::stage* boot_alloc_stage();
} // namespace gx
