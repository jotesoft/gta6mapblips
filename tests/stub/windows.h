#pragma once
#include <cstddef>
#include <cstdint>
#define WINAPI
#define APIENTRY
#define __cdecl
#define TRUE 1
#define FALSE 0
using BOOL = int;
using BYTE = unsigned char;
using WORD = unsigned short;
using DWORD = unsigned long;
using ULONGLONG = unsigned long long;
using HMODULE = void*;
using LPVOID = void*;
using FARPROC = void(*)();
#define DLL_PROCESS_ATTACH 1
#define DLL_PROCESS_DETACH 0
inline BOOL DisableThreadLibraryCalls(HMODULE) { return TRUE; }
inline DWORD GetModuleFileNameW(HMODULE, wchar_t*, DWORD) { return 0; }
inline HMODULE GetModuleHandleW(const wchar_t*) { return nullptr; }
inline FARPROC GetProcAddress(HMODULE, const char*) { return nullptr; }
inline void OutputDebugStringA(const char*) {}
inline ULONGLONG GetTickCount64() { return 0; }
