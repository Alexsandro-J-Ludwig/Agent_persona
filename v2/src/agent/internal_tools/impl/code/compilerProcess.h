#pragma once

#include <boost/version.hpp>
#if BOOST_VERSION >= 108600
#  include <boost/process/v1.hpp>
#include <boost/version.hpp>
#if BOOST_VERSION >= 108600
namespace bp = boost::process::v1;
#else
namespace bp = boost::process;
#endif
#else
#  include <boost/process.hpp>
namespace bp = boost::process;
#endif

#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// ====== PROCESSOS DE COMPILAÇÃO: SEM SHELL E COM DIAGNÓSTICOS LIMITADOS ======
namespace CompilerProcess
{
#include <boost/version.hpp>
#if BOOST_VERSION >= 108600
namespace bp = boost::process::v1;
#else
namespace bp = boost::process;
#endif
    inline std::mutex compilerMutex;

    struct Result
    {
        int exitCode = -1;
        std::string output;
        std::string error;
        bool executed = false;
        bool timedOut = false;
        bool truncated = false;
    };

    inline std::string find(const std::vector<std::string> &names)
    {
        for (const auto &name : names)
        {
            auto path = bp::search_path(name);
            if (!path.empty())
                return path.string();
        }
        return {};
    }

    inline Result run(const std::string &executable, const std::vector<std::string> &arguments)
    {
        // ====== UMA COMPILAÇÃO POR VEZ PARA NÃO SATURAR A MÁQUINA ======
        std::lock_guard lock(compilerMutex);
        Result result;
        try
        {
            bp::ipstream out, err;
            bp::group group;
            bp::child child(executable, bp::args(arguments), group,
                            bp::std_out > out, bp::std_err > err);

            bool outTruncated = false, errTruncated = false;
            auto drain = [](auto &stream, std::string &destination, bool &truncated)
            {
                char c;
                while (stream.get(c))
                {
                    if (destination.size() < 8192)
                        destination += c;
                    else
                        truncated = true;
                }
            };
            std::jthread outputReader([&] { drain(out, result.output, outTruncated); });
            std::jthread errorReader([&] { drain(err, result.error, errTruncated); });

            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(120);
            while (child.running() && std::chrono::steady_clock::now() < deadline)
                std::this_thread::sleep_for(std::chrono::milliseconds(20));

            if (child.running())
            {
                result.timedOut = true;
                group.terminate();
            }
            child.wait();
            result.exitCode = child.exit_code();
            result.executed = true;
            outputReader.join();
            errorReader.join();
            result.truncated = outTruncated || errTruncated;
        }
        catch (const std::exception &e)
        {
            result.error = e.what();
        }
        return result;
    }
}
