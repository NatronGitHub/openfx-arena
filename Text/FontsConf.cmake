# arena_bundle_fonts_conf(TARGET): Text/fonts.conf.in, configured with the system font folders of
# the platform, as Resources/fonts/fonts.conf of TARGET's bundle (BUNDLE_FONTS_CONF), for the
# Arena bundle (the root CMakeLists.txt) and the standalone Text bundle (Text/CMakeLists.txt).
function(arena_bundle_fonts_conf TARGET)
    if(APPLE)
        set(FC_FONTS_DIR "<dir>/System/Library/Fonts</dir><dir>/Library/Fonts</dir><dir>~/Library/Fonts</dir>")
        set(FC_CACHE_DIR "<cachedir>~/.cache/fontconfig</cachedir>")
    elseif(WIN32)
        set(FC_FONTS_DIR "<dir>WINDOWSFONTDIR</dir>")
        set(FC_CACHE_DIR "<cachedir>LOCAL_APPDATA_FONTCONFIG_CACHE</cachedir>")
    else()
        set(FC_FONTS_DIR "<dir>/usr/share/fonts/OTF</dir><dir>/usr/share/fonts/TTF</dir><dir>/usr/share/fonts/Type1</dir><dir>/usr/share/fonts/Speedo</dir><dir>/usr/share/fonts/cyrillic</dir><dir>/usr/share/fonts/misc</dir><dir prefix=\"xdg\">fonts</dir>")
        set(FC_CACHE_DIR "<cachedir prefix=\"xdg\">fontconfig</cachedir><cachedir>~/.fontconfig</cachedir>")
    endif()
    configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/fonts.conf.in" "${CMAKE_CURRENT_BINARY_DIR}/fonts.conf" @ONLY)
    ofx_plugin_resources(${TARGET} DESTINATION fonts "${CMAKE_CURRENT_BINARY_DIR}/fonts.conf")
endfunction()
