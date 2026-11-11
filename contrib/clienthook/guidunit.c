/*
 * guidunit.dll -- lets a 1.12.1 (build 5875) client take a raw guid wherever it takes a unit token.
 *
 * The client resolves every unit token ("player", "target", "party1", ...) through one function,
 * which returns the unit's guid or 0. This hooks it so a token written as "0x" and sixteen hex
 * digits resolves to that guid, and everything else goes to the original. A model frame can then
 * draw a unit the client knows about without it being anybody's target:
 *
 *     model:SetUnit("0x0000000000000035")
 *
 * Built for this client build alone; the hook refuses to install if the bytes it replaces are not
 * the ones it expects.
 */

#include <windows.h>
#include <stdint.h>

#define RESOLVE_TOKEN_ADDRESS 0x00515970
#define RESOLVE_TOKEN_RESUME  0x00515975

static unsigned char const kExpectedPrologue[5] = { 0x55, 0x8B, 0xEC, 0x51, 0x56 };

typedef uint64_t (__fastcall *ResolveToken)(char const* token);
static ResolveToken g_original = NULL;

static int HexValue(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

static uint64_t __fastcall ResolveTokenHook(char const* token)
{
    if (token && token[0] == '0' && (token[1] == 'x' || token[1] == 'X'))
    {
        uint64_t guid = 0;
        int n;
        for (n = 0; n < 16; ++n)
        {
            int value = HexValue(token[2 + n]);
            if (value < 0)
                break;
            guid = (guid << 4) | (uint64_t)value;
        }
        if (n == 16 && token[18] == '\0')
            return guid;
    }
    return g_original(token);
}

static BOOL InstallHook(void)
{
    unsigned char* target = (unsigned char*)RESOLVE_TOKEN_ADDRESS;
    if (memcmp(target, kExpectedPrologue, sizeof(kExpectedPrologue)) != 0)
        return FALSE;

    unsigned char* trampoline = VirtualAlloc(NULL, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!trampoline)
        return FALSE;
    memcpy(trampoline, kExpectedPrologue, sizeof(kExpectedPrologue));
    trampoline[5] = 0xE9;
    *(int32_t*)(trampoline + 6) = (int32_t)(RESOLVE_TOKEN_RESUME - ((uintptr_t)trampoline + 10));
    g_original = (ResolveToken)trampoline;

    DWORD oldProtect;
    if (!VirtualProtect(target, 5, PAGE_EXECUTE_READWRITE, &oldProtect))
        return FALSE;
    target[0] = 0xE9;
    *(int32_t*)(target + 1) = (int32_t)((uintptr_t)ResolveTokenHook - (RESOLVE_TOKEN_ADDRESS + 5));
    VirtualProtect(target, 5, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), target, 5);
    return TRUE;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(instance);
        if (!InstallHook())
            OutputDebugStringA("guidunit: unexpected client build, hook not installed\n");
    }
    return TRUE;
}
