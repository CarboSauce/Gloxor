module;

#include <limits.h>

export module glox;

import std;
import std.compat;

#define GLOX_EXPORT export
#define GLOX_BEGIN_EXPORT export {
#define GLOX_END_EXPORT }
#define GLOX_MODULE_BUILD
#define GLOX_COMPILING_MODULE

// clang-format off
#include "glox/macros.hpp"
#include "glox/util.hpp"
#include "glox/detail/moveutils.hpp"
#include "glox/utilalgs.hpp"
#include "glox/detail/memory.hpp"
#include "glox/hash.hpp"
#include "glox/detail/movesem.hpp"
#include "glox/string.h"
#include "glox/metaprog.hpp"
#include "glox/option.hpp"
#include "glox/result.hpp"
#include "glox/algo.hpp"
#include "glox/alloc_types.hpp"
#include "glox/alloc.hpp"
#include "glox/array.hpp"
#include "glox/assert.hpp"
#include "glox/bitfields.hpp"
#include "glox/box.hpp"
#include "glox/shared_ptr.hpp"
#include "glox/intrusive_shared_ptr.hpp"
#include "glox/intrusive.hpp"
#include "glox/intrusive_fwd_list.hpp"
#include "glox/intrusive_list.hpp"
#include "glox/intrusive_rb_tree.hpp"
#include "glox/interval_tree.hpp"
#include "glox/math.hpp"
#include "glox/tuple.hpp"
#include "glox/mutex.hpp"
#include "glox/types.hpp"
#include "glox/variant.hpp"
#include "glox/vector.hpp"
#include "glox/string.hpp"
#include "glox/format.hpp"
#include "glox/hash_map.hpp"
#include "glox/heap_alloc.hpp"
#include "glox/deque.hpp"
#include "glox/path.hpp"
#include "glox/initgraph.hpp"
#include "glox/circular_buffer.hpp"
#include "glox/function.hpp"
#include "glox/mpsc_queue.hpp"
#include "glox/list.hpp"
#include "glox/radix_tree.hpp"
#include "glox/buddy_alloc.hpp"
#include "glox/kheap_alloc.hpp"
