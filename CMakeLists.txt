cmake_minimum_required(VERSION 3.20)

project(VICEBooster VERSION 2.4 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(VICEBooster WIN32
    main.cpp
)

target_compile_definitions(VICEBooster PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

target_compile_options(VICEBooster PRIVATE
    /permissive-
    /EHsc
)

target_link_libraries(VICEBooster PRIVATE
    Psapi
    DXGI
    Shell32
    Ole32
    Comctl32
    Msimg32
    Comdlg32
)

if(MSVC)
    set_property(
        TARGET VICEBooster
        PROPERTY VS_DEBUGGER_WORKING_DIRECTORY
        "${CMAKE_CURRENT_SOURCE_DIR}"
    )
endif()