
export module gloxor.lib.stack;

import gloxor.memory.buddy;
import glox;
import std;

export namespace gx {

class stack_box
{
    void* stack_base = nullptr;
    void* saved_sp_ = nullptr;

public:
    stack_box(void* base, void* sp)
        : stack_base(base)
        , saved_sp_(sp)
    {
    }
    stack_box(stack_box const&) = delete;
    stack_box& operator=(stack_box const&) = delete;

    stack_box(stack_box&& other)
        : stack_base(glox::exchange(other.stack_base, nullptr))
        , saved_sp_(glox::exchange(other.saved_sp_, nullptr))
    {
    }

    stack_box& operator=(stack_box&& other)
    {
        if (this != &other) {
            if (stack_base != nullptr)
                gx::buddy_free_order(stack_base, 2);

            stack_base = glox::exchange(other.stack_base, nullptr);
            saved_sp_ = glox::exchange(other.saved_sp_, nullptr);
        }

        return *this;
    }

    ~stack_box()
    {
        if (stack_base != nullptr)
            gx::buddy_free_order(stack_base, 1);
    }

    static glox::option<stack_box> create()
    {
        auto stack = gx::buddy_alloc_order(1);

        if (stack == nullptr)
            return { };

        auto* base = static_cast<void*>(stack);
        auto* top = static_cast<void*>(
            static_cast<std::byte*>(base)
            + (gx::k_buddy_allocator.PAGE_SIZE * 2)
        );

        return stack_box { base, top };
    }

    void* base() const
    {
        return stack_base;
    }

    void* top() const
    {
        return static_cast<void*>(
            static_cast<std::byte*>(stack_base)
            + (gx::k_buddy_allocator.PAGE_SIZE * 2)
        );
    }

    void*& saved_sp()
    {
        return saved_sp_;
    }
    void* const& saved_sp() const
    {
        return saved_sp_;
    }

    void set_saved_sp(void* sp)
    {
        saved_sp_ = sp;
    }
};

} // namespace gx
