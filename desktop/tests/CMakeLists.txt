find_package(Qt6 REQUIRED COMPONENTS Test HttpServer)

# The fake core: QHttpServer is GPL, which is fine for tests, never shipped.
add_library(fakecore STATIC fakecore.h fakecore.cpp)
target_link_libraries(fakecore PUBLIC Qt6::HttpServer)
target_include_directories(fakecore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(fakecore PRIVATE
  LUMEO_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
)

# Units: one executable per file under QtTest.
foreach(name artwork connection core facts glyphs home l10n library mpv next opening releases search settings stores title tracks)
  qt_add_executable(${name}_test ${name}_test.cpp)
  target_link_libraries(${name}_test PRIVATE lumeo fakecore Qt6::Test)
  # Some Windows runs leave CTest's captured stream empty on failure.
  # QtTest's file logger preserves the assertion independently of that stream.
  add_test(NAME ${name} COMMAND ${name}_test
    -o ${CMAKE_CURRENT_BINARY_DIR}/${name}-results.txt,txt -o -,txt)
endforeach()

target_compile_definitions(connection_test PRIVATE LUMEO_TEST_TLS="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/localhost.pem")
target_compile_definitions(mpv_test PRIVATE LUMEO_TEST_TLS="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/localhost.pem")

# Pictures are decoded under a QGuiApplication, which needs a platform.
set_tests_properties(artwork PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
set_tests_properties(glyphs PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

target_compile_definitions(l10n_test PRIVATE LUMEO_QML="${CMAKE_CURRENT_SOURCE_DIR}/../qml")

# App tests: the whole app over the fake core, under Qt Quick Test.
find_package(Qt6 REQUIRED COMPONENTS QuickTest)
qt_add_executable(app_test app/main.cpp)
target_link_libraries(app_test PRIVATE lumeo lumeoplugin fakecore Qt6::QuickTest)
target_compile_definitions(app_test PRIVATE QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/app")
# One test per QML file so ctest runs them in parallel across CPUs.
# No GPU and no display needed; the player tests have their own run.
foreach(name connection downloads home library menu search settings shell title)
  add_test(NAME app_${name} COMMAND app_test
    -input ${CMAKE_CURRENT_SOURCE_DIR}/app/tst_${name}.qml
    -o ${CMAKE_CURRENT_BINARY_DIR}/app_${name}-results.txt,txt -o -,txt)
  set_tests_properties(app_${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

# Player tests: a real libmpv on headless Weston, through tool/player-test.sh.
qt_add_executable(player_test player/main.cpp)
target_link_libraries(player_test PRIVATE lumeo lumeoplugin fakecore Qt6::QuickTest)
target_compile_definitions(player_test PRIVATE QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/player"
  LUMEO_TEST_TLS="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/localhost.pem")

# qmllint as a test, so every ctest run has it; qml/.qmllint.ini makes a
# warning fail it.
add_test(NAME qmllint COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target lumeo_qmllint)

# Under the sanitize preset every test runs with the sanitizers' settings:
# a leak or undefined behaviour fails it, and what is not ours is in
# sanitizers/. The player tests run with the system's libmpv and stay out.
if(LUMEO_SANITIZE)
  get_property(tests DIRECTORY PROPERTY TESTS)
  set_property(TEST ${tests} APPEND PROPERTY ENVIRONMENT
    "ASAN_OPTIONS=detect_leaks=1:strict_init_order=1:check_initialization_order=1"
    "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/sanitizers/lsan.supp:print_suppressions=0"
    "UBSAN_OPTIONS=print_stacktrace=1")
endif()
