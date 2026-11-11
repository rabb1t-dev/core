/*
 * GuildLauncher.exe -- starts WoW.exe from its own folder with guidunit.dll loaded, before the
 * client runs any of its own code. Put both files beside WoW.exe and start the game with this.
 */

#include <windows.h>
#include <stdio.h>

static void Fail(char const* what)
{
    char message[256];
    snprintf(message, sizeof(message), "%s (error %lu)", what, GetLastError());
    MessageBoxA(NULL, message, "GuildLauncher", MB_ICONERROR);
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR commandLine, int show)
{
    (void)instance; (void)previous; (void)show;

    char folder[MAX_PATH];
    DWORD length = GetModuleFileNameA(NULL, folder, MAX_PATH);
    while (length > 0 && folder[length - 1] != '\\')
        --length;
    folder[length] = '\0';

    char exe[MAX_PATH], dll[MAX_PATH], line[MAX_PATH * 2];
    snprintf(exe, sizeof(exe), "%sWoW.exe", folder);
    snprintf(dll, sizeof(dll), "%sguidunit.dll", folder);
    snprintf(line, sizeof(line), "\"%s\" %s", exe, commandLine);

    if (GetFileAttributesA(dll) == INVALID_FILE_ATTRIBUTES)
    {
        Fail("guidunit.dll is not beside the launcher");
        return 1;
    }

    STARTUPINFOA startup = { sizeof(startup) };
    PROCESS_INFORMATION process;
    if (!CreateProcessA(exe, line, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, folder, &startup, &process))
    {
        Fail("Could not start WoW.exe");
        return 1;
    }

    SIZE_T size = strlen(dll) + 1;
    LPVOID remote = VirtualAllocEx(process.hProcess, NULL, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    HANDLE thread = NULL;
    if (remote && WriteProcessMemory(process.hProcess, remote, dll, size, NULL))
        thread = CreateRemoteThread(process.hProcess, NULL, 0,
            (LPTHREAD_START_ROUTINE)GetProcAddress(GetModuleHandleA("kernel32.dll"), "LoadLibraryA"),
            remote, 0, NULL);

    DWORD loaded = 0;
    if (thread)
    {
        WaitForSingleObject(thread, INFINITE);
        GetExitCodeThread(thread, &loaded);
        CloseHandle(thread);
    }
    if (!loaded)
    {
        Fail("Could not load guidunit.dll into WoW.exe");
        TerminateProcess(process.hProcess, 1);
        return 1;
    }

    ResumeThread(process.hThread);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return 0;
}
