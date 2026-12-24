#pragma once

#include <string>
#include <Windows.h>

namespace logging
{
/// When the program itself has given up, for example with std::terminate().
inline constexpr DWORD GAVE_UP = 0xE0504C01, PURE_CALL = 0xE0504C02, INVALID_PARAMETER = 0xE0504C03;

/// What has happened in another process, and in which of its files.
std::string describeCrash(HANDLE process, const EXCEPTION_RECORD & record);

template <typename T>
bool readFrom(HANDLE process, const void * address, T & value)
{
    SIZE_T count = 0;
    return ReadProcessMemory(process, address, &value, sizeof(T), &count) && count == sizeof(T);
}
}
