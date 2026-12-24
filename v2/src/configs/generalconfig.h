#ifndef GENERAL_CONFIG_H
#define GENERAL_CONFIG_H

#include <string_view>

namespace Config
{
    enum class Environment
    {
        Home,
        Work,
    };

    inline constexpr Environment ENVIRONMENT =
        Environment::Work;

    enum class Service
    {
        Llama,
        CPU,
        Search
    };

    constexpr std::string_view getRemoteHost(Service service = Service::Llama)
    {
        if (service == Service::CPU)
            return "https://cpu.incubebots.com";

        return service == Service::Search
                   ? "https://search.incubebots.com"
                   : "https://api.incubebots.com";
    }

    constexpr std::string_view getLocalHost(Service service = Service::Llama)
    {
        if (service == Service::CPU)
            return "http://127.0.0.1:9932";

        // 8888 = porta publicada no host pelo docker-compose do SearXNG
        return service == Service::Search
                   ? "http://localhost:8080"
                   : "http://127.0.0.1:9931";
    }

    constexpr std::string_view getLocalDrive()
    {
        return "C:\\";
    }
}

#endif
