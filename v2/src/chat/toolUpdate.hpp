#pragma once

#include <string>

struct ToolUpdate
{
    std::string id;
    std::string name;
    std::string status;
    std::string path;
    std::string chunk;
    bool finished = false;
    std::string output;
    std::string error;
};
