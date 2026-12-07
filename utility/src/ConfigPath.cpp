#include "realtimenet/utility/internal/ConfigPath.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include <system_error>

namespace realtimenet
{
    namespace
    {
        // 실패하면 빈 경로
        std::filesystem::path executableDirectory()
        {
#ifdef _WIN32
            wchar_t buffer[MAX_PATH];
            const DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);

            if (length == 0 || length == MAX_PATH)
            {
                return {};
            }

            return std::filesystem::path(buffer, buffer + length).parent_path();
#else
            std::error_code ec;
            const std::filesystem::path executable = std::filesystem::read_symlink("/proc/self/exe", ec);
            return ec ? std::filesystem::path() : executable.parent_path();
#endif
        }
    } // namespace

    std::filesystem::path resolveConfigPath(const std::string &path, const char *defaultName)
    {
        if (!path.empty())
        {
            return path;
        }

        return executableDirectory() / defaultName;
    }
} // namespace realtimenet
