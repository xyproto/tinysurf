set(TINYSURF_GEN ${CMAKE_CURRENT_BINARY_DIR}/gen)
file(MAKE_DIRECTORY ${TINYSURF_GEN})

add_custom_command(
  OUTPUT ${TINYSURF_GEN}/search_engines.inc
  COMMAND ${CMAKE_COMMAND} -DINPUT=${PROJECT_SOURCE_DIR}/resources/SearchEngines
    -DOUTPUT=${TINYSURF_GEN}/search_engines.inc -DNAME=tinysurf_search_engines
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/bin2c.cmake
  DEPENDS ${PROJECT_SOURCE_DIR}/resources/SearchEngines
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/bin2c.cmake
  VERBATIM)
add_custom_target(tinysurf_search_engines DEPENDS ${TINYSURF_GEN}/search_engines.inc)

set(HOST_TOOLS_DIR ${CMAKE_BINARY_DIR}/host-tools)
if(TINYSURF_HOST_C_COMPILER)
  set(host_compiler -DCMAKE_C_COMPILER=${TINYSURF_HOST_C_COMPILER})
elseif(NOT CMAKE_CROSSCOMPILING)
  set(host_compiler -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER})
endif()
execute_process(
  COMMAND ${CMAKE_COMMAND} -S ${CMAKE_CURRENT_SOURCE_DIR}/tools -B ${HOST_TOOLS_DIR}
    -G ${CMAKE_GENERATOR} -DCMAKE_BUILD_TYPE=Release ${host_compiler}
    -DTINYSURF_BUILD_SDL=${TINYSURF_BUILD_SDL}
  RESULT_VARIABLE host_tools_result
  OUTPUT_VARIABLE host_tools_output
  ERROR_VARIABLE host_tools_output)
if(host_tools_result EQUAL 0)
  execute_process(
    COMMAND ${CMAKE_COMMAND} --build ${HOST_TOOLS_DIR}
    RESULT_VARIABLE host_tools_result
    OUTPUT_VARIABLE host_tools_output
    ERROR_VARIABLE host_tools_output)
endif()
if(NOT host_tools_result EQUAL 0)
  message(FATAL_ERROR "Building the host tools in ${HOST_TOOLS_DIR} failed:\n${host_tools_output}")
endif()
file(GLOB_RECURSE host_tool_sources CONFIGURE_DEPENDS
  ${CMAKE_CURRENT_SOURCE_DIR}/tools/CMakeLists.txt
  ${CMAKE_CURRENT_SOURCE_DIR}/tools/split-messages.c
  ${CMAKE_CURRENT_SOURCE_DIR}/tools/convert_image.c
  ${CMAKE_CURRENT_SOURCE_DIR}/libs/nsgenbind/src/*
  ${CMAKE_CURRENT_SOURCE_DIR}/libs/libcss/src/parse/properties/css_property_parser_gen.c)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${host_tool_sources})
if(CMAKE_HOST_WIN32)
  set(host_executable_suffix .exe)
endif()
set(TINYSURF_NSGENBIND ${HOST_TOOLS_DIR}/nsgenbind${host_executable_suffix})
set(TINYSURF_SPLIT_MESSAGES ${HOST_TOOLS_DIR}/split-messages${host_executable_suffix})
set(TINYSURF_CONVERT_IMAGE ${HOST_TOOLS_DIR}/convert_image${host_executable_suffix})
set(TINYSURF_CSS_GEN_PARSER ${HOST_TOOLS_DIR}/css_gen_parser${host_executable_suffix})

add_subdirectory(libs)

set(TINYSURF_CORE_SOURCES
  content/content.c
  content/content_factory.c
  content/fetch.c
  content/fetchers/about/about.c
  content/fetchers/about/blank.c
  content/fetchers/about/certificate.c
  content/fetchers/about/chart.c
  content/fetchers/about/choices.c
  content/fetchers/about/config.c
  content/fetchers/about/imagecache.c
  content/fetchers/about/nscolours.c
  content/fetchers/about/query_auth.c
  content/fetchers/about/query.c
  content/fetchers/about/start.c
  content/fetchers/about/query_fetcherror.c
  content/fetchers/about/query_privacy.c
  content/fetchers/about/query_timeout.c
  content/fetchers/about/testament.c
  content/fetchers/about/websearch.c
  content/fetchers/curl.c
  content/fetchers/data.c
  content/fetchers/file/dirlist.c
  content/fetchers/file/file.c
  content/fetchers/gemini.c
  content/fetchers/resource.c
  content/handlers/css/css.c
  content/handlers/css/dump.c
  content/handlers/css/hints.c
  content/handlers/css/internal.c
  content/handlers/css/select.c
  content/handlers/html/box_construct.c
  content/handlers/html/box_inspect.c
  content/handlers/html/box_manipulate.c
  content/handlers/html/box_normalise.c
  content/handlers/html/box_special.c
  content/handlers/html/box_textarea.c
  content/handlers/html/css.c
  content/handlers/html/css_fetcher.c
  content/handlers/html/dom_event.c
  content/handlers/html/font.c
  content/handlers/html/form.c
  content/handlers/html/forms.c
  content/handlers/html/html.c
  content/handlers/html/imagemap.c
  content/handlers/html/image_select.c
  content/handlers/html/interaction.c
  content/handlers/html/layout.c
  content/handlers/html/layout_flex.c
  content/handlers/html/layout_grid.c
  content/handlers/html/object.c
  content/handlers/html/shadow.c
  content/handlers/html/redraw_border.c
  content/handlers/html/redraw.c
  content/handlers/html/script.c
  content/handlers/html/table.c
  content/handlers/html/textselection.c
  content/handlers/image/bmp.c
  content/handlers/image/gif.c
  content/handlers/image/ico.c
  content/handlers/image/image.c
  content/handlers/image/image_cache.c
  content/handlers/image/jpeg.c
  content/handlers/image/nssprite.c
  content/handlers/image/png.c
  content/handlers/image/svg.c
  content/handlers/text/textplain.c
  content/hlcache.c
  content/llcache.c
  content/mimesniff.c
  content/no_backing_store.c
  content/textsearch.c
  content/urldb.c
  desktop/bitmap.c
  desktop/browser.c
  desktop/browser_history.c
  desktop/browser_window.c
  desktop/cookie_manager.c
  desktop/cw_helper.c
  desktop/download.c
  desktop/font_haru.c
  desktop/frames.c
  desktop/global_history.c
  desktop/gui_factory.c
  desktop/hotlist.c
  desktop/knockout.c
  desktop/local_history.c
  desktop/mouse.c
  desktop/tinysurf.c
  desktop/page-info.c
  desktop/plot_style.c
  desktop/print.c
  desktop/save_complete.c
  desktop/save_pdf.c
  desktop/save_text.c
  desktop/scrollbar.c
  desktop/search.c
  desktop/searchweb.c
  ${TINYSURF_GEN}/search_engines.inc
  desktop/selection.c
  desktop/system_colour.c
  desktop/textarea.c
  desktop/textinput.c
  desktop/treeview.c
  desktop/version.c
  utils/bloom.c
  utils/corestrings.c
  utils/file.c
  utils/filepath.c
  utils/hashmap.c
  utils/hashtable.c
  utils/http/cache-control.c
  utils/http/challenge.c
  utils/http/content-disposition.c
  utils/http/content-type.c
  utils/http/generics.c
  utils/http/parameter.c
  utils/http/primitives.c
  utils/http/strict-transport-security.c
  utils/http/www-authenticate.c
  utils/idna.c
  utils/libdom.c
  utils/log.c
  utils/messages.c
  utils/nscolour.c
  utils/nsoption.c
  utils/nsurl/nsurl.c
  utils/nsurl/parse.c
  utils/punycode.c
  utils/ssl_certs.c
  utils/talloc.c
  utils/time.c
  utils/url.c
  utils/useragent.c
  utils/utf8.c
  utils/utils.c
)
if(TINYSURF_FS_BACKING_STORE)
  list(APPEND TINYSURF_CORE_SOURCES content/fs_backing_store.c)
endif()
if(TINYSURF_USE_WEBP)
  list(APPEND TINYSURF_CORE_SOURCES content/handlers/image/webp.c)
endif()
if(TINYSURF_USE_JPEGXL)
  list(APPEND TINYSURF_CORE_SOURCES content/handlers/image/jpegxl.c)
endif()

set(TINYSURF_GTK_SOURCES
  frontends/gtk/about.c
  frontends/gtk/accelerator.c
  frontends/gtk/bitmap.c
  frontends/gtk/compat.c
  frontends/gtk/completion.c
  frontends/gtk/cookies.c
  frontends/gtk/corewindow.c
  frontends/gtk/download.c
  frontends/gtk/fetch.c
  frontends/gtk/gdk.c
  frontends/gtk/gettext.c
  frontends/gtk/global_history.c
  frontends/gtk/gui.c
  frontends/gtk/hotlist.c
  frontends/gtk/layout_pango.c
  frontends/gtk/local_history.c
  frontends/gtk/menu.c
  frontends/gtk/misc.c
  frontends/gtk/page_info.c
  frontends/gtk/plotters.c
  frontends/gtk/preferences.c
  frontends/gtk/print.c
  frontends/gtk/resources.c
  frontends/gtk/scaffolding.c
  frontends/gtk/schedule.c
  frontends/gtk/search.c
  frontends/gtk/selection.c
  frontends/gtk/tabs.c
  frontends/gtk/throbber.c
  frontends/gtk/toolbar.c
  frontends/gtk/viewdata.c
  frontends/gtk/viewsource.c
  frontends/gtk/window.c
)

add_custom_target(testament
  COMMAND ${CMAKE_COMMAND} -DROOT=${PROJECT_SOURCE_DIR}
    -DTARGET=${TINYSURF_GEN}/testament.h
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/git-testament.cmake
  WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
  BYPRODUCTS ${TINYSURF_GEN}/testament.h
  VERBATIM)

set(JAVASCRIPT_DIR ${CMAKE_CURRENT_SOURCE_DIR}/content/handlers/javascript)
if(TINYSURF_USE_QUICKJS)
  set(QUICKJS_GEN ${TINYSURF_GEN}/quickjs)
  file(GLOB quickjs_bindings CONFIGURE_DEPENDS
    ${JAVASCRIPT_DIR}/quickjs/*.bnd ${JAVASCRIPT_DIR}/WebIDL/*.idl)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${quickjs_bindings})
  file(MAKE_DIRECTORY ${QUICKJS_GEN})
  execute_process(
    COMMAND ${TINYSURF_NSGENBIND} -I ${JAVASCRIPT_DIR}/WebIDL
      ${JAVASCRIPT_DIR}/quickjs/tinysurf.bnd ${QUICKJS_GEN}
    RESULT_VARIABLE nsgenbind_result
    OUTPUT_QUIET)
  if(NOT nsgenbind_result EQUAL 0)
    message(FATAL_ERROR "nsgenbind failed to generate the JavaScript bindings")
  endif()
  file(STRINGS ${QUICKJS_GEN}/Makefile nsgenbind_sources_line
    REGEX "^NSGENBIND_SOURCES:=")
  string(REGEX REPLACE "^NSGENBIND_SOURCES:=" "" nsgenbind_sources "${nsgenbind_sources_line}")
  separate_arguments(nsgenbind_sources UNIX_COMMAND "${nsgenbind_sources}")
  list(TRANSFORM nsgenbind_sources PREPEND ${QUICKJS_GEN}/)

  add_custom_command(
    OUTPUT ${QUICKJS_GEN}/prelude.js.inc
    COMMAND ${CMAKE_COMMAND} -DINPUT=${JAVASCRIPT_DIR}/quickjs/prelude.js
      -DOUTPUT=${QUICKJS_GEN}/prelude.js.inc -DNAME=prelude_js
      -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/bin2c.cmake
    DEPENDS ${JAVASCRIPT_DIR}/quickjs/prelude.js
      ${CMAKE_CURRENT_SOURCE_DIR}/tools/bin2c.cmake
    VERBATIM)

  if(CMAKE_CROSSCOMPILING)
    file(WRITE ${QUICKJS_GEN}/prelude.bc.inc.tmp
      "static const char prelude_bc_version[] = \"\";\nstatic const size_t prelude_bc_len = 0;\nstatic const uint8_t prelude_bc[] = {0};\n")
    file(COPY_FILE ${QUICKJS_GEN}/prelude.bc.inc.tmp ${QUICKJS_GEN}/prelude.bc.inc ONLY_IF_DIFFERENT)
    file(REMOVE ${QUICKJS_GEN}/prelude.bc.inc.tmp)
  else()
    add_executable(tinysurf-prelude-bytecode tools/prelude-bytecode.c)
    target_link_libraries(tinysurf-prelude-bytecode PRIVATE qjs)
    add_custom_command(
      OUTPUT ${QUICKJS_GEN}/prelude.bc.inc
      COMMAND tinysurf-prelude-bytecode ${JAVASCRIPT_DIR}/quickjs/prelude.js
        ${QUICKJS_GEN}/prelude.bc.inc
      DEPENDS tinysurf-prelude-bytecode ${JAVASCRIPT_DIR}/quickjs/prelude.js
      VERBATIM)
  endif()

  set(TINYSURF_JAVASCRIPT_SOURCES
    content/handlers/javascript/content.c
    content/handlers/javascript/quickjs/qjsky.c
    content/handlers/javascript/quickjs/geometry.c
    content/handlers/javascript/quickjs/mutation.c
    content/handlers/javascript/quickjs/urlutils.c
    content/handlers/javascript/fetcher.c
    ${QUICKJS_GEN}/prelude.js.inc
    ${QUICKJS_GEN}/prelude.bc.inc
    ${nsgenbind_sources})
else()
  set(TINYSURF_JAVASCRIPT_SOURCES
    content/handlers/javascript/fetcher.c
    content/handlers/javascript/none/none.c)
endif()

set(GTK_RES_DIR ${CMAKE_CURRENT_SOURCE_DIR}/frontends/gtk/res)
set(TINYSURF_RESOLVE_RESOURCES OFF)
if(WIN32 OR NOT IS_SYMLINK "${GTK_RES_DIR}/default.css")
  set(TINYSURF_RESOLVE_RESOURCES ON)
endif()
if(TINYSURF_RESOLVE_RESOURCES)
  function(tinysurf_copy_resource source destination)
    if(source STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/frontends/gtk/res/Messages")
      return()
    endif()
    if(NOT IS_DIRECTORY "${source}")
      file(SIZE "${source}" size)
      if(size LESS 512)
        file(READ "${source}" link)
        if(link MATCHES "^[a-zA-Z0-9_.-]+/[^ \t\r\n]+$")
          get_filename_component(directory "${source}" DIRECTORY)
          if(EXISTS "${directory}/${link}")
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
            tinysurf_copy_resource("${directory}/${link}" "${destination}")
            return()
          endif()
        endif()
      endif()
    endif()
    if(IS_DIRECTORY "${source}")
      file(GLOB children CONFIGURE_DEPENDS "${source}/*")
      foreach(child IN LISTS children)
        get_filename_component(name "${child}" NAME)
        tinysurf_copy_resource("${child}" "${destination}/${name}")
      endforeach()
    else()
      configure_file("${source}" "${destination}" COPYONLY)
    endif()
  endfunction()
  tinysurf_copy_resource("${GTK_RES_DIR}" "${TINYSURF_GEN}/resources")
  set(GTK_RES_DIR ${TINYSURF_GEN}/resources)
endif()
file(GLOB TINYSURF_FLAT_ICONS CONFIGURE_DEPENDS
  "${PROJECT_SOURCE_DIR}/img/icons-*.png"
  "${PROJECT_SOURCE_DIR}/img/icons-*.svg")
foreach(icon IN LISTS TINYSURF_FLAT_ICONS)
  get_filename_component(icon_name "${icon}" NAME)
  string(REGEX REPLACE "^icons-" "" icon_path "${icon_name}")
  if(icon_path MATCHES "^(16x16|24x24|48x48)-actions-(.+)$")
    set(icon_path "${CMAKE_MATCH_1}/actions/${CMAKE_MATCH_2}")
  elseif(icon_path MATCHES "^scalable-actions-(.+)$")
    set(icon_path "scalable/actions/${CMAKE_MATCH_1}")
  endif()
  configure_file("${icon}" "${TINYSURF_GEN}/resources/icons/${icon_path}" COPYONLY)
endforeach()
set(MESSAGES_DIR ${TINYSURF_GEN}/messages)
set(TINYSURF_MESSAGES)
foreach(language ${TINYSURF_MESSAGES_LANGUAGES})
  add_custom_command(
    OUTPUT ${MESSAGES_DIR}/${language}/Messages
    COMMAND ${CMAKE_COMMAND} -E make_directory ${MESSAGES_DIR}/${language}
    COMMAND ${TINYSURF_SPLIT_MESSAGES} -l ${language} -p gtk -f messages
      -o ${MESSAGES_DIR}/${language}/Messages -z ${PROJECT_SOURCE_DIR}/resources/FatMessages
    DEPENDS ${PROJECT_SOURCE_DIR}/resources/FatMessages ${TINYSURF_SPLIT_MESSAGES}
    VERBATIM)
  list(APPEND TINYSURF_MESSAGES ${MESSAGES_DIR}/${language}/Messages)
  if(WIN32)
    add_custom_command(
      OUTPUT ${TINYSURF_GEN}/resources/${language}/Messages
      COMMAND ${CMAKE_COMMAND} -E make_directory ${TINYSURF_GEN}/resources/${language}
      COMMAND ${CMAKE_COMMAND} -E copy ${MESSAGES_DIR}/${language}/Messages ${TINYSURF_GEN}/resources/${language}/Messages
      DEPENDS ${MESSAGES_DIR}/${language}/Messages
      VERBATIM)
    list(APPEND TINYSURF_MESSAGES ${TINYSURF_GEN}/resources/${language}/Messages)
  endif()
endforeach()
add_custom_command(
  OUTPUT ${MESSAGES_DIR}/Messages
  COMMAND ${CMAKE_COMMAND} -E copy ${MESSAGES_DIR}/en/Messages ${MESSAGES_DIR}/Messages
  DEPENDS ${MESSAGES_DIR}/en/Messages
  VERBATIM)
list(APPEND TINYSURF_MESSAGES ${MESSAGES_DIR}/Messages)
if(TINYSURF_RESOLVE_RESOURCES)
  add_custom_command(
    OUTPUT ${TINYSURF_GEN}/resources/Messages
    COMMAND ${CMAKE_COMMAND} -E copy ${MESSAGES_DIR}/Messages ${TINYSURF_GEN}/resources/Messages
    DEPENDS ${MESSAGES_DIR}/Messages
    VERBATIM)
  list(APPEND TINYSURF_MESSAGES ${TINYSURF_GEN}/resources/Messages)
endif()

function(tinysurf_gresource name sourcedir)
  set(dependencies ${ARGN})
  if(NOT dependencies)
    execute_process(
      COMMAND ${GLIB_COMPILE_RESOURCES} --sourcedir ${sourcedir} --sourcedir ${PROJECT_SOURCE_DIR}
        --generate-dependencies ${GTK_RES_DIR}/${name}.gresource.xml
      OUTPUT_VARIABLE dependencies
      RESULT_VARIABLE dependency_result
      ERROR_VARIABLE dependency_error
      OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT dependency_result EQUAL 0)
      message(FATAL_ERROR "Cannot discover ${name} resources: ${dependency_error}")
    endif()
    string(REPLACE "\r" "" dependencies "${dependencies}")
    string(REPLACE "\n" ";" dependencies "${dependencies}")
    foreach(dependency IN LISTS dependencies)
      if(NOT IS_ABSOLUTE "${dependency}" OR NOT EXISTS "${dependency}")
        message(FATAL_ERROR "Missing ${name} resource: ${dependency}")
      endif()
    endforeach()
  endif()
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    ${GTK_RES_DIR}/${name}.gresource.xml)
  add_custom_command(
    OUTPUT ${TINYSURF_GEN}/${name}_gresource.c
    COMMAND ${GLIB_COMPILE_RESOURCES} --generate-source --sourcedir ${sourcedir} --sourcedir ${PROJECT_SOURCE_DIR}
      --target=${TINYSURF_GEN}/${name}_gresource.c ${GTK_RES_DIR}/${name}.gresource.xml
    DEPENDS ${GTK_RES_DIR}/${name}.gresource.xml ${dependencies}
    VERBATIM)
endfunction()
if(TINYSURF_BUILD_GTK OR TINYSURF_BUILD_HEADLESS)
tinysurf_gresource(tinysurf ${GTK_RES_DIR})
tinysurf_gresource(messages ${MESSAGES_DIR} ${TINYSURF_MESSAGES})
endif()

if(TINYSURF_BUILD_GTK)
tinysurf_gresource(ui ${GTK_RES_DIR}/gtk4)

add_executable(tinysurf
  ${TINYSURF_CORE_SOURCES}
  ${TINYSURF_JAVASCRIPT_SOURCES}
  ${TINYSURF_GTK_SOURCES}
  ${TINYSURF_GEN}/tinysurf_gresource.c
  ${TINYSURF_GEN}/ui_gresource.c
  ${TINYSURF_GEN}/messages_gresource.c)
add_dependencies(tinysurf testament)
set_target_properties(tinysurf PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

if(WIN32)
  set_target_properties(tinysurf PROPERTIES WIN32_EXECUTABLE TRUE)
  target_sources(tinysurf PRIVATE frontends/gtk/tinysurf.rc)
  target_include_directories(tinysurf PRIVATE ${PROJECT_SOURCE_DIR}/img)
  set_property(SOURCE frontends/gtk/tinysurf.rc APPEND PROPERTY OBJECT_DEPENDS
    ${PROJECT_SOURCE_DIR}/img/tinysurf.ico)
endif()

target_include_directories(tinysurf PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${CMAKE_CURRENT_SOURCE_DIR}/frontends
  ${CMAKE_CURRENT_SOURCE_DIR}/content/handlers
  ${TINYSURF_GEN})

target_compile_definitions(tinysurf PRIVATE
  ${TINYSURF_CORE_DEFINES}
  gtk
  nsgtk
  G_DISABLE_SINGLE_INCLUDES
  G_DISABLE_DEPRECATED
  GTK_DISABLE_SINGLE_INCLUDES
  GTK_MULTIHEAD_SAFE
  PANGO_DISABLE_DEPRECATED
  _XOPEN_SOURCE=700
  _POSIX_C_SOURCE=200809L
  _BSD_SOURCE
  _DEFAULT_SOURCE
  "GTK_RESPATH=\"${TINYSURF_GTK_RES_PATH}\""
  WITH_GRESOURCE)

target_compile_options(tinysurf PRIVATE
  "$<$<COMPILE_LANGUAGE:C>:${TINYSURF_WARNING_FLAGS};-include;${TINYSURF_CONFIG_HEADER}>")

target_link_libraries(tinysurf PRIVATE
  ${TINYSURF_CORE_LIBRARIES}
  $<$<BOOL:${TINYSURF_USE_QUICKJS}>:qjs>
  PkgConfig::GTK)

install(TARGETS tinysurf RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

if(TINYSURF_BUILD_SDL)
  set(SDL_IMAGES
    left_arrow=framebuffer-icons-back right_arrow=framebuffer-icons-forward reload=framebuffer-icons-reload
    stop_image=framebuffer-icons-stop history_image=framebuffer-icons-history
    left_arrow_g=framebuffer-icons-back_g right_arrow_g=framebuffer-icons-forward_g reload_g=framebuffer-icons-reload_g
    stop_image_g=framebuffer-icons-stop_g history_image_g=framebuffer-icons-history_g
    scrolll=framebuffer-icons-scrolll scrollr=framebuffer-icons-scrollr
    scrollu=framebuffer-icons-scrollu scrolld=framebuffer-icons-scrolld osk_image=framebuffer-icons-osk
    pointer_image=framebuffer-pointers-default hand_image=framebuffer-pointers-point caret_image=framebuffer-pointers-caret
    menu_image=framebuffer-pointers-menu progress_image=framebuffer-pointers-progress move_image=framebuffer-pointers-move)
  foreach(n RANGE 8)
    list(APPEND SDL_IMAGES throbber${n}=throbber-throbber${n})
  endforeach()
  set(SDL_IMAGE_SOURCES)
  foreach(entry IN LISTS SDL_IMAGES)
    string(REGEX MATCH "^(.*)=(.*)$" entry "${entry}")
    set(image_source ${TINYSURF_GEN}/image-${CMAKE_MATCH_1}.c)
    add_custom_command(
      OUTPUT ${image_source}
      COMMAND ${TINYSURF_CONVERT_IMAGE} ${PROJECT_SOURCE_DIR}/img/${CMAKE_MATCH_2}.png ${image_source} ${CMAKE_MATCH_1}
      DEPENDS ${PROJECT_SOURCE_DIR}/img/${CMAKE_MATCH_2}.png ${TINYSURF_CONVERT_IMAGE}
      VERBATIM)
    list(APPEND SDL_IMAGE_SOURCES ${image_source})
  endforeach()
  set(TINYSURF_SDL_RES_PATH "${CMAKE_INSTALL_FULL_DATADIR}/tinysurf-sdl" CACHE STRING "Resource path of the SDL frontend")
  set(TINYSURF_SDL_FONT_PATH "/usr/share/fonts/TTF:/usr/share/fonts/truetype/dejavu" CACHE STRING "Font path of the SDL frontend")
  add_executable(tinysurf-sdl
    ${TINYSURF_CORE_SOURCES}
    ${TINYSURF_JAVASCRIPT_SOURCES}
    ${SDL_IMAGE_SOURCES}
    frontends/framebuffer/bitmap.c
    frontends/framebuffer/clipboard.c
    frontends/framebuffer/corewindow.c
    frontends/framebuffer/fbtk/bitmap.c
    frontends/framebuffer/fbtk/event.c
    frontends/framebuffer/fbtk/fbtk.c
    frontends/framebuffer/fbtk/fill.c
    frontends/framebuffer/fbtk/osk.c
    frontends/framebuffer/fbtk/scroll.c
    frontends/framebuffer/fbtk/text.c
    frontends/framebuffer/fbtk/user.c
    frontends/framebuffer/fbtk/window.c
    frontends/framebuffer/fetch.c
    frontends/framebuffer/findfile.c
    frontends/framebuffer/font_freetype.c
    frontends/framebuffer/framebuffer.c
    frontends/framebuffer/gui.c
    frontends/framebuffer/local_history.c
    frontends/framebuffer/schedule.c)
  add_custom_target(tinysurf-messages DEPENDS ${TINYSURF_MESSAGES})
  add_dependencies(tinysurf-sdl testament tinysurf-messages)
  set_target_properties(tinysurf-sdl PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
  target_include_directories(tinysurf-sdl PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/frontends
    ${CMAKE_CURRENT_SOURCE_DIR}/content/handlers
    ${TINYSURF_GEN})
  target_compile_definitions(tinysurf-sdl PRIVATE
    ${TINYSURF_CORE_DEFINES}
    nsframebuffer
    small
    FB_USE_FREETYPE
    _XOPEN_SOURCE=700
    _POSIX_C_SOURCE=200809L
    _BSD_SOURCE
    _DEFAULT_SOURCE
    "TINYSURF_FB_RESPATH=\"${TINYSURF_SDL_RES_PATH}\""
    "TINYSURF_FB_FONTPATH=\"${TINYSURF_SDL_FONT_PATH}\""
    TINYSURF_FB_FONT_SANS_SERIF="DejaVuSans.ttf"
    TINYSURF_FB_FONT_SANS_SERIF_BOLD="DejaVuSans-Bold.ttf"
    TINYSURF_FB_FONT_SANS_SERIF_ITALIC="DejaVuSans-Oblique.ttf"
    TINYSURF_FB_FONT_SANS_SERIF_ITALIC_BOLD="DejaVuSans-BoldOblique.ttf"
    TINYSURF_FB_FONT_SERIF="DejaVuSerif.ttf"
    TINYSURF_FB_FONT_SERIF_BOLD="DejaVuSerif-Bold.ttf"
    TINYSURF_FB_FONT_MONOSPACE="DejaVuSansMono.ttf"
    TINYSURF_FB_FONT_MONOSPACE_BOLD="DejaVuSansMono-Bold.ttf"
    TINYSURF_FB_FONT_CURSIVE="DejaVuSans.ttf"
    TINYSURF_FB_FONT_FANTASY="DejaVuSans.ttf")
  target_compile_options(tinysurf-sdl PRIVATE ${TINYSURF_WARNING_FLAGS} -include ${TINYSURF_CONFIG_HEADER})
  target_link_libraries(tinysurf-sdl PRIVATE
    ${TINYSURF_CORE_LIBRARIES}
    libnsfb
    $<$<BOOL:${TINYSURF_USE_QUICKJS}>:qjs>
    PkgConfig::FREETYPE)
  install(TARGETS tinysurf-sdl RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES ${PROJECT_SOURCE_DIR}/img/favicon.png ${PROJECT_SOURCE_DIR}/img/tinysurf.png ${MESSAGES_DIR}/Messages
    DESTINATION ${TINYSURF_SDL_RES_PATH})
  foreach(res adblock.css credits.html default.css internal.css licence.html quirks.css)
    get_filename_component(res_file ${GTK_RES_DIR}/${res} REALPATH)
    install(FILES ${res_file} DESTINATION ${TINYSURF_SDL_RES_PATH} RENAME ${res})
  endforeach()
endif()

if(TINYSURF_BUILD_HEADLESS)
  add_executable(tinysurf-headless
    ${TINYSURF_CORE_SOURCES}
    ${TINYSURF_JAVASCRIPT_SOURCES}
    frontends/headless/401login.c
    frontends/headless/bitmap.c
    frontends/headless/browser.c
    frontends/headless/dispatch.c
    frontends/headless/download.c
    frontends/headless/duck.c
    frontends/headless/fetch.c
    frontends/headless/filetype.c
    frontends/headless/layout.c
    frontends/headless/main.c
    frontends/headless/output.c
    frontends/headless/plot.c
    frontends/headless/schedule.c)
  target_sources(tinysurf-headless PRIVATE
    ${TINYSURF_GEN}/tinysurf_gresource.c
    ${TINYSURF_GEN}/messages_gresource.c)
  add_dependencies(tinysurf-headless testament)
  set_target_properties(tinysurf-headless PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
  target_include_directories(tinysurf-headless PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/frontends
    ${CMAKE_CURRENT_SOURCE_DIR}/content/handlers
    ${TINYSURF_GEN})
  target_compile_definitions(tinysurf-headless PRIVATE
    ${TINYSURF_CORE_DEFINES}
    nsheadless
    _XOPEN_SOURCE=700
    _POSIX_C_SOURCE=200809L
    _BSD_SOURCE
    _DEFAULT_SOURCE
    "HEADLESS_RESPATH=\"${TINYSURF_GTK_RES_PATH}\"")
  target_compile_options(tinysurf-headless PRIVATE ${TINYSURF_WARNING_FLAGS} -include ${TINYSURF_CONFIG_HEADER})
  target_link_libraries(tinysurf-headless PRIVATE
    ${TINYSURF_CORE_LIBRARIES}
    $<$<BOOL:${TINYSURF_USE_QUICKJS}>:qjs>
    PkgConfig::GLIB)
endif()

install(FILES ${PROJECT_SOURCE_DIR}/img/tinysurf-256x256.png
  DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps
  RENAME tinysurf.png)
