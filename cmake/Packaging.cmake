include(GNUInstallDirs)

if(POLICY CMP0177)
    cmake_policy(SET CMP0177 NEW)
endif()

function(darkeye_configure_packaging target)
    get_target_property(is_bundle ${target} MACOSX_BUNDLE)
    if(APPLE AND is_bundle)
        set(resource_dir "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources")
        set(resource_install_dir "${target}.app/Contents/Resources")
    else()
        set(resource_dir "$<TARGET_FILE_DIR:${target}>")
        set(resource_install_dir "${CMAKE_INSTALL_BINDIR}")
    endif()
    if(NOT "${ARGV1}" STREQUAL "NO_INSTALL")
        add_custom_target(${target}_runtime_resources
            COMMAND "${CMAKE_COMMAND}" -E rm -rf "${resource_dir}/docs"
            COMMAND "${CMAKE_COMMAND}" -E copy_directory "${PROJECT_SOURCE_DIR}/docs" "${resource_dir}/docs"
            COMMAND "${CMAKE_COMMAND}" -E copy_directory
                "${PROJECT_SOURCE_DIR}/apps/mosaic/extensions/chrome_capture" "${resource_dir}/extensions/chrome_capture"
            COMMAND "${CMAKE_COMMAND}" -E copy_directory
                "${PROJECT_SOURCE_DIR}/apps/mosaic/extensions/firefox_capture" "${resource_dir}/extensions/firefox_capture"
            COMMENT "Copying local help documents for ${target}"
            VERBATIM
        )
        add_dependencies(${target} ${target}_runtime_resources)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_directory "${PROJECT_SOURCE_DIR}/avwiki" "${resource_dir}/avwiki"
            VERBATIM
        )
    endif()

    # --------------------------------
    # 开发阶段：让 build 目录中的程序可以直接运行
    # --------------------------------
    if(WIN32 AND DARKEYE_DEPLOY_QT_RUNTIME)
        unset(DARKEYE_WINDEPLOYQT_EXECUTABLE CACHE)
        find_program(DARKEYE_WINDEPLOYQT_EXECUTABLE
            NAMES windeployqt windeployqt6
            HINTS "${DARKEYE_QT_BIN_DIR}"
            NO_DEFAULT_PATH
            NO_CACHE
            REQUIRED
        )

        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${DARKEYE_WINDEPLOYQT_EXECUTABLE}"
                "$<$<CONFIG:Debug>:--debug>"
                "$<$<NOT:$<CONFIG:Debug>>:--release>"
                --no-translations
                --no-quick-import
                --dir "$<TARGET_FILE_DIR:${target}>"
                "$<TARGET_FILE:${target}>"
            COMMENT "Deploying Qt runtime beside ${target}"
            COMMAND_EXPAND_LISTS
            VERBATIM
        )
    endif()

    # Development tools need build-tree runtime deployment, but no install payload.
    if("${ARGV1}" STREQUAL "NO_INSTALL")
        return()
    endif()

    # --------------------------------
    # install：安装程序本身
    # --------------------------------
    install(
        TARGETS ${target}
        BUNDLE DESTINATION .
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    )

    # Each platform supplies one native executable in resources.
    # macOS supplies its native updater without an extension.
    if(WIN32)
        set(updater_name "updater.exe")
    else()
        set(updater_name "updater")
    endif()
    if(EXISTS "${PROJECT_SOURCE_DIR}/resources/${updater_name}")
        set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS
            "${PROJECT_SOURCE_DIR}/resources/${updater_name}")
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${PROJECT_SOURCE_DIR}/resources/${updater_name}"
                "$<TARGET_FILE_DIR:${target}>/${updater_name}"
            VERBATIM)
    endif()
    if(APPLE AND is_bundle)
        set(updater_install_dir "${target}.app/Contents/MacOS")
    else()
        set(updater_install_dir "${CMAKE_INSTALL_BINDIR}")
    endif()
    # Missing artifacts intentionally fail at install time, not during normal
    # development builds. PROGRAMS also sets executable permissions on Unix.
    install(PROGRAMS
        "${PROJECT_SOURCE_DIR}/resources/${updater_name}"
        DESTINATION "${updater_install_dir}")

    # Qt's deployment script only installs Qt runtime files. msdfgen is a
    # shared vcpkg dependency, so install both imported DLLs and recursively
    # collect their non-system dependencies (FreeType, PNG, zlib, and so on).
    if(WIN32)
        install(
            IMPORTED_RUNTIME_ARTIFACTS
                msdfgen::msdfgen-core
                msdfgen::msdfgen-ext
            RUNTIME_DEPENDENCY_SET darkeye_msdfgen_runtime_dependencies
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        )

        install(
            RUNTIME_DEPENDENCY_SET darkeye_msdfgen_runtime_dependencies
            DIRECTORIES
                "$<$<CONFIG:Debug>:${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/debug/bin>"
                "$<$<NOT:$<CONFIG:Debug>>:${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin>"
            PRE_EXCLUDE_REGEXES
                "^api-ms-"
                "^ext-ms-"
            POST_EXCLUDE_REGEXES
                "^[A-Za-z]:[/\\\\][Ww][Ii][Nn][Dd][Oo][Ww][Ss][/\\\\][Ss][Yy][Ss][Tt][Ee][Mm]32[/\\\\].*"
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        )
    endif()

    # Read-only seeds: runtime edits and downloads live in user data.
    if(APPLE AND is_bundle)
        # Installing a bundle can carry an older build-tree copy.
        install(CODE "file(REMOVE_RECURSE \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${resource_install_dir}/config/people-seed\" \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${resource_install_dir}/docs\")")
    endif()
    install(DIRECTORY "${PROJECT_SOURCE_DIR}/avwiki" "${PROJECT_SOURCE_DIR}/config"
        DESTINATION "${resource_install_dir}" PATTERN "people-seed" EXCLUDE)
    install(DIRECTORY "${PROJECT_SOURCE_DIR}/docs" DESTINATION "${resource_install_dir}"
        PATTERN ".DS_Store" EXCLUDE)
    install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" DESTINATION "${resource_install_dir}")
    install(FILES "${PROJECT_SOURCE_DIR}/libs/render3d/third_party/cgltf/LICENSE"
        DESTINATION "${resource_install_dir}/licenses/cgltf")
    if(VCPKG_INSTALLED_DIR AND VCPKG_TARGET_TRIPLET)
        install(DIRECTORY "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/"
            DESTINATION "${resource_install_dir}/licenses"
            FILES_MATCHING PATTERN copyright)
    endif()
    find_path(DARKEYE_QT_LICENSE_DIR NAMES LICENSE LICENSE.LGPL3 LGPL-3.0-only.txt
        HINTS "${DARKEYE_QT_PREFIX}/licenses" "${DARKEYE_QT_PREFIX}/../../Licenses"
        NO_DEFAULT_PATH)
    if(DARKEYE_QT_LICENSE_DIR)
        install(DIRECTORY "${DARKEYE_QT_LICENSE_DIR}/"
            DESTINATION "${resource_install_dir}/licenses/qt")
    endif()
    install(DIRECTORY "${DARKEYE_QT_PREFIX}/licenses/"
        DESTINATION "${resource_install_dir}/licenses/qt" OPTIONAL)

    # --------------------------------
    # install：部署 Qt DLL / plugins
    # --------------------------------
    qt_generate_deploy_app_script(
        TARGET ${target}
        OUTPUT_SCRIPT deploy_script
        NO_TRANSLATIONS
    )

    if(APPLE AND is_bundle)
        # macdeployqt runs otool on every entry in MacOS. The CLI install
        # step restores the skill link after deployment.
        install(CODE "file(REMOVE \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${target}.app/Contents/MacOS/SKILL.md\")")
    endif()
    install(SCRIPT "${deploy_script}")

endfunction()

# Installs a console helper beside the main executable. On macOS the helper is
# placed directly in Darkeye.app/Contents/MacOS (not a separate .app bundle);
# on Windows it is a console executable in the same directory as Darkeye.exe.
function(darkeye_configure_cli_helper helper_target main_target)
    set(skill "${PROJECT_SOURCE_DIR}/docs/SKILL.md")
    set(skill_path "$<TARGET_FILE_DIR:${main_target}>/SKILL.md")
    if(APPLE)
        set(helper_install_dir "${main_target}.app/Contents/MacOS")
        # codesign treats regular files in Contents/MacOS as nested code.
        # Keep the document in Resources/docs and install the relative link.
        set(skill_command create_symlink "../Resources/docs/SKILL.md")
        install(FILES "${skill_path}" DESTINATION "${helper_install_dir}")
    else()
        set(helper_install_dir "${CMAKE_INSTALL_BINDIR}")
        set(skill_command copy_if_different "${skill}")
        install(FILES "${skill}" DESTINATION "${helper_install_dir}")
    endif()
    # Refresh even when only the Markdown changed and no relink is needed.
    add_custom_target(${helper_target}_skill
        COMMAND "${CMAKE_COMMAND}" -E make_directory
            "$<TARGET_FILE_DIR:${helper_target}>" "$<TARGET_FILE_DIR:${main_target}>"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${skill}" "$<TARGET_FILE_DIR:${helper_target}>/SKILL.md"
        COMMAND "${CMAKE_COMMAND}" -E ${skill_command} "${skill_path}"
        DEPENDS "${skill}"
        VERBATIM)
    if(APPLE)
        add_dependencies(${helper_target}_skill ${main_target}_runtime_resources)
    endif()
    add_dependencies(${helper_target} ${helper_target}_skill)
    add_custom_command(TARGET ${helper_target} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${main_target}>"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:${helper_target}>"
            "$<TARGET_FILE_DIR:${main_target}>/$<TARGET_FILE_NAME:${helper_target}>"
        COMMENT "Copying ${helper_target} beside ${main_target}"
        VERBATIM)
    install(TARGETS ${helper_target} RUNTIME DESTINATION "${helper_install_dir}")
endfunction()
