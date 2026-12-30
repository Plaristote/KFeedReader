find_package(Qt6 REQUIRED COMPONENTS Network)

# HTML5 parser for offline reading
option(FLUXKAP_SYSTEM_LEXBOR "Use an installed lexbor instead of downloading it" OFF)
enable_language(C)
if (FLUXKAP_SYSTEM_LEXBOR)
    find_package(lexbor REQUIRED)
    set(FLUXKAP_LEXBOR lexbor::lexbor)
else()
    include(FetchContent)
    set(LEXBOR_BUILD_SHARED OFF CACHE BOOL "" FORCE)
    set(LEXBOR_BUILD_STATIC ON CACHE BOOL "" FORCE)
    # SOURCE_SUBDIR points nowhere so that lexbor's install rules can be excluded below
    FetchContent_Declare(lexbor
        GIT_REPOSITORY https://github.com/lexbor/lexbor.git
        GIT_TAG v3.0.1
        GIT_SHALLOW TRUE
        SOURCE_SUBDIR do-not-add)
    FetchContent_MakeAvailable(lexbor)
    # KDE's settings would put lexbor's top folder on our include path, where its
    # "version" file hides the C++ <version> header
    set(saved_include_current_dir ${CMAKE_INCLUDE_CURRENT_DIR})
    set(saved_include_current_dir_in_interface ${CMAKE_INCLUDE_CURRENT_DIR_IN_INTERFACE})
    set(CMAKE_INCLUDE_CURRENT_DIR OFF)
    set(CMAKE_INCLUDE_CURRENT_DIR_IN_INTERFACE OFF)
    add_subdirectory(${lexbor_SOURCE_DIR} ${lexbor_BINARY_DIR} EXCLUDE_FROM_ALL)
    set(CMAKE_INCLUDE_CURRENT_DIR ${saved_include_current_dir})
    set(CMAKE_INCLUDE_CURRENT_DIR_IN_INTERFACE ${saved_include_current_dir_in_interface})
    # Third-party code: keep its warnings out of our build log
    target_compile_options(lexbor_static PRIVATE -w)
    set(FLUXKAP_LEXBOR lexbor_static)
endif()

# messages and rules shared with the synchronization server
include(FetchContent)
FetchContent_Declare(fluxkap-protocol
    GIT_REPOSITORY https://github.com/Plaristote/fluxkap-protocol.git
    GIT_TAG b551e60e510a26419a896baeca386f17641477aa)
FetchContent_MakeAvailable(fluxkap-protocol)

option(FLUXKAP_SITE_DOWNLOADERS "Offer site specific downloads (YouTube needs yt-dlp on the system)" ON)

set(kfeedreader_src
    offline/htmltools.cpp
    offline/readerextractor.cpp
    offline/filedownloader.cpp
    offline/savedarticle.cpp
    offline/offlinelibrary.cpp
    offline/sitedownloader.cpp
    opml/import.cpp
    opml/export.cpp
    youtube/sync.cpp
    youtube/favicon.cpp
    main.cpp
    app.cpp
    menuitem.cpp
    feedfolder.cpp
    feed.cpp
    feedfetch.cpp
    feedfetch_customrequestcreators.cpp
    feedupdate.cpp
    feedfavicon.cpp
    feedarticle.cpp
    feedarticlemedia.cpp
    feedarticleenclosure.cpp
    feednavigation.cpp
    aggregatedfeed.cpp
    articlelistmodel.cpp
    reader-rss.cpp
    reader-rdf.cpp
    reader-atom.cpp
    reader-json.cpp
    ttlsettings.cpp
    htmlprobe.cpp
    sharingservice.cpp
    sync/syncservice.cpp
    javascriptplugins.cpp
    resources.qrc)

set(kfeedreader_link_libraries
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Svg
    Qt6::Multimedia
    Qt6::Xml
    Qt6::${WEBVIEW_PROVIDER}
    KF6::I18n
    KF6::CoreAddons
    KF6::ConfigCore
    KF6::ConfigGui
    Qt6::Network
    ${FLUXKAP_LEXBOR}
    FluxKap::protocol)

if ("${WEBVIEW_PROVIDER}" STREQUAL "WebEngineQuick")
  message(STATUS "Using webengine.qrc")
  set(kfeedreader_src ${kfeedreader_src} webengine.qrc)
else()
  message(STATUS "Using webview.qrc")
  set(kfeedreader_src ${kfeedreader_src} webview.qrc)
endif()

if (WIN32)
    add_executable(fluxkap ${kfeedreader_src} contents/windows.rc)
else()
    add_executable(fluxkap ${kfeedreader_src})
endif()

if (NOT ANDROID)
  set(kfeedreader_link_libraries
    ${kfeedreader_link_libraries}
    Qt6::Widgets)
endif()

target_link_libraries(fluxkap ${kfeedreader_link_libraries})

if (FLUXKAP_SITE_DOWNLOADERS)
    target_sources(fluxkap PRIVATE offline/webtoondownloader.cpp)
    target_compile_definitions(fluxkap PRIVATE FLUXKAP_SITE_DOWNLOADERS)
    # Android would have to ship yt-dlp: not yet
    if (NOT ANDROID)
        target_sources(fluxkap PRIVATE offline/youtubedownloader.cpp)
        target_compile_definitions(fluxkap PRIVATE FLUXKAP_YOUTUBE)
    endif()
endif()

if (ANDROID)
    # Android 14: downloads can then rely on user-initiated data transfer jobs alone
    set_target_properties(fluxkap PROPERTIES QT_ANDROID_MIN_SDK_VERSION 34)
endif()

if (ANDROID)
    kirigami_package_breeze_icons(ICONS
        list-add
        help-about
        application-exit
        applications-graphics
        bookmarks
        bookmark-new
        bookmark-remove
        configure
        preferences-system-network-share
        network-connect
        view-refresh
        edit-delete
        window-new
        checkmark
        download
        document-open
        folder-open
        media-playback-start
        media-playback-pause
        view-fullscreen
        process-stop
        internet-services
        audio-x-generic
        video-x-generic
        image-x-generic
        text-x-generic
        x-office-document
        package-x-generic
        application-pdf
        application-x-executable
        mail-attachment
        unknown
    )
endif()

kconfig_add_kcfg_files(fluxkap GENERATE_MOC fluxkapconfig.kcfgc)
install(TARGETS fluxkap ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
