#pragma once

#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <streambuf>
#include <string>

namespace Log
{
    inline std::mutex mutex;
    inline std::ofstream file;

    inline void write(const char *tag, const std::string &message)
    {
        const auto now = std::chrono::system_clock::now();
        const std::time_t time = std::chrono::system_clock::to_time_t(now);
        std::tm local{};
#ifdef _WIN32
        localtime_s(&local, &time);
#else
        localtime_r(&time, &local);
#endif
        std::lock_guard lock(mutex);
        if (!file.is_open())
            return;
        std::istringstream lines(message);
        std::string line;
        while (std::getline(lines, line))
            file << '[' << std::put_time(&local, "%Y-%m-%d|%H:%M:%S")
                 << " #" << tag << "] " << line << '\n';
        file.flush();
    }

    class SystemBuffer : public std::streambuf
    {
        int overflow(int ch) override
        {
            if (ch == traits_type::eof())
                return traits_type::not_eof(ch);
            auto &line = currentLine();
            if (ch == '\n')
            {
                if (!line.empty())
                {
                    const char *tag = line.rfind("[RECOVERY]", 0) == 0                               ? "RECOVERY"
                                      : line.rfind("[TTS", 0) == 0 || line.rfind("[Speach]", 0) == 0 ? "TTS"
                                                                                                     : "SYSTEM";
                    write(tag, line);
                }
                line.clear();
            }
            else
                line.push_back(static_cast<char>(ch));
            return ch;
        }

        static std::string &currentLine()
        {
            thread_local std::string line;
            return line;
        }
    };
}
