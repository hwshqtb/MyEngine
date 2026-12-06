# W7: the frame-driven world demo — a ui::world_t attached to a gui::window_t, a repeating timer
# advancing one shared state, and a 2D widget content root painting the world once per tick. It links
# ui (which links gui, metaobject and SDL3), so the demo drives exactly the paint, resize and interact
# path the ui tests assert on.
add_executable(game_demo main.cpp)
target_link_libraries(game_demo PRIVATE ui)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_link_options(game_demo PRIVATE -Wl,--allow-multiple-definition)
endif()
