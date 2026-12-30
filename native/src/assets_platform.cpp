#include <span>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

std::span<const unsigned char> embeddedAssets() {
#ifdef _WIN32
    HMODULE module=GetModuleHandleW(nullptr);
    HRSRC resource=FindResourceW(module,MAKEINTRESOURCEW(201),MAKEINTRESOURCEW(10));
    if(!resource)return {};
    const auto size=SizeofResource(module,resource);
    const auto data=LoadResource(module,resource);
    if(data&&size) {
        const auto* bytes=static_cast<const unsigned char*>(LockResource(data));
        if(bytes)return {bytes,size};
    }
#endif
    return {};
}
