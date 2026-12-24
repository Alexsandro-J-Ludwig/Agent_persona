#pragma once

#include <openssl/evp.h>

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>

namespace FileEditRevision
{
    inline constexpr std::size_t maxFileBytes = 10 * 1024 * 1024;
    inline constexpr std::size_t maxRangeLines = 300;

    inline std::string make(std::string_view content, std::size_t start, std::size_t end)
    {
        unsigned char digest[EVP_MAX_MD_SIZE];
        unsigned int size = 0;
        if (EVP_Digest(content.data(), content.size(), digest, &size, EVP_sha256(), nullptr) != 1)
            throw std::runtime_error("Não foi possível identificar a revisão do arquivo");

        std::string revision = std::to_string(start) + "-" + std::to_string(end) + ":";
        constexpr char hex[] = "0123456789abcdef";
        for (unsigned int i = 0; i < size; ++i)
        {
            revision += hex[digest[i] >> 4];
            revision += hex[digest[i] & 15];
        }
        return revision;
    }
}
