#ifndef xr_resourceH
#define xr_resourceH
#pragma once

// Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4a -
// _InterlockedExchangeAdd for the resource count ( resptr_base below ).
// Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4а плану FPS -
// _InterlockedExchangeAdd для лічильника ресурсу ( resptr_base нижче ).
#include <intrin.h>

// resource itself, the base class for all derived resources
class XRCORE_API xr_resource {
public:
    enum { RF_REGISTERED = 1 << 0 };

public:
    u32 dwReference;
    xr_resource() : dwReference(0) {}
};

class XRCORE_API xr_resource_flagged : public xr_resource {
public:
    enum { RF_REGISTERED = 1 << 0 };

public:
    u32 dwFlags;
    xr_resource_flagged() : dwFlags(0) {}
};

class XRCORE_API xr_resource_named : public xr_resource_flagged {
public:
    shared_str cName;

    const char* set_name(const char* name) {
        cName = name;
        return *cName;
    }
    xr_resource_named() : cName(0) {}
    ~xr_resource_named() {}
};

// resptr_BASE
template <class T>
class resptr_base {
protected:
    T* p_;

protected:
    // ref-counting
    // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4a - the
    // count changes in one indivisible processor step, as the donor's xr_atomic_u32 does: particles
    // updated on another core take and release the same shaders and geometry while the main thread does
    // the same, and two plain "++" / "--" at one moment lose one change ( a resource deleted while it is
    // used, or never deleted ). _InterlockedExchangeAdd is the call MSVC's std::atomic makes for a 4-byte
    // count; the count itself stays u32, so every renderer and file that reads it is unchanged.
    // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4а плану FPS -
    // лічильник змінюється одним неподільним кроком процесора, як xr_atomic_u32 донора: частинки, що
    // оновлюються на іншому ядрі, беруть і звільняють ті самі шейдери й геометрію, поки головний потік
    // робить те саме, і два звичайні "++" / "--" в одну мить гублять одну зміну ( ресурс видалено, коли
    // він ще потрібен, або не видалено ніколи ). _InterlockedExchangeAdd - той виклик, який робить
    // std::atomic у MSVC для 4-байтового лічильника; сам лічильник лишається u32, тож усі рендери й
    // файли, що його читають, не змінюються.
    void _inc() {
        if (0 == p_)
            return;
        _InterlockedExchangeAdd(reinterpret_cast<volatile long*>(&p_->dwReference), 1);
    }
    void _dec() {
        if (0 == p_)
            return;
        if (1 == _InterlockedExchangeAdd(reinterpret_cast<volatile long*>(&p_->dwReference), -1))
            xr_delete(p_);
    }

public:
    ICF void _set(T* rhs) {
        if (0 != rhs)
            _InterlockedExchangeAdd(reinterpret_cast<volatile long*>(&rhs->dwReference), 1);
        _dec();
        p_ = rhs;
    }
    ICF void _set(resptr_base<T> const& rhs) {
        T* prhs = rhs._get();
        _set(prhs);
    }
    ICF T* _get() const { return p_; }
    void _clear() { p_ = 0; }
};

// TODO: [imdex] remove this boolshit
// resptr_CORE
template <class T, typename C>
class resptr_core : public C {
protected:
    typedef resptr_core this_type;
    typedef resptr_core<T, C> self;

public:
    // construction
    resptr_core() { this->p_ = 0; }
    resptr_core(T* p, bool add_ref = true) {
        this->p_ = p;
        if (add_ref)
            this->_inc();
    }
    resptr_core(const self& rhs) {
        this->p_ = rhs.p_;
        this->_inc();
    }
    ~resptr_core() { this->_dec(); }

    // assignment
    self& operator=(const self& rhs) {
        this->_set(rhs);
        return (self&)*this;
    }

    // accessors
    T& operator*() const { return *this->p_; }
    T* operator->() const { return this->p_; }

    // unspecified bool type
    typedef T* (resptr_core::*unspecified_bool_type)() const;
    operator unspecified_bool_type() const { return this->p_ == 0 ? 0 : &resptr_core::_get; }
    bool operator!() const { return this->p_ == 0; }

    // fast swapping
    void swap(self& rhs) {
        std::swap(this->p_, rhs.p_);
    }
};

// res_ptr == res_ptr
// res_ptr != res_ptr
// const res_ptr == ptr
// const res_ptr != ptr
// ptr == const res_ptr
// ptr != const res_ptr
// res_ptr < res_ptr
// res_ptr > res_ptr
template <class T, class U, typename D>
inline bool operator==(resptr_core<T, D> const& a, resptr_core<U, D> const& b) {
    return a._get() == b._get();
}
template <class T, class U, typename D>
inline bool operator!=(resptr_core<T, D> const& a, resptr_core<U, D> const& b) {
    return a._get() != b._get();
}
template <class T, typename D>
inline bool operator==(resptr_core<T, D> const& a, T* b) {
    return a._get() == b;
}
template <class T, typename D>
inline bool operator!=(resptr_core<T, D> const& a, T* b) {
    return a._get() != b;
}
template <class T, typename D>
inline bool operator==(T* a, resptr_core<T, D> const& b) {
    return a == b._get();
}
template <class T, typename D>
inline bool operator!=(T* a, resptr_core<T, D> const& b) {
    return a != b._get();
}
template <class T, typename D>
inline bool operator<(resptr_core<T, D> const& a, resptr_core<T, D> const& b) {
    return std::less<T*>()(a._get(), b._get());
}
template <class T, typename D>
inline bool operator>(resptr_core<T, D> const& a, resptr_core<T, D> const& b) {
    return std::less<T*>()(b._get(), a._get());
}

// externally visible swap
template <class T, typename D>
void swap(resptr_core<T, D>& lhs, resptr_core<T, D>& rhs) {
    lhs.swap(rhs);
}

// mem_fn support
template <class T, typename D>
T* get_pointer(resptr_core<T, D> const& p) {
    return p.get();
}

// casting
template <class T, class U, typename D>
resptr_core<T, D> static_pointer_cast(resptr_core<U, D> const& p) {
    return static_cast<T*>(p.get());
}
template <class T, class U, typename D>
resptr_core<T, D> dynamic_pointer_cast(resptr_core<U, D> const& p) {
    return dynamic_cast<T*>(p.get());
}

#endif // xr_resourceH
