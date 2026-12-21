set(CMAKE_AUTOMOC ON)

set(SRC
	main.cpp
	gpsmanager.cpp
)
set(HEADERS
	gpsmanager.h
)

add_library(asteroid-map ${SRC} ${HEADERS} resources.qrc)
set_target_properties(asteroid-map PROPERTIES PREFIX "")

target_link_libraries(
	asteroid-map
	PUBLIC
		Asteroid::AsteroidApp6
		Qt6::Core
		Qt6::Qml
		Qt6::Quick
		Qt6::DBus
)

install(
	TARGETS asteroid-map
	DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
