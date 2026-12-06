find_package(Git QUIET)

set(GIT_COMMIT "unknown")
set(GIT_COMMIT_DATE "")

if(GIT_FOUND)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" rev-parse --short HEAD
        WORKING_DIRECTORY "${PROJECT_ROOT}"
        OUTPUT_VARIABLE _git_sha
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
        RESULT_VARIABLE _git_sha_rc
    )
    if(_git_sha_rc EQUAL 0 AND NOT "${_git_sha}" STREQUAL "")
        set(GIT_COMMIT "${_git_sha}")
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" status --porcelain --untracked-files=no
            WORKING_DIRECTORY "${PROJECT_ROOT}"
            OUTPUT_VARIABLE _git_dirty
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
        )
        if(NOT "${_git_dirty}" STREQUAL "")
            set(GIT_COMMIT "${GIT_COMMIT}-dirty")
        endif()
    endif()

    execute_process(
        COMMAND "${GIT_EXECUTABLE}" log -1 --format=%cI
        WORKING_DIRECTORY "${PROJECT_ROOT}"
        OUTPUT_VARIABLE _git_date
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
        RESULT_VARIABLE _git_date_rc
    )
    if(_git_date_rc EQUAL 0)
        set(GIT_COMMIT_DATE "${_git_date}")
    endif()
endif()

string(TIMESTAMP BUILD_TIME "%Y-%m-%dT%H:%M:%SZ" UTC)

set(PLATFORM_LABEL "${TARGET_PLATFORM}")
if(NOT "${TARGET_ARCH}" STREQUAL "")
    set(PLATFORM_LABEL "${TARGET_PLATFORM} ${TARGET_ARCH}")
endif()

set(_content "#include \"version/build_info.hpp\"

namespace spacestation
{
const BuildInfo& GetBuildInfo()
{
    static constexpr BuildInfo kInfo{
        .version = \"0.1.0\",
        .git_commit = \"${GIT_COMMIT}\",
        .git_commit_date = \"${GIT_COMMIT_DATE}\",
        .build_time = \"${BUILD_TIME}\",
        .platform = \"${PLATFORM_LABEL}\",
    };
    return kInfo;
}
} // namespace spacestation
")

file(WRITE "${OUTPUT_CPP}" "${_content}")
