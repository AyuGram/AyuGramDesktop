# This file is part of Telegram Desktop,
# the official desktop application for the Telegram messaging service.
#
# For license and copyright information please follow this link:
# https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL

function(generate_update_keys target_name update_loc)
    set(gen_dst ${CMAKE_CURRENT_BINARY_DIR}/gen)
    file(MAKE_DIRECTORY ${gen_dst})

    set(gen_files ${gen_dst}/update_keys_data.h)
    set(gen_script ${CMAKE_CURRENT_SOURCE_DIR}/cmake/update_keys_header.cmake)

    if (update_loc)
        set(root_pem "${update_loc}/root-public.pem")
        set(manifest "${update_loc}/manifest.min.json")
        set(manifest_sig "${update_loc}/manifest.sig")
        set(inputs "${root_pem}" "${manifest}" "${manifest_sig}")
    endif()
    set(selection "${gen_dst}/update_keys_directory.txt")
    file(CONFIGURE OUTPUT "${selection}" CONTENT "@update_loc@")

    add_custom_command(
    OUTPUT "${gen_files}"
    COMMAND "${CMAKE_COMMAND}"
        "-Droot_pem=${root_pem}"
        "-Dmanifest=${manifest}"
        "-Dmanifest_sig=${manifest_sig}"
        "-Doutput=${gen_files}"
        -P "${gen_script}"
    COMMENT "Generating update keys header (${target_name})"
    DEPENDS "${gen_script}" "${selection}" ${inputs}
    VERBATIM
    )
    generate_target(${target_name} update_keys ${gen_files} "${gen_files}" ${gen_dst})
endfunction()
