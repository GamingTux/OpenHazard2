if(UNIX AND NOT APPLE)
    configure_file(
        misc/linux/com.openhazard2.desktop.in
        ${CMAKE_BINARY_DIR}/misc/linux/com.openhazard2.desktop
        @ONLY
    )

    install(FILES ${CMAKE_BINARY_DIR}/misc/linux/com.openhazard2.desktop DESTINATION ${INSTALL_DATADIR_FULL}/applications)
    install(FILES misc/linux/com.openhazard2.metainfo.xml DESTINATION ${INSTALL_DATADIR_FULL}/metainfo)
    install(FILES misc/openhazard2.svg DESTINATION ${INSTALL_DATADIR_FULL}/icons/hicolor/symbolic/apps/ RENAME com.openhazard2.svg)
endif()
