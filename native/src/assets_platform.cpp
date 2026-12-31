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

#ifdef _WIN32
#include <cstdio>

void showStartupError(const char* message) {
    wchar_t details[1024]{};
    MultiByteToWideChar(CP_UTF8,0,message,-1,details,1024);
    MessageBoxW(nullptr,details,L"НКЗ.ТРАНЗИТ — ошибка игры",MB_OK|MB_ICONERROR|MB_SETFOREGROUND);
}

namespace {
LONG WINAPI reportCrash(EXCEPTION_POINTERS* error) {
    char message[160]{};
    std::snprintf(message,sizeof message,"Unexpected process error: 0x%08lX",
                  static_cast<unsigned long>(error->ExceptionRecord->ExceptionCode));
    showStartupError(message);
    return EXCEPTION_EXECUTE_HANDLER;
}
}

void installStartupDiagnostics() {
    SetUnhandledExceptionFilter(reportCrash);
}
#endif
