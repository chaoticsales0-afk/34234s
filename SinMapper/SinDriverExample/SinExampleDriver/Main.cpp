//=============================================================================
// SinDriverExample\main.cpp - COMPLETE WORKING DRIVER
//=============================================================================
#include <ntifs.h>
#include <ntstrsafe.h>

#define SHARED_MEMORY_SIZE 0x1000
#define SHARED_MEMORY_TAG 'ShrD'
#define SHARED_SECTION_NAME L"\\BaseNamedObjects\\EftSharedMemory"

typedef struct _SHARED_MEMORY {
    volatile LONG Command;
    volatile LONG ProcessId;
    volatile ULONG64 Address;
    volatile ULONG Size;
    UCHAR Data[0x1000 - 32];
} SHARED_MEMORY, * PSHARED_MEMORY;

#define CMD_NONE    0
#define CMD_READ    1
#define CMD_WRITE   2
#define CMD_EXIT    3

PSHARED_MEMORY g_SharedMemory = NULL;
HANDLE g_SectionHandle = NULL;
KEVENT g_CommandEvent;
LARGE_INTEGER g_SectionSize;

//=============================================================================
// Read memory from any process using direct method
//=============================================================================
NTSTATUS ReadProcessMemoryById(HANDLE ProcessId, ULONG64 Address, PVOID Buffer, ULONG Size) {
    PEPROCESS TargetProcess = NULL;
    NTSTATUS status;
    KAPC_STATE apcState;

    // Find target process
    status = PsLookupProcessByProcessId(ProcessId, &TargetProcess);
    if (!NT_SUCCESS(status)) {
        DbgPrint("BEKernelDriver: PsLookupProcessByProcessId failed: 0x%X\n", status);
        return status;
    }

    __try {
        // Attach to the target process's address space
        KeStackAttachProcess(TargetProcess, &apcState);

        // Now we can directly access the process's memory
        RtlCopyMemory(Buffer, (const VOID*)Address, Size);

        // Detach from the process
        KeUnstackDetachProcess(&apcState);

        status = STATUS_SUCCESS;
        DbgPrint("BEKernelDriver: Direct memory read successful: %lu bytes\n", Size);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        status = GetExceptionCode();
        DbgPrint("BEKernelDriver: Exception during memory read: 0x%X\n", status);
    }

    ObDereferenceObject(TargetProcess);
    return status;
}

//=============================================================================
// Worker thread
//=============================================================================
VOID WorkerThread(PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);

    DbgPrint("BEKernelDriver: Worker thread started\n");

    LARGE_INTEGER timeout;
    timeout.QuadPart = -10000000; // 1 second

    while (TRUE) {
        NTSTATUS waitStatus = KeWaitForSingleObject(
            &g_CommandEvent,
            Executive,
            KernelMode,
            FALSE,
            &timeout
        );

        if (waitStatus == STATUS_SUCCESS && g_SharedMemory) {
            LONG cmd = InterlockedExchange(&g_SharedMemory->Command, CMD_NONE);

            switch (cmd) {
            case CMD_READ: {
                DbgPrint("BEKernelDriver: READ command - PID: %lu, Addr: %p, Size: %lu\n",
                    g_SharedMemory->ProcessId,
                    (void*)g_SharedMemory->Address,
                    g_SharedMemory->Size);

                // Validate size
                if (g_SharedMemory->Size > 0 && g_SharedMemory->Size <= 0x1000 - 32) {
                    // READ FROM PROCESS MEMORY using direct method!
                    NTSTATUS readStatus = ReadProcessMemoryById(
                        (HANDLE)(ULONG_PTR)g_SharedMemory->ProcessId,
                        g_SharedMemory->Address,
                        (PVOID)g_SharedMemory->Data,
                        g_SharedMemory->Size
                    );

                    DbgPrint("BEKernelDriver: Read result: 0x%X\n", readStatus);

                    if (!NT_SUCCESS(readStatus)) {
                        // Fill with pattern so we know read failed
                        for (ULONG i = 0; i < g_SharedMemory->Size; i++) {
                            g_SharedMemory->Data[i] = 0xCC; // Debug pattern
                        }
                    }
                }
                break;
            }

            case CMD_EXIT:
                DbgPrint("BEKernelDriver: EXIT command\n");
                return;
            }
            KeSetEvent(&g_CommandEvent, IO_NO_INCREMENT, FALSE);
        }
    }
}

//=============================================================================
// Heartbeat thread
//=============================================================================
VOID HeartbeatThread(PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    LARGE_INTEGER timeout;
    timeout.QuadPart = -10000000;

    int counter = 0;
    while (TRUE) {
        DbgPrint("BEKernelDriver: Heartbeat #%d\n", ++counter);
        KeDelayExecutionThread(KernelMode, FALSE, &timeout);
    }
}

//=============================================================================
// Create shared section
//=============================================================================
NTSTATUS CreateSharedSection() {
    NTSTATUS status;
    UNICODE_STRING sectionName;
    OBJECT_ATTRIBUTES objectAttributes;
    SIZE_T viewSize = 0;
    LARGE_INTEGER sectionSize;

    DbgPrint("BEKernelDriver: Creating shared section\n");

    sectionSize.QuadPart = SHARED_MEMORY_SIZE;
    RtlInitUnicodeString(&sectionName, SHARED_SECTION_NAME);
    InitializeObjectAttributes(&objectAttributes, &sectionName, OBJ_KERNEL_HANDLE, NULL, NULL);

    status = ZwCreateSection(
        &g_SectionHandle,
        SECTION_ALL_ACCESS,
        &objectAttributes,
        &sectionSize,
        PAGE_READWRITE,
        SEC_COMMIT,
        NULL
    );

    if (!NT_SUCCESS(status)) {
        DbgPrint("BEKernelDriver: ZwCreateSection failed: 0x%X\n", status);
        return status;
    }

    viewSize = SHARED_MEMORY_SIZE;
    status = ZwMapViewOfSection(
        g_SectionHandle,
        ZwCurrentProcess(),
        (PVOID*)&g_SharedMemory,
        0,
        0,
        NULL,
        &viewSize,
        ViewShare,
        0,
        PAGE_READWRITE
    );

    if (!NT_SUCCESS(status)) {
        DbgPrint("BEKernelDriver: ZwMapViewOfSection failed: 0x%X\n", status);
        ZwClose(g_SectionHandle);
        return status;
    }

    DbgPrint("BEKernelDriver: Shared memory mapped at 0x%p\n", g_SharedMemory);
    RtlZeroMemory(g_SharedMemory, SHARED_MEMORY_SIZE);
    g_SharedMemory->Command = CMD_NONE;

    return STATUS_SUCCESS;
}

//=============================================================================
// Driver Entry
//=============================================================================
extern "C" NTSTATUS DriverEntry(ULONG_PTR mappedImageBase, ULONG mappedImageSize)
{
    UNREFERENCED_PARAMETER(mappedImageBase);
    UNREFERENCED_PARAMETER(mappedImageSize);

    DbgPrint("========== BEKernelDriver: ENTRY POINT REACHED ==========\n");

    KeInitializeEvent(&g_CommandEvent, NotificationEvent, FALSE);

    NTSTATUS status = CreateSharedSection();
    if (!NT_SUCCESS(status)) {
        DbgPrint("BEKernelDriver: CreateSharedSection failed: 0x%X\n", status);
        return status;
    }

    HANDLE hThread;
    status = PsCreateSystemThread(&hThread, THREAD_ALL_ACCESS, NULL, NULL,
        NULL, WorkerThread, NULL);
    if (NT_SUCCESS(status)) {
        ZwClose(hThread);
        DbgPrint("BEKernelDriver: Worker thread created\n");
    }

    status = PsCreateSystemThread(&hThread, THREAD_ALL_ACCESS, NULL, NULL,
        NULL, HeartbeatThread, NULL);
    if (NT_SUCCESS(status)) {
        ZwClose(hThread);
        DbgPrint("BEKernelDriver: Heartbeat thread created\n");
    }

    DbgPrint("========== BEKernelDriver: READY ==========\n");
    return STATUS_SUCCESS;
}