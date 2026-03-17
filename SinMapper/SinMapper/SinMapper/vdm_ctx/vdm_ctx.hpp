#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <thread>
#include <atomic>
#include <mutex>
#include <cstdint>

namespace vdm
{
	// Syscall hook configuration
	constexpr std::pair<const char*, const char*> syscall_hook = { "NtShutdownSystem", "ntdll.dll" };

	// Global variables
	inline std::atomic<bool> is_page_found = false;
	inline std::atomic<void*> syscall_address = nullptr;
	inline std::uint16_t nt_page_offset;
	inline std::uint32_t nt_rva;
	inline std::uint8_t* ntoskrnl;

	// Forward declarations for physical memory functions
	bool read_phys(std::uintptr_t address, void* buffer, std::size_t size);
	bool write_phys(std::uintptr_t address, void* buffer, std::size_t size);

	// Main VDM context class
	class vdm_ctx
	{
	public:
		// Constructor/Destructor
		vdm_ctx();
		~vdm_ctx();

		// Core memory operations
		bool rkm(void* dst, void* src, std::size_t size);
		bool wkm(void* dst, void* src, std::size_t size);

		// Syscall template - FIXED SYNTAX
		template <typename Ret, typename... Args>
		__forceinline Ret syscall(void* addr, Args... args)
		{
			static const auto proc = GetProcAddress(
				LoadLibraryA(syscall_hook.second),
				syscall_hook.first
			);

			if (!proc || !vdm::syscall_address.load())
				return Ret();

			static std::mutex syscall_mutex;
			syscall_mutex.lock();

			// jmp [rip+0x0] instruction
			std::uint8_t jmp_code[] =
			{
				0xff, 0x25, 0x00, 0x00,
				0x00, 0x00, 0x00, 0x00,
				0x00, 0x00, 0x00, 0x00,
				0x00, 0x00
			};

			std::uint8_t orig_bytes[sizeof(jmp_code)];
			*reinterpret_cast<void**>(jmp_code + 6) = addr;

			// Save original bytes
			if (!vdm::read_phys(reinterpret_cast<std::uintptr_t>(vdm::syscall_address.load()), orig_bytes, sizeof(orig_bytes)))
			{
				syscall_mutex.unlock();
				return Ret();
			}

			// Write our hook
			if (!vdm::write_phys(reinterpret_cast<std::uintptr_t>(vdm::syscall_address.load()), jmp_code, sizeof(jmp_code)))
			{
				syscall_mutex.unlock();
				return Ret();
			}

			// Cast to function pointer and call
			typedef Ret(WINAPI* FuncType)(Args...);
			FuncType func = (FuncType)proc;
			Ret result = func(args...);

			// Restore original bytes
			vdm::write_phys(reinterpret_cast<std::uintptr_t>(vdm::syscall_address.load()), orig_bytes, sizeof(orig_bytes));

			syscall_mutex.unlock();
			return result;
		}

		// Template for reading any type from kernel memory
		template <typename T>
		__forceinline T read_kernel(std::uintptr_t addr)
		{
			T buffer = { 0 };
			this->rkm(&buffer, reinterpret_cast<void*>(addr), sizeof(T));
			return buffer;
		}

		// Template for writing any type to kernel memory
		template <typename T>
		__forceinline bool write_kernel(std::uintptr_t addr, const T& value)
		{
			return this->wkm(reinterpret_cast<void*>(addr), const_cast<void*>(reinterpret_cast<const void*>(&value)), sizeof(T));
		}
	};

	// Driver loading functions
	bool load_drv();
	bool unload_drv();
}