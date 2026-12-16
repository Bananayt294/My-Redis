#pragma once

#include "database.hpp"
#include <string>
#include <vector>

void dispatch_command(
    const std::vector<std::string>& args,
    Database& database,
    std::string& response
);