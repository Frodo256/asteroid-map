cmake_minimum_required(VERSION 3.20)

project(
	asteroid-map
	VERSION 2.1.0
	DESCRIPTION "Map app for AsteroidOS"
)

find_package(ECM REQUIRED NO_MODULE)
find_package(AsteroidApp6 REQUIRED)
find_package(Qt6 COMPONENTS Core Qml Quick DBus REQUIRED)

set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH} ${ASTEROID_MODULE_PATH})

include(FeatureSummary)
include(GNUInstallDirs)
include(ECMFindQmlModule)
include(Asteroid6CMakeSettings)
include(Asteroid6Translations)

# Nemo.Configuration 1.0 is a runtime dependency on the watch; it is not part
# of the Qt 6 SDK sysroot, so it is declared in the package dependencies below
# instead of being probed at configure time.
add_subdirectory(src)

# There are no .ts files in i18n/, and the nightly SDK does not ship
# Qt6LinguistTools, so building translations would only break configuration.
generate_desktop(${CMAKE_SOURCE_DIR} asteroid-map)
install(FILES waypoint.svg DESTINATION /usr/share/icons/asteroid/)
install(FILES ios-topographic-outline.svg DESTINATION /usr/share/icons/asteroid/)

configure_file(
        ${CMAKE_CURRENT_SOURCE_DIR}/asteroid-map.in
        ${CMAKE_BINARY_DIR}/asteroid-map
        @ONLY
)

install(
        PROGRAMS ${CMAKE_BINARY_DIR}/asteroid-map
        DESTINATION ${CMAKE_INSTALL_BINDIR}
)

feature_summary(WHAT ALL FATAL_ON_MISSING_REQUIRED_PACKAGES)

set(CMAKE_INSTALL_SO_NO_EXE 0 CACHE INTERNAL "Install .so files with execute permission.")
set(CPACK_GENERATOR "DEB")
string(TOLOWER "${CMAKE_PROJECT_NAME}" lcproject_name)
set(CPACK_DEBIAN_FILE_NAME "${lcproject_name}-${CMAKE_PROJECT_VERSION}.ipk")
set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "armv7vehf-neon")
set(CPACK_DEBIAN_PACKAGE_SECTION "misc")
set(CPACK_DEBIAN_PACKAGE_DEPENDS
    "libasteroidapp6-2, gpscore, nemo-qml-plugin-configuration, qtdeclarative-qmlplugins, qtpositioning-qmlplugins, qtpositioning-plugins, libqt6location-qmlplugins, libqt6location-plugins, qtsensors-qmlplugins, qtbase")
set(CPACK_STRIP_FILES TRUE)
if (NOT CPACK_PACKAGE_CONTACT)
    set(CPACK_PACKAGE_CONTACT "AsteroidOS <community@asteroidos.org>")
    message(WARNING "No package contact specified: using ${CPACK_PACKAGE_CONTACT}")
endif()
include(CPack)
