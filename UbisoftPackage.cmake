function(ubisoft_package package)
    set(src "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
    add_executable(UbisoftStorePlugin "${src}/main.cpp")
    target_link_libraries(UbisoftStorePlugin PRIVATE Qt6::Core Qt6::Network advapi32)
    target_compile_features(UbisoftStorePlugin PRIVATE cxx_std_17)
    set_target_properties(UbisoftStorePlugin PROPERTIES OUTPUT_NAME plugin RUNTIME_OUTPUT_DIRECTORY "${package}")
    add_custom_target(UbisoftPackage ALL
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${src}/manifest.json" "${package}/manifest.json"
        DEPENDS UbisoftStorePlugin VERBATIM)
endfunction()

function(ubisoft_distribution package destination)
    set(src "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
    install(TARGETS UbisoftStorePlugin RUNTIME DESTINATION "${destination}")
    install(FILES "${src}/manifest.json" DESTINATION "${destination}")
endfunction()
