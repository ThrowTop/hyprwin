foreach(variable VERSION EXE PDB RUNTIME_DIR SOURCE_DIR OUTPUT_DIR)
  if(NOT DEFINED ${variable} OR "${${variable}}" STREQUAL "")
    message(FATAL_ERROR "${variable} is required")
  endif()
endforeach()

set(required_files
  "${EXE}"
  "${PDB}"
  "${RUNTIME_DIR}/lua51.dll"
  "${RUNTIME_DIR}/d3dcompiler_47.dll"
  "${RUNTIME_DIR}/shaders/hyprwin_shader_api.hlsl"
  "${SOURCE_DIR}/.luarc.json"
  "${SOURCE_DIR}/hw_annotations.lua"
)
foreach(path IN LISTS required_files)
  if(NOT EXISTS "${path}")
    message(FATAL_ERROR "Required package file does not exist: ${path}")
  endif()
endforeach()

set(package_name "hyprwin-${VERSION}-windows-x64")
set(stage_root "${OUTPUT_DIR}/stage")
set(package_dir "${stage_root}/${package_name}")
set(archive "${OUTPUT_DIR}/${package_name}.zip")

file(REMOVE_RECURSE "${package_dir}")
file(MAKE_DIRECTORY "${package_dir}")

file(COPY_FILE "${EXE}" "${package_dir}/hyprwin.exe" ONLY_IF_DIFFERENT)
file(COPY_FILE "${RUNTIME_DIR}/lua51.dll" "${package_dir}/lua51.dll" ONLY_IF_DIFFERENT)
file(COPY_FILE "${SOURCE_DIR}/.luarc.json" "${package_dir}/.luarc.json" ONLY_IF_DIFFERENT)
file(COPY_FILE "${SOURCE_DIR}/hw_annotations.lua" "${package_dir}/hw_annotations.lua" ONLY_IF_DIFFERENT)
file(MAKE_DIRECTORY "${package_dir}/shaders")
file(COPY_FILE
  "${RUNTIME_DIR}/shaders/hyprwin_shader_api.hlsl"
  "${package_dir}/shaders/hyprwin_shader_api.hlsl"
  ONLY_IF_DIFFERENT
)

file(COPY_FILE
  "${RUNTIME_DIR}/d3dcompiler_47.dll"
  "${package_dir}/d3dcompiler_47.dll"
  ONLY_IF_DIFFERENT
)

# HyprWin and LuaJIT link the Visual C++ runtime dynamically, and Windows does not include it.
file(TO_CMAKE_PATH "$ENV{VCToolsRedistDir}" redist_dir)
file(GLOB crt_dir "${redist_dir}/x64/Microsoft.VC*.CRT")
foreach(name IN ITEMS msvcp140 msvcp140_atomic_wait vcruntime140 vcruntime140_1)
  if(NOT EXISTS "${crt_dir}/${name}.dll")
    message(FATAL_ERROR "${name}.dll was not found. Package from an x64 Visual Studio developer environment.")
  endif()
  file(COPY_FILE "${crt_dir}/${name}.dll" "${package_dir}/${name}.dll" ONLY_IF_DIFFERENT)
endforeach()

file(REMOVE "${archive}")
file(ARCHIVE_CREATE
  OUTPUT "${archive}"
  PATHS "${package_name}"
  WORKING_DIRECTORY "${stage_root}"
  FORMAT zip
  COMPRESSION Deflate
  COMPRESSION_LEVEL 9
  THREADS 0
)

message(STATUS "Created ${archive}")

# Debuggers look for the name the program was linked with.
file(COPY_FILE "${PDB}" "${OUTPUT_DIR}/hyprwin.pdb")

find_program(ISCC ISCC
  PATHS "$ENV{LOCALAPPDATA}/Programs/Inno Setup 7" "$ENV{ProgramFiles}/Inno Setup 7"
  NO_DEFAULT_PATH
  REQUIRED
)
file(TO_NATIVE_PATH "${package_dir}" setup_source)
file(TO_NATIVE_PATH "${OUTPUT_DIR}" setup_output)
file(TO_NATIVE_PATH "${SOURCE_DIR}/src/res/hw.ico" setup_icon)
file(TO_NATIVE_PATH "${SOURCE_DIR}/installer/hyprwin.iss" setup_script)
execute_process(
  COMMAND "${ISCC}" /Qp
    "/DAppVersion=${VERSION}"
    "/DSourceDir=${setup_source}"
    "/DOutputDir=${setup_output}"
    "/DIconFile=${setup_icon}"
    "${setup_script}"
  COMMAND_ERROR_IS_FATAL ANY
)
message(STATUS "Created ${OUTPUT_DIR}/HyprWin-Setup.exe")
