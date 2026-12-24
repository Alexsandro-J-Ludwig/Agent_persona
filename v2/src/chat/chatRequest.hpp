#pragma once

#include <string>
#include <vector>

struct Attachment
{
    std::string name;
    std::string mime;
    std::string data;
};

struct Request
{
    std::string prompt;
    std::vector<Attachment> attachments;
    std::string model;
    std::string cognition;
};
