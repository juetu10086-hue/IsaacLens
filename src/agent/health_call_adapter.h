#pragma once
#include <cstddef>

namespace isaac_lens::agent_build {
// Native stack cleanup differs across releases. The extra + argument is not
// passed to Repentance. Never reinterpret a two-argument callee as three.
struct RedHeartCall {
    using Plus = void(__thiscall*)(void*, int, bool, bool);
    using Repentance = void(__thiscall*)(void*, int, bool);
    Plus plus = nullptr;
    Repentance old = nullptr;
    RedHeartCall& operator=(Plus value) { plus=value; old=nullptr; return *this; }
    void BindOld(Repentance value) { old=value; plus=nullptr; }
    bool operator==(std::nullptr_t) const { return !plus && !old; }
    explicit operator bool() const { return plus || old; }
    bool operator!=(std::nullptr_t) const { return plus || old; }
    void operator()(void* p, int value, bool ignore, bool other) const {
        if (old) old(p,value,ignore);
        else if (plus) plus(p,value,ignore,other);
    }
};
struct SoulHeartCall {
    using Plus = void(__thiscall*)(void*, int, bool);
    using Repentance = void(__thiscall*)(void*, int);
    Plus plus = nullptr;
    Repentance old = nullptr;
    SoulHeartCall& operator=(Plus value) { plus=value; old=nullptr; return *this; }
    void BindOld(Repentance value) { old=value; plus=nullptr; }
    bool operator==(std::nullptr_t) const { return !plus && !old; }
    explicit operator bool() const { return plus || old; }
    bool operator!=(std::nullptr_t) const { return plus || old; }
    void operator()(void* p, int value, bool flag) const {
        if (old) old(p,value);
        else if (plus) plus(p,value,flag);
    }
};
}
