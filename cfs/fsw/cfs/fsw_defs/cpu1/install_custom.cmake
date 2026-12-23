# Startup scripts: the program's own, and one that adds NASA's functional suite.
install(FILES ${CMAKE_CURRENT_LIST_DIR}/cfe_es_startup.scr ${CMAKE_CURRENT_LIST_DIR}/functional.scr
        DESTINATION ${TGTNAME}/${INSTALL_SUBDIR})
