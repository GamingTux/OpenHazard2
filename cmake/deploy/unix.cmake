    # Configure the .desktop entries with the arch suffix
    configure_file(
    misc/linux/com.openhazard2.desktop.in
    ${CMAKE_BINARY_DIR}/misc/linux/com.openhazard2.desktop
    @ONLY
    )
    configure_file(
    misc/linux/com.openhazard2b.desktop.in
    ${CMAKE_BINARY_DIR}/misc/linux/com.openhazard2b.desktop
    @ONLY
    )
    configure_file(
    misc/linux/com.openhazard2s.desktop.in
    ${CMAKE_BINARY_DIR}/misc/linux/com.openhazard2s.desktop
    @ONLY
    )

    # Install .desktop entries
    install(FILES ${CMAKE_BINARY_DIR}/misc/linux/com.openhazard2.desktop  DESTINATION ${INSTALL_DATADIR_FULL}/applications)
    install(FILES ${CMAKE_BINARY_DIR}/misc/linux/com.openhazard2b.desktop DESTINATION ${INSTALL_DATADIR_FULL}/applications)
    install(FILES ${CMAKE_BINARY_DIR}/misc/linux/com.openhazard2s.desktop DESTINATION ${INSTALL_DATADIR_FULL}/applications)

    install(FILES misc/linux/com.openhazard2.metainfo.xml DESTINATION ${INSTALL_DATADIR_FULL}/metainfo)

    install(FILES misc/openhazard2.svg DESTINATION ${INSTALL_DATADIR_FULL}/icons/hicolor/symbolic/apps/ RENAME com.openhazard2.svg)
