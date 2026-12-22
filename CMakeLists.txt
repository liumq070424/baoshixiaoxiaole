cmake_minimum_required(VERSION 3.20)
project(gem_crusher LANGUAGES C CXX)

# 语言标准：核心层 C99，允许成员把自己的 .c 换成 .cpp
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    add_compile_options(/utf-8 /W3)
endif()

# ---------------------------------------------------------------
# gem_core：BoardModel / MatchEngine / GameController 静态库
# 用 GLOB + CONFIGURE_DEPENDS，往 src/core 里新增/改名文件后
# VS 会自动重新配置，不用手动改 CMakeLists
# ---------------------------------------------------------------
file(GLOB GEM_CORE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/*.cpp"
)
if(NOT GEM_CORE_SOURCES)
    message(FATAL_ERROR "src/core 下没有 .c/.cpp 源文件")
endif()

file(GLOB GEM_CORE_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/gem/*.h"
)

# 头文件一并列进目标，VS 的“CMake 目标视图”才会把它们归到 gem_core 下
add_library(gem_core STATIC ${GEM_CORE_SOURCES} ${GEM_CORE_HEADERS} "include/gem/Types.h" "include/gem/MatchEngine.h" "include/gem/GameController.h" "src/core/MatchEngine.c")
target_include_directories(gem_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")

# ---------------------------------------------------------------
# gem_tests：控制台测试程序（tests/ 下有源文件才创建）
# ---------------------------------------------------------------
file(GLOB GEM_TEST_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp"
)
if(GEM_TEST_SOURCES)
    add_executable(gem_tests ${GEM_TEST_SOURCES})
    target_link_libraries(gem_tests PRIVATE gem_core)
    set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT gem_tests)
endif()

# ---------------------------------------------------------------
# gem_game：EasyX 图形窗口程序（src/view/ 有 main 才创建）
# 没装 EasyX 时可用 -DGEM_BUILD_GAME=OFF 关掉，或先只编 gem_core/gem_tests
# ---------------------------------------------------------------
option(GEM_BUILD_GAME "构建 EasyX 图形界面（需要已安装 EasyX）" ON)
if(GEM_BUILD_GAME)
    file(GLOB GEM_VIEW_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/view/*.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/view/*.cpp"
    )
    if(GEM_VIEW_SOURCES)
        add_executable(gem_game ${GEM_VIEW_SOURCES})
        target_include_directories(gem_game PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/view")
        target_link_libraries(gem_game PRIVATE gem_core gdiplus)

        find_path(EASYX_INCLUDE_DIR graphics.h
            PATHS
                "$ENV{EASYX_HOME}/include"
                "C:/Program Files (x86)/EasyX/include"
                "C:/Program Files/EasyX/include"
                "D:/EasyX/include"
        )
        if(EASYX_INCLUDE_DIR)
            target_include_directories(gem_game PRIVATE "${EASYX_INCLUDE_DIR}")
        else()
            message(WARNING "未找到 EasyX 的 graphics.h；装好 EasyX 后重新配置，或把 GEM_BUILD_GAME 设为 OFF 只编核心库与测试")
        endif()
    endif()
endif()
