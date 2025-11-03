cmake_minimum_required(VERSION 3.22) # CMake version check
project(app)                         # Create project "app"
set(CMAKE_CXX_STANDARD 20)           # Enable C++20 standard

add_executable(app "main.cpp")

if(EMSCRIPTEN)
  set_target_properties(app PROPERTIES SUFFIX ".html")
  # target_link_libraries(app PRIVATE emdawnwebgpu_cpp webgpu_glfw)
  target_link_libraries(app PRIVATE
    # webgpu_glfw
  )
  target_link_options(app PRIVATE
    "-sASYNCIFY=1"
    "--use-port=contrib.glfw3"
    "--use-port=emdawnwebgpu"
    # "-sUSE_GLFW=3"
  )
else()
  set(DAWN_FETCH_DEPENDENCIES ON)
  set(DAWN_BUILD_MONOLITHIC_LIBRARY STATIC)
  add_subdirectory("dawn" EXCLUDE_FROM_ALL)
  
  target_link_libraries(app PRIVATE webgpu_dawn webgpu_glfw glfw)
endif()
