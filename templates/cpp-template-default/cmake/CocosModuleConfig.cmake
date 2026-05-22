#/****************************************************************************
# Copyright (c) 2024 cocos2d-x.org
#
# CMake module for including generated module configuration.
# 
# This module includes the pre-generated module_config.cmake which contains
# compile definitions, include directories, and link libraries based on the
# enabled modules in modules.json.
# 
# To refresh the generated files after modifying modules.json, run:
#   python tools/gen_project_modules.py --project <project_root>
# or if using the build system:
#   cmake --build . --target refresh_modules
# ****************************************************************************/

if(NOT DEFINED COCOS_MODULE_CONFIG_INCLUDED)
set(COCOS_MODULE_CONFIG_INCLUDED TRUE)

# Determine the project root
if(NOT DEFINED COCOS_PROJECT_ROOT)
    set(COCOS_PROJECT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
endif()

# Include the generated module_config.cmake if it exists
set(MODULE_CONFIG_CMAKE "${COCOS_PROJECT_ROOT}/module_config.cmake")
if(EXISTS "${MODULE_CONFIG_CMAKE}")
    include("${MODULE_CONFIG_CMAKE}")
else()
    message(STATUS "module_config.cmake not found. Run 'python tools/gen_project_modules.py --project ${COCOS_PROJECT_ROOT}' to generate it.")
endif()

# Add a custom target to refresh the module configuration
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_FOUND)
    # Find gen_project_modules.py
    set(GEN_SCRIPT "${COCOS_PROJECT_ROOT}/tools/gen_project_modules.py")
    if(NOT EXISTS "${GEN_SCRIPT}")
        if(DEFINED COCOS2DX_ROOT_PATH)
            set(GEN_SCRIPT "${COCOS2DX_ROOT_PATH}/tools/gen_project_modules.py")
        endif()
    endif()
    
    if(EXISTS "${GEN_SCRIPT}")
        add_custom_target(refresh_modules
            COMMAND ${Python3_EXECUTABLE} "${GEN_SCRIPT}" --project "${COCOS_PROJECT_ROOT}"
            COMMENT "Refreshing module configuration from modules.json..."
        )
    endif()
endif()

endif()
