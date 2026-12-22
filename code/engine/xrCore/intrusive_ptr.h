////////////////////////////////////////////////////////////////////////////
//	Module 		: intrusive_ptr.h
//	Created 	: 30.07.2004
//  Modified 	: 30.07.2004
//	Author		: Dmitriy Iassenev
//	Description : Intrusive pointer template
////////////////////////////////////////////////////////////////////////////

#pragma once

// Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4b - std::atomic
// for intrusive_base_atomic below.
// Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4б плану FPS - std::atomic
// для intrusive_base_atomic нижче.
#include <atomic>

struct intrusive_base {
    intrusive_base() XR_NOEXCEPT : m_ref_count(0) {}

    template <typename T>
    void release(T* object) XR_NOEXCEPT {
        try {
            xr_delete(object);
        } catch (...) {
        }
    }

    void acquire() XR_NOEXCEPT { ++m_ref_count; }

    bool release() XR_NOEXCEPT { return --m_ref_count == 0; }

    bool released() const XR_NOEXCEPT { return m_ref_count == 0; }

private:
    std::size_t m_ref_count;
};

// Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4b - the
// donor's intrusive count with CounterPolicy::Atomic ( its xrCore\intrusive_ptr.h ref_count_storage: add
// relaxed, subtract acq_rel, an acquire fence before the delete ) for objects that several threads
// share: the particle manager's effects and action lists ( xrParticles\particle_manager.h ). Used as the
// BaseType of intrusive_ptr below; intrusive_base above stays as it was for every other user.
// Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4б плану FPS -
// атомарний лічильник донора ( CounterPolicy::Atomic ) для об'єктів, якими користуються кілька
// потоків: ефекти й списки дій менеджера частинок ( xrParticles\particle_manager.h ). Це BaseType для
// intrusive_ptr нижче; intrusive_base вище лишається, як був, для всіх інших.
struct intrusive_base_atomic {
    intrusive_base_atomic() XR_NOEXCEPT : m_ref_count(0) {}

    template <typename T>
    void release(T* object) XR_NOEXCEPT {
        try {
            xr_delete(object);
        } catch (...) {
        }
    }

    void acquire() XR_NOEXCEPT { m_ref_count.fetch_add(1, std::memory_order_relaxed); }

    bool release() XR_NOEXCEPT {
        if (m_ref_count.fetch_sub(1, std::memory_order_acq_rel) != 1)
            return false;
        std::atomic_thread_fence(std::memory_order_acquire);
        return true;
    }

    bool released() const XR_NOEXCEPT { return m_ref_count.load(std::memory_order_relaxed) == 0; }

private:
    std::atomic<u32> m_ref_count;
};

template <typename ObjectType, typename BaseType = intrusive_base>
class intrusive_ptr {
    using object_type = ObjectType;
    using base_type = BaseType;
    using self_type = intrusive_ptr<object_type, base_type>;

    static_assert(std::is_base_of_v<BaseType, ObjectType>,
                  "ObjectType must be derived from the BaseType");

    object_type* m_object;

protected:
    void dec() XR_NOEXCEPT {
        if (!m_object)
            return;

        if (m_object->release())
            m_object->release(m_object);
    }

public:
    intrusive_ptr() XR_NOEXCEPT : m_object(nullptr) {}

    intrusive_ptr(object_type* rhs) XR_NOEXCEPT : m_object(rhs) {
        if (m_object != nullptr)
            m_object->acquire();
    }

    intrusive_ptr(const self_type& rhs) XR_NOEXCEPT : m_object(rhs.m_object) {
        if (m_object != nullptr)
            m_object->acquire();
    }

    intrusive_ptr(self_type&& rhs) XR_NOEXCEPT : m_object(rhs.m_object) { rhs.m_object = nullptr; }

    ~intrusive_ptr() XR_NOEXCEPT { dec(); }

    self_type& operator=(object_type* rhs) XR_NOEXCEPT {
        dec();
        m_object = rhs;
        if (m_object != nullptr)
            m_object->acquire();

        return *this;
    }

    self_type& operator=(const self_type& rhs) XR_NOEXCEPT {
        dec();
        m_object = rhs.m_object;
        if (m_object != nullptr)
            m_object->acquire();

        return *this;
    }

    self_type& operator=(self_type&& rhs) XR_NOEXCEPT {
        dec();
        m_object = rhs.m_object;
        if (m_object != nullptr)
            rhs.m_object = nullptr;
        return *this;
    }

    object_type& operator*() const XR_NOEXCEPT {
        VERIFY(m_object);
        return *m_object;
    }

    object_type* operator->() const XR_NOEXCEPT {
        VERIFY(m_object);
        return m_object;
    }

    explicit operator bool() const XR_NOEXCEPT { return m_object != nullptr; }

    bool operator==(const self_type& rhs) const XR_NOEXCEPT { return m_object == rhs.m_object; }

    bool operator!=(const self_type& rhs) const XR_NOEXCEPT { return m_object != rhs.m_object; }

    bool operator<(const self_type& rhs) const XR_NOEXCEPT { return m_object < rhs.m_object; }

    bool operator>(const self_type& rhs) const XR_NOEXCEPT { return m_object > rhs.m_object; }

    void swap(self_type& rhs) XR_NOEXCEPT {
        object_type* tmp = m_object;
        m_object = rhs.m_object;
        rhs.m_object = tmp;
    }

    const object_type* get() const XR_NOEXCEPT { return m_object; }
};

template <typename object_type, typename base_type>
void swap(intrusive_ptr<object_type, base_type>& lhs,
          intrusive_ptr<object_type, base_type>& rhs) XR_NOEXCEPT {
    lhs.swap(rhs);
}
