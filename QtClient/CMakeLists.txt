cmake_minimum_required(VERSION 3.21)

# 版本号唯一来源：改这一行即可，C++、QML、Android、安装器全部跟随
project(BiliDownloader VERSION 2.0.3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.6 REQUIRED COMPONENTS Quick QuickControls2 Network)

qt_standard_project_setup()

# Android versionCode 由版本号推导：major*10000 + minor*100 + patch
math(EXPR BILI_VERSION_CODE
     "${PROJECT_VERSION_MAJOR} * 10000 + ${PROJECT_VERSION_MINOR} * 100 + ${PROJECT_VERSION_PATCH}")

configure_file(src/appversion.h.in
               "${CMAKE_CURRENT_BINARY_DIR}/generated/appversion.h" @ONLY)

set(app_icon_resource_windows "${CMAKE_CURRENT_SOURCE_DIR}/resources/app.ico")

qt_add_executable(BiliDownloader
    src/main.cpp
    src/appsettings.h
    src/appsettings.cpp
    src/biliclient.h
    src/biliclient.cpp
    src/sphclient.h
    src/sphclient.cpp
    src/downloadmanager.h
    src/downloadmanager.cpp
    src/androidutils.h
    src/androidutils.cpp
)

qt_add_resources(BiliDownloader "qml"
    PREFIX "/"
    FILES
        qml/Main.qml
        resources/appicon.png
        resources/glow_pink.png
        resources/glow_purple.png
        resources/glow_cyan.png
)

target_include_directories(BiliDownloader PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(BiliDownloader PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Network)

set_target_properties(BiliDownloader PROPERTIES
    WIN32_EXECUTABLE TRUE
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_BUNDLE_NAME "BiliDownloader"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.bilidownloader.qt"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
)

if(MSVC)
    target_compile_options(BiliDownloader PRIVATE /utf-8)
endif()

if(ANDROID)
    set_target_properties(BiliDownloader PROPERTIES
        QT_ANDROID_PACKAGE_NAME "com.bilidownloader.qt"
        QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android"
        QT_ANDROID_VERSION_NAME "${PROJECT_VERSION}"
        QT_ANDROID_VERSION_CODE ${BILI_VERSION_CODE}
        QT_ANDROID_MIN_SDK_VERSION 23
        QT_ANDROID_TARGET_SDK_VERSION 34
        QT_ANDROID_PERMISSIONS "android.permission.WRITE_EXTERNAL_STORAGE;android.permission.READ_EXTERNAL_STORAGE;android.permission.WAKE_LOCK;android.permission.POST_NOTIFICATIONS;android.permission.VIBRATE;android.permission.SYSTEM_ALERT_WINDOW;android.permission.SYSTEM_ALERT_WINDOW"
        QT_ANDROID_EXTRA_LIBS
            "${CMAKE_CURRENT_SOURCE_DIR}/android/openssl/${CMAKE_ANDROID_ARCH_ABI}/libcrypto_3.so;${CMAKE_CURRENT_SOURCE_DIR}/android/openssl/${CMAKE_ANDROID_ARCH_ABI}/libssl_3.so"
    )
endif()

install(TARGETS BiliDownloader
    BUNDLE DESTINATION .
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib
)