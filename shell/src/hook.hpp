// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "../vendor/shellui-loader/prologue.hpp"
#include <cstdint>
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>
namespace overlay {
using ProtectionQuery=int(*)(void*,void**,void**,int*);
// mprotect is injected by pointer: the payload-side libc names it
// kernel_mprotect, which does not exist inside SceShellUI.
using MprotectCall=int(*)(void*,std::size_t,int);
// Same rule as mprotect: plain mmap/munmap do not resolve inside SceShellUI.
using MmapCall=void*(*)(void*,std::size_t,int,int,int,std::int64_t);
using MunmapCall=int(*)(void*,std::size_t);
constexpr std::size_t trampoline_slot=128,gateway_offset=32,entry_window=32;
constexpr int prot_rwx=PROT_READ|PROT_WRITE|PROT_EXEC;
// One RWX page the loader mapped into SceShellUI (Request::trampoline_pool): hooks take slots
// from it, because an in-process mprotect(RX) of our own mapping can fail on 14.xx.
// ponytail: slots are never reused; the page holds 128 and the worker prepares at most three.
struct TrampolinePool {
    std::uintptr_t next=0,end=0;
    TrampolinePool()=default;
    TrampolinePool(std::uint64_t base,std::uint64_t size){
        if(!base||size<trampoline_slot||(base&(trampoline_slot-1)))return;
        next=std::uintptr_t(base);end=next+std::uintptr_t(size);}
    bool provided()const{return end!=0;}
    void* take(){
        if(end-next<trampoline_slot)return nullptr;
        void* slot=reinterpret_cast<void*>(next);next+=trampoline_slot;return slot;}
};
struct Hook {
    void* target=nullptr;
    void* trampoline=nullptr;
    void* page=nullptr;
    std::size_t page_size=0;
    MprotectCall mprotect=nullptr;
    int original_prot=0;
    alignas(16) std::uint8_t before[16]{},after[16]{};
    bool restore_pending=false;
    bool installed=false;
    bool was_installed=false; // sticky: distinguishes "prepared" from "really patched"
    bool pooled=false; // the trampoline is a pool slot: never unmap it
    std::uint8_t entry[entry_window]{}; // what target held, for the log
    std::size_t entry_size=0,length=0; // bytes read into entry, and bytes of it moved
    std::size_t chained=0; // length of another overlay's detour found at target, 0 if none
    // Another overlay hooked target after us, so its bytes stay. Its trampoline may still call
    // our replacement, which must only forward to the (still mapped) trampoline from now on.
    bool passthrough=false;
};
inline bool replace16(void* at,const std::uint8_t expected[16],const std::uint8_t desired[16]){
    if(reinterpret_cast<std::uintptr_t>(at)&15)return false;
    std::uint64_t a,d,b,c;std::memcpy(&a,expected,8);std::memcpy(&d,expected+8,8);
    std::memcpy(&b,desired,8);std::memcpy(&c,desired+8,8);unsigned char ok;
    __asm__ volatile("lock cmpxchg16b %1; sete %0":"=q"(ok),"+m"(*static_cast<volatile __int128*>(at)),"+a"(a),"+d"(d):"b"(b),"c"(c):"cc","memory");
    return ok;
}
inline void absolute_jump(std::uint8_t* out,const void* to){
    out[0]=0x48;out[1]=0xb8;
    auto address=reinterpret_cast<std::uintptr_t>(to);std::memcpy(out+2,&address,8);
    out[10]=0xff;out[11]=0xe0;
}
inline void preserving_jump(std::uint8_t* out,const void* to){
    out[0]=0xff;out[1]=0x25;std::memset(out+2,0,4);
    auto address=reinterpret_cast<std::uintptr_t>(to);std::memcpy(out+6,&address,8);
}
// Five-byte jump; false when to is out of rel32 range.
inline bool near_jump(std::uint8_t* out,const void* from,const void* to){
    const auto delta=std::int64_t(reinterpret_cast<std::uintptr_t>(to))-std::int64_t(reinterpret_cast<std::uintptr_t>(from))-5;
    const auto relative=std::int32_t(delta);if(relative!=delta)return false;
    out[0]=0xe9;std::memcpy(out+1,&relative,4);return true;
}
constexpr std::size_t stacked_patch=14;
inline std::size_t native_patch_length(const std::uint8_t* code,std::size_t available=16){
    // Our jump needs 12 bytes, but always move 14: an overlay hooking on top (nexHEN) may overwrite
    // 14, and our trampoline must not return into the middle of its jump. Only an entry that ends
    // in a jump may be shorter, as nothing returns behind it.
    using home_bridge::Relocation;
    if(!code)return 0;std::size_t length=0;
    while(length<stacked_patch){
        Relocation move;
        auto decoded=home_bridge::decode_relocatable_instruction(code+length,available-length,&move);
        if(!decoded)return 0;
        length+=decoded;
        // What follows an unconditional jump may be another function: never patch into it.
        if(move.kind==Relocation::jump)return length>=12?length:0;
    }
    return length;
}
// Writes the first length bytes of the entry at from so that they run at out, then returns to
// from+length. Firmwares differ in what an entry holds, so branches and RIP-relative operands move too.
inline bool move_entry(std::uint8_t* out,std::size_t capacity,const std::uint8_t* code,std::size_t length,std::uintptr_t from){
    using home_bridge::Relocation;
    std::size_t used=0;const auto patched=length<stacked_patch?stacked_patch:length;
    for(std::size_t offset=0;offset<length;){
        Relocation move;
        const auto size=home_bridge::decode_relocatable_instruction(code+offset,length-offset,&move);
        if(!size||capacity-used<size+16+14)return false; // largest form below, and the jump back
        const auto next=from+offset+size;auto* at=out+used;
        const auto destination=next+std::uintptr_t(std::intptr_t(move.relative));
        if(move.kind!=Relocation::copy&&destination>=from&&destination<from+patched)return false;
        if(move.kind==Relocation::jump){
            preserving_jump(at,reinterpret_cast<void*>(destination));used+=14;
        }else if(move.kind==Relocation::conditional){
            at[0]=std::uint8_t(0x70|(move.condition^1));at[1]=14; // the opposite condition skips the jump
            preserving_jump(at+2,reinterpret_cast<void*>(destination));used+=16;
        }else{
            std::memcpy(at,code+offset,size);
            if(move.rip){
                std::int32_t near;std::memcpy(&near,at+move.rip,4);
                const auto operand=next+std::uintptr_t(std::intptr_t(near));
                if(operand+32>from&&operand<from+16)return false; // it would read our patch
                const auto delta=std::int64_t(operand-(reinterpret_cast<std::uintptr_t>(at)+size));
                near=std::int32_t(delta);if(near!=delta)return false;
                std::memcpy(at+move.rip,&near,4);
            }
            used+=size;
        }
        offset+=size;
    }
    preserving_jump(out+used,reinterpret_cast<void*>(from+length));return true;
}
inline bool code_protection(int prot){
    return prot==(PROT_READ|PROT_EXEC)||prot==PROT_EXEC||prot==prot_rwx;}
inline bool page_bounds(void* target,std::size_t page,ProtectionQuery query,void** page_out,
                        void** lo_out,void** hi_out,int* prot_out){
    if(!target||!query||page<16||(page&(page-1))||(reinterpret_cast<std::uintptr_t>(target)&15))return false;
    void* page_at=reinterpret_cast<void*>(reinterpret_cast<std::uintptr_t>(target)&~(page-1));
    void* lo=nullptr;void* hi=nullptr;int prot=0;
    if(query(target,&lo,&hi,&prot)||!code_protection(prot))return false;
    if(reinterpret_cast<std::uintptr_t>(lo)>reinterpret_cast<std::uintptr_t>(page_at)||
       reinterpret_cast<std::uintptr_t>(hi)<reinterpret_cast<std::uintptr_t>(page_at)+page)return false;
    *page_out=page_at;*lo_out=lo;*hi_out=hi;*prot_out=prot;return true;
}
inline bool restore_hook_protection(Hook& h){
    if(!h.restore_pending)return true;
    if(h.mprotect(h.page,h.page_size,h.original_prot))return false;
    h.restore_pending=false;return true;
}
// A page that is already RWX is left as it is: no mprotect now and none to undo.
inline bool make_writable(Hook& h,void* page,int prot){
    if(prot==prot_rwx)return true;
    if(h.mprotect(page,h.page_size,prot_rwx))return false;
    h.restore_pending=true;return true;
}
// With a pool the trampoline needs no mmap/mprotect/munmap; without one the hook maps its own.
inline bool prepare_hook(Hook& h,void* target,void* replacement,ProtectionQuery query,MprotectCall mprotect,
                         MmapCall do_mmap,MunmapCall do_munmap,void(*step)(const char*)=nullptr,
                         TrampolinePool* pool=nullptr){
    const bool pooled=pool&&pool->provided();
    if(h.target||h.restore_pending||!replacement||!mprotect||(!pooled&&(!do_mmap||!do_munmap)))return false;
    long size=sysconf(_SC_PAGESIZE);if(size<=0)return false;
    void* page=nullptr,*lo=nullptr,*hi=nullptr;int prot=0;
    if(!page_bounds(target,std::size_t(size),query,&page,&lo,&hi,&prot))return false;
    h.page=page;h.page_size=std::size_t(size);h.mprotect=mprotect;h.original_prot=prot;
    if(step)step("mprotect+r begin");
    // Exec-only JIT pages need read permission only while copying the prologue.
    if(prot==PROT_EXEC&&mprotect(page,std::size_t(size),PROT_READ|PROT_EXEC))return false;
    if(prot==PROT_EXEC)h.restore_pending=true;
    if(step)step("copy begin");
    const auto left=std::size_t(size)-(reinterpret_cast<std::uintptr_t>(target)&(std::size_t(size)-1));
    h.entry_size=left<entry_window?left:entry_window; // the next page may not be readable
    std::memcpy(h.entry,target,h.entry_size);std::memcpy(h.before,h.entry,16);
    if(step)step("restore begin");
    if(!restore_hook_protection(h))return false;
    if(step)step("decode begin");
    // Another overlay's detour already at target: the trampoline goes straight to its destination.
    std::uintptr_t next=0;
    const auto detour=home_bridge::decode_detour(h.before,reinterpret_cast<std::uintptr_t>(target),&next);
    if(detour&&(next==reinterpret_cast<std::uintptr_t>(target)||next==reinterpret_cast<std::uintptr_t>(replacement)))return false;
    const auto length=detour?std::size_t(0):native_patch_length(h.entry,h.entry_size);
    if(!detour&&length<12)return false;
    if(step)step("decode done");
    // A 5-byte detour and RIP-relative operands need our slot within rel32 range: ask for one near the target.
    void* trampoline=pooled?pool->take():
        do_mmap(page,std::size_t(size),PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if(!trampoline||trampoline==reinterpret_cast<void*>(-1))return false;
    if(step)step(pooled?"pool slot taken":"mmap done");
    auto* code=static_cast<std::uint8_t*>(trampoline);
    bool ok=true;
    if(detour)preserving_jump(code,reinterpret_cast<void*>(next));
    else ok=move_entry(code,trampoline_slot,h.entry,length,reinterpret_cast<std::uintptr_t>(target));
    std::memcpy(h.after,h.before,16);
    if(detour==5){
        // The other overlay's trampoline may return to target+5 or later: change only the five
        // bytes it owns, through a gateway in our slot. Out of range is refused.
        preserving_jump(code+gateway_offset,replacement);
        ok=near_jump(h.after,target,code+gateway_offset);
    }else{
        // Bytes past another overlay's detour stay: its trampoline may return there. What is left
        // of the detour itself becomes nops, so an overlay hooking on top can still decode it.
        absolute_jump(h.after,replacement);for(std::size_t i=12;i<16&&i<(detour?detour:length);i++)h.after[i]=0x90;
    }
    if(ok&&!pooled){
        if(step)step("trampoline protect begin");
        ok=!mprotect(trampoline,std::size_t(size),PROT_READ|PROT_EXEC);
    }
    if(!ok){if(!pooled)do_munmap(trampoline,std::size_t(size));return false;}
    h.pooled=pooled;h.chained=detour;h.length=length;h.target=target;h.trampoline=trampoline;return true;
}
inline bool install_hook(Hook& h,ProtectionQuery query){
    if(!h.trampoline||h.installed||!h.mprotect||!restore_hook_protection(h))return false;
    void* page=nullptr,*lo=nullptr,*hi=nullptr;int prot=0;
    if(!page_bounds(h.target,h.page_size,query,&page,&lo,&hi,&prot))return false;
    if(!make_writable(h,page,prot))return false;
    h.installed=replace16(h.target,h.before,h.after);
    // A protection restoration failure is visible to the caller even if CAS worked.
    bool protected_ok=restore_hook_protection(h);
    if(h.installed){h.was_installed=true;h.passthrough=false;}
    return h.installed&&protected_ok;
}
// The caller first clears the flag its replacement checks: if another overlay stacked on top,
// the replacement stays reachable and may only forward to the trampoline.
inline bool remove_hook(Hook& h,ProtectionQuery query){
    if(!h.installed)return restore_hook_protection(h);
    void* page=nullptr,*lo=nullptr,*hi=nullptr;int prot=0;
    // Permit our page left RWX by a failed restore, but never change foreign code.
    if(!page_bounds(h.target,h.page_size,query,&page,&lo,&hi,&prot))return false;
    if(!make_writable(h,page,prot))return false;
    // A mismatch means the bytes are no longer ours: leave them, and stay as a pass-through.
    h.passthrough=!replace16(h.target,h.after,h.before);
    h.installed=false;
    return restore_hook_protection(h);
}
// Only safe when target bytes were never patched: never unmap a trampoline
// that a concurrent CPU could still be entering.
inline void discard_uninstalled_hook(Hook& h,MunmapCall do_munmap){
    if(h.was_installed||!h.trampoline)return;
    void* tramp=h.trampoline;
    h.trampoline=nullptr;
    h.target=nullptr;
    if(!h.pooled&&do_munmap&&h.page_size)do_munmap(tramp,h.page_size);
}
// Keep a published trampoline mapped after removal: a CPU can already be
// entering the hook before its in-flight counter becomes visible.
}
