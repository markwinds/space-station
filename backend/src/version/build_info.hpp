#pragma once

#include <string_view>

namespace spacestation
{
struct BuildInfo
{
    std::string_view version;
    std::string_view git_commit;
    std::string_view git_commit_date;
    std::string_view build_time;
    std::string_view platform;
};

const BuildInfo& GetBuildInfo();
} // namespace spacestation
